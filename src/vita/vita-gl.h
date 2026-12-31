/*
** vita-gl.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifndef MKXPZ_VITA_GL_H
#define MKXPZ_VITA_GL_H

#ifdef __vita__

/* Whether the bound framebuffer can be drawn to. The first call makes the
 * driver create its render target. When that fails, the framebuffer must not
 * be used again: the driver (PVR_PSP2 3.9) keeps a pointer to the freed target
 * and crashes a few calls later. */
bool vitaFramebufferReady();

#endif /* __vita__ */

#endif /* MKXPZ_VITA_GL_H */
