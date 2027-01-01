/*
** vita-trace.cpp
**
** This file is part of mkxp-z (PS Vita port). GPLv2+.
**
** The GPU driver says "out of memory" for any failure. These hooks sit between
** its modules and the system, and log which call was refused, with what code,
** and how many objects of each kind were alive.
*/

#ifdef __vita__

#include "vita-trace.h"

#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <taihen.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern void vitaBootLog(const char *msg);

/* TAI_CONTINUE, which is for C only */
template<typename R, typename... Args> static R original(tai_hook_ref_t ref, Args... args) {
    const _tai_hook_user *cur = reinterpret_cast<_tai_hook_user *>(ref);
    const _tai_hook_user *next = reinterpret_cast<_tai_hook_user *>(cur->next);
    return reinterpret_cast<R (*)(Args...)>(next ? next->func : cur->old)(args...);
}

enum Kind { TARGET, SYNC, DEVMEM, BLOCK, KIND_COUNT };
static const char *const KIND_NAMES[KIND_COUNT] = {"targets", "syncs", "device memory", "blocks"};

/* [0]: libIMGEGL, [1]: libGLESv2 */
static int made[2][KIND_COUNT], freed[2][KIND_COUNT];

/* Some refusals are normal, like video memory that is full: each call has its
 * own share of the log. */
static bool worthLogging(const char *call) {
    static struct { const char *call; int times; } seen[12];
    for (auto &s : seen) {
        if (!s.call)
            s.call = call;
        if (!strcmp(s.call, call))
            return ++s.times <= 8;
    }
    return false;
}

static tai_hook_ref_t addTargetRef, removeTargetRef, registerRef[2];
static tai_hook_ref_t allocSyncRef[2], freeSyncRef[2], allocMemRef[2], freeMemRef[2], allocBlockRef[2], freeBlockRef[2];

void vitaTraceCounts(const char *when) {
    char buf[320];
    int n = snprintf(buf, sizeof(buf), "trace: %s:", when);
    for (int k = 0; k < KIND_COUNT; ++k)
        n += snprintf(buf + n, sizeof(buf) - n, " %s egl %d-%d gles %d-%d%s", KIND_NAMES[k], made[0][k], freed[0][k],
                      made[1][k], freed[1][k], k + 1 < KIND_COUNT ? "," : "");
    vitaBootLog(buf);
}

static void failed(const char *call, int module, int code, unsigned int a, unsigned int b) {
    if (!worthLogging(call))
        return;
    char buf[160];
    snprintf(buf, sizeof(buf), "trace: %s from %s failed: %d (0x%08x), args %x %x", call,
             module ? "libGLESv2" : "libIMGEGL", code, (unsigned)code, a, b);
    vitaBootLog(buf);
    vitaTraceCounts(call);
}

static int count(const char *call, int module, Kind kind, int code, unsigned int a = 0, unsigned int b = 0) {
    if (code)
        failed(call, module, code, a, b);
    else
        __atomic_add_fetch(&made[module][kind], 1, __ATOMIC_RELAXED);
    return code;
}

static int addTarget(void *dev, void *info, void **target) {
    int code = original<int>(addTargetRef, dev, info, target);
    static int retried = 0;
    if (code && retried < 3) {
        ++retried;
        count("SGXAddRenderTarget", 0, TARGET, code);
        static const int WAITS[] = {20, 200, 1000};
        for (int ms : WAITS) {
            sceKernelDelayThread(ms * 1000);
            code = original<int>(addTargetRef, dev, info, target);
            char buf[96];
            snprintf(buf, sizeof(buf), "trace: again after %d ms: %d", ms, code);
            vitaBootLog(buf);
            if (!code)
                break;
        }
    }
    count("SGXAddRenderTarget", 0, TARGET, code);
    if (!code && made[0][TARGET] % 50 == 0)
        vitaTraceCounts("so far");
    return code;
}

static int removeTarget(void *dev, void *context, void *target) {
    const int code = original<int>(removeTargetRef, dev, context, target);
    if (code)
        failed("SGXRemoveRenderTarget", 0, code, 0, 0);
    else
        __atomic_add_fetch(&freed[0][TARGET], 1, __ATOMIC_RELAXED);
    return code;
}

template<int M> static int allocSync(void *dev, void **sync) {
    return count("PVRSRVAllocSyncInfo", M, SYNC, original<int>(allocSyncRef[M], dev, sync));
}

template<int M> static int freeSync(void *dev, void *sync) {
    const int code = original<int>(freeSyncRef[M], dev, sync);
    if (code)
        failed("PVRSRVFreeSyncInfo", M, code, 0, 0);
    else
        __atomic_add_fetch(&freed[M][SYNC], 1, __ATOMIC_RELAXED);
    return code;
}

template<int M> static int allocMem(void *dev, void *heap, unsigned int attribs, unsigned int size, unsigned int align, void *ref, void **info) {
    return count("PVRSRVAllocDeviceMem", M, DEVMEM, original<int>(allocMemRef[M], dev, heap, attribs, size, align, ref, info),
                 (unsigned int)(uintptr_t)heap, size);
}

template<int M> static int freeMem(void *dev, void *info) {
    const int code = original<int>(freeMemRef[M], dev, info);
    if (code)
        failed("PVRSRVFreeDeviceMem", M, code, 0, 0);
    else
        __atomic_add_fetch(&freed[M][DEVMEM], 1, __ATOMIC_RELAXED);
    return code;
}

template<int M> static SceUID allocBlock(const char *name, unsigned int type, unsigned int size, void *opt) {
    const SceUID uid = original<SceUID>(allocBlockRef[M], name, type, size, opt);
    count(name ? name : "sceKernelAllocMemBlock", M, BLOCK, uid < 0 ? uid : 0, type, size);
    return uid;
}

template<int M> static int freeBlock(SceUID uid) {
    const int code = original<int>(freeBlockRef[M], uid);
    if (code < 0)
        failed("sceKernelFreeMemBlock", M, code, uid, 0);
    else
        __atomic_add_fetch(&freed[M][BLOCK], 1, __ATOMIC_RELAXED);
    return code;
}

static int registerBlock(void *dev, SceUID uid, int *ref, int flag) {
    const int code = original<int>(registerRef[0], dev, uid, ref, flag);
    if (code)
        failed("PVRSRVRegisterMemBlock", 0, code, uid, 0);
    return code;
}

void vitaTraceInstall() {
    static const char *const MODULES[] = {"libIMGEGL", "libGLESv2"};
    unsigned int missing = 0;
    int bit = 0;
    const auto hook = [&](tai_hook_ref_t &ref, int module, unsigned int nid, const void *function) {
        if (taiHookFunctionImport(&ref, MODULES[module], TAI_ANY_LIBRARY, nid, function) < 0)
            missing |= 1u << bit;
        ++bit;
    };
    hook(addTargetRef, 0, 0x0162A405, (const void *)addTarget);
    hook(removeTargetRef, 0, 0xD90B0707, (const void *)removeTarget);
    hook(registerRef[0], 0, 0x0EA7458D, (const void *)registerBlock);
    hook(allocSyncRef[0], 0, 0x94286660, (const void *)allocSync<0>);
    hook(allocSyncRef[1], 1, 0x94286660, (const void *)allocSync<1>);
    hook(freeSyncRef[0], 0, 0xB26DF3D2, (const void *)freeSync<0>);
    hook(freeSyncRef[1], 1, 0xB26DF3D2, (const void *)freeSync<1>);
    hook(allocMemRef[0], 0, 0x071E62F0, (const void *)allocMem<0>);
    hook(allocMemRef[1], 1, 0x071E62F0, (const void *)allocMem<1>);
    hook(freeMemRef[0], 0, 0xB6CFD213, (const void *)freeMem<0>);
    hook(freeMemRef[1], 1, 0xB6CFD213, (const void *)freeMem<1>);
    hook(allocBlockRef[0], 0, 0xB9D5EBDE, (const void *)allocBlock<0>);
    hook(allocBlockRef[1], 1, 0xB9D5EBDE, (const void *)allocBlock<1>);
    hook(freeBlockRef[0], 0, 0xA91E15EE, (const void *)freeBlock<0>);
    hook(freeBlockRef[1], 1, 0xA91E15EE, (const void *)freeBlock<1>);
    char buf[64];
    snprintf(buf, sizeof(buf), "trace: installed, missing %04x", missing);
    vitaBootLog(buf);
}

#endif /* __vita__ */
