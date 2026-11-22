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

copy_models() {
    source_dir=$1
    [ -d "$source_dir" ] || return 0

    for model in "$source_dir"/*.traineddata; do
        [ -f "$model" ] || continue
        if head -c 64 "$model" | grep -q '^version https://git-lfs.github.com/spec/v1'; then
            skipped_models=$((skipped_models + 1))
            continue
        fi
        cp -f "$model" "$destination/"
    done
}

skipped_models=0
copy_models "$project_root/bin/tessdata"
copy_models "$project_root/tessdata"

if [ -f "$project_root/bin/tessdata/LICENSE-2.0.txt" ]; then
    cp -f "$project_root/bin/tessdata/LICENSE-2.0.txt" "$destination/"
fi
if [ -f "$project_root/tessdata/LICENSE-2.0.txt" ]; then
    cp -f "$project_root/tessdata/LICENSE-2.0.txt" "$destination/"
fi

if [ "$skipped_models" -gt 0 ]; then
    echo "Skipped $skipped_models unhydrated Git LFS OCR model pointer(s)." >&2
fi
