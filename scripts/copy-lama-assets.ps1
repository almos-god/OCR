param(
    [Parameter(Mandatory = $true)][string]$ApplicationDir
)
$ErrorActionPreference = "Stop"

# 将 LaMa 模型与 ONNX Runtime 动态库拷贝到输出目录，供运行目录下的 drawing 加载。
$projectRoot = Split-Path -Parent $PSScriptRoot

$modelsSrc = Join-Path $projectRoot "models"
$modelsDst = Join-Path $ApplicationDir "models"
if (Test-Path $modelsSrc) {
    $srcAbs = (Resolve-Path $modelsSrc).Path.TrimEnd('\')
    $dstAbs = ""
    if (Test-Path $modelsDst) { $dstAbs = (Resolve-Path $modelsDst).Path.TrimEnd('\') }
    if ($srcAbs -ne $dstAbs) {
        New-Item -ItemType Directory -Force -Path $modelsDst | Out-Null
        foreach ($name in @("lama_fp32.onnx", "model.onnx", "model.data")) {
            $src = Join-Path $modelsSrc $name
            if (-not (Test-Path $src)) { continue }
            $head = Get-Content -Path $src -TotalCount 1 -ErrorAction SilentlyContinue
            if ($head -like "version https://git-lfs*") { continue }
            $dst = Join-Path $modelsDst $name
            try {
                Copy-Item -Path $src -Destination $dst -Force -ErrorAction Stop
            } catch {
                Write-Warning "Skip locked model file: $name"
            }
        }
    }
}

$ortSrc = Join-Path $projectRoot "third_party\onnxruntime\lib"
if (Test-Path $ortSrc) {
    foreach ($dll in @("onnxruntime.dll", "onnxruntime_providers_shared.dll")) {
        $src = Join-Path $ortSrc $dll
        if (-not (Test-Path $src)) { continue }
        try {
            Copy-Item -Path $src -Destination (Join-Path $ApplicationDir $dll) -Force -ErrorAction Stop
        } catch {
            Write-Warning "Skip locked file: $dll"
        }
    }
}
