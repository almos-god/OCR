#!/bin/sh
set -eu

project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
build_dir="$project_root/build/freebsd-15-amd64"

"$project_root/scripts/prepare-freebsd-deps.sh"

if ! command -v qmake6 >/dev/null 2>&1; then
    echo "qmake6 is required to build the Qt application." >&2
    exit 1
fi

if ! command -v make >/dev/null 2>&1; then
    echo "make is required to build the Qt application." >&2
    exit 1
fi

if ! command -v pkg-config >/dev/null 2>&1; then
    echo "pkg-config is required to link the downloaded Tesseract library." >&2
    exit 1
fi

deps_root="$project_root/bin/freebsd/15/amd64/root"
export PKG_CONFIG_SYSROOT_DIR="$deps_root"
export PKG_CONFIG_LIBDIR="$deps_root/usr/local/libdata/pkgconfig:$deps_root/usr/local/lib/pkgconfig"

mkdir -p "$build_dir"
cd "$build_dir"
qmake6 "$project_root/drawing.pro"
make -j"$(sysctl -n hw.ncpu)"
