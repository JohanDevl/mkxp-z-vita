project('mkxp-z', 'c', 'cpp', version: '2.4.2', meson_version: '>=0.56.0', default_options: ['cpp_std=c++14', 'buildtype=release'])

host_system = host_machine.system()

if host_system == 'darwin'
    error('\nThis Meson project no longer supports macOS. Please use the Xcode project instead.')
endif

xxd = find_program('xxd', native: true)

git_hash = run_command('git', 'rev-parse', '--short', 'HEAD').stdout().strip()

compilers = {'cpp': meson.get_compiler('cpp')}

global_sources = []
global_dependencies = []
global_include_dirs = []
global_args = []
global_link_args = []

sizeof = {'void*': compilers['cpp'].sizeof('void*'),
          'long': compilers['cpp'].sizeof('long')
         }
win64 = (sizeof['void*'] != sizeof['long'])

global_args += '-DMKXPZ_BUILD_MESON'
global_args += '-DMKXPZ_VERSION="@0@"'.format(meson.project_version())
global_args += '-DMKXPZ_GIT_HASH="@0@"'.format(git_hash)
global_args += '-DHAVE_NANOSLEEP'
# ====================
# Ext libs
# ====================

# STEAMWORKS

steamworks = false
steamworks_path = get_option('steamworks_path')
if steamworks_path != ''
    libname = 'steam_api'
    if host_system == 'linux'
        if sizeof['void*'] == 4
            bindir = 'linux32'
        else
            bindir = 'linux64'
        endif
    else
        if win64 == true
            bindir = 'win64'
            libname += '64'
        else
            bindir = ''
        endif
    endif

    steam_libpath = steamworks_path + '/redistributable_bin/' + bindir
    steamlib = compilers['cpp'].find_library(libname, required: false, dirs: [steam_libpath])

    if steamlib.found() == true
        global_include_dirs += include_directories('steamshim')
        global_args += '-DMKXPZ_STEAM'
        global_sources += 'steamshim/steamshim_child.c'
        steamworks = true
    endif
endif

# GLES
gfx_backend = get_option('gfx_backend')
if gfx_backend == 'gles'
    # Needs to be manually set up for now
    global_args += '-DGLES2_HEADER'
    if host_system == 'vita'
        # bring-up: taiHEN import hooks reroute driver logs to boot.log
        global_dependencies += compilers['cpp'].find_library('taihen_stub_weak')
        # direct-linked GLES2 core entry points (weak; bound when SDL
        # loads libGLESv2.suprx) - eglGetProcAddress is extensions-only
        global_dependencies += compilers['cpp'].find_library('libGLESv2_stub_weak')
        # vita-elf-create stores the import/export tables between the text
        # and data segments. The default script only aligns the data segment,
        # so the gap is whatever the code size leaves (0 to 64 KiB) and a
        # build fails at random with "segment 1 overlaps". Reserve it.
        vita_ldscript = meson.current_build_dir() / 'vita.ld'
        run_command('sh', '-c', 'arm-vita-eabi-ld --verbose | sed -e "1,/^====/d" -e "/^====/,\\$d" -e "s/^  \\. = DATA_SEGMENT_ALIGN/  . = . + 0x4000;\\n&/" > "$0" && grep -q 0x4000 "$0"',
                    vita_ldscript, check: true)
        global_link_args += '-Wl,-T,' + vita_ldscript
        # src/vita/vita-mem.cpp sizes the newlib heap to the free memory
        global_link_args += '-Wl,--wrap=_init_vita_heap'
        # src/vita/vita-gl.cpp gives the GPU driver more memory
        global_link_args += '-Wl,--wrap=PVRSRVCreateVirtualAppHint'
        # src/vita/vita-io.cpp keeps lookups of missing files off the card
        foreach f : ['Getstat', 'Open', 'Read', 'Mkdir', 'Rename']
            global_link_args += '-Wl,--wrap=sceIo' + f
        endforeach
    endif
    # GLES2 on the Vita is provided at runtime by the PVR_PSP2 (Piglet)
    # driver through the pib wrapper. SDL2 must be built with
    # SDL_VIDEO_VITA_PIB (see platform/vita/build-deps.sh), and its
    # sdl2.pc then carries -lpib plus the *weak* Piglet/ShaccCg/taiHEN
    # stubs. Do not add the non-weak stubs here: they would become hard
    # module imports resolved at process load, so the app could never
    # even start on a console without the PVR modules installed.
elif gfx_backend == 'gl'
    global_dependencies += dependency('gl')
    # boop
endif

# ====================
# Main source
# ====================

# Suppress warnings
global_args += ['-Wno-non-virtual-dtor', '-Wno-reorder', '-Wno-uninitialized', '-Wno-unknown-pragmas', '-Wno-stringop-truncation']
if compilers['cpp'].get_id() == 'clang'
    global_args += ['-Wno-undefined-var-template', '-Wno-delete-non-abstract-non-virtual-dtor']
endif
if host_system == 'windows'
    if compilers['cpp'].get_id() != 'clang'
        global_args += '-masm=intel'
    endif
endif

# Decide whether or not to use MiniFFI
miniffi = get_option('use_miniffi')
if miniffi == true
    miniffi = true
    global_args += '-DMKXPZ_MINIFFI'
endif

# Defines
if get_option('workdir_current')
    global_args += '-DWORKDIR_CURRENT'
endif

if get_option('cxx11_experimental') == true
    global_args += '-DMKXPZ_EXP_FS'
endif

if get_option('force32') == true
    global_args += '-m32'
endif

build_static = false
if get_option('static_executable') == true
    build_static = true
endif

global_args += '-DMKXPZ_INIT_GL_LATER'

subdir('src')
subdir('binding')
subdir('shader')
subdir('assets')

global_include_dirs += include_directories('src', 'binding')

rpath = ''

if host_system == 'windows'
    windows_resource_directory = '../' + get_option('windows_resource_directory')
    subdir('windows')
    global_sources += windows_resources
    global_include_dirs += include_directories('windows')
elif host_system == 'vita'
    # No desktop install scripts; VPK packaging lives in platform/vita,
    # entered after the executable target is defined below.
else
    subdir('linux')
    rpath = '$ORIGIN/lib'
    if get_option('appimage') != true
        if sizeof['long'] == 8 and get_option('force32') != true
            rpath += '64'
        else
            rpath += '32'
        endif
    endif
endif

exe_name = meson.project_name()

if host_system == 'linux' and get_option('appimage') == false
    exe_name += '.' + host_machine.cpu()
endif

if steamworks == true
    exe_name = 'steam_' + exe_name
    la = ''
    if build_static == true
        if host_system == 'windows'
            la = '-static'
        else
            la = '-static-libgcc -static-libstdc++'
        endif
    endif

    shim_args = [
        '-DGAME_LAUNCH_NAME="' + exe_name + '"',
        '-I' + steamworks_path + '/public'
        ]

    if get_option('steam_appid') != ''
        shim_args += '-DSTEAM_APPID=' + get_option('steam_appid')
    endif

    if get_option('steamshim_debug') == true
        shim_args += '-DSTEAMSHIM_DEBUG'
        shim_ws = 'console'
    else
        shim_ws = 'windows'
    endif

    executable(meson.project_name(),
        sources: files('steamshim/steamshim_parent.cpp'),
        dependencies: steamlib,
        cpp_args: shim_args,
        link_args: la.split(),
        win_subsystem: shim_ws,
        install: (host_system != 'windows'))
endif

mkxp_exe = executable(exe_name,
    sources: global_sources,
    dependencies: global_dependencies,
    include_directories: global_include_dirs,
    install_rpath: rpath,
    link_args: global_link_args,
    cpp_args: global_args,
    objc_args: global_args,
    objcpp_args: global_args,
    win_subsystem: 'windows',
    install: (host_system != 'windows' and host_system != 'vita')
)

if host_system == 'vita'
    subdir('platform/vita')
endif
