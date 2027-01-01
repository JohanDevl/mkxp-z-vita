/*
** vita-gl.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-gl.h"
#include "vita-probe.h"
#include "vita-targets.h"

#include <GLES2/gl2.h>
#include <gpu_es4/psp2_pvr_hint.h>

#include <stdio.h>

extern void vitaBootLog(const char *msg);

/* SDL fills the hints in and hands them over just before it starts EGL. */
extern "C" unsigned int __real_PVRSRVCreateVirtualAppHint(PVRSRV_PSP2_APPHINT *hint);
extern "C" unsigned int __wrap_PVRSRVCreateVirtualAppHint(PVRSRV_PSP2_APPHINT *hint) {
    char buf[160];
    hint->ui32DriverMemorySize = vitaGpuHints.driver * 1024;
    hint->ui32PDSFragBufferSize = vitaGpuHints.pdsFragment * 1024;
    hint->ui32ParamBufferSize = vitaGpuHints.parameters * 1024;
    hint->ui32OverloadTexLayout = vitaGpuHints.layout;
    /* The one thing that needs the sync object of a texture (vita-sync.h) */
    hint->bDisableAsyncTextureOp = 1;
    /* How long the copies of uploaded textures stay, in microseconds: one
     * second by default, long enough to use up the memory. Uploads are
     * waited for, so they are not needed for long. */
    hint->ui32SwTexOpCleanupDelay = 8000;
    hint->bDisableHWTQTextureUpload = !vitaGpuHints.gpuUpload;
    snprintf(buf, sizeof(buf), "gpu: driver %u KiB, fragment %u KiB, parameters %u KiB, layout %02x, release method %d, uploads by the %s",
             vitaGpuHints.driver, vitaGpuHints.pdsFragment, vitaGpuHints.parameters, vitaGpuHints.layout, (int)vitaReleaseMethod,
             vitaGpuHints.gpuUpload ? "GPU" : "CPU");
    vitaBootLog(buf);
    return __real_PVRSRVCreateVirtualAppHint(hint);
}

bool vitaFramebufferReady() {
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

#endif /* __vita__ */
