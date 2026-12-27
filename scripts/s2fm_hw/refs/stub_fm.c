// stub_fm.c : L1C stub (b 0x18b88 -> s 0x73018028, r0=descriptor, r1=port). AMT bw3 "constant" -> DMA 15.36 Msps, 15360 samples/ms.
// Words are taken from the stock builder for bw4 (emu/h5.out.txt), cross-check in emu/h6.c. NOT TESTED ON HARDWARE.
#include <stdint.h>
struct ctl { volatile uint32_t cnt, mode, base, period, pos, active, tails; };
#ifndef CTL
#define CTL ((struct ctl *)0x732f0000u)
#endif
#define SLOT_S 15360u
void slot_stub(uint32_t *d, uint32_t port)
{
    struct ctl *c = CTL;
    if (port != 0u || !(d[8] >> 31)) return;
    uint32_t start = (d[7] >> 24) & 1u, tail = !(d[9] >> 31);
    if (start && !tail) c->active = (c->mode == 2u);
    if (!c->active) return;
    d[7]  = (d[7] & 0x01800000u) | 0x00080000u;        // delay 8
    d[8]  = 0u;
    d[11] = (d[11] & 0xc0ffffffu) | 0x07000000u;       // rate2+1
    d[16] = (d[16] & ~(0x3fu << 16)) | (0x1fu << 16);  // HB mask: 3 stages
    d[0] &= 0xc0000000u;                               // CP = 0
    // w12 is left alone: 122.88/247*2^29 = 0x0feb6fe5 is the same for bw3/4/5
    if (tail) {
        d[1] = 0x63004000u; d[9] = 0x00000185u;
        d[35] = (d[35] & 0xfffc0000u) | SLOT_S;        // tail tag 0x00a8 is set by stock
        c->tails++; c->active = 0u; return;
    }
    d[1]  = 0x6303c000u;                               // 15 x 1024, 3 HB
    d[9]  = 0x80008185u;                               // DMA, rate2 = 6
    d[16] &= ~(1u << 13);
    d[35] = (d[35] & 0xfffc0000u) | SLOT_S;
    uint32_t q = c->base + (c->pos >> 1);
    d[33] = (d[33] & 0xfffc0000u) | (q & 0x3ffffu);
    d[34] = q & 0x3ffffu;
    uint32_t p = c->pos + SLOT_S;
    c->pos = p >= c->period ? p - c->period : p;
    c->cnt++;
}
