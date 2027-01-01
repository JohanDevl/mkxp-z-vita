/*
** vita-targets.h
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifndef MKXPZ_VITA_TARGETS_H
#define MKXPZ_VITA_TARGETS_H

#ifdef __vita__

/* The console allows 8 render targets, the screen's included (measured with
 * PVR_PSP2 3.9, whatever the driver's hints). The driver makes one for every
 * texture that is drawn to and keeps it as long as the texture, and mkxp draws
 * to a hundred of them. So the oldest target is taken away from its texture,
 * which keeps its contents, whenever there would be too many.
 *
 * gl-util.h reports what happens to textures and framebuffers. */

enum VitaReleaseMethod {
    /* Read the texture and give it a new image, which drops the target. */
    VITA_RELEASE_UPLOAD = 0,
    /* Read it, delete it with its framebuffer, and make both again under the
     * same names. */
    VITA_RELEASE_RECREATE = 1
};
extern VitaReleaseMethod vitaReleaseMethod;

void vitaTextureBound(unsigned int tex);
/* New contents for the bound texture: no target any more */
void vitaTextureImage(int width, int height);
void vitaTextureDeleted(unsigned int tex);

void vitaFramebufferAttached(unsigned int fbo, unsigned int tex);
void vitaFramebufferDeleted(unsigned int fbo);
/* Call before fbo is bound, respectively before the first draw into it */
void vitaFramebufferUsed(unsigned int fbo);

/* How many targets were taken away since the start, and the time it took to
 * read the textures */
unsigned int vitaTargetsReleased();
unsigned int vitaTargetsLive();

/* Call after uploading this much to textures. Waits when it was a lot. */
void vitaUploaded(unsigned int bytes);

/* How many textures may have one at once, at most */
void vitaTargetsLimit(unsigned int count);

float vitaTargetsReadMs();

#endif /* __vita__ */

#endif /* MKXPZ_VITA_TARGETS_H */
