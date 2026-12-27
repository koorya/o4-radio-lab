/* stream_tx.h : "stream" mode of the pusher: camera rows are sent in groups of 8 while the camera is writing the slot. Included from s2bulk.c.
 * v6, --color: O4S2, groups of 4 luma rows + 2 chroma rows (conv_c6.h). Without --color the O4S1 stream is the same as in v5.
 * UV is in the same slot, the camera writes it in parallel with Y: chroma rows of group g end at Y row 18g+13, we wait for the start of 18g+15.
 *
 * Camera (measured): slots in a ring, period 33.36666 ms, raster top to bottom, 1080 Y rows in 28.40 ms, then a pause of ~5 ms.
 * Rows are read from the cacheable mmap only after dc civac: without it 62 % of live rows are stale.
 * Frame start = change of row 0 of the slot. A group is ready when the camera has started row y+2 (seen as a change of samples) or when that time
 * has passed according to the raster (the scene may not have changed). */
#define CAM_P   33.36666e-3
#define CAM_ROW 26.30e-6
#define SRC(y)  ((uint32_t)(y) * CAM_H / O4B_H)
static void civac(const uint8_t *p, size_t n)
{
#ifdef __aarch64__
    static uintptr_t l; if (!l) { uint64_t c; __asm__("mrs %0, ctr_el0" : "=r"(c)); l = 4u << (c >> 16 & 15); }
    const uint8_t *e = p + n;
    for (p = (const uint8_t *)((uintptr_t)p & ~(l - 1)); p < e; p += l) __asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
#else
    (void)p; (void)n; __sync_synchronize();
#endif
}
#define UVOFF 0x195000u                   /* start of UV in the slot: STRIDE * 1080 */
#include "conv_c6.h"
struct sfmt { uint32_t magic, fmt, rows, ng, pay, len; };
static const struct sfmt SF[2] = { { O4S_MAGIC, 0, O4S_ROWS, O4S_NG, O4S_PAY, O4S_LEN }, { O4S2_MAGIC, O4S2_FMT, O4S2_ROWS, O4S2_NG, O4S2_PAY, O4S2_LEN } };
static uint32_t pk[QMAX][O4S2_LEN / 4], full[2][O4S2_NG * O4S2_PAY / 4];       /* packets in flight; the last two frames for --save */
static uint32_t *pk_seal(uint32_t *p, const struct sfmt *f, uint32_t g, uint32_t tune, double t)
{
    p[0] = f->magic; p[1] = o.seq; p[2] = g; p[3] = tune; p[4] = (uint32_t)(uint64_t)(t * 1e6); p[5] = f->fmt; p[6] = o4b_fnv(p + 8, f->pay / 4); p[7] = o4b_fnv(p, 7);
    return p;
}
static uint32_t tune_word(uint32_t *soft)            /* target and threshold; soft: extra margin for the first 45 s */
{
    int k = o.color ? 4 : 2; *soft = o.pll && o.target + 1500 <= 33000 && o.need + k <= (int)SF[o.color].ng ? 1500u + ((uint32_t)k << 16) : 0;
    return (uint32_t)o.target | (uint32_t)o.need << 16 | (uint32_t)o.pll << 24;
}
/* row fingerprint: 6 places of 8 B */
static uint64_t rkey(int s, uint32_t row)
{
    const uint8_t *p = ring + (size_t)s * SLOT + (size_t)row * STRIDE; uint64_t h = 0, v;
    for (int x = 0; x < 6; x++) { const uint8_t *a = p + 8 + x * 232; civac(a, 8); memcpy(&v, a, 8); h = h * 0x9E3779B97F4A7C15ull + v; }
    return h;
}
/* timestamp in the picture (--stamp): 32 bits of 4 pixels each in the group rows, MSB on the left: 24 bits of time (10 us) + checksum */
static void stamp(uint8_t *row4, unsigned rows, double t)
{
    uint32_t v = (uint32_t)((uint64_t)(t * 1e5) & 0xFFFFFFu), c = (v ^ v >> 8 ^ v >> 16 ^ 0x5A) & 255; v = v << 8 | c;
    for (unsigned r = 0; r < rows; r++, row4 += O4B_W / 2) for (int i = 0; i < 32; i++) row4[2 * i] = row4[2 * i + 1] = v >> (31 - i) & 1 ? 0xFF : 0x22;
}
static void stamp6(uint8_t *d, double t)      /* same for an O4S2 group: 4 rows, 128 pixels white or black, chroma under them 0 */
{
    uint32_t v = (uint32_t)((uint64_t)(t * 1e5) & 0xFFFFFFu), c = (v ^ v >> 8 ^ v >> 16 ^ 0x5A) & 255; v = v << 8 | c;
    for (unsigned r = 0; r < O4S2_ROWS; r++) for (int i = 0; i < 32; i++) memset(d + r * O4S2_YSTR + 3 * i, v >> (31 - i) & 1 ? 0xFF : 0, 3);
    for (unsigned r = 0; r < 2; r++) memset(d + O4S2_ROWS * O4S2_YSTR + r * O4S2_CSTR, 0, 64);
}
struct lag { double s, m; unsigned n; };
static void lag_add(struct lag *l, double v) { l->s += v; if (v > l->m) l->m = v; l->n++; }
#define LAG(l) (l).n ? (l).s / (l).n * 1e3 : 0, (l).m * 1e3

static double cam_wait(int s, uint64_t k0, double t_pred, double limit)      /* wait for row 0 to change; <0: unchanged until limit */
{
    nap(t_pred - 0.4e-3 - now());
    for (;;) { double t = now(); if (rkey(s, 0) != k0) return now(); if (t > limit || stop) return -1; nap(60e-6); }
}
/* catch the camera: the first slot that changed; -1 stop */
static int cam_sync(double *S)
{
    uint64_t k[NS]; double w = now(); for (int s = 0; s < NS; s++) k[s] = rkey(s, 0);
    while (!stop) {
        for (int s = 0; s < NS; s++) if (rkey(s, 0) != k[s]) { *S = now(); return s; }
        nap(200e-6); if (now() - w > 5) { printf("WARN camera stalled: slots unchanged for 5 s\n"); w = now(); }
    }
    return -1;
}
/* one group: 8 slot rows -> 4-bit; histogram for the tone of the next frame */
static void conv8(const uint8_t *slot, unsigned g, const uint8_t *lut, uint8_t *d, unsigned *hist)
{
    static uint16_t x0[O4B_W]; static uint8_t w4[O4B_W], d3[766], d4[1021]; uint8_t gr[O4B_W];
    if (!d4[1020]) {
        for (uint32_t x = 0; x < O4B_W; x++) { x0[x] = (uint16_t)(x * CAM_W / O4B_W); w4[x] = (x + 1) * CAM_W / O4B_W - x0[x] == 4; }
        for (uint32_t i = 0; i < 766; i++) d3[i] = (uint8_t)((i + 1) / 3);
        for (uint32_t i = 0; i < 1021; i++) d4[i] = (uint8_t)((i + 2) / 4);
    }
    for (unsigned y = g * O4S_ROWS; y < (g + 1) * O4S_ROWS; y++, d += O4B_W / 2) {
        const uint8_t *s = slot + (size_t)SRC(y) * STRIDE; civac(s, CAM_W);
        for (uint32_t x = 0; x < O4B_W; x++) { const uint8_t *p = s + x0[x]; uint32_t v = (uint32_t)p[0] + p[1] + p[2]; gr[x] = w4[x] ? d4[v + p[3]] : d3[v]; }
        for (uint32_t x = 0; x < O4B_W / 2; x++) d[x] = (uint8_t)(lut[gr[2 * x]] | lut[gr[2 * x + 1]] << 4);
        if (y % 4 == 0) for (uint32_t x = 0; x < O4B_W; x += 4) hist[gr[x]]++;
    }
}
static void tone_lv(const unsigned *hist)                       /* levels t_lo/t_hi: as in tone(), but from the previous frame's histogram */
{
    static int init; unsigned n = 0; for (int i = 0; i < 256; i++) n += hist[i];
    if (n && (!o.have_lo || !o.have_hi)) {
        double lo = pct(hist, n, 1), hi = pct(hist, n, 99); if (hi - lo < 48) { double m = (lo + hi) / 2; lo = m - 24; hi = m + 24; }
        double k = init ? 1 - exp(-CAM_P / .5) : 1; t_lo += k * (lo - t_lo); t_hi += k * (hi - t_hi); init = 1;
    }
    if (o.have_lo) t_lo = o.lo;
    if (o.have_hi) t_hi = o.hi;
}
static void tone_lut(const unsigned *hist, uint8_t *lut)
{
    tone_lv(hist); double d = t_hi - t_lo; if (d < 1) d = 1;
    for (int i = 0; i < 256; i++) { double x = (i - t_lo) / d; x = x < 0 ? 0 : x > 1 ? 1 : x; lut[i] = (uint8_t)rint(2 + pow(x, o.gamma) * 13); }
}
static int run_stream(void)
{
    const struct sfmt *f = &SF[o.color]; const unsigned NG = f->ng, ROWS = f->rows; static struct tone6 t6;
    unsigned hist[256] = { 0 }; uint8_t lut[256];
    if (!o.base && ion_base()) return finish(1);
    memfd = open(o.devmem, O_RDONLY | O_CLOEXEC); if (memfd < 0) { printf("ERR open %s: %s\n", o.devmem, strerror(errno)); return finish(1); }
    void *m = mmap64(0, (size_t)NS * SLOT, PROT_READ, MAP_SHARED, memfd, (off64_t)o.base);
    if (m == MAP_FAILED) { printf("ERR mmap: %s\n", strerror(errno)); return finish(1); }
    ring = m; mlockall(MCL_CURRENT | MCL_FUTURE);
    printf("stream base=0x%llx depth=%d target=%d us need=%d pll=%d%s\n", (unsigned long long)o.base, o.depth, o.target, o.need, o.pll, o.stamp ? " STAMP" : "");
    if (o.color) printf("color O4S2 sat=%.2f uvrows=%d gamma=%.2f\n", o.sat, o.uvrows, o.gamma);
    /* for the first 45 s, while the FM phase converges, target and threshold have extra margin: otherwise at the window edge the frame bottom may be late */
    uint32_t soft, tune_w = tune_word(&soft);
    double S, t; int s = cam_sync(&S), r = 0, lost = 0; if (s < 0) return finish(0);
    { static uint8_t tmp[O4S2_PAY]; const uint8_t *sl = ring + (size_t)((s + NS - 1) % NS) * SLOT; memset(lut, 2, sizeof lut);
      for (unsigned g = 0; g < NG; g++) if (o.color) conv_c6(sl, g, &t6, tmp, hist, 1); else conv8(sl, g, lut, tmp, hist); }   /* tone from a completed frame */
    struct lag det = { 0 }, snd = { 0 }, urb = { 0 }, per = { 0 }; unsigned stat = 0, nochg = 0, miss = 0, resync = 0, late = 0; double t_st = now(), c0 = cpu_t(), pm = 1; unsigned long nc = 0;
    for (long i = 0; !stop && (!o.n || o.n < 0 || i < o.n); ) {
        s = (s + 1) % NS; double pred = S + CAM_P; uint64_t k0 = rkey(s, 0), kg[O4S2_NG]; uint32_t yr[O4S2_NG];
        for (unsigned g = 0; g < NG; g++) { yr[g] = SRC(g * ROWS + ROWS - 1) + 2; kg[g] = rkey(s, yr[g]); }
        if (o.color) { tone_lv(hist); tone6_make(&t6, t_lo, t_hi, o.gamma, o.sat); } else tone_lut(hist, lut);
        memset(hist, 0, sizeof hist);
        t = cam_wait(s, k0, pred, pred + 1.5e-3);
        if (t < 0) {                                                    /* row 0 unchanged: same scene or the camera lost sync */
            miss++; if (++lost > 3) { resync++; printf("WARN resynchronizing with the camera\n"); if ((s = cam_sync(&S)) < 0) break; lost = 0; continue; }
            S = pred;
        } else {
            lost = 0; double e = t - pred; lag_add(&per, fabs(e)); if (e < pm) pm = e;
            if (e < -3e-3 || e > 1e-3) S = t; else S = pred + (e < 0 ? e : e * .05);       /* lower envelope: polling delays only ever add */
        }
        uint8_t *fp = (uint8_t *)full[i & 1];
        for (unsigned g = 0; g < NG && !r; g++) {
            double tr = S + (yr[g] + 1) * CAM_ROW; nap(tr - now());
            while (rkey(s, yr[g]) == kg[g]) { if (now() > tr + .5e-3) { nochg++; break; } nap(50e-6); }
            t = now(); lag_add(&det, t - tr); if (t - tr > 1.5e-3) late++;
            uint32_t *p = pk[q_wr % QMAX]; uint8_t *d = (uint8_t *)(p + 8);
            if (o.color) conv_c6(ring + (size_t)s * SLOT, g, &t6, d, hist, o.uvrows); else conv8(ring + (size_t)s * SLOT, g, lut, d, hist);
            if (o.stamp) { double ts = S + (yr[g] - 1) * CAM_ROW; if (o.color) stamp6(d, ts); else stamp(d, O4S_ROWS, ts); }  /* timestamp = the camera finished writing the last row of the group */
            memcpy(fp + g * f->pay, d, f->pay); pk_seal(p, f, g, i < 1350 ? tune_w + soft : tune_w, t);
            if (!o.dry) r = send_chunk(p, f->len, (int)g);
            lag_add(&snd, now() - t);
            unsigned long n0 = nc = ncms; q_reap(0); for (; n0 < ncms; n0++) lag_add(&urb, cms[n0 & 0xFFFF] * 1e-3);
        }
        if (r) { st_err++; if (r == -2) break; r = 0; }
        else { st_frames++; st_bytes += NG * f->pay; last_out = fp; last_len = NG * f->pay; saved = 0; }
        do o.seq++; while (o.seq == 0 || o.seq == 0xFFFFFFFFu);
        i++;
        if (++stat == (unsigned)(o.prof ? o.prof : 300)) {
            double n = now();
            printf("S seq=%u cam_fps=%.3f start_jit=%.3f/%.3f/%.3f row_read=%.2f/%.2f proc_submit=%.2f/%.2f urb=%.2f/%.2f ms(avg/max) cpu=%.2f ms/frame unchanged=%u late=%u miss=%u resync=%u err=%u lo=%.1f hi=%.1f\n",
                o.seq, stat / (n - t_st), pm * 1e3, LAG(per), LAG(det), LAG(snd), LAG(urb), (cpu_t() - c0) * 1e3 / stat, nochg, late, miss, resync, st_err, t_lo, t_hi);
            det = snd = urb = per = (struct lag){ 0 }; pm = 1; stat = 0; t_st = n; c0 = cpu_t();
        }
    }
    (void)nc; return finish(r == -2);
}
/* O4S2 color bars without the camera: group pace and order as with the camera (paced) or without pauses (bench --color). Codes = model/gen_fm_color.py bars() */
static void bars_make(uint8_t *fb, double lv)
{
    static const uint8_t C[8][3] = { { 1, 1, 1 }, { 1, 1, 0 }, { 0, 1, 1 }, { 0, 1, 0 }, { 1, 0, 1 }, { 1, 0, 0 }, { 0, 0, 1 }, { 0, 0, 0 } };
    uint32_t y6[8]; int8_t uv[8][2];
    for (int i = 0; i < 8; i++) {
        double R = C[i][0] * lv, G = C[i][1] * lv, B = C[i][2] * lv, y = .299 * R + .587 * G + .114 * B, u = 49.211 * (B - y), v = 87.728 * (R - y), a = sqrt(u * u + v * v), m;
        y *= 100; m = 120 - y; if (y + 33 < m) m = y + 33;
        if (m > 63.5) m = 63.5;
        if (a > m) { u *= m / a; v *= m / a; }
        y6[i] = (uint32_t)rint(y * .63); uv[i][0] = (int8_t)rint(2 * u); uv[i][1] = (int8_t)rint(2 * v);
    }
    memset(fb, 0, O4S2_NG * O4S2_PAY);
    for (uint32_t g = 0; g < O4S2_NG; g++, fb += O4S2_PAY) {
        for (uint32_t r = 0; r < O4S2_ROWS; r++) for (uint32_t x = 0; x < O4B_W; x++) { uint32_t b = 6 * x, w = y6[x * 8 / O4B_W] << (b & 7); uint8_t *d = fb + r * O4S2_YSTR + b / 8; d[0] |= (uint8_t)w; d[1] |= (uint8_t)(w >> 8); }
        for (uint32_t r = 0; r < 2; r++) for (uint32_t k = 0; k < 101; k++) memcpy(fb + O4S2_ROWS * O4S2_YSTR + r * O4S2_CSTR + 2 * k, uv[(4 * k + 2) * 8 / O4B_W], 2);
    }
}
static int run_bars(int paced)
{
    const struct sfmt *f = &SF[1]; uint8_t *fb = (uint8_t *)full[0]; int r = 0; uint32_t soft, tw; double S, late = 0; long i;
    if (!paced) { o.pll = 0; if (o.n < 0) o.n = 200; }
    tw = tune_word(&soft); bars_make(fb, o.level / 100); S = now() + .05;
    printf("bars %.0f%% %s depth=%d target=%d us need=%d pll=%d\n", o.level, paced ? "at camera pace" : "no pauses", o.depth, o.target, o.need, o.pll);
    for (i = 0; !stop && r != -2 && (o.n <= 0 || i < o.n); i++) {
        r = 0;
        for (uint32_t g = 0; g < f->ng && !r; g++) {                 /* finish sending a started frame even after stop */
            if (paced) { double t = S + i * CAM_P + (SRC(g * f->rows + f->rows - 1) + 3) * CAM_ROW; nap(t - now()); if (now() - t > late) late = now() - t; }
            uint32_t *p = pk[q_wr % QMAX]; memcpy(p + 8, fb + g * f->pay, f->pay); pk_seal(p, f, g, paced && i < 1350 ? tw + soft : tw, now());
            if (!o.dry) r = send_chunk(p, f->len, (int)g);
            q_reap(0);
        }
        if (r) { st_err++; continue; }
        st_frames++; st_bytes += f->ng * f->pay; last_out = fb; last_len = f->ng * f->pay; saved = 0;
        do o.seq++; while (o.seq == 0 || o.seq == 0xFFFFFFFFu);
        if (paced && (i + 1) % 300 == 0) { printf("B seq=%u frames=%ld late_max=%.2f ms err=%u\n", o.seq, i + 1, late * 1e3, st_err); late = 0; }
    }
    return finish(r == -2);
}
/* timestamps for the old cam mode: slot start is derived from a measurement at the beginning (the camera period is stable) */
static double cal_S; static int cal_s = -1;
static void cam_calib(void)
{
    double S; int s = cam_sync(&S); if (s < 0) return;
    int s0 = s; double S0 = S, best = 1;
    for (int k = 1; k <= 90 && !stop; k++) { s = (s + 1) % NS; uint64_t k0 = rkey(s, 0); double t = cam_wait(s, k0, S + k * CAM_P, S + k * CAM_P + 5e-3); if (t > 0 && t - (S + k * CAM_P) < best) best = t - (S + k * CAM_P); }
    cal_S = S0 + (best < 1 ? best : 0); cal_s = s0; printf("calibration: slot %d start %.6f correction %.3f ms\n", s0, cal_S, best * 1e3);
}
static void cam_stamp(uint8_t *f4, int slot)                             /* slot: number of the slot that was read */
{
    long n = (long)((now() - cal_S) / CAM_P); while (((cal_s + n) % NS + NS) % NS != slot) n--;
    for (unsigned g = 0; g < O4S_NG; g++) stamp(f4 + g * O4S_PAY, O4S_ROWS, cal_S + n * CAM_P + (SRC(g * O4S_ROWS + O4S_ROWS - 1) + 1) * CAM_ROW);
}
