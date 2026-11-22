#!/bin/sh
set -eu

application_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ -z "${OMP_THREAD_LIMIT:-}" ]; then
    export OMP_THREAD_LIMIT=1
fi

exec "$application_dir/drawing" "$@"
