/* s2bulk.c : 404x240 frame pusher "O4 module Linux -> Sparrow2 radio" over usb0bulk10 (usbfs, iface 10, EP 0x0b OUT).
 * Receiver: src/hook_bulk.c (rx_task). Protocol: src/o4b_proto.h. Build: see the s2cam README.
 * Modes and options: run s2bulk without arguments. Everything is written to stdout line by line. */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <math.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <linux/usbdevice_fs.h>
#include "o4b_proto.h"
#include "o4s_proto.h"
#include "o4s2_proto.h"

#define VID 0x2ca3u
#define PID 0x1020u
#define IFACE 10u
#define EP_OUT 0x0bu
#define NPIX (O4B_W * O4B_H)

static struct {
    const char *mode, *save, *sysfs, *usbroot, *devmem, *ion, *in;
    long n; int period, fmt, timeout, interval, vrows, dry, raw, depth, legacy, prof, rt, nommap, target, need, pll, stamp, color, uvrows; double save_s, sat, level; unsigned chunk, idx, seq;
    double lo, hi, gamma, fps; int have_lo, have_hi; uint64_t base;
} o = { .sysfs = "/sys/bus/usb/devices", .usbroot = "/dev/bus/usb", .devmem = "/dev/mem", .ion = "/sys/kernel/debug/ion/stat",
        .n = -1, .period = -1, .fmt = 4, .timeout = 2000, .interval = 0, .vrows = 2, .depth = -1, .target = -1, .need = -1, .uvrows = 2, .sat = 1, .level = 75, .pll = 1, .save_s = 5, .chunk = O4B_CHUNK, .seq = 1, .gamma = 0.8 };
static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; if (stop) _exit(130); stop = 1; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
/* profile: frame stages, ms (wall and thread CPU) */
enum { P_CAM, P_READ, P_TONE, P_SAVE, P_SEND, P_LOG, P_N };
static const char *const pname[P_N] = { "wait_camera", "read+gray", "tone+pack", "save", "usb", "log" };
static double pw[P_N], pc[P_N], p_w0, p_c0; static long p_n; static unsigned long long p_run, p_que;
static double cpu_t(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void mark(int st)      /* attribute the time since the last mark to stage st; <0 just start counting */
{
    if (!o.prof) return;
    double w = now(), c = cpu_t(); if (st >= 0) { pw[st] += w - p_w0; pc[st] += c - p_c0; } p_w0 = w; p_c0 = c;
}
static void sstat(unsigned long long *r, unsigned long long *q)
{
    FILE *f = fopen("/proc/self/schedstat", "r"); *r = *q = 0; if (f) { if (fscanf(f, "%llu %llu", r, q) != 2) *r = *q = 0; fclose(f); }
}
static void prof_frame(void)
{
    if (!o.prof || ++p_n < o.prof) return;
    unsigned long long r, q; sstat(&r, &q); double w = 0, c = 0; printf("P n=%ld", p_n);
    for (int i = 0; i < P_N; i++) { printf(" %s=%.2f/%.2f", pname[i], pw[i] * 1e3 / p_n, pc[i] * 1e3 / p_n); w += pw[i]; c += pc[i]; pw[i] = pc[i] = 0; }
    printf(" total=%.2f/%.2f ms(wall/cpu) waited_kernel=%.2f fps=%.2f\n", w * 1e3 / p_n, c * 1e3 / p_n, (q - p_que) / 1e6 / p_n, p_n / w);
    p_run = r; p_que = q; p_n = 0;
}
static void nap(double s) { if (s > 0 && !stop) { struct timespec t = { (time_t)s, (long)((s - (time_t)s) * 1e9) }; nanosleep(&t, 0); } }

/* ---------------------------------------------------------------- USB */
static int usb_fd = -1;
static char dev_name[64], dev_path[320];

static int rd_attr(const char *d, const char *a, char *b, size_t n)
{
    char p[600]; snprintf(p, sizeof p, "%s/%s/%s", o.sysfs, d, a);
    int f = open(p, O_RDONLY); if (f < 0) return -1;
    ssize_t r = read(f, b, n - 1); close(f); if (r <= 0) return -1;
    b[r] = 0; b[strcspn(b, "\r\n")] = 0; return 0;
}
static int find_dev(void)
{
    DIR *d = opendir(o.sysfs); struct dirent *e; char v[32], p[32], b[32], n[32];
    if (!d) { printf("ERR open %s: %s\n", o.sysfs, strerror(errno)); return -1; }
    dev_path[0] = 0;
    while ((e = readdir(d)))
        if (e->d_name[0] != '.' && !strchr(e->d_name, ':') && !rd_attr(e->d_name, "idVendor", v, sizeof v) && !rd_attr(e->d_name, "idProduct", p, sizeof p)
            && strtoul(v, 0, 16) == VID && strtoul(p, 0, 16) == PID && !rd_attr(e->d_name, "busnum", b, sizeof b) && !rd_attr(e->d_name, "devnum", n, sizeof n)) {
            snprintf(dev_name, sizeof dev_name, "%.63s", e->d_name);
            snprintf(dev_path, sizeof dev_path, "%s/%03lu/%03lu", o.usbroot, strtoul(b, 0, 10), strtoul(n, 0, 10));
            break;
        }
    closedir(d);
    if (!dev_path[0]) { printf("ERR 2ca3:1020 not found in %s\n", o.sysfs); return -1; }
    return 0;
}
static int usb_open(void)
{
    unsigned i = IFACE;
    if (find_dev()) return -1;
    usb_fd = open(dev_path, O_RDWR | O_CLOEXEC);
    if (usb_fd < 0) { printf("ERR open %s: errno=%d %s\n", dev_path, errno, strerror(errno)); return -1; }
    if (ioctl(usb_fd, USBDEVFS_CLAIMINTERFACE, &i) < 0) {
        printf("ERR claim iface %u on %s: errno=%d %s\n", i, dev_path, errno, strerror(errno));
        close(usb_fd); usb_fd = -1; return -1;
    }
    printf("claim ok %s iface %u\n", dev_path, i);
    return 0;
}
static void usb_close(void)
{
    unsigned i = IFACE;
    if (usb_fd >= 0) { ioctl(usb_fd, USBDEVFS_RELEASEINTERFACE, &i); close(usb_fd); usb_fd = -1; }
}
static int bulk_out(void *b, unsigned n)
{
    struct usbdevfs_bulktransfer t = { .ep = EP_OUT, .len = n, .timeout = (unsigned)o.timeout, .data = b };
    return ioctl(usb_fd, USBDEVFS_BULK, &t);
}
static int info(void)
{
    if (find_dev()) return 1;
    char b[64], drv[256], p[700];
    printf("dev %s path %s\n", dev_name, dev_path);
    static const char *const at[] = { "busnum", "devnum", "speed", "bNumInterfaces", "bConfigurationValue", "bcdDevice" };
    for (unsigned i = 0; i < 6; i++) if (!rd_attr(dev_name, at[i], b, sizeof b)) printf("%s=%s ", at[i], b);
    putchar('\n');
    struct dirent **l; int n = scandir(o.sysfs, &l, 0, alphasort); size_t k = strlen(dev_name);
    for (int i = 0; i < n; i++) {
        if (!strncmp(l[i]->d_name, dev_name, k) && l[i]->d_name[k] == ':' && !rd_attr(l[i]->d_name, "bInterfaceNumber", b, sizeof b)) {
            snprintf(p, sizeof p, "%s/%s/driver", o.sysfs, l[i]->d_name);
            ssize_t r = readlink(p, drv, sizeof drv - 1); drv[r > 0 ? r : 0] = 0; char *s = strrchr(drv, '/');
            printf("iface %lu %s driver=%s%s\n", strtoul(b, 0, 16), l[i]->d_name, r > 0 ? (s ? s + 1 : drv) : "-", strtoul(b, 0, 16) == IFACE ? "  <- usb0bulk10" : "");
        }
        free(l[i]);
    }
    if (n >= 0) free(l);
    printf("access %s: %s\n", dev_path, access(dev_path, R_OK | W_OK) ? strerror(errno) : "rw");
    return 0;
}

/* ---------------------------------------------------------------- sending */
static uint32_t bufs[2][O4B_LEN8 / 4], *buf4 = bufs[0]; static uint8_t *out = (uint8_t *)bufs[0];    /* packed frame */
static double t_save; static int saved = 1;
static unsigned long long st_bytes; static unsigned st_frames, st_err; static double st_t0;
static float cms[1u << 16]; static unsigned long ncms; static double c_sum, c_max;

/* URB queue: up to o.depth transfers in flight, the kernel preserves the order. Frame memory must live until reap, hence two buffers. */
#define DEPTH_MAX 64
#define QMAX 128          /* greater than DEPTH_MAX: a stream packet is assembled in cell q_wr % QMAX before waiting for a slot, so that cell must be free */
static struct { struct usbdevfs_urb u; uint32_t h[8]; double t; unsigned seq, idx; int busy; } q[QMAX];
static unsigned q_wr, q_n, bad_seq, bad_idx; static int q_err;
static void q_fail(unsigned i, int e)
{
    if (!q_err) { q_err = e ? e : EIO; bad_seq = q[i].seq; bad_idx = q[i].idx; }
}
/* collect completed ones; wait: wait for at least one. 0 ok, -1 timeout or ioctl error */
static int q_reap(int wait)
{
    int got = 0; double t0 = now();
    while (q_n) {
        struct usbdevfs_urb *u = 0;
        if (ioctl(usb_fd, USBDEVFS_REAPURBNDELAY, &u) == 0) {
            unsigned i = (unsigned)(uintptr_t)u->usercontext; double t = (now() - q[i].t) * 1e3;
            q[i].busy = 0; q_n--; got = 1;
            if (u->status || u->actual_length != u->buffer_length) q_fail(i, -u->status);
            else { cms[ncms++ & 0xFFFF] = (float)t; c_sum += t; if (t > c_max) c_max = t; }
            continue;
        }
        if (errno != EAGAIN && errno != EINTR) { if (!q_err) q_err = errno; return -1; }
        if (got || !wait) return 0;
        int left = o.timeout - (int)((now() - t0) * 1e3);
        if (left <= 0) { if (!q_err) q_err = ETIMEDOUT; return -1; }
        struct pollfd p = { .fd = usb_fd, .events = POLLOUT }; poll(&p, 1, left);
    }
    return 0;
}
/* take everything out of flight (after an error); the earliest lost frame stays in bad_* */
static void q_abort(void)
{
    int e = q_err;
    for (unsigned k = 0; k < QMAX; k++) if (q[k].busy) ioctl(usb_fd, USBDEVFS_DISCARDURB, &q[k].u);
    double t0 = now(); unsigned was = 0, ws = 0, wi = 0;
    for (unsigned k = 0; k < QMAX; k++) { unsigned i = (q_wr + k) % QMAX; if (q[i].busy && !was) { was = 1; ws = q[i].seq; wi = q[i].idx; } }
    while (q_n && now() - t0 < 1) {
        struct usbdevfs_urb *u = 0;
        if (ioctl(usb_fd, USBDEVFS_REAPURBNDELAY, &u) == 0) { q[(unsigned)(uintptr_t)u->usercontext].busy = 0; q_n--; }
        else if (errno == EAGAIN || errno == EINTR) usleep(1000); else break;
    }
    if (was && (!bad_seq || (int32_t)(ws - bad_seq) < 0)) { bad_seq = ws; bad_idx = wi; }
    q_err = e;
}
static int q_submit(const void *b, unsigned n)
{
    while (q_n >= (unsigned)o.depth) if (q_reap(1) || q_err) return -1;
    unsigned i = q_wr++ % QMAX;
    if (q[i].busy) { q_err = EBUSY; return -1; }                       /* cannot happen: depth <= QMAX, completions are in order */
    if (n == O4B_HDR_LEN) { memcpy(q[i].h, b, n); b = q[i].h; }
    memset(&q[i].u, 0, sizeof q[i].u);
    q[i].u.type = USBDEVFS_URB_TYPE_BULK; q[i].u.endpoint = EP_OUT; q[i].u.buffer = (void *)(uintptr_t)b; q[i].u.buffer_length = (int)n;
    q[i].u.usercontext = (void *)(uintptr_t)i; q[i].seq = o.seq; q[i].idx = o.idx; q[i].t = now();
    if (ioctl(usb_fd, USBDEVFS_SUBMITURB, &q[i].u) < 0) { q_fail(i, errno); return -1; }
    q[i].busy = 1; q_n++; return 0;
}
static int send_chunk(void *b, unsigned n, int i)
{
    if (o.depth) {
        if (!q_submit(b, n) && !q_err) return 0;
        q_abort(); int e = q_err; printf("ERR urb chunk %d errno=%d %s, frame seq=%u idx=%u\n", i, e, strerror(e), bad_seq, bad_idx);
        if (bad_seq) { o.seq = bad_seq; o.idx = bad_idx; }              /* resume from the lost one: the buffer on air is still the previous one */
        if (e == EPIPE) { unsigned ep = EP_OUT; ioctl(usb_fd, USBDEVFS_CLEAR_HALT, &ep); }
        q_err = 0; bad_seq = 0;
        return e == ENODEV || e == ESHUTDOWN || e == ENOENT || e == EBADF ? -2 : -1;
    }
    double t = now(); int r = bulk_out(b, n), e = errno; t = (now() - t) * 1e3;
    if (r == (int)n) { cms[ncms++ & 0xFFFF] = (float)t; c_sum += t; if (t > c_max) c_max = t; return 0; }
    printf("ERR chunk %d rc=%d errno=%d %s\n", i, r, r < 0 ? e : 0, r < 0 ? strerror(e) : "short transfer");
    if (r < 0 && e == EPIPE) { unsigned ep = EP_OUT; ioctl(usb_fd, USBDEVFS_CLEAR_HALT, &ep); }
    return r < 0 && (e == ENODEV || e == ESHUTDOWN || e == ENOENT || e == EBADF) ? -2 : -1;
}
static int save(const uint8_t *b, uint32_t len)
{
    FILE *f = fopen(o.save, "wb"); int r = 0;
    if (!f || fwrite(b, 1, len, f) != len) { printf("ERR save %s: %s\n", o.save, strerror(errno)); r = -1; }
    if (f) fclose(f);
    return r;
}
static const uint8_t *last_out; static uint32_t last_len;
/* 0 sent, -1 frame aborted (idx/seq unchanged: the previous buffer is still on air), -2 device gone */
static int send_frame(int quiet, const char *tail)
{
    static uint32_t h[8];
    uint32_t fmt = o.fmt == 4, len = o4b_len(fmt), k = 0; int r = 0; double t = now();
    h[0] = O4B_MAGIC; h[1] = o.seq; h[2] = len; h[3] = fmt; h[4] = o.idx; h[5] = o4b_fnv(buf4, len / O4B_H * 2 / 4); h[6] = 0; h[7] = o4b_fnv(h, 7);
    mark(P_TONE);
    if (o.save) { saved = 0; if (now() - t_save >= o.save_s) { if (save(out, len)) return -2; saved = 1; t_save = now(); } }
    mark(P_SAVE);
    if (!o.dry && !o.raw) r = send_chunk(h, sizeof h, -1);                              /* chunk -1 = header */
    for (uint32_t off = 0; off < len && !r; off += o.chunk, k++)
        if (!o.dry) r = send_chunk(out + off, len - off < o.chunk ? len - off : o.chunk, (int)k);
    if (r) { st_err++; return r; }
    st_frames++; st_bytes += len; last_out = out; last_len = len;
    mark(P_SEND);
    if (!quiet) printf("F seq=%u idx=%u fmt=%u len=%u crc=%08x chunks=%u ms=%.2f%s\n", h[1], h[4], fmt, len, h[5], k, (now() - t) * 1e3, tail);
    mark(P_LOG);
    if (o.depth) {                                                     /* the second buffer is free once the previous frame has gone out completely */
        buf4 = buf4 == bufs[0] ? bufs[1] : bufs[0]; out = (uint8_t *)buf4;
        while (q_n > k + 1) if (q_reap(1) || q_err) break;
        q_reap(0); mark(P_SEND);
    }
    prof_frame();
    o.idx ^= 1; do o.seq++; while (o.seq == 0 || o.seq == 0xFFFFFFFFu);
    return 0;
}
static int fcmp(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }
static int finish(int rc)
{
    while (o.depth && usb_fd >= 0 && q_n && !q_err) if (q_reap(1)) break;
    if (q_err || q_n) { printf("ERR queue tail: errno=%d %s\n", q_err, strerror(q_err)); q_abort(); st_err++; if (bad_seq) { o.seq = bad_seq; o.idx = bad_idx; } }
    if (o.save && !saved && last_out) save(last_out, last_len);        /* the file on disk is always the last frame sent */
    double el = now() - st_t0;
    printf("STAT frames=%u bytes=%llu elapsed=%.2f s rate=%.2f MB/s errors=%u\n", st_frames, st_bytes, el, el > 0 ? st_bytes / el / 1e6 : 0, st_err);
    if (ncms) {
        size_t n = ncms < 65536 ? ncms : 65536; qsort(cms, n, sizeof *cms, fcmp);
        printf("chunk_ms avg=%.3f p50=%.3f p99=%.3f max=%.3f n=%lu wire=%.2f MB/s\n", c_sum / ncms, cms[n / 2], cms[n * 99 / 100], c_max, ncms, c_sum > 0 ? st_bytes / c_sum / 1e3 : 0);
    }
    if (!o.raw) printf("NEXT --idx0 %u --seq %u\n", o.idx, o.seq);                      /* what to continue with on the next run */
    usb_close();
    return rc ? rc : st_err != 0;
}
/* pause between frames; t: start of the previous frame */
static void pace(double t)
{
    nap(o.period / 1e3);
    if (o.fps > 0) nap(t + 1 / o.fps - now());
}

/* ---------------------------------------------------------------- packing and tone (as in pump.py) */
static void pack(const uint8_t *ix)
{
    if (o.fmt == 4) for (unsigned i = 0; i < NPIX / 2; i++) out[i] = (uint8_t)(ix[2 * i] | ix[2 * i + 1] << 4);
    else for (unsigned i = 0; i < NPIX; i++) out[i] = (uint8_t)(ix[i] << 4);
}
/* numpy.percentile(..., method='linear') from a histogram */
static double pct(const unsigned *hist, unsigned n, double q)
{
    double v = q / 100 * (n - 1); unsigned i = (unsigned)v, c = 0, a = 0, b; double t = v - i;
    while (c + hist[a] <= i) c += hist[a++];
    for (b = a; c + hist[b] <= i + 1 && i + 1 < n; ) c += hist[b++];
    return t < .5 ? a + ((double)b - a) * t : b - ((double)b - a) * (1 - t);
}
static double t_lo, t_hi;
static void tone(const uint8_t *g, uint32_t ms, uint8_t *ix)
{
    static int init; static uint32_t last; uint8_t lut[256];
    if (!o.have_lo || !o.have_hi) {
        unsigned hist[256] = { 0 }, n = 0;
        for (unsigned y = 0; y < O4B_H; y += 4) for (unsigned x = 0; x < O4B_W; x += 4, n++) hist[g[y * O4B_W + x]]++;
        double lo = pct(hist, n, 1), hi = pct(hist, n, 99);
        if (hi - lo < 48) { double m = (lo + hi) / 2; lo = m - 24; hi = m + 24; }       /* flat frame: do not amplify noise */
        double k = init ? 1 - exp(-(double)(uint32_t)(ms - last) / 1e3 / .5) : 1;
        t_lo += k * (lo - t_lo); t_hi += k * (hi - t_hi); init = 1; last = ms;
    }
    if (o.have_lo) t_lo = o.lo;
    if (o.have_hi) t_hi = o.hi;
    double d = t_hi - t_lo; if (d < 1) d = 1;
    for (int i = 0; i < 256; i++) {
        double x = (i - t_lo) / d; x = x < 0 ? 0 : x > 1 ? 1 : x;
        lut[i] = (uint8_t)rint(2 + pow(x, o.gamma) * 13);                              /* 2 = 7.5 IRE, 15 = white */
    }
    if (o.legacy || o.fmt != 4) { for (unsigned i = 0; i < NPIX; i++) ix[i] = lut[g[i]]; pack(ix); return; }
    uint8_t hi4[256]; for (int i = 0; i < 256; i++) hi4[i] = (uint8_t)(lut[i] << 4);
    for (unsigned i = 0; i < NPIX / 2; i++) out[i] = lut[g[2 * i]] | hi4[g[2 * i + 1]];
}
static uint8_t gray[NPIX], ix[NPIX];

/* ---------------------------------------------------------------- pattern / bench */
static void pattern(unsigned fr)
{
    unsigned p = fr * 24u % (O4B_W - 40u);
    for (unsigned r = 0; r < O4B_H; r++)
        for (unsigned c = 0; c < O4B_W; c++) {
            unsigned v = 1 + c * 15u / O4B_W;                           /* background 1..15 */
            if (c >= p && c < p + 40) v = 15;                           /* bar moves right */
            if (r < 24) v = c < fr % 20u * 20u ? 14 : v;                /* frame counter */
            ix[r * O4B_W + c] = (uint8_t)v;
        }
    pack(ix);
}
static int run_pattern(int bench)
{
    int r = 0;
    if (!bench) { if (o.n < 0) o.n = 0; if (o.period < 0) o.period = 40; } else { if (o.n < 0) o.n = 200; o.period = 0; }
    for (long i = 0; !stop && (!o.n || i < o.n); i++) {
        double t = now(); pattern((unsigned)i);
        if ((r = send_frame(bench, "")) == -2) break;
        if (!o.n || i + 1 < o.n) pace(t);
    }
    return finish(r == -2);
}

/* ---------------------------------------------------------------- camera: NV12 ring in /dev/mem (camgray.c logic) */
#define NS 8
#define SLOT 0x261000u
#define STRIDE 1536u
#define CAM_H 1080u
#define CAM_W 1440u
#define SIG 1024
static int memfd = -1; static const uint8_t *ring;
static int rd(uint64_t a, void *b, size_t n)
{
    if (ring) { memcpy(b, ring + (a - o.base), n); return 0; }
    ssize_t r = pread64(memfd, b, n, (off64_t)a);
    if (r == (ssize_t)n) return 0;
    printf("ERR read %s at 0x%llx: %s\n", o.devmem, (unsigned long long)a, r < 0 ? strerror(errno) : "short read"); return -1;
}
static int sig(int s, uint64_t *h)
{
    uint64_t w[SIG / 8]; if (rd(o.base + (uint64_t)s * SLOT, w, SIG)) return -1;
    *h = 1469598103934665603ull; for (int i = 0; i < SIG / 8; i++) { *h ^= w[i]; *h *= 1099511628211ull; } return 0;
}
static int cmp64(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return (x > y) - (x < y); }
/* ring base: 8 contiguous 0x261000 blocks of client dji_camera3-dji_camera3-0 (parse_ion from pump.py) */
static int ion_base(void)
{
    FILE *f = fopen(o.ion, "r"); char l[512]; int in = 0, n = 0; uint64_t a[64];
    static const char who[] = "client name: dji_camera3-dji_camera3-0";
    if (!f) { printf("ERR open %s: %s (specify --base)\n", o.ion, strerror(errno)); return -1; }
    while (fgets(l, sizeof l, f)) {
        char *c = strstr(l, "client name:");
        if (c) { char e = strncmp(c, who, sizeof who - 1) ? 'x' : c[sizeof who - 1]; in = !isalnum((unsigned char)e) && e != '_'; continue; }
        if (strstr(l, "==============================")) { in = 0; continue; }
        unsigned long long s, e, z;
        if (in && n < 64 && sscanf(l, " %llx- %llx %llx", &s, &e, &z) == 3 && z == SLOT) a[n++] = s;
    }
    fclose(f); qsort(a, (size_t)n, sizeof *a, cmp64);
    int u = 0; for (int i = 0; i < n; i++) if (!u || a[u - 1] != a[i]) a[u++] = a[i];
    int bad = u != NS; for (int i = 1; i < u; i++) bad |= a[i] - a[i - 1] != SLOT;
    if (bad) { printf("ERR dji_camera3 ring not found in %s (blocks: %d); is the camera running?\n", o.ion, u); return -1; }
    o.base = a[0]; return 0;
}
#include "stream_tx.h"
/* next fresh COMPLETED slot -> gray; 1 frame, 0 stop, -1 error */
static int last = -1;
static int cam_next(uint32_t *te)
{
    static uint64_t sg[NS]; static int init; static double t_last;
    uint8_t row[CAM_W]; uint32_t acc[O4B_W]; double t_warn = now();
    if (!init) { for (int s = 0; s < NS; s++) if (sig(s, &sg[s])) return -1; init = 1; t_last = -1e9; }
    for (;; usleep(4000)) {
        int chg[NS], n = 0, cur = -1; uint64_t h;
        if (stop) return 0;
        for (int s = 0; s < NS; s++) { if (sig(s, &h)) return -1; n += chg[s] = h != sg[s]; sg[s] = h; }
        for (int s = 0; s < NS; s++) if (chg[s] && !chg[(s + 1) % NS]) cur = s;         /* the newest of those started */
        if (now() - t_warn > 5) { printf("WARN camera stalled: slots unchanged for 5 s\n"); t_warn = now(); }
        if (n && cur >= 0 && cur != last && now() - t_last >= o.interval / 1e3) { last = cur; break; }
    }
    t_last = now(); *te = (uint32_t)(uint64_t)(t_last * 1e3);
    mark(P_CAM);
    uint64_t b = o.base + (uint64_t)((last + NS - 1) % NS) * SLOT; uint32_t vr = (uint32_t)o.vrows;
    if (!o.legacy && vr == 1) {                                        /* same average, bit for bit: column width is 3 or 4 */
        static uint16_t x0[O4B_W]; static uint8_t w4[O4B_W], d3[766], d4[1021];
        if (!d4[1020]) {
            for (uint32_t x = 0; x < O4B_W; x++) { x0[x] = (uint16_t)(x * CAM_W / O4B_W); w4[x] = (x + 1) * CAM_W / O4B_W - x0[x] == 4; }
            for (uint32_t i = 0; i < 766; i++) d3[i] = (uint8_t)((i + 1) / 3);
            for (uint32_t i = 0; i < 1021; i++) d4[i] = (uint8_t)((i + 2) / 4);
        }
        for (uint32_t y = 0; y < O4B_H; y++) {
            const uint8_t *s = row; uint64_t a = b + (uint64_t)(y * CAM_H / O4B_H) * STRIDE;
            if (rd(a, row, CAM_W)) return -1;
            uint8_t *g = gray + y * O4B_W;
            for (uint32_t x = 0; x < O4B_W; x++) { const uint8_t *p = s + x0[x]; uint32_t v = (uint32_t)p[0] + p[1] + p[2]; g[x] = w4[x] ? d4[v + p[3]] : d3[v]; }
        }
        mark(P_READ); return 1;
    }
    for (uint32_t y = 0; y < O4B_H; y++) {
        memset(acc, 0, sizeof acc);
        for (uint32_t k = 0; k < vr; k++) {
            if (rd(b + (uint64_t)((y * vr + k) * CAM_H / (O4B_H * vr)) * STRIDE, row, CAM_W)) return -1;
            for (uint32_t x = 0; x < O4B_W; x++) for (uint32_t i = x * CAM_W / O4B_W, e = (x + 1) * CAM_W / O4B_W; i < e; i++) acc[x] += row[i];
        }
        for (uint32_t x = 0; x < O4B_W; x++) { uint32_t m = ((x + 1) * CAM_W / O4B_W - x * CAM_W / O4B_W) * vr; gray[y * O4B_W + x] = (uint8_t)((acc[x] + m / 2) / m); }
    }
    mark(P_READ);
    return 1;
}
/* next camgray frame (CGR1 + gray) from in; 1 frame, 0 end */
static FILE *in;
static int pipe_next(uint32_t *te)
{
    uint8_t h[20]; uint32_t w[5]; unsigned skip = 0; int c;
    if (stop || fread(h, 1, 20, in) != 20) return 0;
    while (memcmp(h, "CGR1", 4)) { memmove(h, h + 1, 19); if ((c = fgetc(in)) == EOF) return 0; h[19] = (uint8_t)c; skip++; }
    if (skip) printf("WARN pipe: skipped %u bytes before the CGR1 marker\n", skip);
    memcpy(w, h, 20); *te = w[2];
    if (fread(gray, 1, NPIX, in) != NPIX) { if (!stop) printf("WARN pipe: stream ended in the middle of a frame\n"); return 0; }
    return 1;
}
static int run_video(int cam)
{
    int r = 0, s = 0; uint32_t te = 0; double tf = 0; float fps = 0; char tail[96];
    if (o.n < 0) o.n = 0;
    if (o.period < 0) o.period = 0;
    if (cam) {
        if (!o.base && ion_base()) return finish(1);
        memfd = open(o.devmem, O_RDONLY | O_CLOEXEC);
        if (memfd < 0) { printf("ERR open %s: errno=%d %s\n", o.devmem, errno, strerror(errno)); return finish(1); }
        if (!o.nommap && !o.legacy) {
            void *m = mmap64(0, (size_t)NS * SLOT, PROT_READ, MAP_SHARED, memfd, (off64_t)o.base);
            if (m == MAP_FAILED) printf("WARN mmap: %s, reading with pread\n", strerror(errno)); else ring = m;
        }
        printf("camera base=0x%llx slot=0x%x n=%d %s depth=%d\n", (unsigned long long)o.base, SLOT, NS, ring ? "mmap" : "pread", o.depth);
    } else {
        in = o.in && strcmp(o.in, "-") ? fopen(o.in, "rb") : stdin;
        if (!in) { printf("ERR open %s: %s\n", o.in, strerror(errno)); return finish(1); }
    }
    if (cam && o.stamp && ring) cam_calib();
    sstat(&p_run, &p_que); mark(-1);
    for (long i = 0; !stop && (!o.n || i < o.n); i++) {
        double t = now();
        if ((s = cam ? cam_next(&te) : pipe_next(&te)) <= 0) break;
        double t1 = now(); if (tf > 0) fps = (float)(fps ? .9 * fps + .1 / (t1 - tf) : 1 / (t1 - tf));
        tf = t1; tone(gray, te, ix);
        if (cam && o.stamp && cal_s >= 0) cam_stamp(out, (last + NS - 1) % NS);
        snprintf(tail, sizeof tail, " cam_fps=%.1f lo=%.1f hi=%.1f", fps, t_lo, t_hi);
        if ((r = send_frame(0, tail)) == -2) break;
        pace(t);
    }
    return finish(r == -2 || s < 0);
}

/* ---------------------------------------------------------------- */
static int usage(const char *why, ...)
{
    if (why) { va_list a; va_start(a, why); fputs("ERROR: ", stderr); vfprintf(stderr, why, a); fputc('\n', stderr); va_end(a); }
    fputs("s2bulk info | claim\n"
          "s2bulk pattern [-n N=0] [--period MS=40]            moving pattern, N=0 endless\n"
          "s2bulk bench   [-n N=200] [--raw]                   no pauses; --raw = no headers: channel throughput, frames are not published\n"
          "s2bulk cam     [--base HEX] [--interval-ms MS=0] [--vrows V=2]   live camera from /dev/mem\n"
          "s2bulk stream  [--base HEX] [--target-us T=15500] [--need G=16] [--no-pll]   live camera row by row (hook v5): groups of 8 rows,\n"
          "               T: FM field start after reception of the first group; G: groups required for latching; --no-pll: do not adjust the FM phase\n"
          "               --color: color, O4S2 (needs hook v6): 60 groups of 4 rows, defaults T=14300 G=28 depth=64; --sat S=1.0 saturation;\n"
          "               --uvrows 1|2 (2): UV rows per chroma row (1 is cheaper)\n"
          "s2bulk bars    [--level 75|100] [-n N=0]            O4S2 color bars at camera pace, without the camera (hook v6)\n"
          "s2bulk bench --color [-n N=200]                     same without pauses: channel limit on O4S2\n"
          "s2bulk pipe    [FIFO]                               camgray stream from stdin or a file\n"
          "common: --fmt 4|8 (4)  -n|--frames N  --period MS  --fps-limit F  --seq S=1  --idx0 I=0  --chunk B=2000  --timeout MS=2000\n"
          "       --dry (no USB)  --save FILE (last frame: every --save-s S=5 seconds and on exit)\n"
          "       --depth N=32, color 64 (URBs in flight, 0 = synchronous)  --rt P (SCHED_FIFO)  --prof N (P line every N frames)\n"
          "       --no-mmap  --legacy (behavior of the previous version: pread, synchronous, save every frame; put it first)\n"
          "cam/pipe: --lo L --hi H (0..255, otherwise auto)  --gamma G=0.8  --stamp (cam/stream: camera timestamp at the left of the picture, for latency measurement)\n"
          "for tests: --sysfs DIR --usbroot DIR --devmem FILE --ion FILE\n", stderr);
    return 2;
}
static int num(const char *s, double lo, double hi, double *v) { char *e; errno = 0; *v = strtod(s, &e); return !*s || *e || errno || !(*v >= lo && *v <= hi); }

int main(int argc, char **argv)
{
    enum { PERIOD = 256, FMT, SEQ, IDX0, CHUNK, TIMEOUT, BASE, INTERVAL, VROWS, LO, HI, GAMMA, FPS, DRY, RAW, DEPTH, LEGACY, PROF, RT, NOMMAP, SAVES, SAVE, SYSFS, USBROOT, DEVMEM, ION, TARGET, NEED, NOPLL, STAMP, COLOR, SAT, UVROWS, LEVEL };
    static const struct option L[] = {
        { "n", 1, 0, 'n' }, { "frames", 1, 0, 'n' }, { "period", 1, 0, PERIOD }, { "fmt", 1, 0, FMT }, { "seq", 1, 0, SEQ }, { "idx0", 1, 0, IDX0 },
        { "chunk", 1, 0, CHUNK }, { "timeout", 1, 0, TIMEOUT }, { "base", 1, 0, BASE }, { "interval-ms", 1, 0, INTERVAL }, { "vrows", 1, 0, VROWS },
        { "lo", 1, 0, LO }, { "hi", 1, 0, HI }, { "gamma", 1, 0, GAMMA }, { "fps-limit", 1, 0, FPS }, { "dry", 0, 0, DRY }, { "raw", 0, 0, RAW }, { "depth", 1, 0, DEPTH }, { "legacy", 0, 0, LEGACY }, { "prof", 1, 0, PROF }, { "rt", 1, 0, RT },
        { "no-mmap", 0, 0, NOMMAP }, { "save-s", 1, 0, SAVES },
        { "save", 1, 0, SAVE }, { "sysfs", 1, 0, SYSFS }, { "usbroot", 1, 0, USBROOT }, { "devmem", 1, 0, DEVMEM }, { "ion", 1, 0, ION }, { "target-us", 1, 0, TARGET }, { "need", 1, 0, NEED }, { "no-pll", 0, 0, NOPLL }, { "stamp", 0, 0, STAMP },
        { "color", 0, 0, COLOR }, { "sat", 1, 0, SAT }, { "uvrows", 1, 0, UVROWS }, { "level", 1, 0, LEVEL }, { 0, 0, 0, 0 } };
    setvbuf(stdout, 0, _IOLBF, 0);
    if (argc < 2) return usage(0);
    o.mode = argv[1];
    static const char *const modes[] = { "info", "claim", "pattern", "bench", "cam", "pipe", "stream", "bars" };
    int m = 0, c; double v = 0; char *e; while (m < 8 && strcmp(o.mode, modes[m])) m++;
    if (m == 8) return usage("unknown mode %s", o.mode);
    argc--; argv++;
    while ((c = getopt_long(argc, argv, "n:", L, 0)) != -1) {
        int bad = 0;
        switch (c) {
        case 'n':      bad = num(optarg, 0, 2e9, &v); o.n = (long)v; break;
        case PERIOD:   bad = num(optarg, 0, 1e6, &v); o.period = (int)v; break;
        case FMT:      bad = num(optarg, 4, 8, &v); o.fmt = (int)v; bad |= o.fmt != 4 && o.fmt != 8; break;
        case SEQ:      bad = num(optarg, 1, 4294967294., &v); o.seq = (unsigned)v; break;
        case IDX0:     bad = num(optarg, 0, 1, &v); o.idx = (unsigned)v; break;
        case CHUNK:    bad = num(optarg, 64, O4B_ELEM, &v); o.chunk = (unsigned)v; break;
        case TIMEOUT:  bad = num(optarg, 1, 1e6, &v); o.timeout = (int)v; break;
        case BASE:     o.base = strtoull(optarg, &e, 0); bad = *e || !o.base; if (bad) { o.base = strtoull(optarg, &e, 16); bad = *e || !o.base; } break;
        case INTERVAL: bad = num(optarg, 0, 1e6, &v); o.interval = (int)v; break;
        case VROWS:    bad = num(optarg, 1, 4, &v); o.vrows = (int)v; break;
        case LO:       bad = num(optarg, 0, 255, &o.lo); o.have_lo = 1; break;
        case HI:       bad = num(optarg, 0, 255, &o.hi); o.have_hi = 1; break;
        case GAMMA:    bad = num(optarg, .05, 10, &o.gamma); break;
        case FPS:      bad = num(optarg, 0, 1e4, &o.fps); break;
        case DRY: o.dry = 1; break;
        case RAW: o.raw = 1; break;
        case DEPTH: bad = num(optarg, 0, DEPTH_MAX, &v); o.depth = (int)v; break;
        case LEGACY: o.legacy = 1; o.depth = 0; o.save_s = 0; break;
        case PROF: bad = num(optarg, 1, 1e6, &v); o.prof = (int)v; break;
        case RT: bad = num(optarg, 1, 50, &v); o.rt = (int)v; break;
        case NOMMAP: o.nommap = 1; break;
        case SAVES: bad = num(optarg, 0, 1e6, &o.save_s); break;
        case SAVE: o.save = optarg; break;
        case SYSFS: o.sysfs = optarg; break;
        case USBROOT: o.usbroot = optarg; break;
        case DEVMEM: o.devmem = optarg; break;
        case ION: o.ion = optarg; break;
        case TARGET: bad = num(optarg, 1000, 33000, &v); o.target = (int)v; break;
        case NEED: bad = num(optarg, 1, O4S2_NG, &v); o.need = (int)v; break;
        case NOPLL: o.pll = 0; break;
        case STAMP: o.stamp = 1; break;
        case COLOR: o.color = 1; break;
        case SAT: bad = num(optarg, 0, 4, &o.sat); break;
        case UVROWS: bad = num(optarg, 1, 2, &v); o.uvrows = (int)v; break;
        case LEVEL: bad = num(optarg, 1, 100, &o.level); break;
        default: return usage(0);
        }
        if (bad) return usage("bad value %s", optarg);
    }
    if (optind < argc) { if (m == 5 && optind + 1 == argc) o.in = argv[optind]; else return usage("extra argument %s", argv[optind]); }
    unsigned rem = o4b_len(o.fmt == 4) % o.chunk;
    if (o.chunk % 4 || (o.chunk % 512 == 0 && o.chunk != O4B_ELEM) || (rem && rem % 512 == 0))
        return usage("--chunk %u: must be a multiple of 4, with no transfers that are multiples of 512 (except exactly 2048), otherwise chunks will merge", o.chunk);
    if (o.have_lo && o.have_hi && o.lo >= o.hi) return usage("--lo must be less than --hi");
    if (o.color && m != 3 && m < 6) return usage("--color is only for stream and bench");
    if (m == 7) o.color = 1;
    if (o.color && o.raw) return usage("--raw is only for O4B1");
    if (o.depth < 0) o.depth = o.color ? 64 : 32;
    if (o.target < 0) o.target = o.color ? 14300 : 15500;
    if (o.need < 0) o.need = o.color ? 28 : 16;
    if (!o.color && o.need > (int)O4S_NG) return usage("--need %d: the gray stream has %u groups", o.need, O4S_NG);
    if (m == 6 && (o.fmt != 4 || !o.depth)) return usage("stream: only 4-bit and --depth > 0");
    if (o.raw && m != 3) return usage("--raw is only for bench");

    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = on_sig; sigaction(SIGINT, &sa, 0); sigaction(SIGTERM, &sa, 0);
    if (m == 0) return info();
    if (m == 1) { if (usb_open()) return 1; usb_close(); return 0; }
    if (o.rt) { struct sched_param p = { .sched_priority = o.rt }; if (sched_setscheduler(0, SCHED_FIFO, &p)) printf("WARN SCHED_FIFO %d: %s\n", o.rt, strerror(errno)); }
    if (o.dry) o.depth = 0;
    if (!o.dry && usb_open()) return 1;
    st_t0 = now();
    return m == 7 || (m == 3 && o.color) ? run_bars(m == 7) : m == 6 ? run_stream() : m == 2 ? run_pattern(0) : m == 3 ? run_pattern(1) : run_video(m == 4);
}
