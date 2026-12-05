/* narc_boot.c -- the boot sequence every host shares: load the XBE, lay out
 * guest memory, bring up the APU, kernel, bridge and dispatch table, and run
 * the game's entry point. The hosts (main.c: Windows; main_port.c: POSIX and
 * the Vita) do their own setup first -- settings, log, crash reporting -- and
 * call narc_boot(). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "kernel.h"              /* the runtime: kernel and memory layout */
#include "xbox_memory_layout.h"
#include "narc_boot.h"
#if defined(__vita__)
#include "nv2a_gxm.h"            /* xboxrecomp src/video */
#endif

#define NARC_ENTRY_POINT 0x001A224Eu   /* XBE entry point VA */

extern ptrdiff_t g_xbox_mem_offset;
#ifndef RECOMP_REG_CTX
extern RECOMP_TLS uint32_t g_esp;
#endif
int recomp_dispatch_init(void);        /* the generated dispatch table */
extern void xbe_entry_point(void);
typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;
extern void xbox_path_init(const char *game_dir, const char *save_dir);
extern int xbox_Nv2aMirrorFence(uint32_t, uint32_t, uint32_t);
extern void xbox_OhciInit(void);
extern void xbox_FrameLogMarkGameThread(void);
extern void xbox_FrameLogSpinFunction(uint32_t va);

int narc_load_file(const char *path, void **out_data, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    long size;
    void *data;

    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || !(data = malloc((size_t)size))) {
        fclose(f);
        return 0;
    }
    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return 0;
    }
    fclose(f);
    *out_data = data;
    *out_size = (size_t)size;
    return 1;
}

int narc_apply_ini(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[512];
    int n = 0;

    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        char *k = line, *v, *e;
        while (*k == ' ' || *k == '\t') k++;
        if (*k == '#' || *k == ';' || *k == '[' || !(v = strchr(k, '=')))
            continue;
        *v++ = '\0';
        for (e = v + strlen(v); e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'); ) *--e = '\0';
        for (e = k + strlen(k); e > k && (e[-1] == ' ' || e[-1] == '\t'); ) *--e = '\0';
        while (*v == ' ' || *v == '\t') v++;
        if (!*k || getenv(k))
            continue;
#if defined(_WIN32)
        _putenv_s(k, v);
#else
        setenv(k, v, 0);
#endif
        n++;
    }
    fclose(f);
    return n;
}

int narc_boot(const void *xbe_data, size_t xbe_size, const char *game_dir, const char *save_dir)
{
    xbox_StatusStage("guest memory (128 MB block)");
    printf("Initializing Xbox memory layout...\n");
    if (!xbox_MemoryLayoutInit(xbe_data, xbe_size)) {
        xbox_StatusStage("ERROR: guest memory layout failed");
        fprintf(stderr, "[BOOT] guest memory layout failed\n");
        return 1;
    }
    xbox_StatusStage("guest memory ready");
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    printf("Xbox memory mapped. Offset: 0x%llX\n", (unsigned long long)g_xbox_mem_offset);
#if defined(__vita__)
    /* The GPU back end maps guest memory, so it comes up after it; it turns
     * the null GPU off when it registers. */
    xbox_StatusStage("GPU (GXM)");
    nv2a_gxm_install();
    xbox_StatusStage(nv2a_gxm_status());
#endif

    /* The emulated APU, gated on the variable that routes its registers:
     * the two halves are useless apart. */
    xbox_StatusStage("APU");
    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n", g_apu_state ? "up" : "FAILED to initialise");
    }

    xbox_StatusStage("kernel init");
    printf("Initializing Xbox kernel replacement...\n");
    xbox_kernel_init();
    xbox_path_init(game_dir, save_dir);
    xbox_StatusStage("kernel bridge");
    printf("Initializing kernel bridge...\n");
    xbox_kernel_bridge_init();
    g_esp = XBOX_STACK_TOP;

    printf("Entry point: 0x%08X  ESP: 0x%08X\n", NARC_ENTRY_POINT, g_esp);
    xbox_StatusStage("dispatch table");
    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable; indirect calls will use the binary search\n");
    /* Arms the hang watchdog (RECOMP_HANG_DUMP); from this thread, which is
     * the one that runs guest code. */
    xbox_WatchdogStart();

    printf("\nStarting game...\n");
    fflush(stdout);
    xbox_Nv2aMirrorFence(0x00226428u, 0x2Cu, 0x30u);
    xbox_OhciInit();
    xbox_FrameLogMarkGameThread();        /* this thread runs the game loop */
    xbox_FrameLogSpinFunction(0x001FFD30u);   /* D3D KickOff: a wait (src/native/spin_functions.json) */
    xbox_StatusStage("game entry (waiting for the first frame)");
    xbe_entry_point();
    xbox_StatusStage("game returned");

    printf("\nGame returned. Cleaning up...\n");
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    return 0;
}
