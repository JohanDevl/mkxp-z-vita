#!/usr/bin/env python3
"""Drives the headless Vita3K (run inside the container of platform/vita/emu).

  emu.py install <mkxp-z.vpk> <ruby-stdlib.zip>   install the runtime
  emu.py game <folder> [name]                     link a game folder into ux0:
  emu.py start [--uncapped] [--precise]           boot the runtime in the background
                                                  (--precise: slow JIT, exact fault reports)
  emu.py cmd <command...>                         press/down/up/stick/wait/shot/stats
  emu.py log [n]                                  the end of boot.log
  emu.py status                                   running or not, and the last lines
  emu.py stop
"""
import os, shutil, signal, socket, subprocess, sys, time, zipfile
from pathlib import Path

ROOT = Path(os.environ.get("VITA_EMU_ROOT", "/build/emu"))
BIN = Path(os.environ.get("VITA3K", "/build/v3k/bin/Vita3K"))
FS = ROOT / "fs"
DATA = FS / "ux0/data/RPGPlayer"
APP = FS / "ux0/app/RPGP00001"
SOCK = ROOT / "ctl.sock"
PID = ROOT / "pid"
BOOTLOG = DATA / "boot.log"
EMULOG = ROOT / "vita3k.log"


def running():
    try:
        pid = int(PID.read_text())
        return pid if "Z" not in Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[0] else 0
    except (OSError, ValueError):
        return 0


def install(vpk, stdlib):
    shutil.rmtree(APP, ignore_errors=True)
    APP.mkdir(parents=True)
    zipfile.ZipFile(vpk).extractall(APP)
    # The driver modules are what the user installs next to the eboot. The
    # GLES HLE replaces them; stand-ins keep the presence checks happy.
    shutil.rmtree(DATA / "ruby", ignore_errors=True)
    DATA.mkdir(parents=True, exist_ok=True)
    zipfile.ZipFile(stdlib).extractall(DATA)
    print("installed", vpk)


def game(folder, name=None):
    folder = Path(folder).resolve()
    games = DATA / "games"
    shutil.rmtree(games, ignore_errors=True)
    games.mkdir(parents=True)
    # A copy, so that a run never writes to the source folder
    shutil.copytree(folder, games / (name or folder.name), symlinks=False)
    print("game", name or folder.name)


def start(*opts):
    if running():
        stop()
    ROOT.mkdir(parents=True, exist_ok=True)
    for f in (SOCK, BOOTLOG):
        f.unlink(missing_ok=True)
    home = ROOT / "home"
    cfgdir = ROOT / "config"
    for d in (home, cfgdir, FS):
        d.mkdir(parents=True, exist_ok=True)
    cfg = cfgdir / "config.yml"
    cfg.write_text(f"initial-setup: true\npref-path: {FS}/\nbackend-renderer: Vulkan\nshow-welcome: false\n"
                   "warn-missing-firmware: false\ncheck-for-updates: false\nlog-level: 2\nvalidation-layer: false\n"
                   "audio-backend: SDL\ndiscord-rich-presence: false\nuser-id: 00\nuser-auto-connect: true\n"
                   f"cpu-opt: {'false' if '--precise' in opts else 'true'}\n")
    # Not UTC, as in UTC the mistakes with local times do not show
    env = dict({"TZ": "Europe/Paris"}, **os.environ)
    env = dict(env, HOME=str(home), XDG_RUNTIME_DIR=str(ROOT), GLES_HLE_SOCKET=str(SOCK),
               SDL_AUDIODRIVER="dummy", LIBGL_ALWAYS_SOFTWARE="1", EGL_PLATFORM="surfaceless")
    if "--uncapped" in opts:
        env["GLES_HLE_UNCAPPED"] = "1"
    log = open(EMULOG, "wb")
    p = subprocess.Popen(["xvfb-run", "-a", "-s", "-screen 0 960x544x24", str(BIN), "-c", str(cfg), "-f", "-w", "-r", "RPGP00001"],
                         stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, env=env, start_new_session=True, cwd=ROOT)
    PID.write_text(str(p.pid))
    print("started", p.pid)


def stop():
    pid = running()
    if pid:
        try:
            os.killpg(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    subprocess.run(["pkill", "-9", "-x", "Vita3K"], check=False)
    PID.unlink(missing_ok=True)


def cmd(*words):
    s = socket.socket(socket.AF_UNIX)
    s.settimeout(120)
    try:
        s.connect(str(SOCK))
    except OSError as e:
        sys.exit(f"no control socket ({e}): is the runtime past eglInitialize?")
    s.sendall((" ".join(words) + "\n").encode())
    print(s.makefile().readline().strip())


def log(n="60"):
    if BOOTLOG.exists():
        print("\n".join(BOOTLOG.read_text(errors="replace").splitlines()[-int(n):]))


def status():
    print("running" if running() else "stopped")
    log("5")


if __name__ == "__main__":
    fns = {"install": install, "game": game, "start": start, "stop": stop, "cmd": cmd, "log": log, "status": status}
    if len(sys.argv) < 2 or sys.argv[1] not in fns:
        sys.exit(__doc__)
    fns[sys.argv[1]](*sys.argv[2:])
