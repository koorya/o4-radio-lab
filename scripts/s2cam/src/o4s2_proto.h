/* o4s2_proto.h : row-by-row COLOR stream "O4S2" (hook and pusher). Coexists with O4S1 and O4B1, differs in magic and length.
 * A transfer is self-contained: 32 B header + 4 luma rows + 2 chroma rows = 1656 B (not a multiple of 512, < 2016). Frame = 60 groups. */
#ifndef O4S2_PROTO_H
#define O4S2_PROTO_H
#include "o4b_proto.h"
#define O4S2_MAGIC  0x3253344Fu           /* "O4S2" */
#define O4S2_ROWS   4u
#define O4S2_NG     60u
#define O4S2_YSTR   304u                  /* 404 pixels x 6 bits, LSB first: pixel i in bits 6i..6i+5; byte 303 = 0 */
#define O4S2_CSTR   204u                  /* 101 x [U int8, V int8], 0.5 IRE per code; bytes 202, 203 = 0 */
#define O4S2_PAY    (O4S2_ROWS * O4S2_YSTR + 2u * O4S2_CSTR)   /* 1624 */
#define O4S2_LEN    (O4B_HDR_LEN + O4S2_PAY)                   /* 1656 */
#define O4S2_FULL   ((1ull << O4S2_NG) - 1ull)
#define O4S2_FMT    2u                    /* core g_fmt */
/* w[0] magic, [1] seq (not 0, not ~0), [2] group 0..59, [3] phase target, us (0..15) | group threshold (16..23) | tracking on (24),
 * [4] camera time, us, [5] payload format = 2 (otherwise: st.bad), [6] payload FNV (406 words), [7] FNV of words 0..6.
 * In FB_A/FB_B the payload of group g is stored as is at offset g * 1624 (frame 97440 B <= 0x18000). */
_Static_assert(O4S2_NG * O4S2_PAY <= 0x18000u && O4S2_LEN <= 2016u && O4S2_LEN % 512u != 0u, "O4S2");
#endif
