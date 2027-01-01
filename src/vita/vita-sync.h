/*
** vita-sync.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
**
** The console gives a program only a few dozen sync objects for the GPU. The
** driver makes one for each texture and each buffer with data, and three for a
** render target, so a few sprites are enough to use them up. Then no render
** target can be made, which the driver reports as out of memory.
**
** Only the one of a render target matters (the rest of the driver copes with
** textures that have none, if its uploads in the background are off). These
** hooks give out nothing else, and wait for the uploads by the GPU.
*/

#ifndef VITA_SYNC_H
#define VITA_SYNC_H

/* Before the GL context is made */
void vitaSyncInstall();

/* After it is made, as that loads libGLESv2. What the driver made until then
 * keeps its objects. */
void vitaSyncInstallGles();

/* Call for every texture that gets an image. With rows forced (the layout in
 * vita-probe.cpp) the driver rounds those of a power of two texture up to 8
 * pixels, but takes memory for its width only, and the GPU then writes over
 * the driver's heap. These get the memory they need. */
void vitaSyncTexture(int width, int height);

/* Logs how many objects there are. */
void vitaSyncLog(const char *when);

#endif // VITA_SYNC_H
