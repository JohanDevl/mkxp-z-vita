/*
** vita-probe.cpp
**
** Taking a render target away from a texture (vita-targets.cpp) relies on how
** the GPU driver works inside, and its speed on the memory layout of textures.
** Neither is documented, so the first start tries them on the console.
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-probe.h"

#include <GLES2/gl2.h>
#include <SDL_timer.h>
#include <psp2/appmgr.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <stdlib.h>

#include "vita-progress.h"
#include "vita-targets.h"

#define ROOT "ux0:data/RPGPlayer/"
#define PROBE ROOT "config/gpu-probe.txt"
#define CHOICE ROOT "config/gpu.txt"

extern void vitaBootLog(const char *msg);

VitaGpuHints vitaGpuHints = {4 * 1024, 50, 16 * 1024, 0};

/* OverloadTexLayout: the low 4 bits are for power of two sizes, the next 4 for
 * the others; 0 is the driver's choice, 1 plain rows */
static const unsigned int LAYOUTS[] = {0x00, 0x10, 0x11};
static const int STEP_COUNT = sizeof(LAYOUTS) / sizeof(LAYOUTS[0]);
static const int COUNT = 8;

/* gpu-probe.txt: the next step, then the best result so far */
static int step = -1, next = 0, bestStep = -1, bestMethod = VITA_RELEASE_RECREATE;
static float bestTime = 1e9f;
static int lines = 0;

static void saveState() {
    FILE *f = fopen(PROBE, "w");
    if (f) {
        fprintf(f, "%d %d %d %f\n", next, bestStep, bestMethod, bestTime);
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

static bool readChoice() {
    FILE *f = fopen(CHOICE, "r");
    if (!f)
        return false;
    VitaGpuHints h;
    int method;
    const bool ok = fscanf(f, "%u %u %u %x %d", &h.driver, &h.pdsFragment, &h.parameters, &h.layout, &method) == 5;
    fclose(f);
    if (ok) {
        vitaGpuHints = h;
        vitaReleaseMethod = method == VITA_RELEASE_UPLOAD ? VITA_RELEASE_UPLOAD : VITA_RELEASE_RECREATE;
    }
    return ok;
}

bool vitaProbeSetup() {
    FILE *f = fopen(PROBE, "r");
    if (!f && readChoice())
        return false;
    if (f) {
        if (fscanf(f, "%d %d %d %f", &next, &bestStep, &bestMethod, &bestTime) < 1 || next < 0)
            next = 0;
        fclose(f);
    }

    if (next >= STEP_COUNT) {
        if (bestStep >= 0 && bestStep < STEP_COUNT)
            vitaGpuHints.layout = LAYOUTS[bestStep];
        if ((f = fopen(CHOICE, "w"))) {
            fprintf(f, "%u %u %u %x %d\n", vitaGpuHints.driver, vitaGpuHints.pdsFragment, vitaGpuHints.parameters,
                    vitaGpuHints.layout, bestMethod);
            fclose(f);
        }
        remove(PROBE);
        readChoice();
        return false;
    }

    step = next++;
    vitaGpuHints.layout = LAYOUTS[step];
    /* Written before the measure: a crash must not repeat it for ever. */
    saveState();
    return true;
}

/* False when there is no target for it; nothing may be bound to it again. */
static bool useFramebuffer(GLuint fbo) {
    vitaFramebufferUsed(fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

/* Eight clearly different colours */
static void colour(int i, unsigned char *c) {
    c[0] = i & 1 ? 255 : 0;
    c[1] = i & 2 ? 255 : 0;
    c[2] = i & 4 ? 255 : 0;
    c[3] = 255;
}

static void box(int x, int y, int w, int h, int i) {
    unsigned char c[4];
    colour(i & 7, c);
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, w, h);
    glClearColor(c[0] / 255.f, c[1] / 255.f, c[2] / 255.f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
}

static bool same(int x, int y, int i) {
    unsigned char want[4], got[4] = {1, 2, 3, 4};
    colour(i & 7, want);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, got);
    for (int k = 0; k < 4; ++k)
        if (abs(want[k] - got[k]) > 2)
            return false;
    return true;
}

/* Draws into more textures than there can be targets, over and over, and
 * looks whether anything got lost. Returns ms per target taken away. */
static float measure(VitaReleaseMethod method, int w, int h, bool &correct) {
    while (glGetError() != GL_NO_ERROR) {}
    vitaReleaseMethod = method;
    GLuint tex[COUNT], fbo[COUNT];
    int created = 0;
    bool refused = false;
    for (int i = 0; i < COUNT && !refused; ++i) {
        glGenTextures(1, &tex[i]);
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        vitaTextureBound(tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        vitaTextureImage(w, h);
        glGenFramebuffers(1, &fbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[i], 0);
        vitaFramebufferAttached(fbo[i], tex[i]);
        ++created;
        refused = !useFramebuffer(fbo[i]);
        if (refused)
            break;
        box(0, 0, w, h, i);
        box(0, 0, 2, 2, i + 1);
        box(w / 2, h / 2, w / 4, h / 4, i + 2);
    }
    glFinish();

    const unsigned int before = vitaTargetsReleased();
    const float readBefore = vitaTargetsReadMs();
    const Uint64 start = SDL_GetPerformanceCounter();
    for (int round = 0; round < 3 && !refused; ++round)
        for (int i = 0; i < COUNT; ++i) {
            refused = !useFramebuffer(fbo[i]);
            if (refused)
                break;
            box(4 + 4 * round, 4, 4, 4, i + 3 + round);
        }
    glFinish();
    const float ms = (SDL_GetPerformanceCounter() - start) * 1000.f / SDL_GetPerformanceFrequency();
    const unsigned int releases = vitaTargetsReleased() - before;
    const float read = vitaTargetsReadMs() - readBefore;

    int wrong = 0;
    for (int i = 0; i < COUNT && !refused; ++i) {
        refused = !useFramebuffer(fbo[i]);
        if (refused)
            break;
        wrong += !same(0, 0, i + 1);
        wrong += !same(w - 1, h - 1, i);
        wrong += !same(w / 2 + 1, h / 2 + 1, i + 2);
        for (int round = 0; round < 3; ++round)
            wrong += !same(5 + 4 * round, 5, i + 3 + round);
    }
    unsigned int error = glGetError();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    for (int i = 0; i < created; ++i) {
        glDeleteFramebuffers(1, &fbo[i]);
        vitaFramebufferDeleted(fbo[i]);
        glDeleteTextures(1, &tex[i]);
        vitaTextureDeleted(tex[i]);
    }

    const float each = releases ? ms / releases : 1e9f;
    char buf[200];
    snprintf(buf, sizeof(buf), "probe: layout %02x method %d %dx%d: %.2f ms each (%.2f reading), %u releases, %d of %d pixels wrong, error %04x%s",
             LAYOUTS[step], (int)method, w, h, each, releases ? read / releases : 0, releases, wrong, COUNT * 6, error,
             refused ? ", REFUSED" : "");
    vitaBootLog(buf);
    correct = correct && !wrong && !error && !refused && releases;
    return each;
}

void vitaProbeRun() {
    if (step < 0)
        return;

    /* A letter, a line of text, a dialogue, a full screen */
    static const int SIZES[][2] = {{32, 32}, {128, 64}, {480, 96}, {512, 384}};
    for (int m = VITA_RELEASE_UPLOAD; m <= VITA_RELEASE_RECREATE; ++m) {
        bool correct = true;
        float total = 0;
        for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); ++i) {
            total += measure((VitaReleaseMethod)m, SIZES[i][0], SIZES[i][1], correct);
            vitaProgressScripts(step * 2 + m + 1, STEP_COUNT * 2);
        }
        if (correct && total < bestTime) {
            bestStep = step;
            bestMethod = m;
            bestTime = total;
        }
        saveState();
    }

    vitaBootLog("probe: starting again");
    const int r = sceAppMgrLoadExec("app0:eboot.bin", NULL, NULL);
    char buf[64];
    snprintf(buf, sizeof(buf), "probe: LoadExec failed 0x%08x", (unsigned)r);
    vitaBootLog(buf);
    sceKernelExitProcess(0);
}

#endif /* __vita__ */
