#!/bin/sh
set -eu

if [ "$#" -ne 3 ]; then
    echo "Usage: copy-qt-svg-runtime.sh <application-dir> <qt-lib-dir> <qt-plugin-dir>" >&2
    exit 2
fi

application_dir=$1
qt_lib_dir=$2
qt_plugin_dir=$3
library_dir="$application_dir/lib"
plugin_dir="$application_dir/plugins"

if [ ! -f "$qt_lib_dir/libQt6Svg.so.6" ] \
    || [ ! -f "$qt_plugin_dir/iconengines/libqsvgicon.so" ] \
    || [ ! -f "$qt_plugin_dir/imageformats/libqsvg.so" ]; then
    if ! command -v apt-get >/dev/null 2>&1 || ! command -v dpkg-deb >/dev/null 2>&1; then
        echo "Qt SVG runtime is missing; install libqt6svg6 or use a Debian/Ubuntu build host." >&2
        exit 1
    fi

    package_dir=$(mktemp -d "${TMPDIR:-/tmp}/drawingpad-qt-svg.XXXXXX")
    trap 'rm -rf "$package_dir"' EXIT HUP INT TERM
    (
        cd "$package_dir"
        apt-get download libqt6svg6
    )
    set -- "$package_dir"/*.deb
    if [ "$#" -ne 1 ] || [ ! -f "$1" ]; then
        echo "Failed to download the Qt SVG runtime package." >&2
        exit 1
    fi

    package_root="$package_dir/root"
    dpkg-deb -x "$1" "$package_root"
    svg_library=$(find "$package_root/usr/lib" -type f -name 'libQt6Svg.so.*' -print -quit)
    svg_icon_plugin=$(find "$package_root/usr/lib" -type f -path '*/qt6/plugins/iconengines/libqsvgicon.so' -print -quit)
    svg_image_plugin=$(find "$package_root/usr/lib" -type f -path '*/qt6/plugins/imageformats/libqsvg.so' -print -quit)
    if [ -z "$svg_library" ] || [ -z "$svg_icon_plugin" ] || [ -z "$svg_image_plugin" ]; then
        echo "Downloaded Qt SVG package is missing its runtime library or plugins." >&2
        exit 1
    fi
    qt_lib_dir=$(dirname "$svg_library")
    qt_plugin_dir=$(dirname "$(dirname "$svg_icon_plugin")")
fi

mkdir -p "$library_dir" "$plugin_dir/iconengines" "$plugin_dir/imageformats"

copied_library=false
for library in "$qt_lib_dir"/libQt6Svg.so*; do
    if [ -e "$library" ] || [ -L "$library" ]; then
        cp -a "$library" "$library_dir/"
        copied_library=true
    fi
done
if [ "$copied_library" != true ]; then
    echo "Qt SVG shared libraries were not found in $qt_lib_dir." >&2
    exit 1
fi

for relative_plugin in iconengines/libqsvgicon.so imageformats/libqsvg.so; do
    source_plugin="$qt_plugin_dir/$relative_plugin"
    if [ ! -f "$source_plugin" ]; then
        echo "Qt SVG plugin was not found: $source_plugin" >&2
        exit 1
    fi
    cp -a "$source_plugin" "$plugin_dir/$relative_plugin"
done
