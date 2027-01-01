/*
** vita-sync.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
*/

#ifdef __vita__

#include "vita-sync.h"

#include <psp2/kernel/modulemgr.h>
#include <taihen.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <unordered_map>

extern void vitaBootLog(const char *msg);

static const unsigned int NID_ALLOC = 0x94286660;     /* PVRSRVAllocSyncInfo */
static const unsigned int NID_FREE = 0xB26DF3D2;      /* PVRSRVFreeSyncInfo */
static const unsigned int NID_ADD_TARGET = 0x0162A405; /* SGXAddRenderTarget */
static const unsigned int NID_QUEUE = 0x1B013EF8;      /* SGXQueueTransfer */
static const unsigned int NID_WAIT = 0x7E965369;       /* SGXWaitTransfer */
static const unsigned int NID_MEMALIGN = 0x3C847D57;   /* sceClibMspaceMemalign */

/* The objects of render targets. They are kept when a target is gone, as
 * textures could take them when the hooks of libGLESv2 are missing. */
static const int RESERVE = 18;
static struct { void *sync; bool used; } pool[40];
static int poolSize = 0;

static tai_hook_ref_t addTargetRef, allocEglRef, freeEglRef, allocGlesRef, freeGlesRef, queueRef, waitRef, memalignRef;
static bool targetAdded = false; /* the next object is for a render target */
static bool glesHooked = false;
static int spared = 0, refused = 0, padded = 0;
static uintptr_t glesStart = 0, glesEnd = 0;

/* TAI_CONTINUE, which is for C only */
template<typename R, typename... Args> static R original(tai_hook_ref_t ref, Args... args) {
    const _tai_hook_user *cur = reinterpret_cast<_tai_hook_user *>(ref);
    const _tai_hook_user *next = reinterpret_cast<_tai_hook_user *>(cur->next);
    return reinterpret_cast<R (*)(Args...)>(next ? next->func : cur->old)(args...);
}

void vitaSyncLog(const char *when) {
    int used = 0;
    for (int i = 0; i < poolSize; ++i)
        used += pool[i].used;
    char buf[160];
    snprintf(buf, sizeof(buf), "sync: %s: %d for render targets (%d in use), %d not made, %d refused, %d narrow textures", when,
             poolSize, used, spared, refused, padded);
    vitaBootLog(buf);
}

static void logRefusal(const char *call, int code) {
    if (++refused > 10)
        return;
    char buf[96];
    snprintf(buf, sizeof(buf), "sync: %s refused: %d", call, code);
    vitaBootLog(buf);
    vitaSyncLog(call);
}

static int addTarget(void *dev, void *info, void **target) {
    const int code = original<int>(addTargetRef, dev, info, target);
    if (code)
        logRefusal("SGXAddRenderTarget", code);
    targetAdded = !code;
    return code;
}

static int grow(void *dev) {
    void *sync = nullptr;
    const int code = original<int>(allocEglRef, dev, &sync);
    if (!code) {
        pool[poolSize].sync = sync;
        pool[poolSize].used = false;
        ++poolSize;
    }
    return code;
}

static int allocEgl(void *dev, void **sync) {
    if (!targetAdded) {
        ++spared;
        *sync = nullptr;
        return 0;
    }
    targetAdded = false;

    if (!glesHooked)
        while (poolSize < RESERVE && !grow(dev)) {}
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < poolSize; ++i)
            if (!pool[i].used) {
                pool[i].used = true;
                *sync = pool[i].sync;
                return 0;
            }
        if (poolSize == sizeof(pool) / sizeof(pool[0]))
            break;
        const int code = grow(dev);
        if (code) {
            logRefusal("PVRSRVAllocSyncInfo", code);
            return code;
        }
    }
    return original<int>(allocEglRef, dev, sync);
}

static int freeEgl(void *dev, void *sync) {
    if (!sync)
        return 0;
    for (int i = 0; i < poolSize; ++i)
        if (pool[i].sync == sync) {
            pool[i].used = false;
            return 0;
        }
    return original<int>(freeEglRef, dev, sync);
}

/* These also work on the function itself, for all the modules: the callers
 * other than libGLESv2 get what they asked for. */
static bool fromOthers(void *caller) {
    const uintptr_t at = (uintptr_t)caller;
    return glesStart && (at < glesStart || at >= glesEnd);
}

static int allocGles(void *dev, void **sync) {
    if (fromOthers(__builtin_return_address(0)))
        return original<int>(allocGlesRef, dev, sync);
    ++spared;
    *sync = nullptr;
    return 0;
}

static int freeGles(void *dev, void *sync) {
    return sync ? original<int>(freeGlesRef, dev, sync) : 0;
}

/* Uploads by the GPU. Without its sync object nothing tells when one is done,
 * and the driver could free the memory it still writes to, where its heap
 * then puts its own data. */
static int waitTransfer(void *dev, void *context) { return original<int>(waitRef, dev, context); }

static int queueTransfer(void *dev, void *context, void *transfer) {
    const int code = original<int>(queueRef, dev, context, transfer);
    if (!code) {
        int wait = 1;
        for (int i = 0; i < 10 && wait; ++i)
            wait = original<int>(waitRef, dev, context);
        if (wait)
            logRefusal("SGXWaitTransfer", wait);
    }
    return code;
}

/* Sizes in bytes the driver asks for narrow textures, and those it needs */
static std::unordered_map<unsigned int, unsigned int> narrow;

void vitaSyncTexture(int width, int height) {
    if (width >= 8 || width <= 0 || height <= 0 || (width & (width - 1)) || (height & (height - 1)))
        return;
    unsigned int &need = narrow[width * height * 4];
    if (need < 8u * height * 4)
        need = 8u * height * 4;
}

static void *memalignGles(void *space, unsigned int align, unsigned int size) {
    const auto it = narrow.find(size);
    if (it != narrow.end()) {
        ++padded;
        size = it->second;
    }
    return original<void *>(memalignRef, space, align, size);
}

/* Where a loaded module calls an imported function, for when taiHEN does not
 * find it by name */
struct Module {
    SceUID id;
    uintptr_t start, size;
};

static bool findModule(const char *name, Module &m) {
    SceUID ids[128];
    SceSize count = 128;
    if (sceKernelGetModuleList(0xFF, ids, &count) < 0)
        return false;
    for (SceSize i = 0; i < count; ++i) {
        SceKernelModuleInfo info;
        memset(&info, 0, sizeof(info));
        info.size = sizeof(info);
        if (sceKernelGetModuleInfo(ids[i], &info) < 0 || strncmp(info.module_name, name, sizeof(info.module_name)))
            continue;
        m.id = ids[i];
        m.start = (uintptr_t)info.segments[0].vaddr;
        m.size = info.segments[0].memsz;
        return true;
    }
    return false;
}

static uint32_t word(uintptr_t at) { return *(const uint32_t *)at; }

static uintptr_t findStub(const Module &m, const char *name, uint32_t nid) {
    const uintptr_t end = m.start + m.size;
    const size_t length = strlen(name) + 1;
    /* SceModuleInfo: attributes 0, version 1.1, then the name */
    for (uintptr_t at = m.start; at + 92 < end; at += 4) {
        if (word(at) != 0x01010000 || memcmp((const void *)(at + 4), name, length))
            continue;
        uintptr_t entry = m.start + word(at + 44);
        const uintptr_t last = m.start + word(at + 48);
        while (entry + 0x24 <= last && last <= end) {
            const unsigned int size = *(const uint8_t *)entry;
            if (size != 0x24 && size != 0x34)
                break;
            const unsigned int functions = *(const uint16_t *)(entry + 6);
            const uintptr_t nids = word(entry + (size == 0x34 ? 28 : 24)), stubs = word(entry + (size == 0x34 ? 32 : 28));
            if (nids >= m.start && nids + functions * 4 <= end && stubs >= m.start && stubs + functions * 4 <= end)
                for (unsigned int i = 0; i < functions; ++i)
                    if (word(nids + i * 4) == nid)
                        return word(stubs + i * 4) & ~1u;
            entry += size;
        }
    }
    return 0;
}

static int hookGles(tai_hook_ref_t &ref, const Module &m, uint32_t nid, const void *function) {
    const int byName = taiHookFunctionImport(&ref, "libGLESv2", TAI_ANY_LIBRARY, nid, function);
    int byAddress = 0, byExport = 0;
    uintptr_t stub = 0;
    if (byName < 0) {
        stub = m.start ? findStub(m, "libGLESv2", nid) : 0;
        byAddress = stub ? taiHookFunctionOffset(&ref, m.id, 0, stub - m.start, 0, function) : -1;
        if (byAddress < 0 && m.start)
            byExport = taiHookFunctionExport(&ref, "SceGpuEs4User", TAI_ANY_LIBRARY, nid, function);
        else if (byAddress < 0)
            byExport = -1;
    }
    char buf[160];
    snprintf(buf, sizeof(buf), "sync: hook %08x: by name %08x, by address %08x (stub %08x in %08x), by export %08x",
             (unsigned)nid, (unsigned)byName, (unsigned)byAddress, (unsigned)stub, (unsigned)m.start, (unsigned)byExport);
    vitaBootLog(buf);
    return byName >= 0 || byAddress >= 0 || byExport >= 0;
}

void vitaSyncInstall() {
    /* Freeing first: what the other hook gives out must not reach the system. */
    const int a = taiHookFunctionImport(&freeEglRef, "libIMGEGL", TAI_ANY_LIBRARY, NID_FREE, (const void *)freeEgl);
    const int b = a < 0 ? a : taiHookFunctionImport(&addTargetRef, "libIMGEGL", TAI_ANY_LIBRARY, NID_ADD_TARGET, (const void *)addTarget);
    const int c = b < 0 ? b : taiHookFunctionImport(&allocEglRef, "libIMGEGL", TAI_ANY_LIBRARY, NID_ALLOC, (const void *)allocEgl);
    char buf[96];
    snprintf(buf, sizeof(buf), "sync: libIMGEGL %08x %08x %08x", (unsigned)a, (unsigned)b, (unsigned)c);
    vitaBootLog(buf);
}

void vitaSyncInstallGles() {
    Module gles = {0, 0, 0};
    if (findModule("libGLESv2", gles)) {
        glesStart = gles.start;
        glesEnd = gles.start + gles.size;
    }
    glesHooked = hookGles(freeGlesRef, gles, NID_FREE, (const void *)freeGles) &&
                 hookGles(allocGlesRef, gles, NID_ALLOC, (const void *)allocGles);
    hookGles(memalignRef, gles, NID_MEMALIGN, (const void *)memalignGles);
    if (hookGles(waitRef, gles, NID_WAIT, (const void *)waitTransfer))
        hookGles(queueRef, gles, NID_QUEUE, (const void *)queueTransfer);
}

#endif /* __vita__ */
