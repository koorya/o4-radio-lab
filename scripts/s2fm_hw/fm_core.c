/* fm_core.c : целочисленный ЧМ NTSC-M 525i для AP-хука. 15.36 Мвыб/с, строка 976 отсчётов, слот 15360.
 * Вставляется в hook_*.c вместо line_setup/fill_slot; card.h прежний (s2r5), fm_tab.h делает gen_fm.py --emit-h.
 * НА ЖЕЛЕЗЕ НЕ ПРОВЕРЕНО. */
#include <stdint.h>
#include "card.h"
#include "fm_tab_850.h"
#define LINE_S 976u
#define HALF_S 488u
#define SLOT_S 15360u

static uint32_t *g_inc;                 /* приращения фазы строки, 976 слов. Буфер ОБЯЗАН быть в DTCM: .bss хука (0x61180000) некэшируемая */
static uint32_t g_li, g_pos, g_ph;      /* строка 0..524, позиция в ней, аккумулятор фазы (не сбрасывать!) */

static inline uint32_t *fill(uint32_t *d, uint32_t v, uint32_t n)
{
    while (n >= 4u) { d[0] = v; d[1] = v; d[2] = v; d[3] = v; d += 4; n -= 4u; }
    while (n--) *d++ = v;
    return d;
}
/* импульс на полустроке k (0..524) своего поля: 0..5 и 12..17 уравнивающие, 6..11 широкие, дальше строчные */
static uint32_t pulse_len(uint32_t k, uint32_t second_half)
{
    if (k < 18u) return (k >= 6u && k < 12u) ? 416u : 35u;
    return second_half ? 0u : 72u;
}
static void line_build(uint32_t li)
{
    const uint32_t S = fm_inc[0], B = fm_inc[1];
    uint32_t h = 2u * li, *d = g_inc;
    uint32_t r = li >= 284u ? li - 284u : li - 21u;               /* строка таблицы, >= 240 -> нет картинки */
    if (r < 240u) {
        d = fill(d, S, 72u); d = fill(d, B, 74u);
        const uint8_t *s = card_rle + card_tab[22u + 2u * r];
        uint32_t skip = 73u, left = 404u, v = 0u, n;
        while (left) {
            uint32_t c = *s++; n = c & 15u; if (!n) n = *s++;
            if (skip) { uint32_t k = n < skip ? n : skip; skip -= k; n -= k; if (!n) continue; }
            uint32_t w = fm_inc[c >> 4];
            if (left != 404u) d[-1] = (uint32_t)(((int32_t)v >> 1) + ((int32_t)w >> 1));   /* середина перехода */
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
/* buf - массив uint32_t[976] на стеке задачи (stack_size 0x1000 -> 0x2000), проверить в логе, что адрес 0x2000xxxx..0x2006xxxx */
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
