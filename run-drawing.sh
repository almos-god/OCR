#!/bin/sh
set -eu

application_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ -z "${OMP_THREAD_LIMIT:-}" ]; then
    export OMP_THREAD_LIMIT=1
fi

if [ -d "$application_dir/lib" ]; then
    if [ "$(uname -s)" = "Darwin" ]; then
        export DYLD_LIBRARY_PATH="$application_dir/lib${DYLD_LIBRARY_PATH:+:$DYLD_LIBRARY_PATH}"
    else
        export LD_LIBRARY_PATH="$application_dir/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    fi
fi
if [ -d "$application_dir/plugins" ]; then
    export QT_PLUGIN_PATH="$application_dir/plugins${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
fi

exec "$application_dir/drawing" "$@"
