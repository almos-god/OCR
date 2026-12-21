param(
    [Parameter(Mandatory = $true)][string]$ApplicationDir
)

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $PSScriptRoot
$destination = Join-Path $ApplicationDir "tessdata"
New-Item -ItemType Directory -Force -Path $destination | Out-Null
$skippedModels = 0

foreach ($sourceDir in @(
    (Join-Path $projectRoot "bin\tessdata"),
    (Join-Path $projectRoot "tessdata")
)) {
    if (-not (Test-Path $sourceDir)) {
        continue
    }

    foreach ($model in Get-ChildItem -Path $sourceDir -Filter "*.traineddata" -File) {
        $stream = [System.IO.File]::OpenRead($model.FullName)
        try {
            $buffer = New-Object byte[] 64
            $read = $stream.Read($buffer, 0, $buffer.Length)
            $header = [System.Text.Encoding]::ASCII.GetString($buffer, 0, $read)
        } finally {
            $stream.Dispose()
        }

        if ($header.StartsWith("version https://git-lfs.github.com/spec/v1")) {
            $skippedModels++
            continue
        }
        $targetFile = Join-Path $destination $model.Name
        if ($model.FullName -ne $targetFile) {
            Copy-Item -Path $model.FullName -Destination $destination -Force
        }
    }
}

foreach ($licensePath in @(
    (Join-Path $projectRoot "bin\tessdata\LICENSE-2.0.txt"),
    (Join-Path $projectRoot "tessdata\LICENSE-2.0.txt")
)) {
    if (Test-Path $licensePath) {
        $targetLicense = Join-Path $destination (Split-Path -Leaf $licensePath)
        if ($licensePath -ne $targetLicense) {
            Copy-Item -Path $licensePath -Destination $destination -Force
        }
    }
}

if ($skippedModels -gt 0) {
    Write-Warning "Skipped $skippedModels unhydrated Git LFS OCR model pointer(s)."
}
