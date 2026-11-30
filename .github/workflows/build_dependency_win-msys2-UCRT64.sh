#!/usr/bin/env bash

# Build dependencies for MSYS2 (Windows)
# Converted from Ubuntu 22.04 apt-get script
# Run this script inside an MSYS2 MINGW64 shell (or UCRT64)

# Make pacman downloads resilient to flaky mirrors:
#  - curl retries each file and resumes partial downloads
#  - the download timeout is disabled so slow mirrors do not abort a transfer
if ! grep -q '^XferCommand' /etc/pacman.conf; then
    sed -i '/^\[options\]/a XferCommand = /usr/bin/curl -fL -C - --retry 5 --retry-delay 5 --retry-all-errors --connect-timeout 30 %u -o %o' /etc/pacman.conf
fi
if ! grep -q '^DisableDownloadTimeout' /etc/pacman.conf; then
    sed -i '/^\[options\]/a DisableDownloadTimeout' /etc/pacman.conf
fi

# Retry a command a few times with a growing backoff
retry() {
    local attempt
    for attempt in 1 2 3 4; do
        "$@" && return 0
        echo "Command failed (attempt ${attempt}/4): $*" >&2
        sleep $((attempt * 20))
    done
    return 1
}

# The system is already updated by msys2/setup-msys2 (update: true), so no
# second full upgrade (pacman -Syu) is needed here.
# Latest gcc-16 is not yet stable. Pacman can only install the rolling version. So comment it out
#    mingw-w64-ucrt-x86_64-toolchain \

# This is for code compilation
retry pacman -S --noconfirm --needed \
    autoconf \
    automake \
    libtool \
    bison \
    ccache \
    base-devel \
    mingw-w64-ucrt-x86_64-autotools \
    mingw-w64-ucrt-x86_64-cmake \
    mingw-w64-ucrt-x86_64-ctags \
    curl \
    mingw-w64-ucrt-x86_64-doxygen \
    flex \
    mingw-w64-ucrt-x86_64-fontconfig \
    gdb \
    git \
    gperf \
    gawk \
    mingw-w64-ucrt-x86_64-git \
    mingw-w64-ucrt-x86_64-cairo \
    mingw-w64-ucrt-x86_64-libevent \
    mingw-w64-ucrt-x86_64-libffi \
    mingw-w64-ucrt-x86_64-fontconfig \
    ncurses-devel \
    mingw-w64-ucrt-x86_64-readline \
    mingw-w64-ucrt-x86_64-libxml2 \
    mingw-w64-ucrt-x86_64-make \
    perl \
    mingw-w64-ucrt-x86_64-pkg-config \
    mingw-w64-ucrt-x86_64-python3 \
    mingw-w64-ucrt-x86_64-python \
    mingw-w64-ucrt-x86_64-python-pip \
    mingw-w64-ucrt-x86_64-python-setuptools \
    mingw-w64-ucrt-x86_64-flexdll \
    mingw-w64-ucrt-x86_64-qt5-base \
    mingw-w64-ucrt-x86_64-tcl \
    mingw-w64-ucrt-x86_64-tcllib \
    texinfo \
    wget \
    zip \
    mingw-w64-ucrt-x86_64-swig \
    expect \
    mingw-w64-ucrt-x86_64-lld \
    mingw-w64-ucrt-x86_64-clang \
    mingw-w64-ucrt-x86_64-boost-libs \
    libreadline-devel \
    zlib-devel \
    mingw-w64-ucrt-x86_64-eigen3 \
    openssl-devel \
    mingw-w64-ucrt-x86_64-zlib \
    mingw-w64-ucrt-x86_64-graphviz \
    mingw-w64-ucrt-x86_64-qt5 \
    mingw-w64-ucrt-x86_64-qt-installer-framework \
    mingw-w64-ucrt-x86_64-capnproto \
    mingw-w64-ucrt-x86_64-wineditline \
    mingw-w64-ucrt-x86_64-gtest \
    mingw-w64-ucrt-x86_64-openssl

# This is for openfpga regression tests
retry pacman -S --noconfirm --needed \
    mingw-w64-ucrt-x86_64-gtkwave \
    mingw-w64-ucrt-x86_64-iverilog
