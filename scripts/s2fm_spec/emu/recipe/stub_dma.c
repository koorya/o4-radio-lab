// L1C debug hook stub (call b 0x18b88 -> s 0x73018028, r0=descriptor, r1=port, before the doorbell).
// Converts the WHOLE AMT burst (first/middle/last/tail) from "constant" to the stock DMA form.
// NOT TESTED ON HARDWARE. Words are checked against the output of the stock builder in QEMU (emu/h4.c).
#include <stdint.h>
struct ctl {            // lives in SHARERAM, written by the AP
    volatile uint32_t cnt;     // +0  descriptors converted (excluding tails)
    volatile uint32_t mode;    // +4  0 = leave alone, 2 = DMA
    volatile uint32_t base;    // +8  buffer start in qwords: (address-0x73100000)>>3
    volatile uint32_t period;  // +c  signal period in samples, even, >= 7680
    volatile uint32_t pos;     // +10 current position in samples
    volatile uint32_t active;  // +14 burst was started in DMA (the source is not changed within a burst)
    volatile uint32_t tails;   // +18 tails converted
};
#ifndef CTL
#define CTL ((struct ctl *)0x73180000u)
#endif
void slot_stub(uint32_t *d, uint32_t port)
{
    struct ctl *c = CTL;
    if (port != 0u || !(d[8] >> 31)) return;           // only port 0 and only constant
    uint32_t start = (d[7] >> 24) & 1u, last = (d[7] >> 23) & 1u;
    uint32_t tail = !(d[9] >> 31);                     // a tail has w9 b31 = 0
    if (start && !tail) c->active = (c->mode == 2u);   // the mode is latched at the start of the burst
    if (!c->active) return;
    d[7]  = (d[7] & 0x01800000u) | 0x00040000u;        // constant-mode bits b27..25 cleared, delay=4
    d[8]  = 0u;
    d[11] = (d[11] & 0xc0ffffffu) | 0x0d000000u;       // rate+1
    d[0] &= 0xc0000000u;                               // CP = 0
    if (tail) { d[9] = 0x00000305u; c->tails++; c->active = 0u; return; }
    d[1]  = 0x5403c000u;                               // 15 x 512
    d[9]  = 0x80008305u;                               // DMA, rate 12
    d[16] &= ~(1u << 13);                              // same as stock DMA
    uint32_t q = c->base + (c->pos >> 1);
    d[33] = (d[33] & 0xfffc0000u) | (q & 0x3ffffu);    // the upper bits of w33 belong to another field
    d[34] = q & 0x3ffffu;
    uint32_t p = c->pos + 7680u;
    c->pos = p >= c->period ? p - c->period : p;
    c->cnt++;
}
