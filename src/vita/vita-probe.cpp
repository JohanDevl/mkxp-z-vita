/*
** vita-probe.cpp
**
** How many render targets the GPU driver can have depends on limits of the
** kernel that nobody documented. This measures them on the console.
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-probe.h"

#include <GLES2/gl2.h>
#include <SDL_stdinc.h>
#include <SDL_timer.h>
#include <SDL_video.h>
#include <psp2/appmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <stdio.h>
#include <string.h>

#include "vita-progress.h"

#define ROOT "ux0:data/RPGPlayer/"
#define PROBE ROOT "config/gpu-probe.txt"
#define CHOICE ROOT "config/gpu.txt"

extern void vitaBootLog(const char *msg);

VitaGpuHints vitaGpuHints = {16 * 1024, 50, 16 * 1024};

struct Step {
    VitaGpuHints hints;
    const char *modules; /* other than the installed ones */
    const char *name;
};

static const Step STEPS[] = {
    {{16 * 1024, 50, 16 * 1024}, 0, "driver 16M, fragment 50K"},
    {{16 * 1024, 12, 16 * 1024}, 0, "driver 16M, fragment 12K"},
    {{4 * 1024, 12, 16 * 1024}, 0, "driver 4M, fragment 12K"},
    {{16 * 1024, 50, 8 * 1024}, 0, "driver 16M, fragment 50K, parameters 8M"},
    {{8 * 1024, 9, 8 * 1024}, 0, "driver 8M, fragment 9K, parameters 8M"},
    {{16 * 1024, 50, 16 * 1024}, "app0:module-debug", "debug driver"},
};
static const int STEP_COUNT = sizeof(STEPS) / sizeof(STEPS[0]);
static const int MAX_TARGETS = 150;

/* gpu-probe.txt: the next step, then the best one so far and its result */
static int step = -1, next = 0, best = -1, bestCount = -1;
static int lines = 0;

static void saveState() {
    FILE *f = fopen(PROBE, "w");
    if (f) {
        fprintf(f, "%d %d %d\n", next, best, bestCount);
        fclose(f);
    }
}

void vitaProbeLog(const char *line) {
    if (step < 0 || ++lines > 500)
        return;
    FILE *f = fopen(ROOT "probe.log", "a");
    if (f) {
        fprintf(f, "%d| %s\n", step, line);
        fclose(f);
    }
}

bool vitaProbeSetup() {
    FILE *f = fopen(PROBE, "r");
    if (!f) {
        VitaGpuHints h;
        if ((f = fopen(CHOICE, "r"))) {
            if (fscanf(f, "%u %u %u", &h.driver, &h.pdsFragment, &h.parameters) == 3)
                vitaGpuHints = h;
            fclose(f);
        }
        return false;
    }
    if (fscanf(f, "%d %d %d", &next, &best, &bestCount) < 1 || next < 0)
        next = 0;
    fclose(f);

    if (next >= STEP_COUNT) {
        if (best >= 0 && best < STEP_COUNT) {
            vitaGpuHints = STEPS[best].hints;
            if ((f = fopen(CHOICE, "w"))) {
                fprintf(f, "%u %u %u\n", vitaGpuHints.driver, vitaGpuHints.pdsFragment, vitaGpuHints.parameters);
                fclose(f);
            }
        }
        remove(PROBE);
        return false;
    }

    step = next++;
    vitaGpuHints = STEPS[step].hints;
    if (STEPS[step].modules)
        SDL_setenv("VITA_MODULE_PATH", STEPS[step].modules, 1);

    /* Written before the measure: a crash must not repeat it for ever. */
    saveState();
    return true;
}

struct Target {
    GLuint tex, fbo;
};

static void drop(Target &t) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &t.fbo);
    glDeleteTextures(1, &t.tex);
}

/* A failed target is deleted and never bound again. */
static bool create(Target &t, int w, int h, unsigned int &status, unsigned int &error) {
    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(1, &t.tex);
    glBindTexture(GL_TEXTURE_2D, t.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    const unsigned int upload = glGetError();
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    error = upload != GL_NO_ERROR ? upload : glGetError();
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        drop(t);
        return false;
    }
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    return true;
}

static void report(const char *what, int count, unsigned int status, unsigned int error) {
    SceKernelFreeMemorySizeInfo info;
    info.size = sizeof(info);
    sceKernelGetFreeMemorySize(&info);
    char buf[200];
    snprintf(buf, sizeof(buf), "probe: %s: %d (status %04x error %04x, free main %d KiB cdram %d KiB)", what, count,
             status, error, info.size_user / 1024, info.size_cdram / 1024);
    vitaBootLog(buf);
}

static int fill(const char *what, Target *targets, int w, int h) {
    unsigned int status = 0, error = 0;
    int n = 0;
    while (n < MAX_TARGETS && create(targets[n], w, h, status, error))
        ++n;
    report(what, n, status, error);
    return n;
}

static void present() {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    vitaProgressScripts(step + 1, STEP_COUNT);
    glFinish();
}

static void restart() {
    vitaBootLog("probe: starting again");
    const int r = sceAppMgrLoadExec("app0:eboot.bin", NULL, NULL);
    char buf[64];
    snprintf(buf, sizeof(buf), "probe: LoadExec failed 0x%08x", (unsigned)r);
    vitaBootLog(buf);
    sceKernelExitProcess(0);
}

void vitaProbeRun() {
    if (step < 0)
        return;

    char buf[128];
    snprintf(buf, sizeof(buf), "probe: step %d, %s", step, STEPS[step].name);
    vitaBootLog(buf);

    static Target targets[MAX_TARGETS];
    const int count = fill("targets 64x64", targets, 64, 64);

    /* The debug driver is there for its messages, not to be kept. */
    if (!STEPS[step].modules && count > bestCount) {
        best = step;
        bestCount = count;
    }
    saveState();

    present();
    for (int i = 0; i < count; ++i)
        drop(targets[i]);
    present();

    /* Do deleted ones give everything back? */
    const int again = fill("again after deleting", targets, 64, 64);
    present();
    for (int i = 0; i < again; ++i)
        drop(targets[i]);
    present();

    unsigned int status = 0, error = 0;
    int churn = 0;
    for (; churn < 200; ++churn) {
        Target t;
        if (!create(t, 64, 64, status, error))
            break;
        drop(t);
    }
    report("one at a time", churn, status, error);
    present();

    static const int SIZES[][2] = {{1, 1}, {1, 32}, {32, 1}, {80, 80}, {124, 32}, {512, 384}, {1024, 1024}};
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); ++i) {
        Target t;
        const bool ok = create(t, SIZES[i][0], SIZES[i][1], status, error);
        snprintf(buf, sizeof(buf), "size %dx%d", SIZES[i][0], SIZES[i][1]);
        report(buf, ok, status, error);
        if (ok)
            drop(t);
    }

    restart();
}

#endif /* __vita__ */
