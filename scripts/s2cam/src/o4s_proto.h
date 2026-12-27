/* o4s_proto.h : row-by-row stream "O4S1", shared by the hook and the pusher. Each bulk transfer is self-contained:
 * 32 B header + 8 rows of 202 B (4-bit) = 1648 B (not a multiple of 512). Frame = 30 groups, frame start = seq change. */
#ifndef O4S_PROTO_H
#define O4S_PROTO_H
#include "o4b_proto.h"
#define O4S_MAGIC  0x3153344Fu            /* "O4S1" */
#define O4S_ROWS   8u
#define O4S_NG     (O4B_H / O4S_ROWS)     /* 30 */
#define O4S_PAY    (O4S_ROWS * O4B_W / 2u)/* 1616 */
#define O4S_LEN    (O4B_HDR_LEN + O4S_PAY)/* 1648 */
#define O4S_FULL   ((1u << O4S_NG) - 1u)
/* w[0] magic, [1] seq, [2] group, [3] tuning: phase target, us (0..15) | group threshold (16..23) | tracking on (24),
 * [4] camera time, us (for analysis), [5] 0, [6] payload FNV, [7] FNV of words 0..6 */
#endif
