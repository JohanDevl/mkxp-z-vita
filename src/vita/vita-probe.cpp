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

#include <vector>

#include "vita-progress.h"
#include "vita-sync.h"
#include "vita-targets.h"

#define ROOT "ux0:data/RPGPlayer/"
#define PROBE ROOT "config/gpu-probe.txt"
#define CHOICE ROOT "config/gpu.txt"

extern void vitaBootLog(const char *msg);

VitaGpuHints vitaGpuHints = {4 * 1024, 50, 16 * 1024, 0x11, 1};

/* OverloadTexLayout: the low 4 bits are for power of two sizes, the next 4 for
 * the others; 0 is the driver's choice, 1 plain rows */
/* Always 1 for the power of two sizes: with the driver's own layout the GPU
 * hangs when it draws into a texture of 2x128, and gets one of 1x32 wrong.
 * vitaSyncTexture makes up for what the driver gets wrong with rows. */
static const struct { unsigned int layout; int gpuUpload; } STEPS[] = {{0x11, 1}, {0x11, 0}};
static const int STEP_COUNT = sizeof(STEPS) / sizeof(STEPS[0]);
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
    const bool ok = fscanf(f, "%u %u %u %x %d %d", &h.driver, &h.pdsFragment, &h.parameters, &h.layout, &method, &h.gpuUpload) == 6 &&
                    (h.layout & 15) == 1; /* see STEPS */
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
        /* Nothing right: the slowest and simplest */
        if (bestStep < 0 || bestStep >= STEP_COUNT)
            bestStep = 1;
        vitaGpuHints.layout = STEPS[bestStep].layout;
        vitaGpuHints.gpuUpload = STEPS[bestStep].gpuUpload;
        if ((f = fopen(CHOICE, "w"))) {
            fprintf(f, "%u %u %u %x %d %d\n", vitaGpuHints.driver, vitaGpuHints.pdsFragment, vitaGpuHints.parameters,
                    vitaGpuHints.layout, bestMethod, vitaGpuHints.gpuUpload);
            fclose(f);
        }
        remove(PROBE);
        readChoice();
        return false;
    }

    step = next++;
    vitaGpuHints.layout = STEPS[step].layout;
    vitaGpuHints.gpuUpload = STEPS[step].gpuUpload;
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
             STEPS[step].layout, (int)method, w, h, each, releases ? read / releases : 0, releases, wrong, COUNT * 6, error,
             refused ? ", REFUSED" : "");
    vitaBootLog(buf);
    correct = correct && !wrong && !error && !refused && releases;
    return each;
}

/* How many render targets there can be at once */
static void countTargets() {
    static const int MOST = 20;
    GLuint tex[MOST], fbo[MOST];
    vitaTargetsLimit(MOST);
    int made = 0;
    for (bool ok = true; ok && made < MOST; ++made) {
        glGenTextures(1, &tex[made]);
        glBindTexture(GL_TEXTURE_2D, tex[made]);
        vitaTextureBound(tex[made]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        vitaTextureImage(64, 64);
        glGenFramebuffers(1, &fbo[made]);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[made]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[made], 0);
        vitaFramebufferAttached(fbo[made], tex[made]);
        const unsigned int before = vitaTargetsReleased();
        ok = useFramebuffer(fbo[made]) && vitaTargetsReleased() == before;
    }
    char buf[96];
    snprintf(buf, sizeof(buf), "probe: %u targets at once", vitaTargetsLive());
    vitaBootLog(buf);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    for (int i = 0; i < made; ++i) {
        glDeleteFramebuffers(1, &fbo[i]);
        vitaFramebufferDeleted(fbo[i]);
        glDeleteTextures(1, &tex[i]);
        vitaTextureDeleted(tex[i]);
    }
}

static GLuint compile(GLenum type, const char *source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, 0);
    glCompileShader(shader);
    return shader;
}

/* Draws a texture over everything */
static GLuint useProgram() {
    const GLuint program = glCreateProgram();
    glAttachShader(program, compile(GL_VERTEX_SHADER,
        "attribute vec2 p; varying vec2 t; void main() { t = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }"));
    glAttachShader(program, compile(GL_FRAGMENT_SHADER,
        "precision mediump float; uniform sampler2D s; varying vec2 t; void main() { gl_FragColor = texture2D(s, t); }"));
    glBindAttribLocation(program, 0, "p");
    glLinkProgram(program);
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "s"), 0);
    static const float CORNERS[] = {-1, -1, 1, -1, -1, 1, 1, 1};
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, CORNERS);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glActiveTexture(GL_TEXTURE0);
    return program;
}

/* Uploads a texture and draws it right away, over and over: textures have no
 * sync object, so nothing but the order of the work keeps this right. Returns
 * ms per upload and drawing. */
static float measureUploads(int w, int h, bool &correct) {
    while (glGetError() != GL_NO_ERROR) {}
    const GLuint program = useProgram();

    /* [0] is uploaded, [1] is drawn into */
    GLuint tex[2], fbo;
    glGenTextures(2, tex);
    for (GLuint t : tex) {
        glBindTexture(GL_TEXTURE_2D, t);
        vitaTextureBound(t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        vitaTextureImage(w, h);
    }
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[1], 0);
    vitaFramebufferAttached(fbo, tex[1]);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    vitaTextureBound(tex[0]);

    static const int TIMES = 24;
    std::vector<unsigned char> pixels((size_t)w * h * 4);
    int wrong = 0;
    float ms = 0;
    const bool refused = !useFramebuffer(fbo);
    for (int i = 0; i < TIMES && !refused; ++i) {
        for (size_t at = 0; at < pixels.size(); at += 4)
            colour((at / 4 < pixels.size() / 8 ? i : i + 3) & 7, &pixels[at]);
        const Uint64 start = SDL_GetPerformanceCounter();
        glViewport(0, 0, w, h);
        if (i % 2)
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        else
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glFinish();
        ms += (SDL_GetPerformanceCounter() - start) * 1000.f / SDL_GetPerformanceFrequency();
        wrong += !same(0, 0, i) + !same(w - 1, 1, i) + !same(0, h - 1, i + 3) + !same(w - 1, h - 1, i + 3);
    }
    const unsigned int error = glGetError();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    vitaFramebufferDeleted(fbo);
    glDeleteTextures(2, tex);
    vitaTextureDeleted(tex[0]);
    vitaTextureDeleted(tex[1]);
    glDeleteProgram(program);

    char buf[160];
    snprintf(buf, sizeof(buf), "probe: upload and draw %dx%d by the %s: %.2f ms each, %d of %d pixels wrong, error %04x%s", w, h,
             STEPS[step].gpuUpload ? "GPU" : "CPU", ms / TIMES, wrong, TIMES * 4, error, refused ? ", REFUSED" : "");
    vitaBootLog(buf);
    correct = correct && !wrong && !error && !refused;
    return ms / TIMES;
}

static GLuint makeTexture(int w, int h, const unsigned char *pixels) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    vitaTextureBound(t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    vitaTextureImage(w, h);
    return t;
}

static GLuint makeFramebuffer(GLuint t) {
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    vitaFramebufferAttached(fbo, t);
    return fbo;
}

static const int SMALL[][2] = {{1, 1}, {1, 32}, {32, 1}, {2, 2}, {4, 4}, {4, 32}, {4, 64}, {2, 128}, {16, 16}, {7, 5},
                               {100, 20}, {128, 64}, {300, 40}};
static const int SMALL_COUNT = sizeof(SMALL) / sizeof(SMALL[0]);

/* Draws into each of the sizes above. The size is logged first, as the GPU
 * hangs for good when it does not like one. */
static void drawInto(bool &correct) {
    for (int i = 0; i < SMALL_COUNT; ++i) {
        const int w = SMALL[i][0], h = SMALL[i][1];
        char buf[96];
        snprintf(buf, sizeof(buf), "probe: drawing into %dx%d", w, h);
        vitaBootLog(buf);
        while (glGetError() != GL_NO_ERROR) {}
        int wrong = 0;
        bool refused = false;
        for (int n = 0; n < 8 && !refused; ++n) {
            const GLuint t = makeTexture(w, h, 0);
            const GLuint fbo = makeFramebuffer(t);
            refused = !useFramebuffer(fbo);
            if (!refused) {
                /* All of it, then the last row */
                box(0, 0, w, h, n);
                box(0, h - 1, w, 1, n + 1);
                glDisable(GL_SCISSOR_TEST);
                wrong += h > 1 && !same(0, 0, n);
                wrong += h > 2 && !same(w - 1, h - 2, n);
                wrong += !same(w - 1, h - 1, n + 1);
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &fbo);
            vitaFramebufferDeleted(fbo);
            glDeleteTextures(1, &t);
            vitaTextureDeleted(t);
        }
        const unsigned int error = glGetError();
        if (wrong || error || refused) {
            snprintf(buf, sizeof(buf), "probe: %dx%d: %d pixels wrong, error %04x%s", w, h, wrong, error, refused ? ", REFUSED" : "");
            vitaBootLog(buf);
            correct = false;
        }
    }
}

/* Makes, draws, draws into and deletes small textures the way a game does, in
 * between others that stay. Memory written where it should not be shows as a
 * wrong colour in those, or stops the program in the driver's heap. */
static void churn(bool &correct) {
    while (glGetError() != GL_NO_ERROR) {}
    static const int KEPT = 26, TIMES = 1200;
    const GLuint program = useProgram();
    std::vector<unsigned char> pixels(300 * 40 * 4);
    const auto fill = [&](int i) {
        for (size_t at = 0; at < pixels.size(); at += 4)
            colour(i & 7, &pixels[at]);
    };

    const GLuint screen = makeTexture(64, 64, 0);
    const GLuint screenFbo = makeFramebuffer(screen);
    bool refused = false;
    const auto draw = [&](GLuint t) {
        refused = refused || !useFramebuffer(screenFbo);
        if (refused)
            return;
        glBindTexture(GL_TEXTURE_2D, t);
        vitaTextureBound(t);
        glViewport(0, 0, 64, 64);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    };

    GLuint kept[KEPT];
    for (int i = 0; i < KEPT; ++i) {
        fill(i);
        kept[i] = makeTexture(SMALL[i % SMALL_COUNT][0], SMALL[i % SMALL_COUNT][1], pixels.data());
        draw(kept[i]);
    }

    int wrong = 0, looked = 0;
    unsigned int random = 12345;
    const Uint64 start = SDL_GetPerformanceCounter();
    for (int n = 0; n < TIMES && !refused; ++n) {
        random = random * 1103515245 + 12345;
        const int *size = SMALL[(random >> 16) % SMALL_COUNT];
        fill(n);
        const GLuint t = makeTexture(size[0], size[1], pixels.data());
        if (n % 3 == 0) {
            const GLuint fbo = makeFramebuffer(t);
            refused = !useFramebuffer(fbo);
            if (!refused) {
                box(0, 0, size[0], size[1], n + 1);
                glDisable(GL_SCISSOR_TEST);
                draw(t);
            }
            if (n % 60 == 0 && !refused) {
                wrong += !same(10, 50, n + 1);
                ++looked;
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &fbo);
            vitaFramebufferDeleted(fbo);
        } else {
            draw(t);
            if (n % 50 == 1 && !refused) {
                wrong += !same(50, 10, n);
                ++looked;
            }
        }
        glDeleteTextures(1, &t);
        vitaTextureDeleted(t);
    }
    const float ms = (SDL_GetPerformanceCounter() - start) * 1000.f / SDL_GetPerformanceFrequency();

    for (int i = 0; i < KEPT && !refused; ++i) {
        draw(kept[i]);
        wrong += !same(3, 3, i) + !same(60, 60, i);
        looked += 2;
    }
    const unsigned int error = glGetError();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &screenFbo);
    vitaFramebufferDeleted(screenFbo);
    glDeleteTextures(1, &screen);
    vitaTextureDeleted(screen);
    for (const GLuint t : kept) {
        glDeleteTextures(1, &t);
        vitaTextureDeleted(t);
    }
    glDeleteProgram(program);

    char buf[160];
    snprintf(buf, sizeof(buf), "probe: %d small textures: %.2f ms each, %d of %d pixels wrong, error %04x%s", TIMES, ms / TIMES,
             wrong, looked, error, refused ? ", REFUSED" : "");
    vitaBootLog(buf);
    correct = correct && !wrong && !error && !refused;
}

void vitaProbeRun() {
    if (step < 0)
        return;

    countTargets();
    /* Fewer than there are textures in measure() */
    vitaTargetsLimit(4);
    bool uploadsCorrect = true;
    float uploads = measureUploads(32, 32, uploadsCorrect);
    measureUploads(1, 32, uploadsCorrect);
    measureUploads(4, 4, uploadsCorrect);
    uploads += measureUploads(256, 256, uploadsCorrect);
    uploads += measureUploads(512, 384, uploadsCorrect);
    drawInto(uploadsCorrect);
    vitaBootLog("probe: many small textures");
    churn(uploadsCorrect);
    vitaSyncLog("after them");

    /* A letter, a line of text, a dialogue, a full screen */
    static const int SIZES[][2] = {{32, 32}, {128, 64}, {480, 96}, {512, 384}};
    for (int m = VITA_RELEASE_UPLOAD; m <= VITA_RELEASE_RECREATE; ++m) {
        bool correct = uploadsCorrect;
        float total = uploads;
        for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); ++i) {
            vitaTargetsLimit(4);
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
