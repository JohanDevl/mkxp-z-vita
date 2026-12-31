/*
** vita-gl.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-gl.h"

#include <GLES2/gl2.h>
#include <gpu_es4/psp2_pvr_hint.h>

#include <stdio.h>

extern void vitaBootLog(const char *msg);

/* The driver keeps its shader code, command buffers and more than 50 KiB per
 * render target in one block of a fixed size. The default of 4 MiB has room
 * for two targets after the start; mkxp has one per bitmap that is drawn to,
 * and an Essentials game easily 80 of them. This is enough for about 230. */
static const unsigned int DRIVER_MEMORY = 16 * 1024 * 1024;

/* SDL fills the hints in and hands them over just before it starts EGL. */
extern "C" unsigned int __real_PVRSRVCreateVirtualAppHint(PVRSRV_PSP2_APPHINT *hint);
extern "C" unsigned int __wrap_PVRSRVCreateVirtualAppHint(PVRSRV_PSP2_APPHINT *hint) {
    char buf[96];
    snprintf(buf, sizeof(buf), "driver memory: %u -> %u KiB", hint->ui32DriverMemorySize / 1024, DRIVER_MEMORY / 1024);
    vitaBootLog(buf);

    hint->ui32DriverMemorySize = DRIVER_MEMORY;
    return __real_PVRSRVCreateVirtualAppHint(hint);
}

bool vitaFramebufferReady() {
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

#endif /* __vita__ */
