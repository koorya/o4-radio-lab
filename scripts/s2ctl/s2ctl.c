// s2ctl - scripted loader for the Sparrow2 radio of a DJI O4 Lite (RAM only, nothing is flashed).
// Protocol after tinkerglass-mod-rfscope radio/load.c (AGPL-3.0-or-later; way in from OpenDJI, (c) 2026 LAP87, MIT).
// SPDX-License-Identifier: AGPL-3.0-or-later
// Reads commands from stdin, one per line; stops at the first failure with exit code 1.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/system_properties.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#define RESET "/sys/class/gpio/gpio1/value"
#define TTY   "/dev/ttyS5"
static int usb = -1, tty = -1;
static uint64_t us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ull + t.tv_nsec / 1000; }
static int fail(const char *f, ...) { va_list a; va_start(a, f); printf("FAIL "); vprintf(f, a); va_end(a); printf("\n"); fflush(stdout); return -1; }
static int usb_find(int vendor, int product, char path[64]) {
    DIR *d = opendir("/sys/bus/usb/devices"); path[0] = 0;
    for (struct dirent *e; d && !path[0] && (e = readdir(d));) {
        static const char *const F[4] = { "idVendor", "idProduct", "busnum", "devnum" }; long v[4];
        if (e->d_name[0] == '.' || strchr(e->d_name, ':')) continue;
        for (int i = 0; i < 4; i++) {
            char p[300], b[16] = ""; snprintf(p, sizeof p, "/sys/bus/usb/devices/%s/%s", e->d_name, F[i]);
            int fd = open(p, O_RDONLY | O_CLOEXEC); ssize_t n = fd >= 0 ? read(fd, b, 15) : -1; if (fd >= 0) close(fd);
            v[i] = n > 0 ? strtol(b, NULL, i < 2 ? 16 : 10) : -1;
        }
        if (v[0] == vendor && v[1] == product) snprintf(path, 64, "/dev/bus/usb/%03ld/%03ld", v[2], v[3]);
    }
    if (d) closedir(d);
    return path[0] != 0;
}
static int usb_wait(int vendor, int product, int ms) {
    uint64_t end = us() + ms * 1000ull; char p[64]; int err = 0;
    do {
        if (usb_find(vendor, product, p)) {
            int fd = open(p, O_RDWR | O_CLOEXEC); unsigned i = 0;
            if (fd >= 0 && (product == 0x1020 || ioctl(fd, USBDEVFS_CLAIMINTERFACE, &i) == 0)) { printf("usb %04x:%04x at %s\n", vendor, product, p); return fd; }
            err = errno; if (fd >= 0) close(fd);
        }
        usleep(30000);
    } while (us() < end);
    if (err) printf("last usb error: %s\n", strerror(err));
    return -1;
}
static int bulk(int fd, int ep, const void *d, unsigned len, unsigned ms) {
    struct usbdevfs_bulktransfer b = { .ep = (unsigned)ep, .len = len, .timeout = ms, .data = (void *)d }; return ioctl(fd, USBDEVFS_BULK, &b);
}
static uint8_t *slurp(const char *path, size_t *len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC); uint8_t *b = fd >= 0 ? calloc(1, 0x400004) : NULL; ssize_t n = 0; *len = 0;
    while (b && *len < 0x400000 && (n = read(fd, b + *len, 0x400000 - *len)) > 0) *len += (size_t)n;
    if (fd >= 0) close(fd);
    if (b && *len) return b;
    fail("cannot read %s", path); free(b); return NULL;
}
static int brload(const char *f) {
    size_t n; uint8_t *b = slurp(f, &n), r[512]; if (!b) return -1;
    if (usb < 0 && (usb = usb_wait(0x2ca3, 0x0040, 8000)) < 0) return fail("boot rom not on usb");
    uint32_t sum = 0, hello = 0x7c2a5260u, h[4] = { 0x7c2a5242u, (uint32_t)n };
    for (size_t i = 0; i + 3 < n; i += 4) { uint32_t w; memcpy(&w, b + i, 4); sum += w; }
    h[2] = sum; h[3] = h[0] + h[1] + sum;
    int ok = bulk(usb, 1, &hello, 4, 2000) == 4 && bulk(usb, 0x81, r, 512, 3000) > 0 && r[0] == 'D' &&
             bulk(usb, 1, h, 16, 3000) == 16 && bulk(usb, 0x81, r, 512, 3000) > 0 && r[0] == 'J' &&
             bulk(usb, 1, b, (unsigned)n, 8000) == (int)n && bulk(usb, 0x81, r, 512, 5000) > 0 && r[0] == 'I';
    free(b); close(usb); usb = -1;
    return ok ? 0 : fail("boot loader not taken (last answer %02x)", r[0]);
}
static int fastboot(const char *want, unsigned ms) {
    char r[513];
    for (int i = 0; i < 64; i++) {
        int n = bulk(usb, 0x81, r, 512, ms); if (n < 4) return fail("no fastboot answer");
        r[n] = 0; if (!strncmp(r, want, 4)) return 0;
        if (strncmp(r, "INFO", 4)) return fail("boot loader says: %.80s", r);
    }
    return -1;
}
static int fb_send(const char *part, const char *f) {
    size_t n; uint8_t *b = slurp(f, &n); char c[96]; if (!b) return -1;
    if (!part) n = (n + 3) & ~(size_t)3;
    snprintf(c, sizeof c, "download:%08x", (unsigned)n);
    if (bulk(usb, 1, c, strlen(c), 3000) < 0 || fastboot("DATA", 5000) < 0) return -1;
    for (size_t o = 0; o < n;) { int k = bulk(usb, 1, b + o, n - o > 16384 ? 16384 : n - o, 10000); if (k <= 0) return fail("send"); o += k; }
    free(b); if (fastboot("OKAY", 10000) < 0) return -1;
    if (!part) return 0;
    snprintf(c, sizeof c, "flash:%s", part);
    return bulk(usb, 1, c, strlen(c), 3000) < 0 ? -1 : fastboot("OKAY", 15000);
}
static int con_open(void) {
    struct termios t; tty = open(TTY, O_RDWR | O_NOCTTY | O_CLOEXEC | O_NONBLOCK);
    if (tty < 0 || tcgetattr(tty, &t) < 0) return fail("%s: %s", TTY, strerror(errno));
    cfmakeraw(&t); cfsetspeed(&t, B921600); t.c_cflag |= CLOCAL | CREAD; tcsetattr(tty, TCSANOW, &t); return 0;
}
static int con_read(char *o, size_t max, int ms) {   // until the "] " prompt
    uint64_t end = us() + ms * 1000ull; size_t n = 0; o[0] = 0;
    while (us() < end) {
        struct pollfd p = { .fd = tty, .events = POLLIN };
        if (poll(&p, 1, 8) <= 0) { if (n >= 2 && !memcmp(o + n - 2, "] ", 2)) return (int)n; continue; }
        ssize_t k = read(tty, o + n, max - 1 - n); if (k > 0) n += k; o[n] = 0; if (n >= max - 2) return (int)n;
    }
    return -(int)n - 1;
}
static int tty_capture(const char *out, int ms, char *buf, size_t max, size_t *n) {   // read tty raw for ms, save to file
    uint64_t end = us() + (uint64_t)ms * 1000ull; *n = 0;
    while (us() < end) {
        struct pollfd p = { .fd = tty, .events = POLLIN };
        if (poll(&p, 1, 20) > 0) { ssize_t k = read(tty, buf + *n, max - *n); if (k > 0) *n += (size_t)k; }
    }
    int fd = open(out, O_CREAT | O_TRUNC | O_WRONLY, 0644);
    if (fd < 0) return fail("%s: %s", out, strerror(errno));
    ssize_t w = write(fd, buf, *n); close(fd);
    return w == (ssize_t)*n ? 0 : fail("write %s", out);
}
static int con(char *o, size_t max, const char *c) {
    char b[200]; int n = snprintf(b, sizeof b, "%s\r", c); tcflush(tty, TCIFLUSH);
    return write(tty, b, n) == n ? con_read(o, max, 1500) : -1;
}
static int words(uint32_t addr, uint32_t *w, unsigned n) {   // n words via dw, checked by address
    static char o[65536]; char c[64]; unsigned got = 0;
    snprintf(c, sizeof c, "dw 0x%x %u", addr, n * 4);
    if (con(o, sizeof o, c) < 0) return -1;
    for (char *q = o; *q; q++) if (*q >= 'A' && *q <= 'F') *q += 32;
    for (; got < n; got += 4) {
        char at[16]; snprintf(at, sizeof at, "0x%08x:", addr + got * 4); char *p = strstr(o, at); if (!p) return -1; p += strlen(at);
        for (unsigned k = 0; k < 4 && got + k < n; k++) { char *e; w[got + k] = strtoul(p, &e, 16); if (e == p) return -1; p = e; }
    }
    return 0;
}
static int dump(uint32_t a, uint32_t len, const char *f) {
    int fd = open(f, O_CREAT | O_TRUNC | O_WRONLY, 0644); uint32_t w[256]; uint64_t t = us(); if (fd < 0) return fail("%s", f);
    for (uint32_t o = 0; o < len; o += 1024) {
        int r = -1; for (int i = 0; i < 4 && r < 0; i++) r = words(a + o, w, 256);
        if (r < 0) { close(fd); return fail("dump at %08x", a + o); }
        if (write(fd, w, 1024) != 1024) { close(fd); return fail("write"); }
    }
    close(fd); printf("dumped %08x+%x in %.1f s\n", a, len, (us() - t) / 1e6); return 0;
}
static int agent(const char *v) {
    char b[PROP_VALUE_MAX]; __system_property_set("dji.sdrs_agent_service", v);
    for (int t = 0; t < 5000; t += 50) { if (__system_property_get("init.svc.dji_sdrs_agent", b) > 0 && !strcmp(b, v[0] == '1' ? "running" : "stopped")) return 0; usleep(50000); }
    return fail("radio service state is %s", b);
}
static int reset(void) {
    int fd = open(RESET, O_WRONLY | O_CLOEXEC); if (fd < 0) return fail("reset pin: %s", strerror(errno));
    int ok = write(fd, "0", 1) == 1; usleep(20000); ok &= write(fd, "1", 1) == 1; close(fd); return ok ? 0 : fail("reset pin write");
}
int main(void) {
    char l[256]; static char o[65536]; setvbuf(stdout, NULL, _IOLBF, 0);
    while (fgets(l, sizeof l, stdin)) {
        l[strcspn(l, "\r\n")] = 0; if (!l[0] || l[0] == '#') continue;
        char a[5][160] = { "", "", "", "", "" }; sscanf(l, "%159s %159s %159s %159s %159s", a[0], a[1], a[2], a[3], a[4]); int r = 0; printf("> %s\n", l);
        if (!strcmp(a[0], "agent")) r = agent(a[1]);
        else if (!strcmp(a[0], "reset")) r = reset();
        else if (!strcmp(a[0], "brload")) r = brload(a[1]);
        else if (!strcmp(a[0], "lk")) {
            if ((usb = usb_wait(0x18d1, 0xd00d, 8000)) < 0) r = fail("boot loader not on usb");
            else if ((r = con_open()) == 0) { r = -1; for (int i = 0; i < 10 && r < 0; i++) { if (write(tty, "\r", 1) != 1) break; r = con_read(o, sizeof o, 300); } printf("%s\n", o); if (r < 0) fail("no console prompt"); }
        }
        else if (!strcmp(a[0], "con")) { r = con(o, sizeof o, l + 4); printf("%s\n", o); }
        else if (!strcmp(a[0], "flash")) r = fb_send(a[1], a[2]);
        else if (!strcmp(a[0], "dl")) r = fb_send(NULL, a[1]);
        else if (!strcmp(a[0], "dump")) r = dump(strtoul(a[1], 0, 0), strtoul(a[2], 0, 0), a[3]);
        else if (!strcmp(a[0], "expect") || !strcmp(a[0], "set")) {
            uint32_t w[4], v = strtoul(a[2], 0, 0), ad = strtoul(a[1], 0, 0);
            if (a[0][0] == 's') { char c[64]; snprintf(c, sizeof c, "mw 0x%x 0x%08x", ad, v); if (con(o, sizeof o, c) < 0) r = -1; }
            if (r >= 0 && (words(ad, w, 1) < 0 || w[0] != v)) r = fail("%08x holds %08x, wanted %08x", ad, w[0], v);
        }
        else if (!strcmp(a[0], "tty")) { if (tty >= 0) close(tty); char p[64]; snprintf(p, sizeof p, "/dev/%s", a[1]); struct termios t; tty = open(p, O_RDWR | O_NOCTTY | O_CLOEXEC | O_NONBLOCK);
            if (tty < 0 || tcgetattr(tty, &t) < 0) r = fail("%s: %s", p, strerror(errno)); else { cfmakeraw(&t); int sp = atoi(a[2]); cfsetspeed(&t, sp == 115200 ? B115200 : sp == 460800 ? B460800 : sp == 1500000 ? B1500000 : sp == 3000000 ? B3000000 : B921600); t.c_cflag |= CLOCAL | CREAD; tcsetattr(tty, TCSANOW, &t); } }
        else if (!strcmp(a[0], "send")) { if (write(tty, l + 5, strlen(l + 5)) < 0 || write(tty, "\r", 1) != 1) r = fail("tty write: %s", strerror(errno)); }
        else if (!strcmp(a[0], "fb")) { if ((usb = usb_wait(0x18d1, 0xd00d, 8000)) < 0) r = fail("boot loader not on usb"); }
        else if (!strcmp(a[0], "fbcap")) {   // fbcap <part> <file> <out> <ms>: flash and capture ttyS5 raw during it
            static char cbuf[262144]; size_t cn = 0;
            if (usb < 0 && (usb = usb_wait(0x18d1, 0xd00d, 8000)) < 0) r = fail("boot loader not on usb");
            else if ((r = con_open()) == 0) {
                tcflush(tty, TCIFLUSH);
                int fr = fb_send(a[1], a[2]); printf("fb_send rc=%d\n", fr); fflush(stdout);
                r = tty_capture(a[3], a[4][0] ? atoi(a[4]) : 500, cbuf, sizeof cbuf, &cn);
                printf("captured %zu bytes -> %s\n", cn, a[3]);
                close(tty); tty = -1;
                if (r == 0 && fr < 0) r = -1;
            }
        }
        else if (!strcmp(a[0], "cap")) {   // cap <ms> <out>: capture ttyS5 raw for ms
            static char cbuf[262144]; size_t cn = 0;
            if ((r = con_open()) == 0) {
                r = tty_capture(a[2], a[1][0] ? atoi(a[1]) : 500, cbuf, sizeof cbuf, &cn);
                printf("captured %zu bytes -> %s\n", cn, a[2]); close(tty); tty = -1;
            }
        }
        else if (!strcmp(a[0], "fbcmd")) { char q[513]; if (bulk(usb, 1, l + 6, strlen(l + 6), 3000) < 0) r = fail("send"); else for (int i = 0; i < 40; i++) { int n = bulk(usb, 0x81, q, 512, 1500); if (n < 4) { printf("(end %d)\n", n); break; } q[n] = 0; printf("  %s\n", q); if (strncmp(q, "INFO", 4)) break; } }
        else if (!strcmp(a[0], "sleep")) usleep(atoi(a[1]) * 1000);
        else if (!strcmp(a[0], "up")) { int fd = usb_wait(0x2ca3, 0x1020, 15000); if (fd < 0) r = fail("radio did not start"); else close(fd); }
        else if (!strcmp(a[0], "log")) { uint64_t e = us() + atoi(a[1]) * 1000ull; while (us() < e) { struct pollfd p = { .fd = tty, .events = POLLIN }; if (poll(&p, 1, 50) > 0) { ssize_t k = read(tty, o, sizeof o - 1); if (k > 0) fwrite(o, 1, k, stdout); } } }
        else r = fail("unknown command");
        if (r < 0) return 1;
    }
    return 0;
}
