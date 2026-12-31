/*
** vita-progress.cpp
**
** A start takes a while on the console, and a black screen looks like a
** crash. Only clears are used: nothing else is ready this early.
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-progress.h"

#include <SDL_timer.h>
#include <SDL_video.h>

#include "gl-fun.h"

static const int SCREEN_W = 960, SCREEN_H = 544;
static const int BAR_W = 480, BAR_H = 12;

static void box(int x, int y, int w, int h, float r, float g, float b) {
    gl.Scissor(x, y, w, h);
    gl.ClearColor(r, g, b, 1);
    gl.Clear(GL_COLOR_BUFFER_BIT);
}

static void draw(float done) {
    static Uint32 last = 0;
    const Uint32 now = SDL_GetTicks();
    SDL_Window *win = SDL_GL_GetCurrentWindow();
    if (!win || (last && now - last < 200))
        return;
    last = now;

    GLint fbo = 0, scissor[4] = {0, 0, SCREEN_W, SCREEN_H}, scissorOn = 0;
    gl.GetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    gl.GetIntegerv(GL_SCISSOR_BOX, scissor);
    gl.GetIntegerv(GL_SCISSOR_TEST, &scissorOn);

    const int x = (SCREEN_W - BAR_W) / 2, y = (SCREEN_H - BAR_H) / 2;
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl.Enable(GL_SCISSOR_TEST);
    box(0, 0, SCREEN_W, SCREEN_H, 0, 0, 0);
    box(x - 2, y - 2, BAR_W + 4, BAR_H + 4, 0.35f, 0.35f, 0.40f);
    box(x, y, BAR_W, BAR_H, 0.10f, 0.10f, 0.13f);
    box(x, y, (int)(BAR_W * done), BAR_H, 0.85f, 0.85f, 0.90f);
    SDL_GL_SwapWindow(win);

    /* Black is what GLState believes is set at this point. */
    gl.ClearColor(0, 0, 0, 1);
    gl.Scissor(scissor[0], scissor[1], scissor[2], scissor[3]);
    if (!scissorOn)
        gl.Disable(GL_SCISSOR_TEST);
    gl.BindFramebuffer(GL_FRAMEBUFFER, fbo);
}

/* Nobody knows the number of files beforehand: come closer and closer to 40%. */
void vitaProgressStep() {
    static int files = 0;
    ++files;
    if (files % 32 == 0)
        draw(0.4f * files / (files + 6000));
}

void vitaProgressScripts(int done, int total) {
    draw(0.4f + 0.6f * done / (total > 0 ? total : 1));
}

#endif /* __vita__ */
