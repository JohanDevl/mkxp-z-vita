/*
** vita-targets.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-targets.h"
#include "vita-mem.h"
#include "vita-cost.h"
#include "vita-sync.h"

#include <GLES2/gl2.h>
#include <SDL_timer.h>
#include <psp2/kernel/threadmgr.h>

#include <stddef.h>
#include <stdio.h>

#include <unordered_map>
#include <vector>

/* Goes down when the driver refuses one before that. */
static size_t maxLive = 20;

VitaReleaseMethod vitaReleaseMethod = VITA_RELEASE_UPLOAD;

extern void vitaBootLog(const char *msg);

struct Texture {
    int width, height;
    GLuint fbo; /* attached to, 0 when none */
};
static std::unordered_map<GLuint, Texture> textures;
static std::unordered_map<GLuint, GLuint> attached; /* framebuffer -> texture */
static std::vector<GLuint> live;                     /* textures, oldest first */
static GLuint bound = 0;
static unsigned int released = 0;
static float readMs = 0;

static void forget(GLuint tex) {
    for (size_t i = 0; i < live.size(); ++i)
        if (live[i] == tex) {
            live.erase(live.begin() + i);
            return;
        }
}

void vitaTextureBound(unsigned int tex) { bound = tex; }

void vitaTextureImage(int width, int height) {
    Texture &t = textures[bound];
    t.width = width;
    t.height = height;
    forget(bound);
    vitaSyncTexture(width, height);
}

void vitaTextureDeleted(unsigned int tex) {
    const auto it = textures.find(tex);
    if (it != textures.end()) {
        if (it->second.fbo)
            attached.erase(it->second.fbo);
        textures.erase(it);
    }
    forget(tex);
    if (bound == tex)
        bound = 0;
}

void vitaFramebufferAttached(unsigned int fbo, unsigned int tex) {
    attached[fbo] = tex;
    textures[tex].fbo = fbo;
}

void vitaFramebufferDeleted(unsigned int fbo) {
    const auto it = attached.find(fbo);
    if (it == attached.end())
        return;
    const auto t = textures.find(it->second);
    if (t != textures.end() && t->second.fbo == fbo)
        t->second.fbo = 0;
    attached.erase(it);
}

/* The driver copies what is uploaded, and a thread of its own frees the copies
 * (the delay is in vita-gl.cpp). Many big pictures at once would fill the
 * memory before that, and the driver crashes when it gets none. */
void vitaUploaded(unsigned int bytes) {
    static unsigned int waiting = 0;
    static Uint32 last = 0;
    const Uint32 now = SDL_GetTicks();
    if (now - last > 50)
        waiting = 0;
    last = now;
    waiting += bytes;
    if (waiting > 8 * 1024 * 1024) {
        glFlush();
        sceKernelDelayThread(20 * 1000);
        waiting = 0;
    }
}

static void release(GLuint tex, const Texture &t) {
    VitaCost cost(VitaCost::TARGET);
    static std::vector<unsigned char> pixels;
    pixels.resize((size_t)t.width * t.height * 4);

    const Uint64 start = SDL_GetPerformanceCounter();
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glReadPixels(0, 0, t.width, t.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    readMs += (SDL_GetPerformanceCounter() - start) * 1000.f / SDL_GetPerformanceFrequency();

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (vitaReleaseMethod == VITA_RELEASE_RECREATE) {
        /* The framebuffer first, it holds on to the texture. */
        glDeleteFramebuffers(1, &t.fbo);
        glDeleteTextures(1, &tex);
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    if (vitaReleaseMethod == VITA_RELEASE_RECREATE) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.width, t.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    vitaUploaded((size_t)t.width * t.height * 4);
    if (vitaReleaseMethod == VITA_RELEASE_RECREATE) {
        glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    if (pixels.size() > 1024 * 1024)
        std::vector<unsigned char>().swap(pixels);
}

/* Takes its target away from a texture that was not used for some time. The
 * contents have to be read and uploaded again, which takes 8 ms for a letter
 * and 160 for a sheet of 256x4096, so of the older half it is the smallest. */
static void releaseOne() {
    size_t choice = 0, least = (size_t)-1;
    for (size_t i = 0; i < (live.size() + 1) / 2; ++i) {
        const auto t = textures.find(live[i]);
        const size_t area = t == textures.end() ? 0 : (size_t)t->second.width * t->second.height;
        if (area < least) {
            least = area;
            choice = i;
        }
    }
    const GLuint tex = live[choice];
    live.erase(live.begin() + choice);
    const auto t = textures.find(tex);
    if (t == textures.end() || !t->second.fbo)
        return;
    release(tex, t->second);
    glBindTexture(GL_TEXTURE_2D, bound);
    ++released;
}

/* Has the driver make the target now, as it says nothing when it cannot do it
 * in the middle of a drawing. Releases others until it can. */
static bool makeTarget(GLuint fbo, GLuint tex) {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    while (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_UNSUPPORTED) {
        const GLenum error = glGetError();
        char buf[160];
        snprintf(buf, sizeof(buf), "targets: refused with %u in use (limit %u), %u released, %u textures, error %04x",
                 (unsigned)live.size(), (unsigned)maxLive, released, (unsigned)textures.size(), (unsigned)error);
        vitaBootLog(buf);
        vitaLogMemory("targets: refused");
        vitaSyncLog("targets: refused");

        /* The driver crashes when a refused framebuffer is bound again. */
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        const bool more = !live.empty();
        if (more) {
            maxLive = live.size();
            releaseOne();
            glFinish();
        }
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        if (!more)
            return false;
    }
    return true;
}

void vitaFramebufferUsed(unsigned int fbo) {
    if (!fbo)
        return;
    const auto a = attached.find(fbo);
    if (a == attached.end())
        return;
    const GLuint tex = a->second;
    if (!live.empty() && live.back() == tex)
        return;

    const size_t before = live.size();
    forget(tex);
    if (live.size() == before) {
        while (live.size() >= maxLive)
            releaseOne();
        if (!makeTarget(fbo, tex))
            return;
    }
    live.push_back(tex);
}

void vitaTargetsLimit(unsigned int count) { maxLive = count; }
unsigned int vitaTargetsLive() { return live.size(); }
unsigned int vitaTargetsReleased() { return released; }
float vitaTargetsReadMs() { return readMs; }

#endif /* __vita__ */
