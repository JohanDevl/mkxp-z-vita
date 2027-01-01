/*
** vita-cost.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-cost.h"

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <stdio.h>
#include <string.h>

extern void vitaBootLog(const char *msg);

static const char *const NAMES[VitaCost::KINDS] = {"look up", "open", "read", "decode", "upload", "targets", "text", "blt", "GC", "draw", "swap"};

struct Sum {
    unsigned int times;
    uint64_t us, bytes;
};
static Sum now[VitaCost::KINDS], minute[VitaCost::KINDS];
static uint64_t started[VitaCost::KINDS];
static SceUID scripts = -1;
static unsigned int frames = 0, lines = 0;
static float total = 0;

static bool here() { return sceKernelGetThreadId() == scripts; }

static void add(VitaCost::Kind kind, uint64_t since, unsigned int bytes) {
    now[kind].us += sceKernelGetProcessTimeWide() - since;
    now[kind].bytes += bytes;
    ++now[kind].times;
}

VitaCost::VitaCost(Kind kind) : kind_(kind), start_(here() ? sceKernelGetProcessTimeWide() : 0), bytes_(0) {}

VitaCost::~VitaCost() {
    if (start_)
        add(kind_, start_, bytes_);
}

void VitaCost::begin(Kind kind) {
    if (here())
        started[kind] = sceKernelGetProcessTimeWide();
}

void VitaCost::end(Kind kind) {
    if (!here() || !started[kind])
        return;
    add(kind, started[kind], 0);
    started[kind] = 0;
}

void VitaCost::start() { scripts = sceKernelGetThreadId(); }

void VitaCost::frame(float ms) {
    if (ms > 250 && lines < 400) {
        char buf[480];
        int n = snprintf(buf, sizeof(buf), "slow: %.0f ms:", ms);
        for (int i = 0; i < KINDS; ++i)
            if (now[i].times && n < (int)sizeof(buf) - 60) {
                n += snprintf(buf + n, sizeof(buf) - n, " %s %.0f ms (%u", NAMES[i], now[i].us / 1000.f, now[i].times);
                n += now[i].bytes ? snprintf(buf + n, sizeof(buf) - n, ", %u KiB)", (unsigned)(now[i].bytes / 1024))
                                  : snprintf(buf + n, sizeof(buf) - n, ")");
            }
        vitaBootLog(buf);
        ++lines;
    } else {
        /* The average is for the frames in between */
        for (int i = 0; i < KINDS; ++i) {
            minute[i].us += now[i].us;
            minute[i].times += now[i].times;
        }
        ++frames;
        total += ms;
    }
    memset(now, 0, sizeof(now));
}

void VitaCost::average() {
    if (!frames)
        return;
    char buf[200];
    snprintf(buf, sizeof(buf), "speed: a frame is %.1f ms: drawing %.1f, waiting for the screen %.1f, GC %.1f, the rest %.1f",
             total / frames, minute[DRAW].us / 1000.f / frames, minute[SWAP].us / 1000.f / frames, minute[GC].us / 1000.f / frames,
             (total - (minute[DRAW].us + minute[SWAP].us + minute[GC].us) / 1000.f) / frames);
    vitaBootLog(buf);
    memset(minute, 0, sizeof(minute));
    frames = 0;
    total = 0;
}

#endif /* __vita__ */
