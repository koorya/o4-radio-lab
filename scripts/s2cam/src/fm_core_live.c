/* fm_core_live.c : integer NTSC-M 525i FM for the AP hook, LIVE FRAMES.
 *
 * Based on fm_core.c (s2fm_hw): 15.36 Msps, slot 15360, phase is never reset.
 * v3: line of 976/977 samples (413 + 112 = 512512 per frame, 0 ppm vs NTSC; LINE_FRAC=0 restores 976), picture one
 *     line lower (22..261 and 285..524, counting from 0), black at 0 IRE (table fm_tab_850.h). 
 * Difference: picture rows come from a frame buffer in the radio's SHARERAM (FB), not from the RLE in card.h.
 * card.h is kept as the fallback ("HELLO O4 ANALOG") when there is no live frame.
 *
 * The double-buffering protocol lives in the hook (hook_fm_live.c); this file only receives a POINTER
 * to the active buffer + format, via fm_set_pending(). The switch is latched ONLY at the frame boundary
 * (line 524->0), so a field/frame is never torn in the middle.
 *
 * v5: row-by-row stream. g_frac (977-sample lines per frame, 112 = NTSC) changes only at the frame boundary; hooks FM_FRAME (frame boundary),
 *     FM_FIELD (first picture line of a field, before the row is read) and FM_ROW (where to take the row from). Without them the code = v3 bit for bit.
 *
 * v6: color (reference/08-camera.md): g_fmt == FB_FMT_C6, subcarrier g_sc, burst; fallback card_small.h (202x120).
 *     FM_ROW may return 0: neither buffer of the required format has the row, black is transmitted (sync and burst stay intact).
 *     Switches: FM_COLOR=0 removes color entirely, CARD_V5 restores the old card.h. With both switches = v5 bit for bit.
 *
 * All code is integer. NOT VERIFIED ON HARDWARE (verified on host/QEMU).
 */
#include <stdint.h>
#include "prof.h"
#ifndef FM_COLOR
#define FM_COLOR 1
#endif
#ifdef CARD_V5
#include "card.h"
#else
#include "card_small.h"
#endif
#include "fm_tab_850.h"

#define LINE_S 976u
#define HALF_S 488u
#ifndef LINE_FRAC
#define LINE_FRAC 1
#endif
#define LINE_MAX (LINE_S + LINE_FRAC)    /* size of the caller's line buffer, words */
#ifndef PIC_LINE1
#define PIC_LINE1 22u                    /* first picture line of field 1 (v2: 21); field 2 = +263 */
#endif
#define PIC_LINE2 (PIC_LINE1 + 263u)
#define SLOT_S 15360u

/* frame geometry (as in card.h / gen_fm): 404 picture samples x 240 rows */
#define FB_W   404u
#define FB_H   240u
#ifndef FB_STRIDE8
#define FB_STRIDE8 404u          /* 8 bits/pixel: bytes per row */
#endif
#ifndef FB_STRIDE4
#define FB_STRIDE4 202u          /* 4 bits/pixel: bytes per row */
#endif
#define FB_FMT_8BPP 0u
#define FB_FMT_4BPP 1u
#define FB_FMT_C6   2u           /* v6: 6-bit luma 404x240 + U,V int8 101x120, groups of 4 rows */

/* ---- v6: color. All constants: reference/08-camera.md, section 2 ---- */
#define C6_ROWS   4u
#define C6_YSTR   304u           /* bytes per luma row (75.75 words + 1 zero byte) */
#define C6_CSTR   204u           /* bytes per chroma row (101 x [U,V] + 2 zeros) */
#define C6_GRP    (C6_ROWS * C6_YSTR + 2u * C6_CSTR)     /* 1624 */
#define C6_CELLS  101u
#define SC_STEP   1000913455u    /* 315/88 MHz / 15.36 Msps * 2^32 (error 4.5e-10) */
#define SC_K      185            /* U,V code (0.5 IRE) -> multiplier; 185 * 850 * 2^5 = 5032000 = 0.49988 IRE */
#define SC_SH     5
#define Y6_HALF   7989150u       /* half a luma step: 63 * 2 * 7989150 = 100 IRE */
#define BURST_AT  82u            /* samples 82..120 = 5.34..7.88 us from the sync edge, 9 cycles */
#define BURST_N   39u
#define BURST_UV  ((uint32_t)(-40 * SC_K) & 0xffffu)     /* U = -20 IRE, V = 0 */
#if defined(__ARM_FEATURE_SIMD32)
#include <arm_acle.h>
#define SMUAD(a, b)   ((uint32_t)__smuad((int16x2_t)(a), (int16x2_t)(b)))
#define SHADD16(a, b) ((uint32_t)__shadd16((int16x2_t)(a), (int16x2_t)(b)))
#else
static inline uint32_t SMUAD(uint32_t a, uint32_t b)
{ return (uint32_t)((int32_t)(int16_t)a * (int16_t)b) + (uint32_t)((int32_t)(int16_t)(a >> 16) * (int16_t)(b >> 16)); }
static inline uint32_t SHADD16(uint32_t a, uint32_t b)
{ return ((uint32_t)(((int32_t)(int16_t)a + (int16_t)b) >> 1) & 0xffffu) | (uint32_t)(((int32_t)(int16_t)(a >> 16) + (int16_t)(b >> 16)) >> 1) << 16; }
#endif

#include "fm_fast.h"
_Static_assert(FM_LUT_BITS == 10 && SC_SH == 5, "constants are hard-coded in fm_fast.h");

/* v6.1: working memory of the hot loops. MUST be in DTCM (task stack), the hook sets g_t before fm_init; without the hook: plain .bss */
struct fm_tcm {
    uint32_t lut[1u << FM_LUT_BITS];     /* copy of fm_lut: in ITCM its reads contend with instruction fetch */
    uint32_t yw[C6_YSTR / 4u], cw[(C6_CSTR + 4u) / 4u];
    uint32_t uv[2u * C6_CELLS];          /* half-cell chroma, ready for multiplication; shared by rows r, r+1 */
    const volatile uint8_t *key;         /* where uv was taken from; 0 = not valid */
};
static struct fm_tcm *g_t;
#ifndef FM_TCM_EXT
static struct fm_tcm g_t_bss;
#endif

static uint32_t *g_inc;                 /* phase increments of the line, LINE_MAX words. MUST be in DTCM (task stack) */
static uint32_t g_sc;                   /* subcarrier phase at sample 0 of the line being built (do not reset!) */
static uint32_t g_li, g_pos, g_ph;      /* line 0..524, position, phase accumulator (do not reset!) */

/* Start of line li = (512512*li + 262)/525 from the frame start. g_acc refers to the line being built; over 525 lines
   it returns to 262. Initialized in fm_init, not here: hook.ld has no .data. */
#if LINE_FRAC
static uint32_t g_len, g_acc, g_frac;
#define LINE_N g_len
static inline void line_len(void) { g_len = LINE_S + (g_acc + g_frac >= 525u); }
static inline void line_first(void) { g_acc = 262u; g_frac = 112u; line_len(); }
static inline void line_next(void) { g_acc += g_frac; if (g_acc >= 525u) g_acc -= 525u; line_len(); }
#else
#define LINE_N LINE_S
#define line_first() ((void)0)
#define line_next() ((void)0)
#endif

/* active frame source and the PENDING one (latched at the frame boundary) */
static const volatile uint8_t *g_fb;    /* 0 => card.h fallback */
static uint32_t g_fmt;
static const volatile uint8_t *g_pend_fb;
static uint32_t g_pend_fmt;
static uint32_t g_switches;             /* how many times the active buffer has changed (for the log) */
#ifndef FM_FRAME
#define FM_FRAME()      ((void)0)
#define FM_FIELD(f, p)  ((void)(p))
#define FM_ROW(r)       g_fb
#endif

/* The hook calls this when a new frame appears (or fallback fb=0). Held until the frame boundary. */
static void fm_set_pending(const volatile uint8_t *fb, uint32_t fmt)
{
    g_pend_fb = fb;
    g_pend_fmt = fmt;
}

static inline uint32_t *fill(uint32_t *d, uint32_t v, uint32_t n)
{
    while (n >= 4u) { d[0] = v; d[1] = v; d[2] = v; d[3] = v; d += 4; n -= 4u; }
    while (n--) *d++ = v;
    return d;
}
/* pulse at half-line k (0..524) of its field: 0..5 and 12..17 equalizing, 6..11 broad, then normal line sync */
static uint32_t pulse_len(uint32_t k, uint32_t second_half)
{
    if (k < 18u) return (k >= 6u && k < 12u) ? 416u : 35u;
    return second_half ? 0u : 72u;
}

#ifdef CARD_V5
/* --- picture from the RLE in card.h (v5 fallback, for comparison only) --- */
static uint32_t *line_build_card(uint32_t *d, uint32_t r)
{
    const uint8_t *s = card_rle + card_tab[22u + 2u * r];
    uint32_t skip = 73u, left = 404u, v = 0u, n;
    while (left) {
        uint32_t c = *s++; n = c & 15u; if (!n) n = *s++;
        if (skip) { uint32_t k = n < skip ? n : skip; skip -= k; n -= k; if (!n) continue; }
        uint32_t w = fm_inc[c >> 4];
        if (left != 404u) d[-1] = (uint32_t)(((int32_t)v >> 1) + ((int32_t)w >> 1));   /* transition midpoint */
        v = w; if (n > left) n = left;
        left -= n; d = fill(d, v, 2u * n);
    }
    return d;
}
#else
/* --- card_small.h fallback: 202x120, pixel = 4 samples x 2 lines --- */
static uint32_t *line_build_card(uint32_t *d, uint32_t r)
{
    const uint8_t *s = card_rle + card_tab[r >> 1];
    uint32_t left = 202u, v = 0u, n;
    while (left) {
        uint32_t c = *s++; n = c & 15u; if (!n) n = *s++;
        uint32_t w = fm_inc[c >> 4];
        if (left != 202u) d[-1] = (uint32_t)(((int32_t)v >> 1) + ((int32_t)w >> 1));   /* transition midpoint */
        v = w; left -= n; d = fill(d, v, 4u * n);
    }
    return d;
}
#endif

/* --- picture from the live frame FB --- */
/* the row is copied from SHARERAM to DTCM by words (fewest non-cacheable transactions), then expanded */
static uint32_t *line_build_fb(uint32_t *d, uint32_t r, const volatile uint8_t *fb, uint32_t fmt)
{
    uint32_t row[(FB_STRIDE8 + 3u) / 4u];                 /* <=101 words, on the stack (DTCM) */
    const volatile uint32_t *src;
    uint32_t nbytes, w, k;
    uint8_t *rb = (uint8_t *)row;

    if (fmt == FB_FMT_4BPP) { src = (const volatile uint32_t *)(uintptr_t)(fb + (uintptr_t)r * FB_STRIDE4); nbytes = FB_STRIDE4; }
    else                    { src = (const volatile uint32_t *)(uintptr_t)(fb + (uintptr_t)r * FB_STRIDE8); nbytes = FB_STRIDE8; }
    for (w = 0; w * 4u < nbytes; w++) row[w] = src[w];    /* fast word reads from SHARERAM */

    /* expand 404 pixels into 808 increments: o[2k]=inc_k, o[2k+1]=(inc_k>>1)+(inc_{k+1}>>1).
       All fm_inc[] are even, so inside a flat run the midpoint == the sample itself (bit for bit as gen_fm). */
    {
        int32_t cur, nxt;
        if (fmt == FB_FMT_4BPP) {
            uint32_t b = rb[0];
            cur = (int32_t)fm_inc[b & 15u];
            for (k = 0; k < FB_W; k++) {
                uint32_t idx2;
                if (k + 1u < FB_W) { uint32_t b2 = rb[(k + 1u) >> 1]; idx2 = ((k + 1u) & 1u) ? (b2 >> 4) : (b2 & 15u); nxt = (int32_t)fm_inc[idx2]; }
                else nxt = cur;
                d[0] = (uint32_t)cur;
                d[1] = (uint32_t)((cur >> 1) + (nxt >> 1));
                d += 2; cur = nxt;
            }
        } else {
            cur = (int32_t)fm_inc[rb[0] >> 4];
            for (k = 0; k < FB_W; k++) {
                nxt = (k + 1u < FB_W) ? (int32_t)fm_inc[rb[k + 1u] >> 4] : cur;
                d[0] = (uint32_t)cur;
                d[1] = (uint32_t)((cur >> 1) + (nxt >> 1));
                d += 2; cur = nxt;
            }
        }
    }
    return d;
}

#if FM_COLOR
/* C = U cos(th) - V sin(th); fm_lut[i] = 850 * (cos, sin) in the low and high halves, uv = (U, -V) * SC_K */
#define SC_AT(uv, th) (SMUAD((uv), fm_lut[(th) >> (32u - FM_LUT_BITS)]) << SC_SH)

static void burst_add(uint32_t *d, uint32_t th)
{
    const uint32_t *const fm_lut = g_t->lut;
    d += BURST_AT; th += BURST_AT * SC_STEP;
    for (uint32_t n = BURST_N; n; n--) { *d++ += SC_AT(BURST_UV, th); th += SC_STEP; }
}

/* row r of a color frame: 808 increments; th: subcarrier phase at the first picture sample.
   One chroma row per two rows (r >> 1): the odd row takes the uv computed by the preceding even one if it comes from the same buffer. */
static void c6_uv(uint32_t *o, const int8_t *c)
{
    int32_t kk = SC_K;
    __asm__("" : "+r"(kk));
#define UV_AT(q) (((uint32_t)((q)[0] * kk) & 0xffffu) | (uint32_t)((q)[1] * -kk) << 16)
    uint32_t cur = UV_AT(c), prv = cur, nxt;
    for (uint32_t n = C6_CELLS - 1u; n; n--) {
        c += 2; nxt = UV_AT(c);
        o[0] = SHADD16(cur, SHADD16(cur, prv));               /* 3/4 of own cell + 1/4 of the neighbor */
        o[1] = SHADD16(cur, SHADD16(cur, nxt)); o += 2;
        prv = cur; cur = nxt;
    }
    o[0] = SHADD16(cur, SHADD16(cur, prv)); o[1] = SHADD16(cur, SHADD16(cur, cur));
}
static uint32_t *line_build_c6(uint32_t *d, uint32_t r, const volatile uint8_t *fb, uint32_t th)
{
    struct fm_tcm *t = g_t;
    const volatile uint8_t *g = fb + (r >> 2) * C6_GRP, *cs = g + C6_ROWS * C6_YSTR + ((r >> 1) & 1u) * C6_CSTR;
    if (!(r & 1u) || t->key != cs) {
        cpy_w(t->cw, cs, (C6_CSTR + 4u) / 4u);                /* 52 words: one more than the row, still inside the buffer */
        c6_uv(t->uv, (const int8_t *)t->cw); t->key = cs;
    } else t->key = 0;
    cpy_w(t->yw, g + (r & 3u) * C6_YSTR, C6_YSTR / 4u);
    ((uint8_t *)t->yw)[C6_YSTR - 1u] = ((uint8_t *)t->yw)[C6_YSTR - 2u] >> 2;   /* pixel 404 = pixel 403 */
    const struct c6_par p = { t->lut, SC_STEP, Y6_HALF, fm_inc[1] >> 1 | 0x80000000u, th, t->uv + 2u * C6_CELLS };
    c6_pix(d, (const uint8_t *)t->yw, t->uv, &p);
    return d + 808u;
}

#ifdef FM_OLD
static uint32_t *line_build_c6_old(uint32_t *d, uint32_t r, const volatile uint8_t *fb, uint32_t th);
#define line_build_c6 line_build_c6_old
#endif
#define FM_COL() (g_fb && g_fmt == FB_FMT_C6)
#else
#define FM_COL() 0u
#define line_build_c6(d, r, fb, th) (d)
#define burst_add(d, th) ((void)(th))
#endif

static void line_build_(uint32_t li, uint32_t at)      /* at: slot sample at which the line will start */
{
    const uint32_t S = fm_inc[0], B = fm_inc[1];
    uint32_t h = 2u * li, *d = g_inc;
    const uint32_t th = g_sc; g_sc += LINE_N * SC_STEP;       /* continuous across lines, fields and slots */
    uint32_t r = li >= PIC_LINE2 ? li - PIC_LINE2 : li - PIC_LINE1;               /* picture row, >=240 -> none */
    if (r < 240u) {
        if (r == 0u) FM_FIELD(li >= PIC_LINE2, at);
        const uint32_t col = FM_COL();
        d = fill(d, S, 72u); d = fill(d, B, 74u);                 /* sync + back porch -> sample 146 */
        if (g_fb) {                                               /* live frame */
            PB(c0); const volatile uint8_t *fb = FM_ROW(r); PE(P_ROW, c0); PB(c1);
            if (!fb)    { d = fill(d, B, 808u); g_t->key = 0; }   /* no row: black */
            else if (col) d = line_build_c6(d, r, fb, th + 146u * SC_STEP);
            else          d = line_build_fb(d, r, fb, g_fmt);
            PE(P_C6, c1);
        } else d = line_build_card(d, r);                         /* fallback */
        fill(d, B, 22u);                                          /* front porch -> 976 */
        if (col) burst_add(g_inc, th);
        return;
    }
    for (uint32_t j = 0; j < 2u; j++, h++) {
        uint32_t p = pulse_len(h >= 525u ? h - 525u : h, h & 1u);
        d = fill(d, S, p); d = fill(d, B, HALF_S - p);
        /* burst on blanking lines with a normal line sync pulse: 9..21, 262, 272..284 */
        if (j == 0u && p == 72u && FM_COL()) burst_add(g_inc, th);
    }
}

static void line_build(uint32_t li, uint32_t at) { PB(c); line_build_(li, at); PE(P_LINE, c); }

static uint32_t fm_run(volatile uint32_t *dst, const uint32_t *inc, uint32_t n, uint32_t ph)
{
    const uint32_t *lut = g_t->lut;
    uint32_t b = n >> 3;
    if (b) { ph = fm_run8(dst, inc, lut, b, ph); dst += b * 8u; inc += b * 8u; n &= 7u; }
    while (n--) { ph += *inc++; *dst++ = lut[ph >> (32u - FM_LUT_BITS)]; }
    return ph;
}
#if defined(PROF) || defined(FM_OLD)
#include "prof_old.h"
#endif
#ifdef FM_OLD
#define fm_run fm_run_old
#endif

/* buf: uint32_t[LINE_MAX] array on the task stack (DTCM). fb/fmt: initial source (0 => card.h). */
static void fm_init(uint32_t *buf)
{
#ifndef FM_TCM_EXT
    if (!g_t) g_t = &g_t_bss;
#endif
    cpy_w(g_t->lut, fm_lut, 1u << FM_LUT_BITS); g_t->key = 0;
    g_inc = buf; g_li = 0u; g_pos = 0u; g_ph = 0u; g_sc = 0u;
    g_fb = g_pend_fb; g_fmt = g_pend_fmt;                 /* latch the initial frame */
#if LINE_FRAC
    buf[LINE_S] = fm_inc[1];                              /* sample 977 is always blank; line_build does not touch it */
#endif
    line_first(); line_build(0u, 0u);
}

static void fill_slot_fm(volatile uint32_t *b)
{
    uint32_t left = SLOT_S;
    while (left) {
        uint32_t n = LINE_N - g_pos; if (n > left) n = left;
        { PB(c); g_ph = fm_run(b, g_inc + g_pos, n, g_ph); PE(P_RUN, c); }
        b += n; left -= n; g_pos += n;
        if (g_pos >= LINE_N) {
            g_pos = 0u;
            if (++g_li >= 525u) {                         /* frame boundary: latch the pending buffer */
                g_li = 0u;
                if (g_fb != g_pend_fb || g_fmt != g_pend_fmt) g_switches++;
                g_fb = g_pend_fb; g_fmt = g_pend_fmt;
            }
            line_next();
            if (g_li == 0u) { FM_FRAME(); line_len(); }       /* g_acc is 262 again: the fraction may be changed */
            line_build(g_li, SLOT_S - left);
        }
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
