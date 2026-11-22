#!/bin/sh
set -eu

if [ "$#" -ne 1 ]; then
    echo "Usage: prepare-translation-assets.sh <application-dir>" >&2
    exit 2
fi

project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
application_dir=$1
translation_dir="$application_dir/translation"
build_root="$project_root/build/translation-deps"
source_root="$build_root/src"
install_root="$build_root/install"
model_dir="$translation_dir/nllb-200-distilled-600M-ct2-int8"
model_revision="302d78f00e6fdb50a1064059df7c392b735e9d05"
model_base="https://huggingface.co/JustFrederik/nllb-200-distilled-600M-ct2-int8/resolve/$model_revision"

for tool in cmake curl tar; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "$tool is required to prepare offline translation assets." >&2
        exit 1
    fi
done
qmake_command=qmake
if command -v qmake6 >/dev/null 2>&1; then
    qmake_command=qmake6
fi
if ! command -v make >/dev/null 2>&1; then
    echo "make is required to build the native translation worker." >&2
    exit 1
fi

mkdir -p "$source_root" "$install_root" "$translation_dir/include" \
    "$translation_dir/lib" "$model_dir"

fetch_source() {
    name=$1
    url=$2
    source_dir="$source_root/$name"
    if [ -d "$source_dir" ]; then
        return
    fi

    archive="$build_root/$name.tar.gz"
    temporary_dir="$source_root/$name.tmp"
    mkdir -p "$temporary_dir"
    curl --http1.1 --fail --location --retry 5 --retry-all-errors \
        --retry-delay 2 --max-time 300 --output "$archive" "$url"
    tar -xzf "$archive" --strip-components=1 -C "$temporary_dir"
    mv "$temporary_dir" "$source_dir"
    rm -f "$archive"
}

fetch_asset() {
    url=$1
    destination=$2
    expected_sha256=$3
    if [ ! -f "$destination" ]; then
        temporary_file="$destination.download"
        curl --http1.1 --fail --location --continue-at - \
            --retry 5 --retry-all-errors \
            --retry-delay 2 --max-time 300 --output "$temporary_file" "$url"
        mv "$temporary_file" "$destination"
    fi

    if [ -n "$expected_sha256" ]; then
        if command -v sha256sum >/dev/null 2>&1; then
            actual_sha256=$(sha256sum "$destination" | awk '{print $1}')
        elif command -v shasum >/dev/null 2>&1; then
            actual_sha256=$(shasum -a 256 "$destination" | awk '{print $1}')
        elif command -v sha256 >/dev/null 2>&1; then
            actual_sha256=$(sha256 -q "$destination")
        else
            echo "A SHA-256 utility is required to verify translation models." >&2
            exit 1
        fi
        if [ "$actual_sha256" != "$expected_sha256" ]; then
            echo "SHA-256 mismatch for $(basename "$destination")." >&2
            exit 1
        fi
    fi
}

fetch_submodule() {
    destination=$1
    url=$2
    if [ -f "$destination/CMakeLists.txt" ]; then
        return
    fi

    archive="$build_root/$(basename "$destination").tar.gz"
    curl --http1.1 --fail --location --retry 5 --retry-all-errors \
        --retry-delay 2 --max-time 300 --output "$archive" "$url"
    mkdir -p "$destination"
    tar -xzf "$archive" --strip-components=1 -C "$destination"
    rm -f "$archive"
}

fetch_source "ctranslate2" \
    "https://github.com/OpenNMT/CTranslate2/archive/refs/tags/v4.6.0.tar.gz"
fetch_source "sentencepiece" \
    "https://github.com/google/sentencepiece/archive/refs/tags/v0.2.0.tar.gz"
fetch_source "fastText" \
    "https://github.com/facebookresearch/fastText/archive/refs/tags/v0.9.2.tar.gz"
fetch_submodule "$source_root/ctranslate2/third_party/spdlog" \
    "https://github.com/gabime/spdlog/archive/76fb40d95455f249bd70824ecfcae7a8f0930fa3.tar.gz"
fetch_submodule "$source_root/ctranslate2/third_party/cpu_features" \
    "https://github.com/google/cpu_features/archive/8a494eb1e158ec2050e5f699a504fbc9b896a43b.tar.gz"
fetch_submodule "$source_root/ctranslate2/third_party/ruy" \
    "https://github.com/google/ruy/archive/363f252289fb7a1fba1703d99196524698cb884d.tar.gz"
fetch_submodule "$source_root/ctranslate2/third_party/ruy/third_party/cpuinfo" \
    "https://github.com/pytorch/cpuinfo/archive/082deffc80ce517f81dc2f3aebe6ba671fcd09c9.tar.gz"
sed 's/ -march=native//' "$source_root/fastText/CMakeLists.txt" \
    > "$source_root/fastText/CMakeLists.txt.tmp"
mv "$source_root/fastText/CMakeLists.txt.tmp" "$source_root/fastText/CMakeLists.txt"
if ! grep -q '#include <cstdint>' "$source_root/fastText/src/args.cc"; then
    sed '/#include "args.h"/a\
#include <cstdint>
' "$source_root/fastText/src/args.cc" > "$source_root/fastText/src/args.cc.tmp"
    mv "$source_root/fastText/src/args.cc.tmp" "$source_root/fastText/src/args.cc"
fi

build_and_install() {
    name=$1
    shift
    source_dir="$source_root/$name"
    build_dir="$build_root/$name-build"
    cmake -S "$source_dir" -B "$build_dir" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$install_root" \
        -DBUILD_SHARED_LIBS=ON \
        "$@"
    cmake --build "$build_dir" --parallel
    cmake --install "$build_dir"
}

if [ ! -f "$install_root/.ctranslate2-ready" ]; then
    build_and_install "ctranslate2" \
        -DWITH_MKL=OFF \
        -DWITH_DNNL=OFF \
        -DWITH_OPENBLAS=OFF \
        -DWITH_RUY=ON \
        -DWITH_CUDA=OFF \
        -DOPENMP_RUNTIME=NONE \
        -DBUILD_TESTS=OFF \
        -DBUILD_CLI=OFF
    : > "$install_root/.ctranslate2-ready"
fi

if [ ! -f "$install_root/.sentencepiece-ready" ]; then
    build_and_install "sentencepiece" \
        -DSPM_ENABLE_SHARED=ON \
        -DSPM_ENABLE_TCMALLOC=OFF \
        -DSPM_USE_BUILTIN_PROTOBUF=ON \
        -DSPM_BUILD_TEST=OFF
    : > "$install_root/.sentencepiece-ready"
fi

if [ ! -f "$install_root/.fasttext-ready" ]; then
    build_and_install "fastText" -DBUILD_TESTS=OFF
    : > "$install_root/.fasttext-ready"
fi

fetch_asset "$model_base/model.bin?download=true" \
    "$model_dir/model.bin" \
    "ed1beaf75134de7505315a5223162f56acff397eff6b50638a500d3936fe707b"
fetch_asset "$model_base/config.json?download=true" "$model_dir/config.json" \
    "0c2f6fa2057c7264d052fb4a62ba3476eeae70487acddfa8e779a53a00cbf44c"
fetch_asset "$model_base/shared_vocabulary.txt?download=true" \
    "$model_dir/shared_vocabulary.txt" \
    "a132a83330f45514c2476eb81d1d69b3c41762264d16ce0a7ea982e5d6c728e5"
fetch_asset "$model_base/sentencepiece.bpe.model?download=true" \
    "$model_dir/sentencepiece.bpe.model" \
    "14bb8dfb35c0ffdea7bc01e56cea38b9e3d5efcdcb9c251d6b40538e1aab555a"
fetch_asset "https://dl.fbaipublicfiles.com/fasttext/supervised-models/lid.176.ftz" \
    "$translation_dir/lid.176.ftz" \
    "8f3472cfe8738a7b6099e8e999c3cbfae0dcd15696aac7d7738a8039db603e83"

cp -a "$install_root/include/." "$translation_dir/include/"
cp -a "$install_root/lib/." "$translation_dir/lib/"
if [ -d "$install_root/bin" ]; then
    for runtime_library in "$install_root"/bin/*.dll; do
        [ -f "$runtime_library" ] || continue
        cp -f "$runtime_library" "$translation_dir/lib/"
    done
fi

worker_build="$build_root/worker-build"
mkdir -p "$worker_build"
cd "$worker_build"
"$qmake_command" "$project_root/translation_worker.pro" \
    "TRANSLATION_DEPS_ROOT=$install_root" \
    "TRANSLATION_OUTPUT_DIR=$translation_dir"
make -j"${NUMBER_OF_PROCESSORS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}"

cat > "$translation_dir/NLLB-LICENSE.txt" <<'EOF'
The NLLB-200 distilled model is distributed under CC BY-NC 4.0.
Model: facebook/nllb-200-distilled-600M
Converted CTranslate2 model: JustFrederik/nllb-200-distilled-600M-ct2-int8
License: https://creativecommons.org/licenses/by-nc/4.0/
Attribution and non-commercial-use terms apply to the model weights.
EOF
cat > "$translation_dir/FASTTEXT-LICENSE.txt" <<'EOF'
fastText source and language identification model:
https://github.com/facebookresearch/fastText
The language identification model is distributed under CC BY-SA 3.0.
EOF
cp -f "$source_root/ctranslate2/LICENSE" "$translation_dir/CTRANSLATE2-LICENSE.txt"
cp -f "$source_root/sentencepiece/LICENSE" "$translation_dir/SENTENCEPIECE-LICENSE.txt"
cp -f "$source_root/fastText/LICENSE" "$translation_dir/FASTTEXT-SOURCE-LICENSE.txt"
