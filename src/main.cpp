/*
** main.cpp
**
** This file is part of mkxp.
**
** Copyright (C) 2013 - 2021 Amaryllis Kulla <ancurio@mapleshrine.eu>
**
** mkxp is free software: you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation, either version 2 of the License, or
** (at your option) any later version.
**
** mkxp is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with mkxp.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef MKXPZ_BUILD_XCODE
#include "icon.png.xxd"
#endif

#include <alc.h>
#include <alext.h>

#include <SDL.h>
#include <SDL_image.h>
#include <SDL_sound.h>
#include <SDL_ttf.h>

#include <assert.h>
#include <string.h>
#include <string>
#include <unistd.h>
#include <regex>

#include "binding.h"
#include "sharedstate.h"
#include "eventthread.h"
#include "util/debugwriter.h"
#include "util/exception.h"
#include "display/gl/gl-debug.h"
#include "display/gl/gl-fun.h"

#include "filesystem/filesystem.h"

#include "system/system.h"

#ifdef __vita__
#include <sys/stat.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/sysmodule.h>
#include <psp2/kernel/clib.h>
#include <psp2/power.h>
#include <psp2/kernel/processmgr.h>
#include "vita/vita-msgbox.h"
#include "vita/vita-probe.h"
#include <taihen.h>
#include <stdarg.h>
#include "vita/vita-mem.h"
#include "vita/vita-sync.h"
#include "vita/vita-cost.h"

/* Bring-up breadcrumbs: appended to ux0:data/RPGPlayer/boot.log so a
 * hardware crash can be bisected without a debugger. If the file does
 * not even appear, death happened before main() (heap allocation,
 * module resolution, newlib init). */
void vitaBootLog(const char *msg) {
    static bool started = false;
    if (!started) {
        /* One log per run; the previous one is kept, a crash is often
         * only noticed after the next start. */
        started = true;
        mkdir("ux0:data/RPGPlayer", 0777);
        remove("ux0:data/RPGPlayer/boot.prev.log");
        rename("ux0:data/RPGPlayer/boot.log", "ux0:data/RPGPlayer/boot.prev.log");
    }
    /* Closed after every line: a crash must not lose the last ones. */
    FILE *f = fopen("ux0:data/RPGPlayer/boot.log", "a");
    if (f) {
        fprintf(f, "[%7.2f] ", sceKernelGetProcessTimeWide() / 1e6);
        fputs(msg, f);
        fputc('\n', f);
        fclose(f);
    }
    vitaProbeLog(msg);
}
#define VITA_BOOTLOG(msg) vitaBootLog(msg)

/* Bring-up: reroute the GPU driver modules' sceClibPrintf (their
 * PVR_DPF error channel, otherwise invisible on retail) into
 * boot.log via taiHEN import hooks. */
static tai_hook_ref_t vitaClibHookRefs[12];
static int vitaClibPrintfHook(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == 0x0a || buf[n - 1] == 0x0d)) buf[--n] = 0;
    /* Keep the signal: drop the driver's per-call verbose spam. */
    if (n && !strstr(buf, "(Verbose)") && !strstr(buf, "GetProcAddress") &&
        !strstr(buf, "TLS_Open") && !strstr(buf, "IMGeglGetError"))
        vitaBootLog(buf);
    return (int)n;
}
static void vitaHookDriverLogs(void) {
    const char *mods[] = {"libGLESv2", "libIMGEGL", "libgpu_es4_ext",
                          "libpvrPSP2_WSEGL", "libpvr2d", "SceShaccCg",
                          "PSP2_PVR", "GLESv2", "IMGEGL"};
    char lbuf[96];
    for (size_t i = 0; i < sizeof(mods) / sizeof(mods[0]); i++) {
        SceUID r = taiHookFunctionImport(&vitaClibHookRefs[i], mods[i],
                                         0xCAE9ACE6 /* SceLibKernel */,
                                         0xFA26BC62 /* sceClibPrintf */,
                                         (const void *)vitaClibPrintfHook);
        snprintf(lbuf, sizeof(lbuf), "hook %s -> 0x%08x", mods[i], (unsigned)r);
        vitaBootLog(lbuf);
    }
}
#else
#define VITA_BOOTLOG(msg) ((void)0)
#endif


#if defined(__WIN32__)
#include "resource.h"
#include <Winsock2.h>
#include "util/win-consoleutils.h"

// Try to work around buggy GL drivers that tend to be in Optimus laptops
// by forcing MKXP to use the dedicated card instead of the integrated one
#include <windows.h>
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#ifdef MKXPZ_STEAM
#include "steamshim_child.h"
#endif

#ifdef MKXPZ_BUILD_XCODE
#include <Availability.h>
#include "TouchBar.h"
#if !defined(__MAC_10_15) || __MAC_OS_X_VERSION_MAX_ALLOWED < __MAC_10_15
#define MKXPZ_INIT_GL_LATER
#endif
#endif

#ifndef MKXPZ_INIT_GL_LATER
#define GLINIT_SHOWERROR(s) showInitError(s)
#else
#define GLINIT_SHOWERROR(s) rgssThreadError(threadData, s)
#endif

static void rgssThreadError(RGSSThreadData *rtData, const std::string &msg);
static void showInitError(const std::string &msg);

static inline const char *glGetStringInt(GLenum name) {
  return (const char *)gl.GetString(name);
}

static void printGLInfo() {
    const std::string renderer(glGetStringInt(GL_RENDERER));
    const std::string version(glGetStringInt(GL_VERSION));
    std::regex rgx("ANGLE \\((.+), ANGLE Metal Renderer: (.+), Version (.+)\\)");
        
    std::smatch matches;
    if (std::regex_search(renderer, matches, rgx)) {
        
        Debug() << "Backend           :" << "Metal";
        Debug() << "Metal Device      :" << matches[2] << "(" + matches[1].str() + ")";
        Debug() << "Renderer Version  :" << matches[3].str();
        
    std::smatch vmatches;
        if (std::regex_search(version, vmatches, std::regex("\\(ANGLE (.+) git hash: .+\\)"))) {
            Debug() << "ANGLE Version     :" << vmatches[1].str();
        }
        return;
    }
    
  Debug() << "Backend      :" << "OpenGL";
  Debug() << "GL Vendor    :" << glGetStringInt(GL_VENDOR);
  Debug() << "GL Renderer  :" << renderer;
  Debug() << "GL Version   :" << version;
  Debug() << "GLSL Version :" << glGetStringInt(GL_SHADING_LANGUAGE_VERSION);
}

static SDL_GLContext initGL(SDL_Window *win, Config &conf,
                            RGSSThreadData *threadData);

int rgssThreadFun(void *userdata) {
  VITA_BOOTLOG("rgss: thread entered");
  RGSSThreadData *threadData = static_cast<RGSSThreadData *>(userdata);

#ifdef MKXPZ_INIT_GL_LATER
  threadData->glContext =
      initGL(threadData->window, threadData->config, threadData);
  if (!threadData->glContext) {
    VITA_BOOTLOG("rgss: initGL FAILED");
    return 0;
  }
#else
  SDL_GL_MakeCurrent(threadData->window, threadData->glContext);
#endif
  VITA_BOOTLOG("rgss: GL context ok");
#ifdef __vita__
  vitaSyncInstallGles();
#endif

  /* Setup AL context */
  static const ALCint attrs[] = {
    /* HRTF is explicitly disabled here because it results in poor-quality audio
     * when enabled (see https://github.com/mkxp-z/mkxp-z/issues/341). By
     * default, it's enabled when OpenAL Soft detects that the user is using
     * headphones for audio drivers that support detecting if the user is using
     * headphones, and disabled regardless of whether or not the user is using
     * headphones if the audio driver does not support this detection. The HRTF
     * is required for positional audio support, so we'll need to find a way
     * around the audio quality issues and inconsistent detection of whether or
     * not the user is using headphones once we have positional audio support. */
    ALC_HRTF_SOFT, ALC_FALSE,
    0
  };
  ALCcontext *alcCtx = alcCreateContext(threadData->alcDev, attrs);

  if (!alcCtx) {
    rgssThreadError(threadData, "Error creating OpenAL context");
    return 0;
  }

  alcMakeContextCurrent(alcCtx);
  VITA_BOOTLOG("rgss: AL context ok");

  try {
    SharedState::initInstance(threadData);
  } catch (const Exception &exc) {
    rgssThreadError(threadData, exc.msg);
    alcDestroyContext(alcCtx);

    return 0;
  }
  VITA_BOOTLOG("rgss: SharedState ok, starting scripts");
#ifdef __vita__
  vitaLogMemory("engine ready");
  VitaCost::start();
  vitaSyncLog("engine ready");
  vitaProbeRun();
  if (!vitaHasExtendedMemory()) {
    try {
      vitaShowMessageBox("The console did not grant the extended memory. "
                         "Small games can run, large ones will run out of memory.\n\n"
                         "To fix it, install mkxp-z.vpk with VitaShell: the setting is read when a VPK is installed, "
                         "not when its files are copied. Games and saves are kept.");
    } catch (const Exception &exc) {
      Debug() << exc.msg;
    }
  }
#endif

  /* Start script execution */
  scriptBinding->execute();
  VITA_BOOTLOG("rgss: scripts finished");

  threadData->rqTermAck.set();
  threadData->ethread->requestTerminate();

  SharedState::finiInstance();

  alcDestroyContext(alcCtx);

  return 0;
}

static void printRgssVersion(int ver) {
  const char *const makers[] = {"", "XP", "VX", "VX Ace"};

  char buf[128];
  snprintf(buf, sizeof(buf), "RGSS version %d (RPG Maker %s)", ver,
           makers[ver]);

  Debug() << buf;
}

static void rgssThreadError(RGSSThreadData *rtData, const std::string &msg) {
#ifdef __vita__
  vitaBootLog(("rgssError: " + msg).c_str());
#endif
  rtData->rgssErrorMsg = msg;
  rtData->ethread->requestTerminate();
  rtData->rqTermAck.set();
}

static void showInitError(const std::string &msg) {
  Debug() << msg;
#ifdef __vita__
  vitaBootLog(("initError: " + msg).c_str());
#endif
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "mkxp-z", msg.c_str(), 0);
}

static void setupWindowIcon(const Config &conf, SDL_Window *win) {
  SDL_RWops *iconSrc;

  if (conf.iconPath.empty())
#ifndef MKXPZ_BUILD_XCODE
    iconSrc = SDL_RWFromConstMem(___assets_icon_png, ___assets_icon_png_len);
#else
    iconSrc = SDL_RWFromFile(mkxp_fs::getPathForAsset("icon", "png").c_str(), "rb");
#endif
  else
    iconSrc = SDL_RWFromFile(conf.iconPath.c_str(), "rb");

  SDL_Surface *iconImg = IMG_Load_RW(iconSrc, SDL_TRUE);

  if (iconImg) {
    SDL_SetWindowIcon(win, iconImg);
    SDL_FreeSurface(iconImg);
  }
}

int main(int argc, char *argv[]) {
    VITA_BOOTLOG("main: entered");
#ifdef __vita__
    vitaInstallMemoryHandler();
    const bool probing = vitaProbeSetup();
    vitaLogMemory("main");
    {
        /* Applications start at 333 MHz. Script heavy games need all the
         * console grants without a plugin. */
        scePowerSetArmClockFrequency(444);
        scePowerSetBusClockFrequency(222);
        scePowerSetGpuClockFrequency(222);
        scePowerSetGpuXbarClockFrequency(166);
        char buf[96];
        snprintf(buf, sizeof(buf), "clocks: cpu %d bus %d gpu %d xbar %d MHz",
                 scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(),
                 scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
        vitaBootLog(buf);
    }
#endif
#ifdef __vita__
    /* SDL's PVR backend loads the GLES2 driver modules from
     * VITA_MODULE_PATH (default app0:module). We do not bundle the PVR
     * .suprx set (provenance, PRD D6/10.4); users install it here. */
    /* Prefer bundled modules (app0:module, SDL's default and the layout
     * every known-working PVR setup uses); fall back to the shared
     * ur0:data/external install. */
    {
        struct stat st{};
        if (stat("app0:module/libIMGEGL.suprx", &st) != 0 &&
            !SDL_getenv("VITA_MODULE_PATH"))
            SDL_setenv("VITA_MODULE_PATH", "ur0:data/external", 1);
    }
    {
        /* SDL ignores module-load failures and later jumps through the
         * unresolved weak stubs (PC=0 crash). Check up front and leave
         * a readable trace instead. */
        /* libGLESv2 imports SceUlt, SceLibc/SceLibm and SceShaccCg;
         * none are resident by default and SDL only loads fios2/libc.
         * Bring in everything it needs before touching the driver set. */
        {
            char sbuf[128];
            int r = sceSysmoduleLoadModule(SCE_SYSMODULE_ULT);
            snprintf(sbuf, sizeof(sbuf), "sysmodule ULT -> 0x%08x", (unsigned)r);
            vitaBootLog(sbuf);
            SceUID m1 = sceKernelLoadStartModule("vs0:sys/external/libfios2.suprx", 0, NULL, 0, NULL, NULL);
            SceUID m2 = sceKernelLoadStartModule("vs0:sys/external/libc.suprx", 0, NULL, 0, NULL, NULL);
            SceUID m3 = sceKernelLoadStartModule("vs0:sys/external/libm.suprx", 0, NULL, 0, NULL, NULL);
            snprintf(sbuf, sizeof(sbuf), "vs0 fios2=0x%08x libc=0x%08x libm=0x%08x",
                     (unsigned)m1, (unsigned)m2, (unsigned)m3);
            vitaBootLog(sbuf);
        }
        /* The ES2 driver imports SceShaccCg (runtime shader compiler);
         * it must be resident before libGLESv2 loads. Standard install
         * location is ur0:data/external (ShaRKBR33D). */
        {
            SceUID shacc = sceKernelLoadStartModule(
                "ur0:data/external/libshacccg.suprx", 0, NULL, 0, NULL, NULL);
            char sbuf[128];
            snprintf(sbuf, sizeof(sbuf), "load libshacccg.suprx -> 0x%08x", (unsigned)shacc);
            vitaBootLog(sbuf);
        }
        /* Driver modules are loaded by SDL itself in the canonical
         * order (modules, then app hints, then EGL); loading them here
         * too proved to break eglGetDisplay. Only verify presence. */
        const char *mods[] = {"libgpu_es4_ext.suprx", "libIMGEGL.suprx",
                              "libGLESv2.suprx", "libpvrPSP2_WSEGL.suprx",
                              "libpvr2d.suprx"};
        const char *base = SDL_getenv("VITA_MODULE_PATH");
        if (!base) base = "app0:module";
        char lbuf[192];
        for (const char *m : mods) {
            std::string full = std::string(base) + "/" + m;
            struct stat st{};
            snprintf(lbuf, sizeof(lbuf), "module %s: %s",
                     stat(full.c_str(), &st) == 0 ? "ok" : "MISSING", full.c_str());
            vitaBootLog(lbuf);
        }
    }
#endif
#ifdef __vita__
    /* C++ unwinding self-test: if this aborts, every later throw would
     * terminate the process and nothing else is worth debugging. */
    try {
        throw 42;
    } catch (int) {
        VITA_BOOTLOG("main: exceptions ok");
    }
#endif
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");

#ifdef GLES2_HEADER
    SDL_SetHint(SDL_HINT_OPENGL_ES_DRIVER, "1");
#endif

    SDL_SetHint(SDL_HINT_IME_SHOW_UI, "1");

    /* initialize SDL first */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) < 0) {
      showInitError(std::string("Error initializing SDL: ") + SDL_GetError());
      return 0;
    }

    VITA_BOOTLOG("main: SDL_Init ok");

    if (!EventThread::allocUserEvents()) {
      showInitError("Error allocating SDL user events");
      VITA_BOOTLOG("main: allocUserEvents FAILED");
      return 0;
    }

#ifndef WORKDIR_CURRENT
    char dataDir[512]{};
#if defined(__linux__)
    char *tmp{};
    tmp = getenv("SRCDIR");
    if (tmp) {
      strncpy(dataDir, tmp, sizeof(dataDir));
    }
#endif
    VITA_BOOTLOG("main: user events ok");
    if (!dataDir[0]) {
        strncpy(dataDir, mkxp_fs::getDefaultGameRoot().c_str(), sizeof(dataDir));
    }
    VITA_BOOTLOG("main: game root resolved");
    VITA_BOOTLOG(dataDir);
    mkxp_fs::setCurrentDirectory(dataDir);
    VITA_BOOTLOG("main: chdir done");
#endif
    
    /* now we load the config */
    Config conf;
    VITA_BOOTLOG("main: config constructed");
    conf.read(argc, argv);
    VITA_BOOTLOG("main: config read");
#ifdef __vita__
    if (probing)
        conf.pathCache = false;
#endif

#if defined(__WIN32__)
    // Create a debug console in debug mode
    if (conf.winConsole) {
      if (setupWindowsConsole()) {
        reopenWindowsStreams();
      } else {
        char buf[200];
        snprintf(buf, sizeof(buf), "Error allocating console: %lu",
                GetLastError());
        showInitError(std::string(buf));
      }
    }
#endif

#ifdef MKXPZ_STEAM
    if (!STEAMSHIM_init()) {
      showInitError("Failed to initialize Steamworks. The application cannot "
                    "continue launching.");
      SDL_Quit();
      return 0;
    }
#endif

    if (conf.windowTitle.empty())
      conf.windowTitle = conf.game.title;

    assert(conf.rgssVersion >= 1 && conf.rgssVersion <= 3);
    printRgssVersion(conf.rgssVersion);

    int imgFlags = IMG_INIT_PNG | IMG_INIT_JPG;
    if (IMG_Init(imgFlags) != imgFlags) {
      showInitError(std::string("Error initializing SDL_image: ") +
                    SDL_GetError());
      SDL_Quit();

#ifdef MKXPZ_STEAM
      STEAMSHIM_deinit();
#endif

      return 0;
    }

    if (TTF_Init() < 0) {
      showInitError(std::string("Error initializing SDL_ttf: ") +
                    SDL_GetError());
      IMG_Quit();
      SDL_Quit();

#ifdef MKXPZ_STEAM
      STEAMSHIM_deinit();
#endif

      return 0;
    }

    if (Sound_Init() == 0) {
      showInitError(std::string("Error initializing SDL_sound: ") +
                    Sound_GetError());
      TTF_Quit();
      IMG_Quit();
      SDL_Quit();

#ifdef MKXPZ_STEAM
      STEAMSHIM_deinit();
#endif

      return 0;
    }
#if defined(__WIN32__)
    WSAData wsadata = {0};
    if (WSAStartup(0x101, &wsadata) || wsadata.wVersion != 0x101) {
      char buf[200];
      snprintf(buf, sizeof(buf), "Error initializing winsock: %08X",
               WSAGetLastError());
      showInitError(
          std::string(buf)); // Not an error worth ending the program over
    }
#endif

    SDL_Window *win;
    Uint32 winFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_INPUT_FOCUS | SDL_WINDOW_ALLOW_HIGHDPI;

    if (conf.winResizable)
      winFlags |= SDL_WINDOW_RESIZABLE;
    if (conf.fullscreen)
      winFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    
#ifdef GLES2_HEADER
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);

    // LoadLibrary properly initializes EGL, it won't work otherwise.
    // Doesn't completely do it though, needs a small patch to SDL
#ifdef MKXPZ_BUILD_XCODE
    SDL_setenv("ANGLE_DEFAULT_PLATFORM", (conf.preferMetalRenderer) ? "metal" : "opengl", true);
    SDL_GL_LoadLibrary("@rpath/libEGL.dylib");
#endif
#endif
    
    VITA_BOOTLOG("main: subsystems ok, creating window");
#ifdef __vita__
    /* The display only accepts native surface sizes; a 512x384 game
     * window makes eglCreateWindowSurface fail. Always open the full
     * 960x544 screen - mkxp letterboxes/scales the game internally
     * (PRD 5.6). */
    winFlags |= SDL_WINDOW_FULLSCREEN;
    win = SDL_CreateWindow(conf.windowTitle.c_str(), SDL_WINDOWPOS_UNDEFINED,
                           SDL_WINDOWPOS_UNDEFINED, 960, 544, winFlags);
#else
    win = SDL_CreateWindow(conf.windowTitle.c_str(), SDL_WINDOWPOS_UNDEFINED,
                           SDL_WINDOWPOS_UNDEFINED, conf.defScreenW,
                           conf.defScreenH, winFlags);
#endif

    if (!win) {
      showInitError(std::string("Error creating window: ") + SDL_GetError());

#ifdef MKXPZ_STEAM
      STEAMSHIM_deinit();
#endif
      return 0;
    }
    
#ifdef MKXPZ_BUILD_XCODE
    {
        std::string downloadsPath = "/Users/" + mkxp_sys::getUserName() + "/Downloads";
        
        if (mkxp_fs::getCurrentDirectory().find(downloadsPath) == 0) {
            showInitError(conf.game.title +
                          " cannot run from the Downloads directory.\n\n" +
                          "Please move the application to the Applications folder (or anywhere else) " +
                          "and try again.");
#ifdef MKXPZ_STEAM
            STEAMSHIM_deinit();
#endif
            return 0;
        }
    }
#endif
    
#if defined(MKXPZ_BUILD_XCODE)
#define DEBUG_FSELECT_MSG "Select the folder from which to load game files. This is the folder containing the game's INI."
#define DEBUG_FSELECT_PROMPT "Load Game"
    if (conf.manualFolderSelect) {
        std::string dataDirStr = mkxp_fs::selectPath(win, DEBUG_FSELECT_MSG, DEBUG_FSELECT_PROMPT);
        if (!dataDirStr.empty()) {
            conf.gameFolder = dataDirStr;
            mkxp_fs::setCurrentDirectory(dataDirStr.c_str());
            Debug() << "Current directory set to" << dataDirStr;
            conf.read(argc, argv);
            conf.readGameINI();
        }
    }
#endif

    /* OSX and Windows have their own native ways of
     * dealing with icons; don't interfere with them */
#ifdef __LINUX__
    setupWindowIcon(conf, win);
#else
    (void)setupWindowIcon;
#endif

    ALCdevice *alcDev = alcOpenDevice(0);

    if (!alcDev) {
      showInitError("Could not detect an available audio device.");
      SDL_DestroyWindow(win);
      TTF_Quit();
      IMG_Quit();
      SDL_Quit();

#ifdef MKXPZ_STEAM
      STEAMSHIM_deinit();
#endif
      return 0;
    }

    SDL_DisplayMode mode;
    SDL_GetDisplayMode(0, 0, &mode);

    /* Can't sync to display refresh rate if its value is unknown */
    if (!mode.refresh_rate)
      conf.syncToRefreshrate = false;

    EventThread eventThread;

#ifndef MKXPZ_INIT_GL_LATER
    SDL_GLContext glCtx = initGL(win, conf, 0);
#else
    SDL_GLContext glCtx = NULL;
#endif

    VITA_BOOTLOG("main: window ok");
    RGSSThreadData rtData(&eventThread, argv[0], win, alcDev, mode.refresh_rate,
                          mkxp_sys::getScalingFactor(), conf, glCtx);

    int winW, winH, drwW, drwH;
    SDL_GetWindowSize(win, &winW, &winH);
    rtData.windowSizeMsg.post(Vec2i(winW, winH));
    
    SDL_GL_GetDrawableSize(win, &drwW, &drwH);
    rtData.drawableSizeMsg.post(Vec2i(drwW, drwH));

    /* Load and post key bindings */
    rtData.bindingUpdateMsg.post(loadBindings(conf));
    
#ifdef MKXPZ_BUILD_XCODE
    // Create Touch Bar
    initTouchBar(win, conf);
#endif

    /* Start RGSS thread */
#ifdef __vita__
    vitaHookDriverLogs();
    vitaSyncInstall();
#endif
#ifdef __vita__
    /* SDL's Vita default thread stack is far too small for MRI, and the
     * Ruby port has no working guard pages - stack_check is the only
     * overflow detector, and it needs a real stack under it. */
    SDL_SetHint(SDL_HINT_THREAD_STACK_SIZE, "8388608");
#endif
    SDL_Thread *rgssThread = SDL_CreateThread(rgssThreadFun, "rgss", &rtData);
#ifdef __vita__
    /* The hint applies to every later thread as well. The music, sound and
     * fade threads only decode audio, and there can be half a dozen. */
    SDL_SetHint(SDL_HINT_THREAD_STACK_SIZE, "524288");
#endif

    /* Start event processing */
    eventThread.process(rtData);

    /* Request RGSS thread to stop */
    rtData.rqTerm.set();

    /* Wait for RGSS thread response */
    for (int i = 0; i < 1000; ++i) {
      /* We can stop waiting when the request was ack'd */
      if (rtData.rqTermAck) {
        Debug() << "RGSS thread ack'd request after" << i * 10 << "ms";
        break;
      }

      /* Give RGSS thread some time to respond */
      SDL_Delay(10);
    }

    /* If RGSS thread ack'd request, wait for it to shutdown,
     * otherwise abandon hope and just end the process as is. */
    if (rtData.rqTermAck)
      SDL_WaitThread(rgssThread, 0);
    else
#ifdef __vita__
      Debug() << "The RGSS script seems to be stuck, force quitting.";
#else
      SDL_ShowSimpleMessageBox(
          SDL_MESSAGEBOX_ERROR, conf.game.title.c_str(),
          std::string("The RGSS script seems to be stuck. "+conf.game.title+" will now force quit.").c_str(),
          win);
#endif

    if (!rtData.rgssErrorMsg.empty()) {
      Debug() << rtData.rgssErrorMsg;
#ifdef __vita__
      /* The system dialog cannot share the GPU with the PVR driver;
       * boot.log has the message. */
      if (!rtData.glContext)
#endif
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, conf.game.title.c_str(),
                               rtData.rgssErrorMsg.c_str(), win);
    }

    if (rtData.glContext)
      SDL_GL_DeleteContext(rtData.glContext);

    /* Clean up any remainin events */
    eventThread.cleanup();

    Debug() << "Shutting down.";

    alcCloseDevice(alcDev);
    SDL_DestroyWindow(win);

#if defined(__WIN32__)
    if (wsadata.wVersion)
      WSACleanup();
#endif

#ifdef MKXPZ_STEAM
    STEAMSHIM_deinit();
#endif
    Sound_Quit();
    TTF_Quit();
    IMG_Quit();
    SDL_Quit();

    return 0;
}

static SDL_GLContext initGL(SDL_Window *win, Config &conf,
                            RGSSThreadData *threadData) {
  SDL_GLContext glCtx{};

  /* Setup GL context. Must be done in main thread since macOS 10.15 */
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    
  if (conf.debugMode)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_DEBUG_FLAG);

  VITA_BOOTLOG("initGL: creating context");
  glCtx = SDL_GL_CreateContext(win);

  if (!glCtx) {
    GLINIT_SHOWERROR(std::string("Could not create OpenGL context: ") + SDL_GetError());
    return 0;
  }
  VITA_BOOTLOG("initGL: context created");

  try {
    initGLFunctions();
  } catch (const Exception &exc) {
    GLINIT_SHOWERROR(exc.msg);
    SDL_GL_DeleteContext(glCtx);

    return 0;
  }
  VITA_BOOTLOG("initGL: functions loaded");

  if (!conf.enableBlitting)
    gl.BlitFramebuffer = 0;

  gl.ClearColor(0, 0, 0, 1);
  gl.Clear(GL_COLOR_BUFFER_BIT);
  SDL_GL_SwapWindow(win);
  VITA_BOOTLOG("initGL: first clear+swap done");

  printGLInfo();
  VITA_BOOTLOG("initGL: glinfo printed");

  bool vsync = conf.vsync || conf.syncToRefreshrate;
  SDL_GL_SetSwapInterval(vsync ? 1 : 0);

  // GLDebugLogger dLogger;
  return glCtx;
}
