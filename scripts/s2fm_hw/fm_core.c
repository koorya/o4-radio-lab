/* fm_core.c : integer FM NTSC-M 525i for the AP hook. 15.36 Msps, line 976 samples, slot 15360.
 * Goes into hook_*.c in place of line_setup/fill_slot; card.h is unchanged (s2r5), fm_tab.h is produced by gen_fm.py --emit-h.
 * NOT TESTED ON HARDWARE. */
#include <stdint.h>
#include "card.h"
#include "fm_tab_850.h"
#define LINE_S 976u
#define HALF_S 488u
#define SLOT_S 15360u

static uint32_t *g_inc;                 /* phase increments of the line, 976 words. The buffer MUST be in DTCM: the hook .bss (0x61180000) is non-cacheable */
static uint32_t g_li, g_pos, g_ph;      /* line 0..524, position within it, phase accumulator (do not reset!) */

static inline uint32_t *fill(uint32_t *d, uint32_t v, uint32_t n)
{
    while (n >= 4u) { d[0] = v; d[1] = v; d[2] = v; d[3] = v; d += 4; n -= 4u; }
    while (n--) *d++ = v;
    return d;
}
/* pulse at half-line k (0..524) of its field: 0..5 and 12..17 equalizing, 6..11 broad, then line sync */
static uint32_t pulse_len(uint32_t k, uint32_t second_half)
{
    if (k < 18u) return (k >= 6u && k < 12u) ? 416u : 35u;
    return second_half ? 0u : 72u;
}
static void line_build(uint32_t li)
{
    const uint32_t S = fm_inc[0], B = fm_inc[1];
    uint32_t h = 2u * li, *d = g_inc;
    uint32_t r = li >= 284u ? li - 284u : li - 21u;               /* test card row, >= 240 -> no picture */
    if (r < 240u) {
        d = fill(d, S, 72u); d = fill(d, B, 74u);
        const uint8_t *s = card_rle + card_tab[22u + 2u * r];
        uint32_t skip = 73u, left = 404u, v = 0u, n;
        while (left) {
            uint32_t c = *s++; n = c & 15u; if (!n) n = *s++;
            if (skip) { uint32_t k = n < skip ? n : skip; skip -= k; n -= k; if (!n) continue; }
            uint32_t w = fm_inc[c >> 4];
            if (left != 404u) d[-1] = (uint32_t)(((int32_t)v >> 1) + ((int32_t)w >> 1));   /* midpoint of the transition */
            v = w; if (n > left) n = left;
            left -= n; d = fill(d, v, 2u * n);
        }
        fill(d, B, 22u);
        return;
    }
    for (uint32_t j = 0; j < 2u; j++, h++) {
        uint32_t p = pulse_len(h >= 525u ? h - 525u : h, h & 1u);
        d = fill(d, S, p); d = fill(d, B, HALF_S - p);
    }
}
static uint32_t fm_run(volatile uint32_t *dst, const uint32_t *inc, uint32_t n, uint32_t ph)
{
    const uint32_t *lut = fm_lut;
    const uint32_t sh = 32u - FM_LUT_BITS;
    while (n >= 4u) {
        register uint32_t a __asm__("r4"), b __asm__("r5"), c __asm__("r6"), e __asm__("r8");
        ph += inc[0]; a = lut[ph >> sh]; ph += inc[1]; b = lut[ph >> sh];
        ph += inc[2]; c = lut[ph >> sh]; ph += inc[3]; e = lut[ph >> sh];
        __asm__ volatile("stmia %0!, {%1,%2,%3,%4}" : "+r"(dst) : "r"(a), "r"(b), "r"(c), "r"(e) : "memory");
        inc += 4; n -= 4u;
    }
    while (n--) { ph += *inc++; *dst++ = lut[ph >> sh]; }
    return ph;
}
/* buf is a uint32_t[976] array on the task stack (stack_size 0x1000 -> 0x2000); check in the log that the address is 0x2000xxxx..0x2006xxxx */
static void fm_init(uint32_t *buf) { g_inc = buf; g_li = 0u; g_pos = 0u; g_ph = 0u; line_build(0u); }
static void fill_slot_fm(volatile uint32_t *b)
{
    uint32_t left = SLOT_S;
    while (left) {
        uint32_t n = LINE_S - g_pos; if (n > left) n = left;
        g_ph = fm_run(b, g_inc + g_pos, n, g_ph);
        b += n; left -= n; g_pos += n;
        if (g_pos >= LINE_S) { if (++g_li >= 525u) g_li = 0u; g_pos = 0u; line_build(g_li); }
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
