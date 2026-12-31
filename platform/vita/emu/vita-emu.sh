#!/bin/bash
# Builds and runs the port on this machine, without a console.
#
#   vita-emu.sh setup            containers, dependencies, emulator (first time)
#   vita-emu.sh build            build the VPK and install it in the emulator
#   vita-emu.sh smoke            run the engine checks, print the result
#   vita-emu.sh game <folder>    copy a game in and start it
#   vita-emu.sh shot <out.png>   screenshot
#   vita-emu.sh <emu.py args>    start, stop, status, log 50, cmd press cross 4 20
#
# Two containers do the work: mkxpz-vita-sdk (engine) and mkxpz-vita-emu
# (headless Vita3K). Sources of the emulator go to $VITA_LAB.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
LAB="${VITA_LAB:-$HOME/.cache/mkxpz-vita-lab}"
VITA3K_COMMIT=51b2c0be542a3367ff73aa56a885900555b58578
SDK="${VITA_SDK_CONTAINER:-mkxpz-vita-sdk}"
EMU="${VITA_EMU_CONTAINER:-mkxpz-vita-emu}"
EMU_IMAGE=mkxpz-vita-emu

emu() { docker exec "$EMU" python3 /work/platform/vita/emu/emu.py "$@"; }

setup() {
    mkdir -p "$LAB"
    if [ ! -d "$LAB/Vita3K" ]; then
        git init -q "$LAB/Vita3K"
        git -C "$LAB/Vita3K" remote add origin https://github.com/Vita3K/Vita3K.git
        git -C "$LAB/Vita3K" fetch -q --depth 1 origin "$VITA3K_COMMIT"
        git -C "$LAB/Vita3K" checkout -q FETCH_HEAD
        git -C "$LAB/Vita3K" submodule update -q --init --recursive --depth 1 --jobs 8
        git -C "$LAB/Vita3K" apply "$HERE/vita3k.patch"
    fi

    docker build -q -t "$EMU_IMAGE" "$HERE"
    docker inspect "$SDK" >/dev/null 2>&1 ||
        docker run -d --name "$SDK" -v "$ROOT:/work" -v "$LAB:/lab" -v mkxpz-vita-deps:/deps \
            -e DEPS_WORKDIR=/deps -w /work vitasdk/vitasdk sleep infinity
    docker inspect --type container "$EMU" >/dev/null 2>&1 ||
        docker run -d --name "$EMU" --shm-size 1g -v "$ROOT:/work" -v "$LAB:/lab" \
            -v mkxpz-vita-emu:/build "$EMU_IMAGE" sleep infinity
    docker start "$SDK" "$EMU" >/dev/null

    docker exec -e DEBIAN_FRONTEND=noninteractive "$SDK" bash -c '
        apt-get update -qq
        apt-get install -y -qq ruby-full autoconf automake libtool bison xxd curl file zip unzip \
            meson ninja-build git cmake pkg-config ffmpeg >/dev/null
        git config --global --add safe.directory "*"
        platform/vita/build-deps.sh'
    docker exec -e CCACHE_DIR=/build/ccache "$EMU" bash -c '
        cmake -S /lab/Vita3K -B /build/v3k -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_LTO=NEVER \
            -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DVITA3K_HEADLESS=ON -DVITA3K_FORCE_CUSTOM_BOOST=ON \
            -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld
        ninja -C /build/v3k vita3k'
}

build() {
    docker exec "$SDK" platform/vita/build.sh build-vita
    emu install /work/build-vita/platform/vita/mkxp-z.vpk /work/build-vita/platform/vita/ruby-stdlib.zip
}

smoke() {
    docker exec "$SDK" bash -c 'rm -rf /lab/smoke; ruby platform/vita/emu/smoke/make_project.rb /lab/smoke'
    emu game /lab/smoke
    emu start
    for _ in $(seq 60); do
        sleep 1
        log="$(emu log 400)"
        case "$log" in *"TEST summary"*) break ;; esac
    done
    sleep 1
    grep -E 'TEST (FAIL|summary)' <<<"$log"
    grep -q 'summary: 0 failure' <<<"$log" || return 1

    # The first press closes the message box
    for button in cross cross circle square triangle start select l r; do
        emu cmd press "$button" 4 20 >/dev/null
    done
    emu log 400 | grep -o 'INPUT .' | sort | uniq | tr '\n' ' '
    [ "$(emu log 400 | grep -o 'INPUT .' | sort -u | wc -l)" -eq 7 ] || { echo "a button is missing"; return 1; }
    echo "all buttons ok"
}

case "${1:-}" in
    setup|build|smoke) "$1" ;;
    game)
        name="$(basename "$2")"
        docker exec "$EMU" bash -c 'rm -rf /build/games && mkdir -p /build/games'
        docker cp -q "$2" "$EMU:/build/games/"
        emu game "/build/games/$name"
        emu start
        ;;
    shot)
        emu cmd shot /build/shot.png
        sleep 0.5
        docker cp -q "$EMU:/build/shot.png" "$2"
        ;;
    "") sed -n '2,14p' "$0"; exit 1 ;;
    *) emu "$@" ;;
esac
