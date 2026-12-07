/*
 * vita_status.c -- seeing a run on the PS Vita before there is a picture.
 *
 * Log: every stdout/stderr write in the program (printf, fprintf,
 * puts, fputs, fputc, putchar, fwrite are wrapped at link time) goes
 * straight to ux0:data/<title>/log.txt with sceIoWrite, a line at a time, no
 * stdio buffering between the call and the card. The first line is written
 * before anything else is set up, so an empty log means main never ran.
 *
 * Status screen: the null GPU draws nothing, so a thread draws text into a
 * display framebuffer of its own (sceDisplaySetFrameBuf) four times a
 * second: boot stage, uptime, flips, game-thread ms per frame, the scene, the
 * audio path, and the last log lines. It also writes a heartbeat line to the
 * log every 2 s, keeps the Vita from sleeping, and exits cleanly when START
 * and SELECT are held for 3 s.
 */
#if defined(__vita__)
#include <psp2/display.h>
#include <psp2/ctrl.h>
#include <psp2/power.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel.h"
#include "platform/plat.h"
#include "vita_font.h"

/* ---- the log --------------------------------------------------------------- */

#define LAST_LINES 40
#define LINE_MAX_ 160
static SceUID s_fd = -1;
static plat_rwlock s_lock = PLAT_RWLOCK_INIT;
static char s_line[LINE_MAX_ * 4];
static size_t s_line_len;
static char s_last[LAST_LINES][LINE_MAX_];
static unsigned s_last_n;                 /* lines written so far */
static uint64_t s_t0_us;

/* Completed lines wait here and the status thread writes them to the card
 * (vlog_flush, every pass and at exit): a card write per line, on whatever
 * thread logged it, held up the pushbuffer walk mid-frame. A full buffer
 * is written at once. A crash loses at most the last pass (~0.25 s). */
static char s_io_buf[2][32 * 1024];
static char *s_io = s_io_buf[0];          /* the buffer lines go into */
static size_t s_io_len;
static uint64_t s_io_us;                  /* wall time in sceIoWrite, ever (includes preemption) */
static plat_mutex s_io_write_lock;        /* one card write at a time, in order */
static int s_io_write_lock_ready;

/* Called with s_lock held: a full buffer, written in place (rare). */
static void io_drain(void)
{
    if (s_fd >= 0 && s_io_len)
        sceIoWrite(s_fd, s_io, (SceSize)s_io_len);
    s_io_len = 0;
}

/* Writes the waiting lines to the card. The buffers are swapped under the
 * log lock and the write happens outside it, so a thread that logs while
 * the card is busy does not wait for the card. */
void vlog_flush(void)
{
    char *full;
    size_t n;
    uint64_t t0;

    if (!s_io_write_lock_ready) {
        plat_mutex_init(&s_io_write_lock);
        s_io_write_lock_ready = 1;
    }
    plat_mutex_lock(&s_io_write_lock);
    plat_rwlock_lock(&s_lock);
    full = s_io;
    n = s_io_len;
    s_io = (s_io == s_io_buf[0]) ? s_io_buf[1] : s_io_buf[0];
    s_io_len = 0;
    plat_rwlock_unlock(&s_lock);
    if (s_fd >= 0 && n) {
        t0 = sceKernelGetProcessTimeWide();
        sceIoWrite(s_fd, full, (SceSize)n);
        s_io_us += sceKernelGetProcessTimeWide() - t0;
    }
    plat_mutex_unlock(&s_io_write_lock);
}

static void line_done(void)
{
    char *dst = s_last[s_last_n % LAST_LINES];
    size_t n = s_line_len < LINE_MAX_ - 1 ? s_line_len : LINE_MAX_ - 1;
    if (s_io_len + s_line_len > sizeof s_io)
        io_drain();
    memcpy(s_io + s_io_len, s_line, s_line_len);
    s_io_len += s_line_len;
    memcpy(dst, s_line, n);
    if (n && dst[n - 1] == '\n') n--;
    dst[n] = '\0';
    s_last_n++;
    s_line_len = 0;
}

/* Append text; completed lines are buffered for vlog_flush. */
void vlog_write(const char *p, size_t n)
{
    size_t i;
    plat_rwlock_lock(&s_lock);
    for (i = 0; i < n; i++) {
        s_line[s_line_len++] = p[i];
        if (p[i] == '\n' || s_line_len == sizeof s_line)
            line_done();
    }
    plat_rwlock_unlock(&s_lock);
}

static void vlog_printf(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n > 0)
        vlog_write(buf, (size_t)(n < (int)sizeof buf ? n : (int)sizeof buf - 1));
}

static char s_log_name[72] = "log.txt";

/* name: config.ini's LOG_NAME (so runs of two configs keep two logs), a
 * plain file name in the title's folder; anything else is log.txt. */
void vlog_open(const char *dir, const char *name)
{
    char path[256];
    const char *c;
    int ok = name && *name && strlen(name) < sizeof s_log_name;
    for (c = name; ok && *c; c++)
        ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9')
          || *c == '.' || *c == '_' || *c == '-';
    if (ok && name[0] != '.')
        snprintf(s_log_name, sizeof s_log_name, "%s", name);
    snprintf(path, sizeof path, "%s/%s", dir, s_log_name);
    s_fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    s_t0_us = sceKernelGetProcessTimeWide();
    vlog_printf("[BOOT] NARC %s (built %s %s): main entered (log %s)\n", NARC_VITA_TITLEID,
                __DATE__, __TIME__, s_fd >= 0 ? "open" : "FAILED");
}

/* stdout and stderr, wherever the program writes them (link: --wrap). */
static int is_std(FILE *f) { return f && (fileno(f) == 1 || fileno(f) == 2); }

int __real_vfprintf(FILE *f, const char *fmt, va_list ap);
int __real_fputs(const char *s, FILE *f);
int __real_fputc(int c, FILE *f);
size_t __real_fwrite(const void *p, size_t sz, size_t n, FILE *f);
int __real_fflush(FILE *f);

/* vitasdk's newlib has no C99 length modifiers ("%zu" printed "zu"): size_t
 * and ptrdiff_t are 32-bit here, so drop z and t from each conversion. */
static const char *fix_format(const char *fmt, char *out, size_t cap)
{
    size_t o = 0;
    int in_conv = 0;
    if (!strpbrk(fmt, "zt"))
        return fmt;
    for (; *fmt && o + 1 < cap; fmt++) {
        char c = *fmt;
        if (!in_conv) {
            if (c == '%') in_conv = 1;
        } else if (c == '%' && fmt[-1] == '%') {
            in_conv = 0;
        } else if (c == 'z' || c == 't') {
            continue;
        } else if (strchr("diouxXcspfFeEgGaAn", c)) {
            in_conv = 0;
        }
        out[o++] = c;
    }
    out[o] = '\0';
    return out;
}

int __wrap_vfprintf(FILE *f, const char *fmt, va_list ap)
{
    char buf[1024], fbuf[512];
    int n;
    fmt = fix_format(fmt, fbuf, sizeof fbuf);
    if (!is_std(f))
        return __real_vfprintf(f, fmt, ap);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    if (n > 0)
        vlog_write(buf, (size_t)(n < (int)sizeof buf ? n : (int)sizeof buf - 1));
    return n;
}
int __wrap_fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = __wrap_vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}
int __wrap_vprintf(const char *fmt, va_list ap) { return __wrap_vfprintf(stdout, fmt, ap); }
int __wrap_printf(const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = __wrap_vfprintf(stdout, fmt, ap);
    va_end(ap);
    return n;
}
int __wrap_fputs(const char *s, FILE *f)
{
    if (!is_std(f))
        return __real_fputs(s, f);
    vlog_write(s, strlen(s));
    return 1;
}
int __wrap_puts(const char *s)
{
    vlog_write(s, strlen(s));
    vlog_write("\n", 1);
    return 1;
}
int __wrap_fputc(int c, FILE *f)
{
    char ch = (char)c;
    if (!is_std(f))
        return __real_fputc(c, f);
    vlog_write(&ch, 1);
    return c;
}
int __wrap_putchar(int c) { char ch = (char)c; vlog_write(&ch, 1); return c; }
size_t __wrap_fwrite(const void *p, size_t sz, size_t n, FILE *f)
{
    if (!is_std(f))
        return __real_fwrite(p, sz, n, f);
    vlog_write((const char *)p, sz * n);
    return n;
}
int __wrap_fflush(FILE *f)
{
    if (f && is_std(f))
        return 0;                        /* every line is already on the card */
    return __real_fflush(f);
}

/* ---- the status screen ------------------------------------------------------ */

#define FB_W 960
#define FB_H 544
static uint32_t *s_fb;
static SceDisplayFrameBuf s_fbd;          /* s_fb as the display sees it */
static volatile int s_fbd_ok;

static void glyph(int x, int y, unsigned char c, int scale, uint32_t col)
{
    int r, b, sx, sy;
    for (r = 0; r < 8; r++) {
        unsigned char bits = s_vita_font[c][r];
        for (b = 0; b < 8; b++) {
            if (!(bits & (0x80 >> b)))
                continue;
            for (sy = 0; sy < scale; sy++)
                for (sx = 0; sx < scale; sx++) {
                    int px = x + b * scale + sx, py = y + r * scale + sy;
                    if (px < FB_W && py < FB_H)
                        s_fb[py * FB_W + px] = col;
                }
        }
    }
}

static void text(int col, int row, int scale, uint32_t color, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    int i, max = FB_W / (8 * scale) - col;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    for (i = 0; buf[i] && i < max; i++)
        glyph((col + i) * 8 * scale, row * 8 * scale, (unsigned char)buf[i], scale, color);
}

int xa2_is_active(void);   /* the APU's audio device (apu_vita.c) */
const char *nv2a_gxm_status(void);   /* the GPU back end (xboxrecomp nv2a_gxm.c) */
int nv2a_gxm_presenting(void);

/* ---- movies: the NV2A video overlay --------------------------------------
 * The game's movies (XMV) go through PVIDEO, which the runtime scans out at
 * vblank; xbox_PvideoDraw gives the current frame as 640x480 ARGB. While a
 * movie shows, the screen is that frame scaled to 4:3 full height (725x544,
 * centred) with one status line over it. */
int xbox_PvideoDraw(uint32_t *dst, unsigned width, unsigned height);
uint32_t xbox_PvideoFrames(void);
int xbox_PvideoShowing(void);

#define MV_W 640
#define MV_H 480
#define MV_OW 725                          /* 544 * 4 / 3 */
static uint32_t s_movie[MV_W * MV_H];
static uint16_t s_mx[MV_OW];               /* source column per output column */

static int draw_movie(void)
{
    int x, y, x0 = (FB_W - MV_OW) / 2;
    memset(s_movie, 0, sizeof s_movie);
    if (!xbox_PvideoDraw(s_movie, MV_W, MV_H))
        return 0;
    if (!s_mx[MV_OW - 1])
        for (x = 0; x < MV_OW; x++)
            s_mx[x] = (uint16_t)(x * MV_W / MV_OW);
    for (y = 0; y < FB_H; y++) {
        const uint32_t *src = s_movie + (y * MV_H / FB_H) * MV_W;
        uint32_t *dst = s_fb + y * FB_W;
        memset(dst, 0, (size_t)x0 * 4);
        for (x = 0; x < MV_OW; x++) {
            uint32_t c = src[s_mx[x]];      /* 0xAARRGGBB -> A8B8G8R8 */
            dst[x0 + x] = 0xFF000000u | ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu);
        }
        memset(dst + x0 + MV_OW, 0, (size_t)(FB_W - x0 - MV_OW) * 4);
    }
    return 1;
}

static const char *audio_path(void)
{
    if (xa2_is_active())
        return "APU emulation -> sceAudioOut (RECOMP_APU_OUT=1)";
    if (getenv("RECOMP_AC97_READY"))
        return "APU emulation, no output (silent)";
    return "none (silent)";
}

#define WHITE  0xFFFFFFFFu
#define GREEN  0xFF60FF60u   /* A8B8G8R8 */
#define YELLOW 0xFF40FFFFu
#define GREY   0xFFA0A0A0u

static int exit_thread(void *arg)
{
    (void)arg;
    exit(0);
    return 0;
}

static int status_thread(void *arg)
{
    SceUID blk;
    void *base = NULL;
    SceDisplayFrameBuf fb;
    uint64_t next_hb = 0, combo_since = 0, exit_since = 0;
    (void)arg;

    blk = sceKernelAllocMemBlock("narc_status_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
                                 0x200000 /* 960x544x4 rounded to 256 KB */, NULL);
    if (blk >= 0 && sceKernelGetMemBlockBase(blk, &base) >= 0) {
        s_fb = (uint32_t *)base;
        memset(&fb, 0, sizeof fb);
        fb.size = sizeof fb;
        fb.base = base;
        fb.pitch = FB_W;
        fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
        fb.width = FB_W;
        fb.height = FB_H;
        sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
        s_fbd = fb;
        s_fbd_ok = 1;
    } else {
        fprintf(stderr, "[STATUS] no display framebuffer (0x%08X): log only\n", (unsigned)blk);
    }

    for (;;) {
        uint64_t now = sceKernelGetProcessTimeWide();
        double up = (double)(now - s_t0_us) / 1e6;
        const char *stage = "?", *scene = "?";
        uint32_t flips = 0;
        float work = 0, wall = 0;
        SceCtrlData pad;

        xbox_StatusSnapshot(&stage, &scene, &flips, &work, &wall);

        /* the Vita must not sleep or blank the screen during a blind run */
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);

        if (now >= next_hb) {
            static uint64_t io_us0, hb_us0;
            fprintf(stderr, "[HB] %.0f s  stage %s  scene %s  flips %u  game thread %.1f ms/frame"
                    "  log writes %.1f ms/s\n", up, stage, scene, flips, work,
                    hb_us0 ? (double)(s_io_us - io_us0) / ((double)(now - hb_us0) / 1e6) / 1000.0 : 0.0);
            io_us0 = s_io_us;
            hb_us0 = now;
            next_hb = now + 2000000;
        }
        vlog_flush();                      /* the waiting log lines to the card */

        memset(&pad, 0, sizeof pad);
        sceCtrlPeekBufferPositive(0, &pad, 1);
        if (exit_since) {
            /* The exit runs on its own thread; this one watches it. */
            if (now - exit_since >= 10000000) {
                fprintf(stderr, "[EXIT] cleanup still running after 10 s: ending the process now\n");
                vlog_flush();
                sceKernelExitProcess(0);
            }
        } else if ((pad.buttons & SCE_CTRL_START) && (pad.buttons & SCE_CTRL_SELECT)) {
            if (!combo_since)
                combo_since = now;
            else if (now - combo_since >= 3000000) {
                fprintf(stderr, "[EXIT] START+SELECT held 3 s: exiting at %.0f s, stage %s, %u flips\n",
                        up, stage, flips);
                /* exit() runs the port's cleanup (atexit), which ends the
                 * process when it is done; a thread of its own, so this
                 * one can end it anyway should the cleanup hang. */
                exit_since = now;
                if (!plat_thread_create(exit_thread, NULL, 64 * 1024, "narc_exit"))
                    exit(0);
            }
        } else {
            combo_since = 0;
        }

        /* Movies (PVIDEO) are this screen's even with the GPU back end up:
         * the back end skips presenting while one shows. */
        if (s_fb && xbox_PvideoShowing() && draw_movie()) {
            sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
            text(1, 0, 1, GREEN, "%s  %.0f s  scene %s  flips %u  game %.1f ms  movie frames %u",
                 NARC_VITA_TITLEID, up, scene, flips, work, xbox_PvideoFrames());
            sceDisplayWaitVblankStart();
            continue;                          /* ~60 Hz while a movie shows */
        }
        /* Once the GPU back end has shown a frame, the display is its own,
         * however long the next frame takes. */
        if (nv2a_gxm_presenting()) {
            sceKernelDelayThread(100000);
            continue;
        }
        if (s_fb) {
            unsigned i, first;
            int row = 15;                         /* scale-1 rows 15..67 */
            memset(s_fb, 0, FB_W * FB_H * 4);
            text(1, 0, 2, GREEN, "NARC %s  -  status", NARC_VITA_TITLEID);
            text(1, 1, 2, WHITE, "up %.0f s   stage: %s", up, stage);
            text(1, 2, 2, WHITE, "scene: %s   flips: %u", scene, flips);
            text(1, 3, 2, WHITE, "game thread: %.1f ms/frame  (frame %.1f ms)", work, wall);
            text(1, 4, 2, WHITE, "audio: %s", audio_path());
            text(1, 5, 2, WHITE, "natives: %s   gpu: %s",
                 getenv("RECOMP_NATIVE") ? getenv("RECOMP_NATIVE") : "all on", nv2a_gxm_status());
            text(1, 6, 2, combo_since ? YELLOW : GREY, "hold START+SELECT 3 s to exit%s",
                 combo_since ? "  ..." : "");
            text(1, 14, 1, GREY, "--- log (ux0:data/%s/%s) ---", NARC_VITA_TITLEID, s_log_name);
            plat_rwlock_lock(&s_lock);
            first = s_last_n > LAST_LINES ? s_last_n - LAST_LINES : 0;
            for (i = first; i < s_last_n && row < FB_H / 8; i++, row++)
                text(1, row, 1, GREY, "%s", s_last[i % LAST_LINES]);
            plat_rwlock_unlock(&s_lock);
            sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
        }
        sceKernelDelayThread(250000);
    }
    return 0;
}

/* Do timed waits time out? Each primitive waits 20 ms with nothing to wake
 * it; the log says how long it took. The runtime's timer thread sleeps on the
 * condition variable, so a wait that never times out delays every kernel
 * timer until something else wakes it (in Vita3K the USB pad took ~100 s to
 * enumerate). */
void vtimed_wait_selftest(void)
{
    static plat_rmutex m;
    static plat_cond c;
    plat_event *e = plat_event_create(0, 0);
    plat_sema *s = plat_sema_create(0, 1);
    uint64_t t0, t1, t2, t3;

    plat_rmutex_init(&m);
    plat_cond_init(&c);
    t0 = sceKernelGetProcessTimeWide();
    plat_rmutex_lock(&m);
    plat_cond_wait(&c, &m, 20);
    plat_rmutex_unlock(&m);
    t1 = sceKernelGetProcessTimeWide();
    if (e) plat_event_wait(e, 20);
    t2 = sceKernelGetProcessTimeWide();
    if (s) plat_sema_wait(s, 20);
    t3 = sceKernelGetProcessTimeWide();
    fprintf(stderr, "[VITA] 20 ms timed waits took: cond %.1f ms, event %.1f ms, sema %.1f ms%s\n",
            (double)(t1 - t0) / 1000.0, (double)(t2 - t1) / 1000.0, (double)(t3 - t2) / 1000.0,
            (t1 - t0) > 200000 ? "  <-- cond timeout NOT honoured" : "");
    if (e) plat_event_destroy(e);
    if (s) plat_sema_destroy(s);
}

static int selftest_thread(void *arg)
{
    (void)arg;
    vtimed_wait_selftest();
    return 0;
}

/* Points the display back at the status screen's own buffer (which lives
 * until the process ends), so a back end can free its display buffers. */
void vstatus_take_display(void)
{
    if (!s_fbd_ok)
        return;
    sceDisplaySetFrameBuf(&s_fbd, SCE_DISPLAY_SETBUF_IMMEDIATE);
    sceDisplayWaitVblankStart();
}

void vstatus_start(void)
{
    /* its own thread: a wait that never times out must not stop the boot */
    plat_thread_create(selftest_thread, NULL, 16 * 1024, "narc_waittest");
    if (!plat_thread_create(status_thread, NULL, 64 * 1024, "narc_status"))
        fprintf(stderr, "[STATUS] status thread failed to start\n");
}
#endif /* __vita__ */
