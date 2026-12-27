/* o4b_proto.h : "404x240 frame over usb0bulk10" protocol, shared by the AP hook (src/hook_bulk.c) and the pusher (src/s2bulk.c).
 *
 * Host -> radio, EP 0x0b. Each bulk transfer = one chunk = one pool element = one DEV_READ return.
 * Frame: 32 B header as a separate transfer, then ceil(len/2000) payload transfers. Everything is little-endian.
 * A chunk must not be a multiple of 512/1024 (except exactly 2048): otherwise there is no short packet and transfers merge. */
#ifndef O4B_PROTO_H
#define O4B_PROTO_H
#include <stdint.h>

#define O4B_MAGIC    0x3142344Fu          /* "O4B1" */
#define O4B_HDR_LEN  32u
#define O4B_CHUNK    2000u
#define O4B_ELEM     2048u                /* pool element of cfg1, class f_bulk */
#define O4B_W        404u
#define O4B_H        240u
#define O4B_LEN8     (O4B_W * O4B_H)      /* 96960 = 0x17AC0 */
#define O4B_LEN4     (O4B_W / 2u * O4B_H) /* 48480 = 0xBD60  */

struct o4b_hdr {
    uint32_t magic, seq, len, fmt, idx, crc, rsv, hcrc;
};

/* FNV-1a 32 over LE words: same as fb_checksum() in the hook and fnv() in pump.py */
static inline uint32_t o4b_fnv(const volatile uint32_t *w, uint32_t words)
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < words; i++) { h ^= w[i]; h *= 16777619u; }
    return h;
}
static inline uint32_t o4b_len(uint32_t fmt) { return fmt == 1u ? O4B_LEN4 : O4B_LEN8; }

/* does the start of the chunk look like a complete header (magic + header checksum) */
static inline int o4b_is_hdr(const volatile uint32_t *w) { return w[0] == O4B_MAGIC && o4b_fnv(w, 7u) == w[7]; }
/* are the fields valid */
static inline int o4b_hdr_ok(const volatile uint32_t *w)
{
    return w[3] <= 1u && w[4] <= 1u && w[2] == o4b_len(w[3]) && w[1] != 0u && w[1] != 0xFFFFFFFFu;
}
#endif
