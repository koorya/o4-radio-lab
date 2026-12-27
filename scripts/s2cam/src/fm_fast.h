/* fm_fast.h : v6.1, hot loops of the FM core and copying. Same bits as v6; the same computation in C alongside for the host.
 * Rationale (measurements: reference/08-camera.md): all AP memory except TCM is non-cacheable (MPU, TEX=1 C=0 B=0), a single word read
 * from SHARERAM or .bss costs tens of cycles. Hence burst reads with LDM, and tables and intermediate rows in DTCM. */
#ifndef FM_FAST_H
#define FM_FAST_H
#include <stdint.h>

/* copy n words in bursts of 8 */
static inline void cpy_w(volatile void *dst, const volatile void *src, uint32_t n)
{
    volatile uint32_t *d = (volatile uint32_t *)dst; const volatile uint32_t *s = (const volatile uint32_t *)src;
#if defined(__arm__)
    uint32_t b = n >> 3; n &= 7u;
    if (b) __asm__ volatile(
        "1:\tldmia %1!, {r3, r4, r5, r6, r8, r9, r10, r12}\n\tsubs %2, #1\n\tstmia %0!, {r3, r4, r5, r6, r8, r9, r10, r12}\n\tbne 1b\n"
        : "+r"(d), "+r"(s), "+r"(b) : : "r3", "r4", "r5", "r6", "r8", "r9", "r10", "r12", "cc", "memory");
    if (n & 4u) { __asm__ volatile("ldmia %1!, {r3, r4, r5, r6}\n\tstmia %0!, {r3, r4, r5, r6}\n" : "+r"(d), "+r"(s) : : "r3", "r4", "r5", "r6", "memory"); n &= 3u; }
#endif
    while (n--) *d++ = *s++;
}

struct c6_par { const uint32_t *lut; uint32_t st, hf, base, th; const uint32_t *end; };
#if defined(__arm__)
/* ph += inc; I/Q = lut[ph >> 22]; in blocks of 8 samples. Returns: new phase */
uint32_t fm_run8(volatile uint32_t *dst, const uint32_t *inc, const uint32_t *lut, uint32_t blocks, uint32_t ph);
/* picture row: cell = 4 pixels (24 bits) = 8 samples, two half-cells each with its own uv */
void c6_pix(uint32_t *d, const uint8_t *y, const uint32_t *uv, const struct c6_par *p);
__asm__(
".syntax unified\n\t.section .text.fm_fast,\"ax\",%progbits\n\t.balign 8\n"
"\t.thumb_func\n\t.type fm_run8,%function\nfm_run8:\n"
"\tpush {r4-r11, lr}\n\tldr r12, [sp, #36]\n\t.balign 8\n"
"1:\tldmia r1!, {r4-r11}\n"
"\tadd r4, r12, r4\n"
"\tadd r5, r4, r5\n\tlsr r4, r4, #22\n"
"\tadd r6, r5, r6\n\tlsr r5, r5, #22\n"
"\tadd r7, r6, r7\n\tlsr r6, r6, #22\n"
"\tldr r4, [r2, r4, lsl #2]\n\tadd r8, r7, r8\n"
"\tldr r5, [r2, r5, lsl #2]\n\tlsr r7, r7, #22\n"
"\tldr r6, [r2, r6, lsl #2]\n\tadd r9, r8, r9\n"
"\tldr r7, [r2, r7, lsl #2]\n\tlsr r8, r8, #22\n"
"\tadd r10, r9, r10\n\tlsr r9, r9, #22\n"
"\tldr r8, [r2, r8, lsl #2]\n\tadd r12, r10, r11\n"
"\tldr r9, [r2, r9, lsl #2]\n\tlsr r10, r10, #22\n"
"\tsubs r3, r3, #1\n\tlsr r11, r12, #22\n"
"\tldr r10, [r2, r10, lsl #2]\n"
"\tldr r11, [r2, r11, lsl #2]\n"
"\tstmia r0!, {r4-r11}\n"
"\tbne 1b\n"
"\tmov r0, r12\n\tpop {r4-r11, pc}\n\t.size fm_run8, .-fm_run8\n"
/* r0 d, r1 y, r2 uv, r3 lut, r4 st, r5 hf, r6 base, r7 th, r8 24 bits of pixels, r9 uv, r10/r11 half-increments of adjacent pixels, r12/lr */
".macro C6P sh, a, b\n"
"\tlsr r12, r7, #22\n\tadd r7, r7, r4\n"
"\tubfx \\b, r8, #\\sh, #6\n"
"\tldr r12, [r3, r12, lsl #2]\n\tlsr lr, r7, #22\n"
"\tmla \\b, \\b, r5, r6\n\tadd r7, r7, r4\n"
"\tldr lr, [r3, lr, lsl #2]\n"
"\tsmuad r12, r9, r12\n"
"\tsmuad lr, r9, lr\n"
"\tadd r12, \\a, r12, lsl #5\n"
"\tadd r12, r12, \\a\n"
"\tadd lr, \\a, lr, lsl #5\n"
"\tadd lr, lr, \\b\n"
"\tstrd r12, lr, [r0], #8\n"
".endm\n"
"\t.balign 8\n\t.thumb_func\n\t.type c6_pix,%function\nc6_pix:\n"
"\tpush {r4-r11, lr}\n\tldr r12, [r3, #20]\n\tpush {r12, lr}\n"
"\tldrb r10, [r1]\n\tldmia r3, {r3, r4, r5, r6, r7}\n"
"\tand r10, r10, #63\n\tmla r10, r10, r5, r6\n\t.balign 8\n"
"1:\tldr r8, [r1], #3\n\tldr r9, [r2], #4\n"
"\tC6P 6, r10, r11\n\tC6P 12, r11, r10\n"
"\tldr r9, [r2], #4\n"
"\tC6P 18, r10, r11\n\tC6P 24, r11, r10\n"
"\tldr r12, [sp]\n\tcmp r2, r12\n\tbne 1b\n"
"\tpop {r12, lr}\n\tpop {r4-r11, pc}\n\t.size c6_pix, .-c6_pix\n\t.text\n");
#else
static uint32_t fm_run8(volatile uint32_t *dst, const uint32_t *inc, const uint32_t *lut, uint32_t blocks, uint32_t ph)
{
    for (uint32_t n = blocks * 8u; n; n--) { ph += *inc++; *dst++ = lut[ph >> 22]; }
    return ph;
}
static void c6_pix(uint32_t *d, const uint8_t *y, const uint32_t *uv, const struct c6_par *p)
{
    uint32_t th = p->th, a = (y[0] & 63u) * p->hf + p->base;
    for (; uv != p->end; y += 3) {
        uint32_t w = (uint32_t)y[0] | (uint32_t)y[1] << 8 | (uint32_t)y[2] << 16 | (uint32_t)y[3] << 24;
        for (uint32_t k = 1; k <= 4u; k++) {
            uint32_t b = (w >> (6u * k) & 63u) * p->hf + p->base, u = uv[(k - 1u) >> 1];
            *d++ = (SMUAD(u, p->lut[th >> 22]) << 5) + a + a; th += p->st;
            *d++ = (SMUAD(u, p->lut[th >> 22]) << 5) + a + b; th += p->st;
            a = b;
        }
        uv += 2;
    }
}
#endif
#endif
