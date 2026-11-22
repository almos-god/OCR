#!/bin/sh
set -eu

if [ "$#" -ne 2 ]; then
    echo "Usage: bundle-freebsd-runtime.sh <application-dir> <staged-root>" >&2
    exit 2
fi

application_dir=$1
staged_root=$2
project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
library_dir="$application_dir/lib"
plugin_source="$staged_root/usr/local/lib/qt6/plugins"

mkdir -p "$library_dir"

for source_dir in "$staged_root/usr/local/lib" "$staged_root/usr/local/lib/qt6"; do
    [ -d "$source_dir" ] || continue
    for library in "$source_dir"/*.so*; do
        [ -e "$library" ] || continue
        cp -a "$library" "$library_dir/"
    done
done

if [ -d "$plugin_source" ]; then
    mkdir -p "$library_dir/qt6/plugins"
    cp -a "$plugin_source"/. "$library_dir/qt6/plugins/"
fi

license_source="$staged_root/usr/local/share/licenses"
if [ -d "$license_source" ]; then
    mkdir -p "$application_dir/licenses/freebsd"
    cp -a "$license_source"/. "$application_dir/licenses/freebsd/"
fi

has_tesseract=false
for library in "$library_dir"/libtesseract.so*; do
    if [ -e "$library" ]; then
        has_tesseract=true
        break
    fi
done
if [ "$has_tesseract" != true ]; then
    echo "Bundled Tesseract library was not found in $library_dir." >&2
    exit 1
fi

if [ ! -d "$project_root/bin/tessdata" ]; then
    echo "Project OCR models are missing: $project_root/bin/tessdata" >&2
    exit 1
fi

sh "$project_root/scripts/copy-tessdata.sh" "$application_dir"

cat > "$application_dir/qt.conf" <<'EOF'
[Paths]
Prefix = .
Libraries = lib
Plugins = lib/qt6/plugins
EOF

cp -f "$project_root/scripts/run-drawing.sh" "$application_dir/run-drawing.sh"
chmod +x "$application_dir/run-drawing.sh"

"$project_root/scripts/prepare-translation-assets.sh" "$application_dir"
