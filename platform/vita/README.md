# mkxp-z on PlayStation Vita

This directory holds the Vita target for mkxp-z: a Meson cross file, the
dependency bootstrap, VPK packaging, a test bench and this note. The port
strategy and decision register live in the parent project:
[RPG-Player](https://github.com/JohanDevl/RPG-Player) (PRD §5, §12).

## Installing on a console

The console needs taiHEN/HENkaku with unsafe homebrew enabled.

1. Install `mkxp-z.vpk` with VitaShell. Copying its files over an older install is
   not enough: the console then keeps the old memory budget, 109 MiB smaller, and
   large games do not fit. The engine says so at the start.
2. Extract `ruby-stdlib.zip` and copy its `ruby` folder to `ux0:data/RPGPlayer/ruby/`.
   Replace the old one when the VPK is updated: both come from the same build.
3. Copy the PVR_PSP2 v3.9 modules (`libGLESv2.suprx`, `libIMGEGL.suprx`,
   `libgpu_es4_ext.suprx`, `libpvrPSP2_WSEGL.suprx`, `libpvr2d.suprx`) to
   `ur0:data/external/`, from its
   [releases](https://github.com/GrapheneCt/PVR_PSP2/releases). They are not in
   this tree nor in the VPK: they are a port of Imagination's proprietary driver,
   and "distributed on GitHub" is not "licensed for redistribution".
4. `ur0:data/external/libshacccg.suprx` is needed too (ShaRKBR33D installs it).
5. Copy the game folder (the one with `Game.ini`) to `ux0:data/RPGPlayer/games/`.
   Archives extracted on a Mac can have decomposed accents in file names; the
   first start renames those files to what the game asks for.

| Path under `ux0:data/RPGPlayer/` | Content |
|---|---|
| `games/<folder>/` | the games |
| `saves/<game title>/` | saves, key bindings, the user's `mkxp.json` |
| `config/boot.json` | `{"game": "<folder>"}` picks the game to start |
| `config/gpu.txt` | GPU settings measured by the first start |
| `boot.log`, `boot.prev.log` | log of this run and of the previous one |

Buttons: cross confirms (C), circle cancels (B), triangle X, START opens the
menu (A), SELECT Z, L/R page, the right stick is X/Y, d-pad or left stick move.

Script errors are shown on screen and written to `boot.log`, with the original
exception when the game's scripts wrap it in another one.

## Building

```bash
platform/vita/emu/vita-emu.sh setup    # Docker: SDK, dependencies, emulator
platform/vita/emu/vita-emu.sh build    # VPK in build-vita/platform/vita/
```

Inside an existing VitaSDK, `build-deps.sh` then `build.sh` do the same.

| File | Purpose |
|---|---|
| `vita-cross.txt` | Meson cross file for VitaSDK (`arm-vita-eabi`, `-Wl,-q`) |
| `build-deps.sh` | PVR_PSP2 headers and stubs, SDL2 (PVR backend), SDL2_sound, uchardet, fluidlite, ruby |
| `patches/` | Patches applied to the pinned Ruby commit, one problem each |
| `build.sh` | `meson setup` + `meson compile`, produces the VPK and the stdlib |
| `meson.build` | VPK packaging (`vita-elf-create`, `vita-make-fself`, `make-vpk.sh`) |
| `emu/` | The test bench below |

The interpreter is **Ruby 3.1**, the version Essentials v20+ games ship, from
[JohanDevl/ruby3.1-vita](https://github.com/JohanDevl/ruby3.1-vita). Set
`MRI_VERSION=2.7` for both scripts to fall back to the 2.7 scaffold (it needs
autoconf 2.69).

## Test bench

`emu/` runs the real VPK in a headless [Vita3K](https://vita3k.org), with the
PVR driver replaced by an implementation of its GLES2/EGL exports on top of the
host's Mesa (`vita3k.patch`). Buttons, screenshots and statistics go through a
socket.

```bash
platform/vita/emu/vita-emu.sh smoke                    # engine checks
platform/vita/emu/vita-emu.sh game ~/Games/MyGame      # any game folder
platform/vita/emu/vita-emu.sh cmd press cross 4 20     # 4 frames down, 20 up
platform/vita/emu/vita-emu.sh shot /tmp/screen.png
platform/vita/emu/vita-emu.sh log 50
```

`emu/essentials/` fills a checkout of
[Pokémon Essentials](https://github.com/Maruno17/pokemon-essentials) with
synthetic maps, images and sounds, to play its scripts for real.

What it does not cover: the PVR driver itself and its shader compiler, the speed
of the console, and the exact amount of memory a given console grants.

## Known limits

- Only the main Ruby thread can use bitmaps, sprites and `Graphics`: the GL
  context belongs to it. Other threads can do anything else.
- `HTTPLite` raises on use, there is no network support.
- No 2.7 build has been tested since the switch to Ruby 3.1.

## Memory

`param.sfo` asks for the extended budget. `src/vita/vita-mem.cpp` sizes the
newlib heap (Ruby and the engine) to what is free at start minus what the GPU
driver, the thread stacks and the fiber stacks need, and logs it.

## Render targets

The console gives a program a few dozen GPU sync objects. The driver makes one for
every texture and every vertex buffer, and three for a render target, so a few
sprites use them up and no render target can be made any more; the driver calls
that "out of memory". `src/vita/vita-sync.cpp` hooks the driver's modules with
taiHEN, so that only render targets get one.

The driver also keeps a render target for every texture that was ever drawn to.
`src/vita/vita-targets.cpp` keeps 16 at most (fewer if the console refuses one) and
takes the oldest one away from its texture, without losing the contents: they are
read and uploaded again. How to do that fastest depends on the driver, so the first
start tries several ways, restarts a few times and keeps the best in
`config/gpu.txt`. Delete that file to measure again; `probe.log` has the results.

The emulator has neither limit by itself: `GLES_HLE_MAX_RT` sets how many render
targets textures can have (7 by default), `GLES_HLE_MAX_SYNC` how many sync objects
the driver can make without the hooks (38 behaves like the console).

## Speed

`boot.log` has a `speed:` line every minute, and a `slow:` line for each frame over
250 ms that tells what it spent its time on (`src/vita/vita-cost.h`). The emulator
shows how much work there is, not how long it takes on the console:

- A draw call costs about 0.1 ms with this driver, and Essentials makes a sprite of
  every tile. `src/display/gl/spritebatch.cpp` draws sprites that follow each other
  with the same texture and effects in one call.
- Looking up a missing file means reading its folder. `src/vita/vita-io.cpp` answers
  for `Graphics` and `Audio` from the list of files made at the start.
- Pictures that were released unchanged are taken back from the texture pool instead
  of being decoded again, and `GC.start` only does a full collection when memory
  is short, or after half an hour.
- Files are read 64 KiB at a time: some decoders ask for single bytes.
- The driver's copies of uploaded textures are freed after 8 ms instead of a second
  (`src/vita/vita-gl.cpp`); a scene with many big pictures ran out of memory.

## Licensing

GPLv2+ like the rest of mkxp-z. `enable-https=false` keeps mkxp-z's own
HTTPS/OpenSSL dependency out (PRD §10.3), and the Ruby 3.1 build excludes the
openssl extension, so no OpenSSL code reaches the binary. (The legacy 2.7
scaffold still links libcrypto.) No Sony or Imagination proprietary binaries
are in this tree.

Portions of the platform approach are informed by
[LiEnby/mkxp-vita](https://github.com/LiEnby/mkxp-vita) (GPL-2.0), read as a
reference map; and the 2.7 scaffold is
[sinister-kid/ruby2.7-vita](https://github.com/sinister-kid/ruby2.7-vita).
