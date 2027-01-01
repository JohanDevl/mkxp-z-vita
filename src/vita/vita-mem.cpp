/*
** vita-mem.cpp
**
** This file is part of mkxp. Memory budget on the PlayStation Vita.
**
** mkxp is free software: you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation, either version 2 of the License, or
** (at your option) any later version.
*/

#ifdef __vita__

#include "vita-mem.h"
#include "vita-targets.h"
#include "vita-cost.h"

#include <SDL_timer.h>
#include <malloc.h>
#include <new>
#include <psp2/kernel/sysmem.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define MiB (1024 * 1024)

/* The PVR driver modules allocate through the SceLibc heap (vs0
 * libc.suprx); its default is tiny and GLES2CreateGC's very first
 * malloc fails without this (driver log: "Can't alloc memory for the
 * gc"). */
extern "C" unsigned int sceLibcHeapSize __attribute__((used));
unsigned int sceLibcHeapSize = 32 * MiB;

/* What the process needs from the main memory besides the newlib heap:
 *   32 MiB  the SceLibc heap above
 *    4 MiB  the GPU driver's own memory
 *   40 MiB  thread stacks (8 for the script thread), modules, fiber stacks
 *           (324 KiB each)
 *   48 MiB  render targets: the driver takes at least 72 KiB of main
 *           memory for every texture that is drawn into, and mkxp has one
 *           per bitmap, so this covers about 650 of them
 * Textures themselves live in the separate video memory. */
static const int RESERVE = 124 * MiB;
/* A full Essentials game (Pokémon Decay) keeps 145 MiB of the heap busy:
 * 27 for the engine and the sound font, 68 for the compiled scripts, 45 for
 * the battle animations. */
static const int HEAP_MIN = 64 * MiB;
static const int HEAP_MAX = 256 * MiB;

/* Read by newlib when it sets up the heap, before main() and before any
 * constructor. The value here is only a fallback. */
extern "C" unsigned int _newlib_heap_size_user __attribute__((used));
unsigned int _newlib_heap_size_user = 96 * MiB;

static int freeAtStart = 0;

/* The free amount depends on the firmware, on the plugins and on whether
 * the extended budget of param.sfo is granted. A fixed size that does not
 * fit kills the process before main(), so size the heap to what is there.
 * (--wrap; nothing of the C library may be used in here.) */
extern "C" void __real__init_vita_heap(void);
extern "C" void __wrap__init_vita_heap(void) {
    SceKernelFreeMemorySizeInfo info;
    info.size = sizeof(info);
    if (sceKernelGetFreeMemorySize(&info) >= 0) {
        freeAtStart = info.size_user;
        int size = info.size_user - RESERVE;
        if (size > HEAP_MAX)
            size = HEAP_MAX;
        if (size < HEAP_MIN)
            size = HEAP_MIN;
        size &= ~(MiB - 1);

        /* Trust an allocation more than the report. */
        while (size > HEAP_MIN) {
            SceUID uid = sceKernelAllocMemBlock("HeapProbe", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, size, NULL);
            if (uid >= 0) {
                sceKernelFreeMemBlock(uid);
                break;
            }
            size -= 8 * MiB;
        }
        _newlib_heap_size_user = size;
    }
    __real__init_vita_heap();
}

/* 256 MiB without it, 365 with it, minus the program. */
bool vitaHasExtendedMemory() {
    return freeAtStart > 290 * MiB;
}

extern void vitaBootLog(const char *msg);

void vitaLogMemory(const char *when) {
    SceKernelFreeMemorySizeInfo info;
    info.size = sizeof(info);
    if (sceKernelGetFreeMemorySize(&info) < 0)
        info.size_user = info.size_cdram = info.size_phycont = -1;
    const struct mallinfo mi = mallinfo();

    char buf[256];
    snprintf(buf, sizeof(buf),
             "mem: %s: heap %d of %u MiB (%d in use), free main %d (at start %d) cdram %d phycont %d MiB, %u targets released",
             when, (int)(mi.arena / MiB), _newlib_heap_size_user / MiB, (int)(mi.uordblks / MiB),
             info.size_user / MiB, freeAtStart / MiB, info.size_cdram / MiB, info.size_phycont / MiB,
             vitaTargetsReleased());
    vitaBootLog(buf);
}

bool vitaMemoryTight() {
    SceKernelFreeMemorySizeInfo info;
    info.size = sizeof(info);
    if (sceKernelGetFreeMemorySize(&info) >= 0 && info.size_cdram < 12 * MiB && info.size_user < 24 * MiB)
        return true;
    /* arena is what was ever used, fordblks what is free in it. */
    const struct mallinfo mi = mallinfo();
    return _newlib_heap_size_user - mi.arena + mi.fordblks < 32 * MiB;
}

/* The bindings catch the engine's own exceptions, not std::bad_alloc: the
 * process is about to abort, so at least say why. */
static void outOfMemory() {
    vitaLogMemory("OUT OF MEMORY");
    std::set_new_handler(nullptr);
}

void vitaInstallMemoryHandler() {
    std::set_new_handler(outOfMemory);

    /* Ruby lets up to 128 MB of garbage pile up before a full GC, and adds
     * 80% of object slots each time it runs out. Read by its GC at start. */
    setenv("RUBY_GC_OLDMALLOC_LIMIT_MAX", "32000000", 0);
    setenv("RUBY_GC_HEAP_GROWTH_MAX_SLOTS", "100000", 0);
}

/* How smooth the game runs, once a minute */
static void trackSpeed() {
    static Uint64 last = 0, minute = 0;
    static unsigned int frames = 0, slow = 0, released = 0;
    static float longest = 0;
    const Uint64 now = SDL_GetPerformanceCounter(), second = SDL_GetPerformanceFrequency();
    if (!last) {
        last = minute = now;
        return;
    }
    const float ms = (now - last) * 1000.f / second;
    last = now;
    ++frames;
    VitaCost::frame(ms);
    slow += ms > 50;
    if (ms > longest)
        longest = ms;
    if (now - minute < 60 * second)
        return;

    char buf[160];
    snprintf(buf, sizeof(buf), "speed: %.1f frames per second, %u took over 50 ms, longest %.0f ms, %u targets released",
             frames * (float)second / (now - minute), slow, longest, vitaTargetsReleased() - released);
    vitaBootLog(buf);
    VitaCost::average();
    vitaLogMemory("running");
    /* Without the time this took */
    last = minute = SDL_GetPerformanceCounter();
    released = vitaTargetsReleased();
    frames = slow = 0;
    longest = 0;
}

void vitaTrackMemory() {
    trackSpeed();

    /* The heap only grows, so its end is its high-water mark, and reading
     * it costs nothing (mallinfo walks every chunk). */
    static char *base = 0;
    static int lastStep = 0;
    char *end = (char *)sbrk(0);
    if (!base)
        base = end;
    const int step = (int)(end - base) / (16 * MiB);
    if (step > lastStep) {
        lastStep = step;
        vitaLogMemory("grew");
    }
}

#endif /* __vita__ */
