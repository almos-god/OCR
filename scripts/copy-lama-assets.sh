#!/bin/sh
set -eu

# 将 LaMa 模型（model.onnx + 外部权重 model.data）与 ONNX Runtime 动态库
# 拷贝到输出目录，供运行目录下的 drawing 在启动时按相对路径加载。
# 用法: copy-lama-assets.sh <application-dir>

if [ "$#" -ne 1 ]; then
    echo "Usage: copy-lama-assets.sh <application-dir>" >&2
    exit 2
fi

project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
application_dir=$1

mkdir -p "$application_dir/models" "$application_dir/lib"

abs_dir() {
    CDPATH= cd -- "$1" 2>/dev/null && pwd
}

# 模型：原位构建时（application_dir == project_root）源与目标同目录，跳过。
models_src="$project_root/models"
models_dst="$application_dir/models"
if [ -d "$models_src" ] && [ "$(abs_dir "$models_src")" != "$(abs_dir "$models_dst")" ]; then
    for m in "$models_src"/model.onnx "$models_src"/model.data; do
        if [ -f "$m" ]; then
            cp -f "$m" "$models_dst/"
        fi
    done
fi

# ONNX Runtime 动态库：保留 SONAME 软链（-d 保留链接本身）。
for f in libonnxruntime.so libonnxruntime.so.1 libonnxruntime.so.1.32.0; do
    src="$project_root/third_party/onnxruntime/lib/$f"
    if [ -e "$src" ] || [ -L "$src" ]; then
        cp -d "$src" "$application_dir/lib/"
    fi
done