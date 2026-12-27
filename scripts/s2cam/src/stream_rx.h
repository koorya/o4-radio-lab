/* stream_rx.h : row-by-row stream in the hook, hardware-independent (the same code in the host test build).
 * Requires: ST_CYC() 624 MHz cycle counter, ST_FB(i) address of FB_A/FB_B, ST_DSB(), rxp_copy(), g_fb/g_pend_fb/g_fmt/g_switches, g_frac.
 * rx_task: st_packet(). tx_task: st_field() at the picture start of each field, st_row() on every row, st_frame() at the frame boundary.
 * Both tasks run on one core, so the counters are in plain .bss; frame rows are in SHARERAM (FB_A/FB_B).
 *
 * v6: two protocols, O4S1 (4-bit, 30 groups of 8 rows) and O4S2 (color, 60 groups of 4 rows). Each buffer has its own format st.fmt[]:
 * when the protocol changes on the fly, the other buffer holds a frame with a DIFFERENT layout; a row must not be taken from it, such a row is black. */
#ifndef ST_FNV
#define ST_FNV(w, n) o4b_fnv((w), (n))
#endif
#define ST_CPU 624                        /* cycles per us */
#define ST_FIELD_US 16683
#define ST_SH(f)  ((f) == O4S2_FMT ? 2u : 3u)          /* log2 of rows per group */
#define ST_NG(f)  ((f) == O4S2_FMT ? O4S2_NG : O4S_NG)
#define ST_PAY(f) ((f) == O4S2_FMT ? O4S2_PAY : O4S_PAY)
_Static_assert(O4S_ROWS == 8u && O4S2_ROWS == 4u && FB_FMT_4BPP == 1u && FB_FMT_C6 == O4S2_FMT, "format");
static struct {
    volatile uint32_t on, cur;            /* stream is active; buffer being received */
    volatile uint32_t fmt[2];             /* buffer layout: 1 = O4S1, 2 = O4S2, 0 = not a stream */
    volatile uint64_t mask[2];            /* received row groups of the buffer */
    uint32_t seq[2], shown[2], tg[2][O4S2_NG];
    uint32_t tune, idle;
    int32_t ef; uint32_t locked;          /* smoothed phase error, us */
    /* counters */
    uint32_t pkt, pkc, bad, frames, skip, late, hole, lead[2], rep;       /* pkc: O4S2 packets out of pkt */
    int32_t dsum, dmin, dmax, dn, smin;   /* window: field phase relative to reception of group 0; smallest row margin, us */
    uint32_t gmin;                        /* window: groups received by the time of the latch */
} st;

static void st_window(void) { st.dsum = st.dn = 0; st.dmin = st.smin = 0x7fffffff; st.dmax = -0x7fffffff; st.gmin = 99u; }
static uint32_t st_on(void) { return st.on; }

/* 1: stream packet (counted), 0: not ours */
static int st_packet(const volatile uint32_t *w, uint32_t len)
{
    uint32_t f;
    if (len == O4S_LEN && w[0] == O4S_MAGIC) f = FB_FMT_4BPP;
    else if (len == O4S2_LEN && w[0] == O4S2_MAGIC) f = O4S2_FMT;
    else return 0;
    uint32_t now = ST_CYC(), g = w[2], c = st.cur, pay = ST_PAY(f);
    PB(c0); uint32_t h = ST_FNV(w + 8, pay / 4u); PE(P_FNV, c0);
    if (ST_FNV(w, 7u) != w[7] || g >= ST_NG(f) || (f == O4S2_FMT && w[5] != O4S2_FMT) || h != w[6]) { st.bad++; return 1; }
    st.pkt++; if (f == O4S2_FMT) st.pkc++;
    if (!st.on || st.seq[c] != w[1] || st.fmt[c] != f) {        /* new frame: the buffer that is not on air */
        if (!st.on) { g_pend_fb = g_fb; g_pend_fmt = g_fmt; }   /* cancel an O4B1 frame not yet taken on air: its buffer is about to be overwritten */
        c = g_fb == ST_FB(0) ? 1u : 0u;
        uint64_t old = st.mask[c];
        st.mask[c] = 0u; ST_DSB();                              /* from this point on tx_task will not take it */
        if (g_fb == ST_FB(c)) { st.mask[c] = old; c ^= 1u; st.mask[c] = 0u; ST_DSB(); }
        if (!st.on) {                                           /* the other buffer is complete and in the format in which it is on air now */
            st.shown[0] = st.shown[1] = 1u; st.mask[c ^ 1u] = ~0ull; st.locked = 0u;
            st.fmt[c ^ 1u] = g_fb == ST_FB(c ^ 1u) ? g_fmt : 0u;
        }
        if (!st.shown[c]) st.skip++;
        st.seq[c] = w[1]; st.shown[c] = 0u; st.fmt[c] = f; st.cur = c; st.frames++; ST_DSB(); st.on = 1u;
    }
    st.tune = w[3];
    PB(c1); rxp_copy(ST_FB(c) + g * pay, (const volatile uint8_t *)(w + 8), pay); PE(P_COPY, c1);
    st.tg[c][g] = now;
    ST_DSB();
    st.mask[c] |= 1ull << g;                                    /* written only by rx_task; tx_task may see the word halves separately, which is harmless */
    return 1;
}
static void st_stop(void) { st.on = 0u; }
static int32_t st_wrap(int32_t e)
{
    while (e > ST_FIELD_US / 2) e -= ST_FIELD_US;
    while (e < -ST_FIELD_US / 2) e += ST_FIELD_US;
    return e;
}
/* picture start of field f (0/1); t_nom: cycle at which the line falls with uniform generation */
static void st_field(uint32_t f, uint32_t t_nom)
{
    if (!st.on) return;
    uint32_t c = st.cur, m = st.fmt[c], ng = ST_NG(m), n = st.tune >> 16 & 0xffu;
    if (n > ng) n = ng;
    uint64_t need = (1ull << n) - 1u, got = st.mask[c];
    if ((g_fb == ST_FB(c) && g_fmt == m) || (got & need) != need) { st.rep++; return; }
    g_fb = g_pend_fb = ST_FB(c); g_fmt = g_pend_fmt = m; g_switches++;
    st.shown[c] = 1u; st.lead[f]++; st.idle = 0u;
    for (n = 0u; n < ng && (got & 1u); got >>= 1) n++;
    if (n < st.gmin) st.gmin = n;
    int32_t d = (int32_t)(t_nom - st.tg[c][0]) / ST_CPU;
    st.dsum += d; st.dn++; if (d < st.dmin) st.dmin = d; if (d > st.dmax) st.dmax = d;
    int32_t e = st_wrap(d - (int32_t)(st.tune & 0xffffu));
    if (!st.locked) { st.locked = 1u; st.ef = e; }
    else st.ef = st_wrap(st.ef + st_wrap(e - st.ef) / 8);
}
/* FM frame boundary: fraction of 977-sample lines for the next frame. +1 = +1 sample/frame = +1.95 ppm; 0..224 = +-218 ppm */
static void st_frame(void)
{
    int32_t v = 0;
    if (st.on && ++st.idle < 8u && (st.tune >> 24 & 1u)) { v = st.ef / 16; if (v > 112) v = 112; if (v < -112) v = -112; }
    g_frac = (uint32_t)(112 - v);                               /* field is late (e>0): shorter frame */
}
/* where to take row r of the active frame from; if not ready: the same row of the other buffer (previous frame); 0: nowhere to take it from */
static const volatile uint8_t *st_row(uint32_t r)
{
    if (!st.on) return g_fb;
    uint32_t c = g_fb == ST_FB(1), m = g_fmt, g = r >> ST_SH(m);
    if (st.fmt[c] != m) { st.late++; st.hole++; return 0; }     /* the buffer is already being overwritten in another format */
    if (!(st.mask[c] >> g & 1u)) {
        st.late++;
        if (!(st.mask[c ^ 1u] >> g & 1u)) st.hole++;
        if (st.fmt[c ^ 1u] != m) { st.hole += st.mask[c ^ 1u] >> g & 1u; return 0; }
        return ST_FB(c ^ 1u);
    }
    if (c == st.cur && st.idle < 2u && !(r & ((1u << ST_SH(m)) - 1u))) {
        int32_t s = (int32_t)(ST_CYC() - st.tg[c][g]) / ST_CPU;
        if (s >= 0 && s < st.smin) st.smin = s;
    }
    return ST_FB(c);
}
