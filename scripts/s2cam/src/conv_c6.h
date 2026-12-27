/* conv_c6.h : O4S2 group (4 rows of 6-bit luma + 2 rows of U,V) from an NV12 slot. Prototype for stream_tx.h (replaces conv8).
 * Requires: STRIDE 1536, UVOFF 0x195000, SRC(y) = y*1080/240, civac(p,n). Reference: model/cam.py. */
struct tone6 { uint8_t y6[256]; float ku[256], kv[256], lim[256]; };       /* indexed by gray 0..255; ku,kv: U,V code per 1 Cb,Cr code; lim: |C| limit, codes */
static void tone6_make(struct tone6 *t, double lo, double hi, double gamma, double sat)
{
    double d = hi - lo; if (d < 1) d = 1;
    for (int i = 0; i < 256; i++) {
        double x = (i - lo) / d; x = x < 0 ? 0 : x > 1 ? 1 : x;
        double Y = 100 * pow(x, gamma), g = gamma * pow(x < 1e-3 ? 1e-3 : x, gamma - 1); if (g > 1.5) g = 1.5;
        g *= sat * 255 / d; t->y6[i] = (uint8_t)rint(Y * .63);
        t->ku[i] = (float)(2 * .49211 * 1.772 * 100 / 255 * g); t->kv[i] = (float)(2 * .87728 * 1.402 * 100 / 255 * g);
        double m = 120 - Y; if (Y + 33 < m) m = Y + 33; if (m > 63.5) m = 63.5; t->lim[i] = (float)(2 * m);
    }
}
static void conv_c6(const uint8_t *slot, unsigned g, const struct tone6 *t, uint8_t *out, unsigned *hist, int uvrows)
{
    static uint16_t x0[405], c0[102]; uint8_t gr[4][404 + 4];
    if (!x0[404]) { for (int x = 0; x <= 404; x++) x0[x] = (uint16_t)(x * 1440 / 404); for (int k = 0; k <= 101; k++) c0[k] = (uint16_t)(k * 720 / 101); }
    memset(out, 0, 1624);
    for (unsigned r = 0; r < 4; r++) {
        const uint8_t *s = slot + (size_t)SRC(4 * g + r) * STRIDE; uint8_t *q = gr[r] + 2, *d = out + r * 304; civac(s, 1440);
        for (int x = 0; x < 404; x++) { const uint8_t *p = s + x0[x]; unsigned v = (unsigned)p[0] + p[1] + p[2]; q[x] = (uint8_t)(x0[x + 1] - x0[x] == 4 ? (v + p[3] + 2) / 4 : (2 * v + 3) / 6); }
        q[-1] = q[-2] = q[0]; q[404] = q[405] = q[403];
        for (int x = 0; x < 404; x += 4, d += 3) {
            uint32_t w = 0;
            for (int i = 0; i < 4; i++) { const uint8_t *p = q + x + i; int f = (6 * p[0] + 2 * (p[-1] + p[1]) - p[-2] - p[2] + 4) >> 3; w |= (uint32_t)t->y6[f < 0 ? 0 : f > 255 ? 255 : f] << (6 * i); }
            d[0] = (uint8_t)w; d[1] = (uint8_t)(w >> 8); d[2] = (uint8_t)(w >> 16);
        }
        if (r == 0) for (int x = 0; x < 404; x += 4) hist[q[x]]++;
    }
    for (unsigned c = 0; c < 2; c++) {
        unsigned ra = (2 * g + c) * 9 / 2, rb = ra + 2 > 539 ? 539 : ra + 2; int8_t *d = (int8_t *)out + 1216 + 204 * c;
        const uint8_t *a = slot + UVOFF + (size_t)ra * STRIDE, *b = slot + UVOFF + (size_t)rb * STRIDE; civac(a, 1440); if (uvrows > 1) civac(b, 1440); else b = a;
        for (int k = 0; k < 101; k++) {
            int su = 0, sv = 0, n = c0[k + 1] - c0[k];
            for (int i = 2 * c0[k]; i < 2 * c0[k + 1]; i += 2) { su += a[i] + b[i]; sv += a[i + 1] + b[i + 1]; }
            const uint8_t *p = gr[2 * c] + 2 + 4 * k, *q = gr[2 * c + 1] + 2 + 4 * k; unsigned m = (unsigned)(p[0] + p[1] + p[2] + p[3] + q[0] + q[1] + q[2] + q[3] + 4) >> 3;
            float u = ((float)su / (float)(2 * n) - 128.f) * t->ku[m], v = ((float)sv / (float)(2 * n) - 128.f) * t->kv[m], e = u * u + v * v, l = t->lim[m];
            if (e > l * l) { float f = l / sqrtf(e); u *= f; v *= f; }
            d[2 * k] = (int8_t)lrintf(u); d[2 * k + 1] = (int8_t)lrintf(v);
        }
    }
}
