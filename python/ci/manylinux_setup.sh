#!/bin/bash
# Build requirements inside the manylinux_2_28 container (AlmaLinux 8): what GLFW and vcpkg need,
# and vcpkg itself at the baseline of vcpkg.json. Run by cibuildwheel (pyproject.toml).
set -euo pipefail
cd "$(dirname "$0")/../.."

dnf install -y -q epel-release dnf-plugins-core
dnf config-manager --set-enabled powertools
dnf install -y -q zip unzip tar curl git perl-core pkgconfig autoconf autoconf-archive automake libtool ninja-build \
    mesa-libGL-devel mesa-libGLU-devel libglvnd-devel libX11-devel libXrandr-devel \
    libXinerama-devel libXcursor-devel libXi-devel libXext-devel libxkbcommon-devel \
    wayland-devel wayland-protocols-devel extra-cmake-modules

baseline=$(sed -nE 's/.*"builtin-baseline": *"([0-9a-f]+)".*/\1/p' vcpkg.json)
git clone --quiet https://github.com/microsoft/vcpkg.git /opt/vcpkg
git -C /opt/vcpkg checkout --quiet "$baseline"
/opt/vcpkg/bootstrap-vcpkg.sh -disableMetrics
mkdir -p .vcpkg-cache
gcc --version | head -1
