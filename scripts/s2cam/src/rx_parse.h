/* rx_parse.h : hardware-independent O4B1 frame receiver. The same code goes into the AP hook and in the host test build.
 *
 * The including file defines:
 *   RXP_READ(buf, len)   DEV_READ: >0 bytes, 0 empty (stock itself waits 10 ms), <0 USB not ready
 *   RXP_DELAY(t)         pause in ticks;  RXP_TICK()  current tick (1 ms)
 *   RXP_FB(idx)          volatile uint8_t *: address of FB_A / FB_B
 *   RXP_ACTIVE() / RXP_PEND()   g_fb / g_pend_fb of the FM core
 *   RXP_CHECK(fb, fmt)   fb_checksum(fb, fmt, 2)
 *   RXP_PUBLISH(seq, idx, fmt, crc)   write the control block, gen last */
#ifndef RX_PARSE_H
#define RX_PARSE_H
#include "o4b_proto.h"

#define RXP_BUSY_TICKS  200u   /* wait for the target buffer to become free */
#define RXP_GAP_TICKS   500u   /* gap inside a frame after which it is considered cut off */
#define RXP_ERR_DELAY   50u    /* after DEV_READ < 0: stock prints a line to UART on every such call */
#define RXP_MARK        0x5A3C96F1u

struct rxp {
    uint32_t payload;                         /* 0 = waiting for a header, 1 = receiving payload */
    uint32_t seq, len, fmt, idx, crc;         /* current frame */
    uint32_t got, csz, t_data;
    uint32_t unseen;                          /* idx+1 of a buffer published but not yet picked up by tx_task */
    /* counters */
    uint32_t ok, hdr, bad, drop, stray, pub, fix, empty, err, bytes, last_seq;
    uint32_t st, isst;                        /* row-by-row stream packets; the last packet was one of them */
};

static int rxp_busy(struct rxp *s, uint32_t idx)
{
    const volatile uint8_t *fb = RXP_FB(idx), *act = RXP_ACTIVE(), *pend = RXP_PEND();
    if (s->unseen && pend == RXP_FB(s->unseen - 1u)) s->unseen = 0u;
    return fb == act || fb == pend || s->unseen == idx + 1u;
}

/* w: start of the chunk, >= 32 B */
static void rxp_header(struct rxp *s, const volatile uint32_t *w)
{
    s->payload = 0u;
    if (!o4b_is_hdr(w) || !o4b_hdr_ok(w)) { s->bad++; return; }
#ifdef RXP_STREAM
    st_stop();                                  /* the full-frame protocol has arrived */
#endif
    s->hdr++;
    s->seq = w[1]; s->len = w[2]; s->fmt = w[3]; s->idx = w[4]; s->crc = w[5];
    uint32_t t0 = RXP_TICK();
    while (rxp_busy(s, s->idx)) {
        if (RXP_TICK() - t0 >= RXP_BUSY_TICKS) { s->drop++; return; }  /* the frame tail will be rejected by magic */
        RXP_DELAY(1);
    }
    s->got = 0u; s->csz = 0u; s->t_data = RXP_TICK(); s->payload = 1u;
}

static void rxp_copy(volatile uint8_t *d, const volatile uint8_t *b, uint32_t m)
{
#ifdef RXP_COPYW
    if (!(((uintptr_t)d | (uintptr_t)b) & 3u)) { uint32_t n = m >> 2; RXP_COPYW(d, b, n); d += 4u * n; b += 4u * n; m &= 3u; }
#endif
    if (!(((uintptr_t)d | (uintptr_t)b) & 3u))
        for (; m >= 4u; m -= 4u, d += 4, b += 4) *(volatile uint32_t *)(uintptr_t)d = *(const volatile uint32_t *)(uintptr_t)b;
    while (m--) *d++ = *b++;
}

/* one read and its parsing; buf: O4B_ELEM bytes, 4-byte aligned */
static void rxp_step(struct rxp *s, uint8_t *buf)
{
    volatile uint32_t *w = (volatile uint32_t *)(uintptr_t)buf, *mark = 0;
    uint32_t want = 0u;
    if (s->payload && s->csz) {
        /* Stock reads the length from the element AFTER returning it to the pool (0xb83a -> 0xb844): if the element has already received
           the next transfer, n will belong to that one. A marker at the end of the expected chunk shows what was actually copied. */
        want = s->len - s->got; if (want > s->csz) want = s->csz;
        if (want >= 4u && !(want & 3u)) { mark = w + want / 4u - 1u; *mark = RXP_MARK; }
    }
    int n = RXP_READ(buf, O4B_ELEM);
    if (n <= 0) {
        if (n < 0) { s->err++; RXP_DELAY(RXP_ERR_DELAY); }
        else       { s->empty++; RXP_DELAY(1); }
        if (s->payload && RXP_TICK() - s->t_data >= RXP_GAP_TICKS) { s->drop++; s->payload = 0u; }
        return;
    }
    uint32_t u = (uint32_t)n; if (u > O4B_ELEM) u = O4B_ELEM;
#ifdef RXP_STREAM
    s->isst = 0u;
    if (RXP_STREAM(w, u)) { s->st++; s->isst = 1u; s->payload = 0u; s->unseen = 0u; return; }
#endif
    if (!s->payload) {
        if (u < O4B_HDR_LEN) { s->stray++; return; }
        rxp_header(s, w);
        return;
    }
    if (u >= O4B_HDR_LEN && o4b_is_hdr(w)) {              /* the host abandoned the frame and started the next one */
        s->drop++;
        rxp_header(s, w);
        return;
    }
    if (!s->csz) s->csz = u;
    else if (u < want && mark && *mark != RXP_MARK) { u = want; s->fix++; }
    uint32_t m = s->len - s->got; if (m > u) m = u;
    rxp_copy(RXP_FB(s->idx) + s->got, buf, m);
    s->got += m; s->bytes += m; s->t_data = RXP_TICK();
    if (s->got < s->len) return;
    s->payload = 0u;
    if (RXP_CHECK(RXP_FB(s->idx), s->fmt) == s->crc) s->ok++;
    RXP_PUBLISH(s->seq, s->idx, s->fmt, s->crc);
    s->pub++; s->last_seq = s->seq; s->unseen = s->idx + 1u;
}
#endif
