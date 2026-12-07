/* main_port.c -- NARC's entry point off Windows: Linux (headless, for
 * bring-up on a PC) and the PS Vita (title NARC00001).
 *
 * No window, no D3D11, no keyboard: the pushbuffer goes to the null GPU back
 * end (RECOMP_NV2A_NULL: fences, notifies and flips behave, nothing is drawn)
 * until a renderer exists for the target.
 *
 * Settings: built-in defaults below, then config.ini, then (Linux) the
 * environment, which wins. The Vita has no environment: config.ini is it.
 *   Vita:  ux0:data/NARC00001/config.ini; game files in ux0:data/NARC00001/game,
 *          saves in .../UDATA, log in .../log.txt
 *   Linux: $NARC_DIR (default: the current directory) holds config.ini, game/,
 *          UDATA/ and log.txt; NARC_LOG=- keeps the log on stderr. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "kernel.h"              /* the runtime: kernel and memory layout */
#include "xbox_memory_layout.h"
#include "narc_boot.h"
#include "platform/plat.h"
#if defined(RECOMP_REG_CTX)
void xbox_RegsThreadFini(void);
#endif

#if defined(__vita__)
#include <psp2/power.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/io/stat.h>
#include "platform/plat.h"
/* The title ID names the data folder (CMake's NARC_VITA_TITLEID: NARC00001,
 * or NARC00002 for the test build that installs beside it). */
#ifndef NARC_VITA_TITLEID
#define NARC_VITA_TITLEID "NARC00001"
#endif
#define NARC_DIR_DEFAULT "ux0:data/" NARC_VITA_TITLEID
unsigned int sceUserMainThreadStackSize = 1 * 1024 * 1024;
/* newlib's heap, taken from the app's budget at start-up: sized here so the
 * guest block (128 MB, sceKernelAllocMemBlock) and the device apertures
 * (25 MB) still fit beside it in the extended budget (ATTRIBUTE2=12). */
int _newlib_heap_size_user = 64 * 1024 * 1024;
/* vita_status.c: the sceIo log and the status screen */
void vlog_open(const char *dir, const char *name);
void vstatus_start(void);
void vstatus_take_display(void);
void vlog_flush(void);
#include "nv2a_gxm.h"            /* xboxrecomp src/video */
void xa2_shutdown(void);         /* xboxrecomp src/apu/apu_vita.c */

/* What the app changes system-wide, put back on the way out. Every exit
 * the app makes goes through exit() -- START+SELECT, and the title quitting
 * (HalReturnToFirmware -> ExitProcess -> exit) -- so this runs as an atexit
 * handler. The kernel frees the rest (the guest block, threads, the status
 * screen's buffer) when the process ends. Closing the app from the system
 * (PS button) kills the process without running it. */
static int s_arm_mhz_before;

static void vita_cleanup(void)
{
    static int done;
    if (done)
        return;
    done = 1;
    fprintf(stderr, "[EXIT] releasing: audio port, GPU, clocks\n");
    xa2_shutdown();              /* stops the output thread, releases the sceAudioOut port */
    vstatus_take_display();      /* the display off the GPU back end's buffers */
    nv2a_gxm_shutdown();         /* GPU idle, mappings dropped, GXM terminated, compiler unloaded */
    if (s_arm_mhz_before > 0 && scePowerGetArmClockFrequency() != s_arm_mhz_before)
        scePowerSetArmClockFrequency(s_arm_mhz_before);
    /* The GPU's: the system's application defaults (what it reads at start
     * can be a power-saving 41 MHz, not a setting). */
    scePowerSetGpuClockFrequency(111);
    scePowerSetGpuXbarClockFrequency(111);
    fprintf(stderr, "[EXIT] done (ARM clock %d MHz, GPU %d MHz); ending the process\n",
            scePowerGetArmClockFrequency(), scePowerGetGpuClockFrequency());
    fflush(stdout);
    fflush(stderr);
    vlog_flush();                /* the log's last lines to the card */
    /* End here, not in the rest of exit(): vitasdk's _exit frees the C
     * library's heap (_free_vita_heap) while the title's threads still run,
     * and the APU mixer, reading buffers in that heap, crashed in
     * voice_process (core dump, 2026-12-05); the first such exit never got
     * as far as ending the process at all. The kernel frees every block and
     * thread of the process itself. */
    sceKernelExitProcess(0);
}
#else
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#define NARC_DIR_DEFAULT "."
#endif

extern ptrdiff_t g_xbox_mem_offset;   /* the runtime's */

/* Defaults for a host with no renderer, no window and no host input yet. */
static const char *const s_port_defaults[][2] = {
    { "RECOMP_VBLANK",             "paced" },
    { "RECOMP_PB_EXEC",            "1" },
    { "RECOMP_NV2A_NULL",          "1" },   /* the GXM back end turns it off when it comes up */
#if defined(__vita__)
    { "RECOMP_NV2A_GXM",           "1" },   /* the GPU back end (xboxrecomp nv2a_gxm.c) */
#endif
    { "RECOMP_FLIP_PACING",        "1" },   /* a flip completes at vblank, as on the NV2A */
    { "RECOMP_AC97_READY",         "1" },
    { "RECOMP_TITLE_KEVENTS",      "1" },
    { "RECOMP_USB",                "1" },
    { "RECOMP_CONTIG_AVOID_IMAGE", "1" },
    { "RECOMP_HANG_DUMP",          "8" },
    { "RECOMP_FRAME_LOG",          "1" },
#if defined(__vita__)
    { "RECOMP_CORE_GPU",           "1" },   /* the game on core 0, audio on 2 */
    { "RECOMP_APU_OUT",            "1" },   /* sound: the emulated APU's mix on sceAudioOut */
    { "RECOMP_CORE_AUDIO",         "2" },
    /* D3D's kickoffs answered mid-walk (xboxrecomp nv2a_pb_scan.c seg_ack):
     * the game thread overlaps the pushbuffer walk instead of waiting out
     * every segment. Off on the desktop, where the walk is not the limit. */
    { "RECOMP_PB_SEG_ACK",         "1" },
#endif
};

static void set_default(const char *k, const char *v)
{
    if (!getenv(k))
        setenv(k, v, 0);
}

#if !defined(__vita__)
#ifndef RECOMP_REG_CTX
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;
#endif
static void crash_signal(int sig, siginfo_t *si, void *uc)
{
    (void)uc;
    fprintf(stderr, "[CRASH] signal %d at fault addr %p (Xbox VA 0x%08X)\n", sig, si->si_addr,
            (uint32_t)((uintptr_t)si->si_addr - (uintptr_t)g_xbox_mem_offset));
    fprintf(stderr, "  Xbox regs: eax=0x%08X ecx=0x%08X edx=0x%08X esp=0x%08X\n", g_eax, g_ecx, g_edx, g_esp);
    fprintf(stderr, "  Xbox regs: ebx=0x%08X esi=0x%08X edi=0x%08X\n", g_ebx, g_esi, g_edi);
    fflush(stderr);
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif

int main(int argc, char **argv)
{
    char dir[512], path[640], game_dir[640], save_dir[640];
    const char *d;
    void *xbe = NULL;
    size_t xbe_size = 0;
    size_t i;
    int n;

    (void)argc; (void)argv;
#if defined(__vita__)
    /* The very first thing: the log, and the boot marker in it (vita_status.c
     * writes every stdout/stderr line straight to the card). config.ini is
     * read just before it (it prints nothing), for its LOG_NAME: two configs
     * tried in turn keep two logs. Its first comment line says what a config
     * tests, so it goes in the log too. */
    d = NARC_DIR_DEFAULT;
    snprintf(dir, sizeof dir, "%s", d);
    snprintf(path, sizeof path, "%s/config.ini", dir);
    n = narc_apply_ini(path);
    vlog_open(dir, getenv("LOG_NAME"));
    {
        FILE *f = fopen(path, "r");
        char line[200];
        while (f && fgets(line, sizeof line, f)) {
            char *k = line;
            while (*k == ' ' || *k == '\t') k++;
            if (*k == '#' || *k == ';') {
                k[strcspn(k, "\r\n")] = 0;
                printf("[BOOT] config.ini (%d settings): %s\n", n, k);
                break;
            }
            if (*k && *k != '\r' && *k != '\n')
                break;                       /* a setting first: no comment line */
        }
        if (f)
            fclose(f);
    }
#else
    d = getenv("NARC_DIR");
    if (!d || !*d) d = NARC_DIR_DEFAULT;
    snprintf(dir, sizeof dir, "%s", d);
    /* The log: stdout and stderr share one append-mode descriptor (two
     * streams opened on one file each kept their own position and wrote
     * over each other's lines). NARC_LOG=- keeps the terminal. */
    if (!getenv("NARC_LOG") || strcmp(getenv("NARC_LOG"), "-") != 0) {
        int fd;
        snprintf(path, sizeof path, "%s/log.txt", dir);
        fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0644);
        if (fd >= 0) {
            dup2(fd, 1);
            dup2(fd, 2);
            close(fd);
        }
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
#endif
#if defined(RECOMP_REG_CTX)
    /* Every thread that runs guest code gets its register file before it
     * runs: this one now, the rest as plat creates them. */
    plat_set_thread_init(xbox_RegsThreadInit);
    plat_set_thread_fini(xbox_RegsThreadFini);
    xbox_RegsThreadInit();
#endif

    xbox_StatusStage("config");
#if !defined(__vita__)                       /* the Vita read it before the log */
    snprintf(path, sizeof path, "%s/config.ini", dir);
    n = narc_apply_ini(path);
#endif
    for (i = 0; i < sizeof s_port_defaults / sizeof s_port_defaults[0]; i++)
        set_default(s_port_defaults[i][0], s_port_defaults[i][1]);
#if defined(__vita__)
    /* Compiled shaders, so only the first run of each one compiles. */
    snprintf(path, sizeof path, "%s/shader_cache", dir);
    sceIoMkdir(path, 0777);
    set_default("RECOMP_GXM_SHADER_CACHE", path);
#endif
#if defined(__vita__)
    /* The status screen and heartbeat: from here on the Vita shows what it
     * is doing. */
    vstatus_start();
#endif

    snprintf(game_dir, sizeof game_dir, "%s/game", dir);
    snprintf(save_dir, sizeof save_dir, "%s/UDATA", dir);

#if defined(__vita__)
    {
        /* The full ARM clock, and the game thread on its own core
         * (RECOMP_CORE_GAME, default 0; the pushbuffer walk and audio pin
         * themselves to RECOMP_CORE_GPU / RECOMP_CORE_AUDIO). */
        int clk, gclk, xclk;
        s_arm_mhz_before = scePowerGetArmClockFrequency();
        atexit(vita_cleanup);
        clk = scePowerSetArmClockFrequency(444);
        /* The GPU too: left alone it sat at 41 MHz (power saving), a fifth
         * of its 222, and gameplay frames took 300-650 ms of GPU time
         * (2026-12-05 profile). RECOMP_GPU_MHZ overrides (111, 166, 222). */
        {
            int want = plat_env_int("RECOMP_GPU_MHZ", 222);
            gclk = scePowerSetGpuClockFrequency(want);
            xclk = scePowerSetGpuXbarClockFrequency(want >= 166 ? 166 : want);
        }
        int core = plat_env_int("RECOMP_CORE_GAME", 0);
        printf("ARM clock 444 MHz: %s; bus %d MHz, GPU %d MHz (%s), GPU crossbar %d MHz (%s)\n",
               clk < 0 ? "refused" : "set", scePowerGetBusClockFrequency(),
               scePowerGetGpuClockFrequency(), gclk < 0 ? "refused" : "set",
               scePowerGetGpuXbarClockFrequency(), xclk < 0 ? "refused" : "set");
        plat_thread_set_cpu_mask(1u << core, NULL);
        sceIoMkdir(save_dir, 0777);
        {
            /* What is left for the guest block, before it is allocated. */
            SceKernelFreeMemorySizeInfo fm;
            fm.size = sizeof fm;
            if (sceKernelGetFreeMemorySize(&fm) >= 0)
                printf("Free memory: user RW %d MB, CDRAM %d MB, phycont %d MB (guest block needs 128 + 25 MB)%s",
                       fm.size_user >> 20, fm.size_cdram >> 20, fm.size_phycont >> 20, "\n");
        }
    }
#endif
    snprintf(path, sizeof path, "%s/default.xbe", game_dir);

    printf("=== NARC - Static Recompilation (%s) ===\n",
#if defined(__vita__)
           "PS Vita"
#else
           "POSIX"
#endif
           );
    printf("Folder: %s (config.ini: %d settings)\n", dir, n);

#if !defined(__vita__)
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = crash_signal;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, NULL);
        sigaction(SIGBUS, &sa, NULL);
        sigaction(SIGILL, &sa, NULL);
    }
#endif

    xbox_StatusStage("XBE load");
    if (!narc_load_file(path, &xbe, &xbe_size)) {
        xbox_StatusStage("ERROR: game files missing");
        fprintf(stderr, "[BOOT] NARC's game files were not found: %s\n"
                        "Copy default.xbe and the Data folder from the disc into %s.\n", path, game_dir);
#if defined(__vita__)
        for (;;)                        /* keep the message on screen until START+SELECT */
            sceKernelDelayThread(1000000);
#endif
        return 1;
    }
    printf("XBE loaded: %zu bytes\n", xbe_size);
    return narc_boot(xbe, xbe_size, game_dir, save_dir);
}
