/*
** vita-targets.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-targets.h"

#include <GLES2/gl2.h>

#include <stddef.h>

#include <unordered_map>
#include <vector>

/* 8, less the screen and the helper of VITA_RELEASE_PIXEL */
static const size_t MAX_LIVE = 6;

VitaReleaseMethod vitaReleaseMethod = VITA_RELEASE_PIXEL;

struct Texture {
    int width, height;
    GLuint fbo; /* attached to, 0 when none */
};
static std::unordered_map<GLuint, Texture> textures;
static std::unordered_map<GLuint, GLuint> attached; /* framebuffer -> texture */
static std::vector<GLuint> live;                     /* textures, oldest first */
static GLuint bound = 0;
static unsigned int released = 0;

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

static void releasePixel(GLuint tex, GLuint fbo) {
    static GLuint helperTex = 0, helperFbo = 0;
    if (!helperTex) {
        static const unsigned char pixels[8 * 8 * 4] = {0};
        glGenTextures(1, &helperTex);
        glBindTexture(GL_TEXTURE_2D, helperTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glGenFramebuffers(1, &helperFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, helperFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, helperTex, 0);
    }
    /* The pixel goes out and back in, so the contents do not change. */
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glBindTexture(GL_TEXTURE_2D, helperTex);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 1, 1);
    glBindFramebuffer(GL_FRAMEBUFFER, helperFbo);
    glBindTexture(GL_TEXTURE_2D, tex);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 1, 1);
}

static void releaseUpload(GLuint tex, const Texture &t) {
    static std::vector<unsigned char> pixels;
    pixels.resize((size_t)t.width * t.height * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glReadPixels(0, 0, t.width, t.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.width, t.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (pixels.size() > 1024 * 1024)
        std::vector<unsigned char>().swap(pixels);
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

    forget(tex);
    while (live.size() >= MAX_LIVE) {
        const GLuint oldest = live.front();
        live.erase(live.begin());
        const auto t = textures.find(oldest);
        if (t == textures.end() || !t->second.fbo)
            continue;
        if (vitaReleaseMethod == VITA_RELEASE_PIXEL)
            releasePixel(oldest, t->second.fbo);
        else
            releaseUpload(oldest, t->second);
        glBindTexture(GL_TEXTURE_2D, bound);
        ++released;
    }
    live.push_back(tex);
}

unsigned int vitaTargetsReleased() { return released; }

#endif /* __vita__ */
