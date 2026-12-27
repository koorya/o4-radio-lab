/* prof_bench.h : microbenchmark of the computation parts (interrupts masked, minimum of 5) and profile printout */
#include "o4b_proto.h"
#undef line_build_c6
static uint32_t pb_r[24];
static uint32_t __attribute__((noinline)) pb_rdw(uint32_t *d, const volatile uint32_t *s, uint32_t n) { for (uint32_t k = 0; k < n; k++) d[k] = s[k]; return 0; }
#define BN(i, ...) do { uint32_t m_ = ~0u; for (int q_ = 0; q_ < 5; q_++) { uint32_t c_; __asm__ volatile("cpsid i\n\tisb" ::: "memory"); c_ = PCYC; \
    __VA_ARGS__; __asm__ volatile("dsb sy" ::: "memory"); c_ = PCYC - c_; __asm__ volatile("cpsie i" ::: "memory"); if (c_ < m_) m_ = c_; } pb_r[i] = m_; } while (0)
static uint32_t *pb_c6old(uint32_t *d, uint32_t r, const volatile uint8_t *fb) { return line_build_c6_old(d, r, fb, 12345u); }
static void pf_bench(uint32_t *buf)
{
    REG32(0xE000EDFCu) |= 1u << 24; REG32(0xE0001FB0u) = 0xC5ACCE55u; REG32(0xE0001000u) |= 1u;
    const volatile uint8_t *fb = (const volatile uint8_t *)(uintptr_t)FB_A_ADDR;
    volatile uint32_t *ring = (volatile uint32_t *)(uintptr_t)RING, *bss = (volatile uint32_t *)(uintptr_t)0x611A0000u;
    uint32_t *d = buf, *L = g_t->lut; static uint32_t sink;
    BN(0, );                                                   /* empty measurement */
    BN(1, pb_rdw(d, (const volatile uint32_t *)fb, 127u));     /* SHARERAM by words, 127 */
    BN(2, cpy_w(d, fb, 128u));                                 /* SHARERAM LDM, 128 */
    BN(3, pb_c6old(d, 4u, fb));                                /* whole v6 row */
    BN(4, line_build_c6(d, 4u, fb, 12345u));                   /* new, even (with chroma) */
    BN(5, g_t->key = fb + C6_GRP + 1216u; line_build_c6(d, 5u, fb, 12345u));   /* new, odd */
    BN(6, line_build_fb(d, 4u, fb, FB_FMT_4BPP));              /* v5 row, 4-bit */
    { struct c6_par p = { fm_lut, SC_STEP, Y6_HALF, 0u, 1u, g_t->uv + 202u };
      BN(7, c6_pix(d, (const uint8_t *)g_t->yw, g_t->uv, &p)); p.lut = L;   /* pixels, table in ITCM */
      BN(8, c6_pix(d, (const uint8_t *)g_t->yw, g_t->uv, &p)); }            /* pixels, table in DTCM */
    BN(9, sink += fm_run_old(ring, d, 976u, 1u));              /* fm_run v6 -> SHARERAM */
    BN(10, sink += fm_run_old(d, d, 976u, 1u));                /* fm_run v6 -> DTCM */
    BN(11, sink += fm_run8(ring, d, fm_lut, 122u, 1u));        /* new, table in ITCM -> SHARERAM */
    BN(12, sink += fm_run8(ring, d, L, 122u, 1u));             /* new, table in DTCM -> SHARERAM */
    BN(13, sink += fm_run8(d, d, L, 122u, 1u));                /* new, everything in DTCM */
    BN(14, burst_add(d, 1u));
    BN(15, sink += o4b_fnv(bss, 406u));                        /* packet FNV from .bss */
    BN(16, sink += o4b_fnv(d, 406u));                          /* packet FNV from DTCM */
    BN(17, pb_rdw((uint32_t *)(uintptr_t)FB_B_ADDR, bss, 406u));   /* copy .bss -> SHARERAM by words */
    BN(18, cpy_w((volatile uint32_t *)(uintptr_t)FB_B_ADDR, d, 406u));   /* copy DTCM -> SHARERAM, LDM/STM */
    BN(19, for (int k = 0; k < 64; k++) sink = *(volatile uint32_t *)&g_li);   /* 64 reads + 64 writes of a .bss variable */
    BN(20, for (uint32_t k = 0; k < 64u; k++) (void)REG32(CTL));   /* 64 single SHARERAM reads */
    BN(21, c6_uv(g_t->uv, (const int8_t *)g_t->cw));
    g_t->key = 0;
    line_build(0u, 0u);                                        /* restore line 0 */
    g_sc = LINE_N * SC_STEP;                                   /* as after fm_init */
    for (uint32_t i = 0; i < P_N; i++) { pf[i].sum = pf[i].n = pf[i].max = 0u; pf[i].min = ~0u; }
}
static void pf_log(void)
{
    static uint32_t k;
    if (++k % 8u == 0u) for (uint32_t i = 0; i < 24u; i += 8u)
        AP_LOG(4, "[O4PB] %u: %u %u %u %u %u %u %u %u\r\n", i, pb_r[i], pb_r[i+1], pb_r[i+2], pb_r[i+3], pb_r[i+4], pb_r[i+5], pb_r[i+6], pb_r[i+7]);
    static const char *const nm[P_N] = { "slot", "run", "line", "pic", "row", "fnv", "copy", "pkt", "read", "rxon" };
    for (uint32_t i = 0; i < P_N; i++) {
        if (pf[i].n) AP_LOG(4, "[O4PF] %s n%u avg%u min%u max%u\r\n", nm[i], pf[i].n, pf[i].sum / pf[i].n, pf[i].min, pf[i].max);
        pf[i].sum = pf[i].n = pf[i].max = 0u; pf[i].min = ~0u;
    }
}
