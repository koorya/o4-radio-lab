/* prof_old.h : v6 loops as they were, for A/B (-DPROF, -DFM_OLD) */
/* row r of a color frame: 808 increments; th: subcarrier phase at the first picture sample */
static uint32_t *line_build_c6_old(uint32_t *d, uint32_t r, const volatile uint8_t *fb, uint32_t th)
{
    uint32_t yw[C6_YSTR / 4u], cw[C6_CSTR / 4u], k;
    const volatile uint8_t *g = fb + (r >> 2) * C6_GRP;
    const volatile uint32_t *s = (const volatile uint32_t *)(uintptr_t)(g + (r & 3u) * C6_YSTR);
    for (k = 0; k < C6_YSTR / 4u; k++) yw[k] = s[k];
    s = (const volatile uint32_t *)(uintptr_t)(g + C6_ROWS * C6_YSTR + ((r >> 1) & 1u) * C6_CSTR);
#ifdef AB_NOCRD
    for (k = 0; k < C6_CSTR / 4u; k++) cw[k] = 0x10203040u;   /* A/B: chroma row is not read */
#else
    for (k = 0; k < C6_CSTR / 4u; k++) cw[k] = s[k];
#endif

    const int8_t *c = (const int8_t *)cw;
    const uint8_t *y = (const uint8_t *)yw;
    const uint32_t *lut = fm_lut;
    uint32_t st = SC_STEP, hf = Y6_HALF;
    int32_t kk = SC_K;
    __asm__("" : "+r"(st), "+r"(hf), "+r"(kk));             /* do not decompose multiplications and additions by constants */
#undef UV_AT
#define UV_AT(q) (((uint32_t)((q)[0] * kk) & 0xffffu) | (uint32_t)((q)[1] * -kk) << 16)
#define H6(v)    ((fm_inc[1] >> 1 | 0x80000000u) + (v) * hf)       /* half increment: even 2h0, odd h0+h1 */
#define SCL(uv)  (SMUAD((uv), lut[th >> (32u - FM_LUT_BITS)]) << SC_SH)
#ifdef AB_NOCOL
#define C6S(uv) 0u                     /* A/B: luma without chroma */
#else
#define C6S(uv) SCL(uv)
#endif
#define C6_PIX(uv, a, b) do { \
        d[0] = C6S(uv) + (a) + (a); th += st; \
        d[1] = C6S(uv) + (a) + (b); th += st; d += 2; } while (0)
    uint32_t cur = UV_AT(c), prv = cur, h0 = H6(y[0] & 63u);
    for (const int8_t *ce = c + 2u * (C6_CELLS - 1u); ; ) {
        uint32_t last = c == ce, nxt = cur, w, h1, h2, h3, h4, uv;
        if (!last) { c += 2; nxt = UV_AT(c); }
        __builtin_memcpy(&w, y, 4); y += 3;                   /* 4 pixels = 3 bytes, LSB first; the fifth: start of the next cell */
        h1 = H6(w >> 6 & 63u); h2 = H6(w >> 12 & 63u);
        uv = SHADD16(cur, SHADD16(cur, prv));                 /* 3/4 of own cell + 1/4 of the neighbor */
        C6_PIX(uv, h0, h1); C6_PIX(uv, h1, h2);
        h3 = H6(w >> 18 & 63u); h4 = last ? h3 : H6(w >> 24 & 63u);
        uv = SHADD16(cur, SHADD16(cur, nxt));
        C6_PIX(uv, h2, h3); C6_PIX(uv, h3, h4);
        if (last) return d;
        prv = cur; cur = nxt; h0 = h4;
    }
}


static uint32_t fm_run_old(volatile uint32_t *dst, const uint32_t *inc, uint32_t n, uint32_t ph)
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

