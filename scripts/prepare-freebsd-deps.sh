#!/bin/sh
set -eu

project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
deps_root="$project_root/bin/freebsd/15/amd64"
package_dir="$deps_root/packages"
stage_root="$deps_root/root"
marker="$deps_root/.prepared"

if [ "$(uname -s)" != "FreeBSD" ] || [ "$(uname -m)" != "amd64" ] || [ "$(uname -r | cut -d. -f1)" != "15" ]; then
    echo "This dependency bundle targets FreeBSD 15 amd64." >&2
    exit 1
fi

if ! command -v pkg >/dev/null 2>&1; then
    echo "FreeBSD pkg is required to fetch runtime packages." >&2
    exit 1
fi

if [ ! -f "$marker" ]; then
    mkdir -p "$package_dir" "$stage_root"
    pkg fetch -f -y -d -o "$package_dir" qt6-base qt6-svg tesseract

    package_count=0
    for package_file in "$package_dir"/*.pkg; do
        [ -f "$package_file" ] || continue
        data_member=$(tar -tf "$package_file" | grep -E '^data\.tar(\..*)?$' | head -n 1 || true)
        if [ -z "$data_member" ]; then
            echo "Could not find package payload in $package_file" >&2
            exit 1
        fi

        payload="$deps_root/package-data.tar"
        tar -xOf "$package_file" "$data_member" > "$payload"
        tar -xf "$payload" -C "$stage_root"
        rm -f "$payload"
        package_count=$((package_count + 1))
    done

    if [ "$package_count" -eq 0 ]; then
        echo "pkg did not download any packages into $package_dir" >&2
        exit 1
    fi

    : > "$marker"
fi

if [ ! -d "$stage_root/usr/local/lib" ]; then
    echo "The downloaded packages did not provide /usr/local/lib." >&2
    exit 1
fi
