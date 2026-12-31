# Build and run environment of the headless Vita3K used by platform/vita/emu.
FROM ubuntu:26.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends \
        ca-certificates git cmake ninja-build pkg-config clang clang-tools lld llvm ccache \
        curl zip unzip python3 xvfb xauth gdb \
        libssl-dev libgl1-mesa-dev libegl1-mesa-dev libgles2-mesa-dev libegl1 libgl1-mesa-dri \
        mesa-vulkan-drivers libvulkan1 libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
        libxfixes-dev libxi-dev libxss-dev libxtst-dev libwayland-dev wayland-protocols \
        libxkbcommon-dev libdrm-dev libgbm-dev libdbus-1-dev libibus-1.0-dev libudev-dev \
        libasound2-dev libpulse-dev libdecor-0-dev \
    && rm -rf /var/lib/apt/lists/* \
    && git config --system --add safe.directory '*'
