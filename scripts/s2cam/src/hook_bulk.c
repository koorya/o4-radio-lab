/* hook_bulk.c -- 29696 AP hook: FM NTSC-M 525i, live frames, frame channel = usb0bulk10 (bulk OUT, EP 0x0b).
 *
 * Base: the v5 hook. The transmitter (tx_task, poll_frame, fm_core_live.c, stub, CTL) is unchanged;
 * added: flag g_tx_ready and task rx_task ("o4rx"): DEV_READ(usb0bulk10) -> O4B1 parsing (src/rx_parse.h) ->
 * FB_A/FB_B -> fb_fmt, fb_crc, fb_idx, fb_gen (gen last). tx_task sees fb_gen grow and latches the buffer at the
 * frame boundary. Protocol: src/o4b_proto.h, host: src/s2bulk.c.
 *
 * v6: color row-by-row stream O4S2 alongside O4S1 and O4B1 (o4s2_proto.h, stream_rx.h, fm_core_live.c, card_small.h).
 * Linking: hook.ld (ITCM 0x58000, .bss 0x61180000). Build: see the s2cam README.
 * v6c2: same picture bit for bit, half the cycles (fm_fast.h, buffers in DTCM). Bench measurements: reference/08-camera.md */
#include <stdint.h>
#ifndef V6TAG
#define V6TAG "2"
#endif
typedef void (*ap_log_fn)(int level, const char *fmt, ...);
typedef int  (*init_fn)(void);
typedef int  (*kal_task_create_fn)(void **handle, const void *attr);
typedef void (*vtask_delay_fn)(uint32_t ticks);
typedef uint32_t (*xtask_get_tick_fn)(void);
typedef void *(*dev_find_name_fn)(const char *name);
typedef void *(*dev_open_id_fn)(uint32_t dev_id, uint16_t flags);
typedef int  (*dev_read_fn)(void *dev, uint32_t off, void *buf, uint32_t len);
#define AP_LOG          ((ap_log_fn)0x00006a99u)
#define STOCK_INIT      ((init_fn)0x0000b075u)
#define KAL_TASK_CREATE ((kal_task_create_fn)0x00020355u)
#define VTASK_DELAY     ((vtask_delay_fn)0x00035cc1u)
#define XTASK_GET_TICK  ((xtask_get_tick_fn)0x00039d29u)
#define DEV_FIND_NAME   ((dev_find_name_fn)0x0000ee11u)
#define DEV_OPEN_ID     ((dev_open_id_fn)0x0000ee6du)
#define DEV_READ        ((dev_read_fn)0x0000ee99u)

#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))

#define MPU_RNR  0xe000ed98u
#define MPU_RBAR 0xe000ed9cu
#define MPU_RASR 0xe000eda0u
struct kal_task_attr {
    const char *name;
    void *stack_buf;
    uint32_t stack_size;
    uint32_t priority;
    uint32_t flags;
    void (*entry)(void *);
    void *arg;
    uint32_t rsv[3];
};
static void *g_task_handle;
static void *g_rx_handle;
static volatile uint32_t g_tx_ready;        /* tx_task has zeroed the control block: rx_task may publish */

static void map_shareram(void)
{
    REG32(MPU_RNR)  = 12u;
    REG32(MPU_RBAR) = 0x73000000u | 0x10u | 12u;
    REG32(MPU_RASR) = 0x1308002bu;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
}

/* emu/stub_fm.c, CTL=0x732f0000, 15.36 Msps */
static const unsigned char g_stub_fm[228] __attribute__((aligned(4))) = {
  0x70,0xb5,0x00,0x29,0x3d,0xd1,0x03,0x6a,0x00,0x2b,0x3a,0xda,
  0xc3,0x69,0x45,0x6a,0x13,0xf0,0x80,0x7f,0x2e,0x4b,0x06,0xd0,
  0x00,0x2d,0x04,0xda,0x5a,0x68,0x91,0x1e,0x4a,0x42,0x4a,0x41,
  0x5a,0x61,0x5a,0x69,0x5a,0xb3,0xc2,0x69,0x00,0x26,0xd0,0xf8,
  0x8c,0x40,0x02,0xf0,0xc0,0x72,0xb5,0x42,0x06,0x62,0x42,0xf4,
  0x00,0x22,0xc2,0x61,0xc2,0x6a,0x22,0xf0,0x7c,0x52,0x42,0xf0,
  0xe0,0x62,0xc2,0x62,0x02,0x6c,0x22,0xf4,0x7c,0x11,0x41,0xf4,
  0xf8,0x11,0x01,0x64,0x01,0x68,0x01,0xf0,0x40,0x41,0x01,0x60,
  0x1c,0x49,0x04,0xea,0x01,0x04,0x44,0xf4,0x70,0x54,0x0b,0xdb,
  0x1a,0x4a,0xc0,0xf8,0x8c,0x40,0x42,0x60,0x40,0xf2,0x85,0x12,
  0x42,0x62,0x9a,0x69,0x01,0x32,0x9a,0x61,0x5e,0x61,0x70,0xbd,
  0x22,0xf4,0x7c,0x12,0x14,0x4d,0xc0,0xf8,0x8c,0x40,0x22,0xf4,
  0x00,0x52,0x45,0x60,0x12,0x4d,0x42,0xf4,0xf8,0x12,0x45,0x62,
  0x02,0x64,0x9a,0x68,0x1c,0x69,0x02,0xeb,0x54,0x02,0xd0,0xf8,
  0x84,0x40,0xc2,0xf3,0x11,0x02,0x0c,0x40,0x14,0x43,0xc0,0xe9,
  0x21,0x42,0x1a,0x69,0xd9,0x68,0x02,0xf5,0x70,0x52,0x91,0x42,
  0x01,0xd8,0xd9,0x68,0x52,0x1a,0x1a,0x61,0x1a,0x68,0x01,0x32,
  0x1a,0x60,0xd8,0xe7,0x00,0x00,0x2f,0x73,0x00,0x00,0xfc,0xff,
  0x00,0x40,0x00,0x63,0x00,0xc0,0x03,0x63,0x85,0x81,0x00,0x80
};
static void put16(uint8_t *p, uint32_t h) { p[0] = (uint8_t)(h & 0xff); p[1] = (uint8_t)(h >> 8); }
static void make_patch(uint8_t *out, uint32_t addr)
{
    uint32_t a = addr | 1u;
    uint32_t lo = a & 0xffffu, hi = a >> 16;
    uint32_t mw1 = 0xF240u | (((lo >> 11) & 1u) << 10) | ((lo >> 12) & 0xFu);
    uint32_t mw2 = (((lo >> 8) & 7u) << 12) | (12u << 8) | (lo & 0xffu);
    uint32_t mt1 = 0xF2C0u | (((hi >> 11) & 1u) << 10) | ((hi >> 12) & 0xFu);
    uint32_t mt2 = (((hi >> 8) & 7u) << 12) | (12u << 8) | (hi & 0xffu);
    put16(out+0, mw1); put16(out+2, mw2); put16(out+4, mt1); put16(out+6, mt2); put16(out+8, 0x4760u);
}

/* v5: row-by-row stream O4S1 (stream_rx.h): FM core hooks */
static uint32_t g_slot_cyc;                 /* cycle at which slot generation started */
static void st_frame(void);
static void st_field(uint32_t f, uint32_t t_nom);
static uint32_t st_on(void);
static const volatile uint8_t *st_row(uint32_t r);
#define FM_FRAME()      st_frame()
#define FM_FIELD(f, p)  st_field((f), g_slot_cyc + (p) * 325u / 8u)   /* 624 MHz / 15.36 Msps */
#define FM_ROW(r)       st_row(r)
#define FM_TCM_EXT
#include "fm_core_live.c"
#define NSLOT    4u          /* 0x73100000..0x7313BFFF */
#define LEAD     2u
#define PERIOD   (SLOT_S * NSLOT)
#define RING     0x73100000u
#define STUBADDR 0x7313E000u
#define CTL      0x732f0000u
#define CYCCNT   REG32(0xE0001004u)
#define DESC0    0x7120b700u /* L1C DTCM ring0, port 0, 8 x 144 B */

/* --- live frames: buffer layout and control block in SHARERAM (see reference/08-camera.md) --- */
#define FB_A_ADDR 0x73240000u   /* 503 off 0x40000; up to 0x73258000 (8bpp 404x240=0x17AC0) */
#define FB_B_ADDR 0x73260000u   /* 503 off 0x60000; up to 0x73278000, < 0x73280000 (RX base B) */
#define FB_GEN    0x732F0080u   /* u32, written by Linux LAST; 0 => card.h fallback */
#define FB_IDX    0x732F0084u   /* u32, 0=A / 1=B: which buffer is fresh */
#define FB_CRC    0x732F0088u   /* u32, frame checksum (for the log) */
#define FB_FMT    0x732F008Cu   /* u32, 0=8bpp / 1=4bpp (color, format 2, arrives only via the O4S2 stream, bypassing this block) */

/* Cortex-M7 D-cache clean+invalidate by MVA (DCCIMVAC=0xE000EF70), 32-byte lines.
   REQUIRED because the 0x503 handler (im) WRITES 0x73200000+off with the MPU DISABLED -> the write
   lands in the cache (default map=cacheable) and is not visible to our non-cacheable read. Clean before reading. */
static inline void dcache_ci(uintptr_t addr, uint32_t len)
{
    uintptr_t a = addr & ~31u, end = addr + len;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    for (; a < end; a += 32u) REG32(0xE000EF70u) = (uint32_t)a;
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
}

/* seqlock read of the control block; sets pending in the core. Returns the current gen. */
static uint32_t poll_frame(uint32_t *p_idx, uint32_t *p_fmt, uint32_t *p_crc)
{
    dcache_ci(FB_GEN, 16u);                  /* flush the cache line with the 0x503 write to RAM */
    volatile uint32_t *gen = (volatile uint32_t *)(uintptr_t)FB_GEN;
    uint32_t g = *gen;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    uint32_t idx = REG32(FB_IDX), fmt = REG32(FB_FMT), crc = REG32(FB_CRC);
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    uint32_t g2 = *gen;                     /* frame was not rewritten while the fields were being read? */
    *p_idx = idx; *p_fmt = fmt; *p_crc = crc;
    return (g2 == g) ? g : 0xFFFFFFFFu;     /* 0xFFFFFFFF => "torn", postpone */
}

/* cheap checksum of the first "rows" rows of the active buffer (for comparison with the host), by words; format 2: 6-bit luma rows */
static uint32_t fb_checksum(const volatile uint8_t *fb, uint32_t fmt, uint32_t rows)
{
    const volatile uint32_t *s = (const volatile uint32_t *)(uintptr_t)fb;
    uint32_t stride = (fmt == FB_FMT_C6 ? C6_YSTR : fmt == FB_FMT_4BPP ? FB_STRIDE4 : FB_STRIDE8);
    uint32_t words = (stride * rows + 3u) / 4u, h = 2166136261u;
    for (uint32_t i = 0; i < words; i++) { h ^= s[i]; h *= 16777619u; }
    return h;
}

#ifdef TESTPAT
/* Hardware check of FB->FM->air with a moving pattern from .bss (NO external delivery):
   proves that live-frame rendering works on hardware (0x503 delivery is broken separately). */
static uint8_t *const g_testfb = (uint8_t *)0x611A0000u; /* RW region 4, outside .bss */
static void gen_testpat(uint32_t fr)
{
    uint32_t p = (fr * 24u) % (404u - 40u);      /* white bar moves left to right */
    for (uint32_t r = 0; r < 240u; r++) {
        uint8_t *row = g_testfb + r * 404u;
        for (uint32_t c = 0; c < 404u; c++) {
            uint32_t idx = (c * 16u) / 404u;     /* background gradient 0..15 */
            if (c >= p && c < p + 40u) idx = 15u;                 /* moving bar */
            if (r < 24u && c < (fr % 20u) * 20u) idx = 14u;       /* frame counter at the top */
            row[c] = (uint8_t)(idx << 4);
        }
    }
}
#endif

/* v3: phase of the slot interrupt within the RTOS tick, 1/16 tick; 0 = leave alone. Both rates come from one clock, the offset is constant and
   is set by the boot. If the slot arrives in the first ~0.2 tick, late wakeup of tx_task produces tight (v2 and v3
   alike). SysTick is restarted once after transmission starts. */
#ifndef TICK_PHASE
#define TICK_PHASE 12u
#endif
static void tick_align(volatile uint32_t *ctl)
{
    const uint32_t T = REG32(0xE000E014u) + 1u, w = T - T / 16u * TICK_PHASE;
    uint32_t n0 = ctl[0], c0 = CYCCNT;
    while (ctl[0] == n0) if (CYCCNT - c0 > 2u * T) return;      /* slots are not running: change nothing */
    c0 = CYCCNT;
    while (CYCCNT - c0 < w) ;
    REG32(0xE000E018u) = 0u;                                    /* restart SysTick: next tick in T */
}

#ifdef PROF
#include "prof_bench.h"
#endif
#ifndef TX_STACK
#define TX_STACK 0x3800u                         /* v6: 0x2000; fm_tcm added (5.4 KB) */
#endif
static void tx_task(void *arg)
{
    (void)arg;
    uint32_t buf[LINE_MAX];                     /* must be DTCM (task stack) */
    struct fm_tcm tcm; g_t = &tcm;              /* FM table and line: also DTCM */
    map_shareram();
    /* The SHARERAM control block is NOT zeroed by hardware (reads garbage) => force 0:
       otherwise at startup the hook would accept a garbage gen!=0 and transmit garbage instead of card.h. */
    REG32(FB_GEN) = 0u; REG32(FB_IDX) = 0u; REG32(FB_CRC) = 0u; REG32(FB_FMT) = 0u;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    g_tx_ready = 1u;
    AP_LOG(4, "[O4LV] start buf %p ctl zeroed\r\n", buf);
    uint32_t sum = 0u;
    for (uint32_t i = 0, m = 0; i < CARD_LEN; i++) { sum += (m + 1u) * card_rle[i]; if (++m == 251u) m = 0u; }
    AP_LOG(4, "[O4LV] card %u bytes sum %u ck%s\r\n", CARD_LEN, sum, sum == CARD_SUM ? "OK" : "BAD");

    uint32_t last_gen = 0u, torn = 0u, cur_crc = 0u, cur_idx = 0u;
    fm_set_pending(0, FB_FMT_8BPP);             /* start with the fallback (HELLO) until Linux has written */
    fm_init(buf);
#ifdef PROF
    pf_bench(buf);
#endif

    VTASK_DELAY(14000);
    volatile uint32_t *ctl = (volatile uint32_t *)(uintptr_t)CTL;
    volatile uint8_t *flag = (volatile uint8_t *)(uintptr_t)0x731C0637u;
    ctl[0] = 0u; ctl[1] = 2u; ctl[2] = 0u; ctl[3] = PERIOD; ctl[4] = 0u; ctl[5] = 0u; ctl[6] = 0u;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    REG32(0xE000EDFCu) |= 1u << 24;
    REG32(0xE0001FB0u) = 0xC5ACCE55u;
    REG32(0xE0001000u) |= 1u;
    volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)STUBADDR;
    for (unsigned k = 0; k < sizeof(g_stub_fm); k++) dst[k] = g_stub_fm[k];
    uint8_t patch[10];
    make_patch(patch, STUBADDR);
    volatile uint8_t *p = (volatile uint8_t *)(uintptr_t)0x73018028u;
    for (int k = 0; k < 10; k++) p[k] = patch[k];
    __asm__ volatile("dsb sy\n\tisb sy\n\t" ::: "memory");
    uint32_t clog = CYCCNT, tlog = XTASK_GET_TICK(), nf = 0u, lag = 0u, last = 0u;
    uint32_t cmax = 0u, csum = 0u, cn = 0u, call = 0u, dmax = 0u, mmin = 9u, tight = 0u, aligned = 0u;
    for (;;) {
        *flag = 1u;                             /* tune clears it */
        __asm__ volatile("dsb sy\n\t" ::: "memory");

#ifdef TESTPAT
        { uint32_t fr = ctl[0] / 200u;                            /* ~5 frames/s */
          if (fr != last_gen) { last_gen = fr; gen_testpat(fr); fm_set_pending(g_testfb, FB_FMT_8BPP);
                                g_switches++; cur_idx = fr; } }
#else
        /* --- live frames: poll the control block --- */
        uint32_t idx, fmt, crc, g = poll_frame(&idx, &fmt, &crc);
        if (g == 0xFFFFFFFFu) { torn++; }                        /* torn: skip, pick up on the next tick */
        else if (g != last_gen) {
            last_gen = g; cur_idx = idx; cur_crc = crc;
            if (st_on()) ;                                       /* the stream selects the buffer itself; this O4B1 frame is already superseded */
            else if (g == 0u) fm_set_pending(0, FB_FMT_8BPP);    /* freeze/start: card.h fallback */
            else {
                uintptr_t fba = idx ? FB_B_ADDR : FB_A_ADDR;
                uint32_t fblen = (fmt & 1u) ? (202u * 240u) : (404u * 240u);
                dcache_ci(fba, fblen);                           /* flush the frame written via 0x503 to RAM */
                fm_set_pending((const volatile uint8_t *)fba, fmt & 1u); /* latch at the frame boundary */
            }
        }
#endif

        uint32_t cnt = ctl[0];
        if (last && cnt - last > dmax) dmax = cnt - last;
        last = cnt;
        if (nf < cnt) { lag++; nf = cnt; }      /* missed deadline: resync, never spin */
        if (cnt) { if (nf - cnt < mmin) mmin = nf - cnt; if (nf == cnt) tight++; }
        for (uint32_t n = 0; n < LEAD && nf < cnt + LEAD; n++) {
            uint32_t s = CYCCNT; g_slot_cyc = s;
#ifdef PROF
            pf_in = 1u;
#endif
            fill_slot_fm((volatile uint32_t *)(uintptr_t)(RING + (nf & (NSLOT - 1u)) * SLOT_S * 4u)); nf++;
            __asm__ volatile("dsb sy\n\t" ::: "memory");
            s = CYCCNT - s;
#ifdef PROF
            pf_in = 0u; pf_add(P_SLOT, s);
#endif
            csum += s; cn++;
            if (s > cmax) cmax = s;
            if (s > call) call = s;
        }
        if (TICK_PHASE && !aligned && cnt >= 64u) { aligned = 1u; tick_align(ctl); continue; }  /* 2 slots of margin, refill immediately */
        uint32_t t = XTASK_GET_TICK();
        if (t - tlog >= 500u) {
            uint32_t c1 = CYCCNT, cpt = (c1 - clog) / (t - tlog); clog = c1; tlog = t;
            uint32_t s68 = REG32(0x52081068u), s6c = REG32(0x5208106cu), irq = REG32(0x5208001cu);
            uint32_t fck = g_fb ? fb_checksum(g_fb, g_fmt, 2u) : 0u;
            AP_LOG(4, "[O4LV] t%u c%u n%u L%u tight%u\r\n", t, cnt, nf, lag, tight);
            AP_LOG(4, "[O4LV] cy avg%u max%u all%u of %u\r\n", cn ? csum / cn : 0u, cmax, call, cpt);
            AP_LOG(4, "[O4LV] gen%u idx%u fmt%u sw%u torn%u crc%x fck%x live%u\r\n",
                   last_gen, cur_idx, g_fmt, g_switches, torn, cur_crc, fck, g_fb ? 1u : 0u);
            AP_LOG(4, "[O4LV] d%u m%u 68=%x 6c=%x irq%x ck%s buf%p\r\n", dmax, mmin, s68, s6c, irq, sum == CARD_SUM ? "OK" : "BAD", buf);
            dcache_ci(0x73200000u, 32u); dcache_ci(0x73240000u, 32u); dcache_ci(0x73204000u, 32u);
            AP_LOG(4, "[O4LV] probe 200000=%x 204000=%x 240000=%x\r\n",
                   REG32(0x73200000u), REG32(0x73204000u), REG32(0x73240000u));
            cmax = csum = cn = dmax = 0u; mmin = 9u;
#ifdef PROF
            pf_log();
#endif
        }
        VTASK_DELAY(1);
    }
}

/* ---------------------------------------------------------------- frame reception over usb0bulk10 */
#define RXP_READ(b, n)  rx_read((b), (n))
#define RXP_STREAM(w, n) st_packet((w), (n))
#define RXP_DELAY(t)    VTASK_DELAY(t)
#define RXP_TICK()      XTASK_GET_TICK()
#define RXP_FB(i)       ((volatile uint8_t *)(uintptr_t)((i) ? FB_B_ADDR : FB_A_ADDR))
#define RXP_ACTIVE()    (*(const volatile uint8_t *const volatile *)&g_fb)
#define RXP_PEND()      (*(const volatile uint8_t *const volatile *)&g_pend_fb)
#define RXP_CHECK(f, m) fb_checksum((f), (m), 2u)
#define RXP_PUBLISH(s, i, m, c) rx_publish((s), (i), (m), (c))

static void *g_rx_dev;
#ifdef RX_OLD
static uint8_t g_rx_elem[2048] __attribute__((aligned(32)));
#define RX_STACK 0x1000u
#else
static uint8_t *g_rx_elem;                          /* v6.1: on the rx_task stack (DTCM): FNV and the copy used to read the packet from non-cacheable .bss */
#define RX_STACK 0x1900u
#define RXP_COPYW(d, s, n) cpy_w((d), (s), (n))
#define ST_FNV(w, n) fnv_w((const uint32_t *)(uintptr_t)(w), (n))
static uint32_t fnv_w(const uint32_t *w, uint32_t n)   /* = o4b_fnv, without volatile and 8 words at a time */
{
    uint32_t h = 2166136261u; const uint32_t p = 16777619u;
    for (; n >= 8u; n -= 8u, w += 8) {
        h = (h ^ w[0]) * p; h = (h ^ w[1]) * p; h = (h ^ w[2]) * p; h = (h ^ w[3]) * p;
        h = (h ^ w[4]) * p; h = (h ^ w[5]) * p; h = (h ^ w[6]) * p; h = (h ^ w[7]) * p;
    }
    while (n--) h = (h ^ *w++) * p;
    return h;
}
#endif
static void rx_publish(uint32_t seq, uint32_t idx, uint32_t fmt, uint32_t crc)
{
    __asm__ volatile("dsb sy\n\t" ::: "memory");      /* payload in RAM before the control block */
    REG32(FB_FMT) = fmt; REG32(FB_CRC) = crc; REG32(FB_IDX) = idx;
    __asm__ volatile("dsb sy\n\t" ::: "memory");
    REG32(FB_GEN) = seq;                                /* publish */
    __asm__ volatile("dsb sy\n\t" ::: "memory");
}
static uint32_t g_rx_wait;                          /* cycles spent in the last DEV_READ */
static int rx_read(void *b, uint32_t n)
{
    uint32_t c = CYCCNT; int r = DEV_READ(g_rx_dev, 0u, b, n); g_rx_wait = CYCCNT - c;
#ifdef PROF
    if (r > 0 && g_rx_wait < 60000u) pf_add(P_READ, g_rx_wait);
#endif
    return r;
}
static int st_packet(const volatile uint32_t *w, uint32_t len);
static void st_stop(void);
#include "rx_parse.h"
static struct rxp g_rx;
#include "o4s_proto.h"
#include "o4s2_proto.h"
#define ST_CYC() CYCCNT
#define ST_FB(i) RXP_FB(i)
#define ST_DSB() __asm__ volatile("dsb sy\n\t" ::: "memory")
#include "stream_rx.h"

#ifndef RX_BURST
#define RX_BURST 3u      /* packets per tick; 1 = yield after each one (13.7 fps on the 4-bit bench) */
#endif
static void rx_task(void *arg)
{
    (void)arg;
#ifndef RX_OLD
    uint8_t elem[2048] __attribute__((aligned(8))); g_rx_elem = elem;
#endif
    uint32_t t0 = XTASK_GET_TICK();
    while (!g_tx_ready && XTASK_GET_TICK() - t0 < 5000u) VTASK_DELAY(10);
    map_shareram();
    AP_LOG(4, "[O4RX] start tx_ready%u elem%p\r\n", g_tx_ready, g_rx_elem);

    /* the device appears after the stock USB init and opens only after binding to the gadget: retry */
    for (uint32_t k = 0; !g_rx_dev; k++) {
        uint32_t say = k < 3u || k % 20u == 0u;
        void *dev = DEV_FIND_NAME("usb0bulk10");
        uint32_t id = dev ? *(volatile uint32_t *)((uint8_t *)dev + 12) : 0u;
        if (say || dev) AP_LOG(4, "[O4RX] find %p id %x try%u\r\n", dev, id, k);
        if (dev) {
            g_rx_dev = DEV_OPEN_ID(id, 3u);
            if (g_rx_dev) AP_LOG(4, "[O4RX] open ok=%p\r\n", g_rx_dev);
            else          AP_LOG(4, "[O4RX] open FAIL id=%x\r\n", id);
        }
        if (!g_rx_dev) VTASK_DELAY(k < 100u ? 100u : 1000u);
    }

    struct rxp *s = &g_rx;
    st_window();
    uint32_t tlog = XTASK_GET_TICK(), twake = tlog, burst = 0u;
    for (;;) {
        /* v2: yield the rest of the tick to tx_task (same priority 0x1a) after RX_BURST packets received in a row, or
           immediately if the tick changed during reception. rxp_step already waits by itself on empty reads and errors.
           bad/stray: so as not to spin on the tail of a rejected frame either. */
        uint32_t seen = s->bytes + s->hdr + s->pub + s->bad + s->stray + s->st;
        rxp_step(s, g_rx_elem);
        if (s->bytes + s->hdr + s->pub + s->bad + s->stray + s->st == seen) { burst = 0u; twake = XTASK_GET_TICK(); }
        else if (s->isst && g_rx_wait > 60000u) { burst = 0u; twake = XTASK_GET_TICK(); }  /* stream: waited for the packet in DEV_READ, CPU already yielded */
        else if (++burst >= RX_BURST || XTASK_GET_TICK() != twake) {
            VTASK_DELAY(1);
            burst = 0u; twake = XTASK_GET_TICK();
        }
        uint32_t t = XTASK_GET_TICK();
        if (t - tlog >= 500u) {
            tlog = t;
            AP_LOG(4, "[O4RX] t%u ok%u hdr%u bad%u drop%u stray%u pub%u last%u idx%u fmt%u crc%x bytes%u fix%u emp%u err%u st%u\r\n",
                   t, s->ok, s->hdr, s->bad, s->drop, s->stray, s->pub, s->last_seq, s->idx, s->fmt, s->crc,
                   s->bytes, s->fix, s->empty, s->err, s->st);
            if (st.on) {
                AP_LOG(4, "[O4ST] t%u pkt%u bad%u fr%u skip%u late%u hole%u lead%u/%u rep%u fmt%u ng%u c6_%u\r\n",
                       t, st.pkt, st.bad, st.frames, st.skip, st.late, st.hole, st.lead[0], st.lead[1], st.rep,
                       st.fmt[st.cur], ST_NG(st.fmt[st.cur]), st.pkc);
                AP_LOG(4, "[O4ST] d%d/%d/%d n%d ef%d fr977=%u gmin%u smin%d\r\n", st.dn ? st.dsum / st.dn : 0, st.dmin, st.dmax, st.dn,
                       st.ef, g_frac, st.gmin, st.smin);
                st_window();
            }
        }
    }
}

__attribute__((section(".text.entry")))
int o4hook_entry(void)
{
    extern uint32_t __bss_start, __bss_end;
    for (uint32_t *p = &__bss_start; p < &__bss_end; p++) *p = 0u;

    AP_LOG(4, "[O4HOOK] fm bulk v6c" V6TAG " hello b%u p%u from 0x58000 marker=1\r\n", RX_BURST, TICK_PHASE);
    int ret = STOCK_INIT();
    AP_LOG(4, "[O4HOOK] stock init ret=%d marker=2\r\n", ret);

    struct kal_task_attr attr;
    attr.name       = "o4tx";
    attr.stack_buf  = 0;
    attr.stack_size = TX_STACK;
    attr.priority   = 0x1au;
    attr.flags      = 0u;
    attr.entry      = tx_task;
    attr.arg        = 0;
    attr.rsv[0] = attr.rsv[1] = attr.rsv[2] = 0u;
    int rc = KAL_TASK_CREATE(&g_task_handle, &attr);
    AP_LOG(4, "[O4HOOK] task_rc=%d handle=%p\r\n", rc, g_task_handle);

    attr.name       = "o4rx";
    attr.stack_size = RX_STACK;
    attr.entry      = rx_task;
    rc = KAL_TASK_CREATE(&g_rx_handle, &attr);
    AP_LOG(4, "[O4HOOK] rx task_rc=%d handle=%p\r\n", rc, g_rx_handle);
    return ret;
}
