#!/bin/sh
set -eu

if [ "$#" -ne 1 ]; then
    echo "Usage: copy-tessdata.sh <application-dir>" >&2
    exit 2
fi

project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
application_dir=$1
destination="$application_dir/tessdata"
mkdir -p "$destination"

# 原地构建时（application_dir == project_root），source 与 destination 是同一目录，
# 直接跳过，否则 cp 会因“同一文件”报错并中断整个 post-link 链（进而导致 SVG 运行时等未被复制）。
destination_abs=$(CDPATH= cd -- "$destination" && pwd)

abs_dir() {
    CDPATH= cd -- "$1" && pwd
}

copy_models() {
    source_dir=$1
    [ -d "$source_dir" ] || return 0
    if [ "$(abs_dir "$source_dir")" = "$destination_abs" ]; then
        return 0
    fi

    for model in "$source_dir"/*.traineddata; do
        [ -f "$model" ] || continue
        if head -c 64 "$model" | grep -q '^version https://git-lfs.github.com/spec/v1'; then
            skipped_models=$((skipped_models + 1))
            continue
        fi
        cp -f "$model" "$destination/"
    done
}

copy_license() {
    source_file=$1
    [ -f "$source_file" ] || return 0
    if [ "$(abs_dir "$(dirname "$source_file")")" = "$destination_abs" ]; then
        return 0
    fi
    cp -f "$source_file" "$destination/LICENSE-2.0.txt"
}

skipped_models=0
copy_models "$project_root/bin/tessdata"
copy_models "$project_root/tessdata"

copy_license "$project_root/bin/tessdata/LICENSE-2.0.txt"
copy_license "$project_root/tessdata/LICENSE-2.0.txt"

if [ "$skipped_models" -gt 0 ]; then
    echo "Skipped $skipped_models unhydrated Git LFS OCR model pointer(s)." >&2
fi