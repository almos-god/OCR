param(
    [Parameter(Mandatory = $true)][string]$ApplicationDir,
    [string]$CCompiler = "",
    [string]$CxxCompiler = ""
)

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $PSScriptRoot
$translationDir = Join-Path $ApplicationDir "translation"
$buildRoot = Join-Path $projectRoot "build\translation-deps"
$sourceRoot = Join-Path $buildRoot "src"
$installRoot = Join-Path $buildRoot "install"
$modelDir = Join-Path $translationDir "nllb-200-distilled-600M-ct2-int8"
$modelRevision = "302d78f00e6fdb50a1064059df7c392b735e9d05"
$modelBase = "https://hf-mirror.com/JustFrederik/nllb-200-distilled-600M-ct2-int8/resolve/$modelRevision"
$makeCommand = ""
$cmakeGenerator = ""
if ($CCompiler -match "(?i)(^|[\\/])gcc(\.exe)?$") {
    $makeCommand = "mingw32-make.exe"
    $cmakeGenerator = "MinGW Makefiles"
} elseif ($CCompiler -match "(?i)(^|[\\/])cl(\.exe)?$") {
    $makeCommand = "nmake.exe"
    $cmakeGenerator = "NMake Makefiles"
}

foreach ($tool in @("cmake", "curl.exe", "tar.exe", "qmake.exe")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "$tool is required to prepare offline translation assets."
    }
}

New-Item -ItemType Directory -Force -Path $sourceRoot, $installRoot,
    (Join-Path $translationDir "include"), (Join-Path $translationDir "lib"), $modelDir | Out-Null

function Fetch-Source([string]$Name, [string]$Url) {
    $sourceDir = Join-Path $sourceRoot $Name
    if (Test-Path $sourceDir) {
        return
    }

    $archive = Join-Path $buildRoot "$Name.tar.gz"
    $temporaryDir = Join-Path $sourceRoot "$Name.tmp"
    New-Item -ItemType Directory -Force -Path $temporaryDir | Out-Null
    & curl.exe --http1.1 --fail --location --retry 5 --retry-all-errors `
        --retry-delay 2 --max-time 300 --output $archive $Url
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to download $Name source."
    }
    & tar.exe -xzf $archive --strip-components=1 -C $temporaryDir
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to extract $Name source."
    }
    Move-Item $temporaryDir $sourceDir
    Remove-Item $archive -Force
}

function Build-AndInstall([string]$Name, [string[]]$Options) {
    $sourceDir = Join-Path $sourceRoot $Name
    $buildDir = Join-Path $buildRoot "$Name-build"
    $arguments = @(
        "-S", $sourceDir, "-B", $buildDir,
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_INSTALL_PREFIX=$installRoot",
        "-DBUILD_SHARED_LIBS=ON"
    ) + $Options
    if ($cmakeGenerator) {
        $arguments += @("-G", $cmakeGenerator)
    }
    if ($CCompiler) {
        $arguments += "-DCMAKE_C_COMPILER=$CCompiler"
    }
    if ($CxxCompiler) {
        $arguments += "-DCMAKE_CXX_COMPILER=$CxxCompiler"
    }
    & cmake @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configure failed for $Name."
    }
    & cmake --build $buildDir --parallel
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed for $Name."
    }
    & cmake --install $buildDir
    if ($LASTEXITCODE -ne 0) {
        throw "Install failed for $Name."
    }
}

function Fetch-Submodule([string]$Destination, [string]$Url) {
    if (Test-Path (Join-Path $Destination "CMakeLists.txt")) {
        return
    }

    $archive = Join-Path $buildRoot "$(Split-Path -Leaf $Destination).tar.gz"
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    & curl.exe --http1.1 --fail --location --retry 5 --retry-all-errors `
        --retry-delay 2 --max-time 300 --output $archive $Url
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to download the native dependency submodule."
    }
    & tar.exe -xzf $archive --strip-components=1 -C $Destination
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to extract the native dependency submodule."
    }
    Remove-Item $archive -Force
}

Fetch-Source "ctranslate2" "https://gh-proxy.com/https://github.com/OpenNMT/CTranslate2/archive/refs/tags/v4.6.0.tar.gz"
Fetch-Source "sentencepiece" "https://gh-proxy.com/https://github.com/google/sentencepiece/archive/refs/tags/v0.2.0.tar.gz"
Fetch-Source "fastText" "https://gh-proxy.com/https://github.com/facebookresearch/fastText/archive/refs/tags/v0.9.2.tar.gz"
Fetch-Submodule (Join-Path $sourceRoot "ctranslate2\third_party\spdlog") `
    "https://gh-proxy.com/https://github.com/gabime/spdlog/archive/76fb40d95455f249bd70824ecfcae7a8f0930fa3.tar.gz"
Fetch-Submodule (Join-Path $sourceRoot "ctranslate2\third_party\cpu_features") `
    "https://gh-proxy.com/https://github.com/google/cpu_features/archive/8a494eb1e158ec2050e5f699a504fbc9b896a43b.tar.gz"
Fetch-Submodule (Join-Path $sourceRoot "ctranslate2\third_party\ruy") `
    "https://gh-proxy.com/https://github.com/google/ruy/archive/363f252289fb7a1fba1703d99196524698cb884d.tar.gz"
# Windows 下 CMake 的 CMAKE_SYSTEM_PROCESSOR 为 "AMD64"，Ruy 的大小写敏感判断会导致
# AVX2/AVX512 内核没有带上 -mavx2，退化为极慢的标量实现（翻译慢约 10 倍）。
$ruyCmake = Join-Path $sourceRoot "ctranslate2\third_party\ruy\ruy\CMakeLists.txt"
if (Test-Path $ruyCmake) {
    $ruyContents = Get-Content -Raw $ruyCmake
    $ruyOldCondition = "(CMAKE_SYSTEM_PROCESSOR STREQUAL x86_64 OR CMAKE_SYSTEM_PROCESSOR STREQUAL amd64)"
    if ($ruyContents.Contains($ruyOldCondition)) {
        $ruyContents = $ruyContents.Replace($ruyOldCondition,
            'CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|X86_64|amd64|AMD64|Amd64)$"')
        Set-Content -NoNewline -Encoding UTF8 $ruyCmake $ruyContents
    }
}
Fetch-Submodule (Join-Path $sourceRoot "ctranslate2\third_party\ruy\third_party\cpuinfo") `
    "https://gh-proxy.com/https://github.com/pytorch/cpuinfo/archive/082deffc80ce517f81dc2f3aebe6ba671fcd09c9.tar.gz"
$fastTextCmake = Join-Path $sourceRoot "fastText\CMakeLists.txt"
$fastTextContents = Get-Content -Raw $fastTextCmake
$fastTextContents = $fastTextContents.Replace(" -march=native", "")
Set-Content -NoNewline -Encoding UTF8 $fastTextCmake $fastTextContents
$fastTextArgs = Join-Path $sourceRoot "fastText\src\args.cc"
$fastTextArgsContents = Get-Content -Raw $fastTextArgs
if ($fastTextArgsContents -notmatch '#include <cstdint>') {
    $fastTextArgsContents = $fastTextArgsContents.Replace(
        '#include "args.h"', "#include `"args.h`"`n#include <cstdint>")
    Set-Content -NoNewline -Encoding UTF8 $fastTextArgs $fastTextArgsContents
}

# MinGW 下 ctranslate2 的 thread_local ruy::Context 在 worker 线程退出时析构会崩溃
# (ruy::Context::~Context -> delete impl_ 触发线程池析构重入)。改为堆分配并有意泄漏。
$ct2Backend = Join-Path $sourceRoot "ctranslate2\src\cpu\backend.cc"
$ct2BackendContents = Get-Content -Raw $ct2Backend
if ($ct2BackendContents -match 'static thread_local ruy::Context context;') {
    $ct2BackendContents = $ct2BackendContents.Replace(
        'static thread_local ruy::Context context;',
        'static thread_local ruy::Context *context = new ruy::Context();')
    $ct2BackendContents = $ct2BackendContents.Replace(
        'return &context;', 'return context;')
    Set-Content -NoNewline -Encoding UTF8 $ct2Backend $ct2BackendContents
}

$readyMarkers = @(
    @{Name = "ctranslate2"; Options = @("-DWITH_MKL=OFF", "-DWITH_DNNL=OFF", "-DWITH_OPENBLAS=OFF", "-DWITH_RUY=ON", "-DWITH_CUDA=OFF", "-DOPENMP_RUNTIME=NONE", "-DBUILD_TESTS=OFF", "-DBUILD_CLI=OFF", "-DENABLE_CPU_DISPATCH=OFF")},
    @{Name = "sentencepiece"; Options = @("-DSPM_ENABLE_SHARED=ON", "-DSPM_ENABLE_TCMALLOC=OFF", "-DSPM_USE_BUILTIN_PROTOBUF=ON", "-DSPM_BUILD_TEST=OFF")},
    @{Name = "fastText"; Options = @("-DBUILD_TESTS=OFF")}
)

foreach ($dependency in $readyMarkers) {
    $marker = Join-Path $installRoot ".$($dependency.Name)-ready"
    if (-not (Test-Path $marker)) {
        Build-AndInstall $dependency.Name $dependency.Options
        New-Item -ItemType File -Force -Path $marker | Out-Null
    }
}

function Fetch-Asset([string]$Url, [string]$Destination, [string]$ExpectedSha256) {
    if (-not (Test-Path $Destination)) {
        $temporaryFile = "$Destination.download"
        & curl.exe --http1.1 --fail --location --retry 5 --retry-all-errors `
            --retry-delay 2 --max-time 1800 --output $temporaryFile $Url
        if ($LASTEXITCODE -ne 0) {
            throw "Failed to download $(Split-Path -Leaf $Destination)."
        }
        Move-Item $temporaryFile $Destination
    }
    if ($ExpectedSha256) {
        $actual = (Get-FileHash -Algorithm SHA256 $Destination).Hash.ToLowerInvariant()
        if ($actual -ne $ExpectedSha256) {
            throw "SHA-256 mismatch for $(Split-Path -Leaf $Destination)."
        }
    }
}

Fetch-Asset "$modelBase/model.bin?download=true" `
    (Join-Path $modelDir "model.bin") `
    "ed1beaf75134de7505315a5223162f56acff397eff6b50638a500d3936fe707b"
Fetch-Asset "$modelBase/config.json?download=true" `
    (Join-Path $modelDir "config.json") `
    "0c2f6fa2057c7264d052fb4a62ba3476eeae70487acddfa8e779a53a00cbf44c"
Fetch-Asset "$modelBase/shared_vocabulary.txt?download=true" `
    (Join-Path $modelDir "shared_vocabulary.txt") `
    "a132a83330f45514c2476eb81d1d69b3c41762264d16ce0a7ea982e5d6c728e5"
Fetch-Asset "$modelBase/sentencepiece.bpe.model?download=true" `
    (Join-Path $modelDir "sentencepiece.bpe.model") `
    "14bb8dfb35c0ffdea7bc01e56cea38b9e3d5efcdcb9c251d6b40538e1aab555a"
Fetch-Asset "https://dl.fbaipublicfiles.com/fasttext/supervised-models/lid.176.ftz" `
    (Join-Path $translationDir "lid.176.ftz") `
    "8f3472cfe8738a7b6099e8e999c3cbfae0dcd15696aac7d7738a8039db603e83"

Copy-Item (Join-Path $installRoot "include\*") (Join-Path $translationDir "include") -Recurse -Force
try {
    Copy-Item (Join-Path $installRoot "lib\*") (Join-Path $translationDir "lib") -Recurse -Force -ErrorAction Stop
} catch [System.IO.IOException] {
    Write-Warning "Skip locked file(s) in lib: $($_.Exception.Message)"
}
if (Test-Path (Join-Path $installRoot "bin")) {
    Get-ChildItem (Join-Path $installRoot "bin") -Filter "*.dll" | ForEach-Object {
        try {
            Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $translationDir "lib") -Force -ErrorAction Stop
        } catch [System.IO.IOException] {
            Write-Warning "Skip locked file: $($_.Name)"
        }
    }
}

$workerBuild = Join-Path $buildRoot "worker-build"
New-Item -ItemType Directory -Force -Path $workerBuild | Out-Null
Push-Location $workerBuild
try {
    & qmake.exe (Join-Path $projectRoot "translation_worker.pro") `
        "TRANSLATION_DEPS_ROOT=$installRoot" `
        "TRANSLATION_OUTPUT_DIR=$translationDir"
    if ($LASTEXITCODE -ne 0) {
        throw "qmake failed to configure the translation worker."
    }
    if (-not $makeCommand) {
        if (Get-Command mingw32-make.exe -ErrorAction SilentlyContinue) {
            $makeCommand = "mingw32-make.exe"
        } elseif (Get-Command nmake.exe -ErrorAction SilentlyContinue) {
            $makeCommand = "nmake.exe"
        }
    }
    if (-not $makeCommand -or -not (Get-Command $makeCommand -ErrorAction SilentlyContinue)) {
        throw "A make tool compatible with the selected Qt kit is required."
    }
    if ($makeCommand -eq "mingw32-make.exe") {
        & $makeCommand -j
    } else {
        & $makeCommand
    }
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to build the native translation worker."
    }
} finally {
    Pop-Location
}

@"
The NLLB-200 distilled model is distributed under CC BY-NC 4.0.
Model: facebook/nllb-200-distilled-600M
Converted CTranslate2 model: JustFrederik/nllb-200-distilled-600M-ct2-int8
License: https://creativecommons.org/licenses/by-nc/4.0/
Attribution and non-commercial-use terms apply to the model weights.
"@ | Set-Content -Encoding UTF8 (Join-Path $translationDir "NLLB-LICENSE.txt")

@"
fastText source and language identification model:
https://github.com/facebookresearch/fastText
The language identification model is distributed under CC BY-SA 3.0.
"@ | Set-Content -Encoding UTF8 (Join-Path $translationDir "FASTTEXT-LICENSE.txt")
Copy-Item (Join-Path $sourceRoot "ctranslate2\LICENSE") `
    (Join-Path $translationDir "CTRANSLATE2-LICENSE.txt") -Force
Copy-Item (Join-Path $sourceRoot "sentencepiece\LICENSE") `
    (Join-Path $translationDir "SENTENCEPIECE-LICENSE.txt") -Force
Copy-Item (Join-Path $sourceRoot "fastText\LICENSE") `
    (Join-Path $translationDir "FASTTEXT-SOURCE-LICENSE.txt") -Force
