# Build and package Spindlr release artifacts (Installer EXE, Portable EXE, Portable ZIP, SHA256SUMS).
param(
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $repoRoot
try {
    # Read version from CMakeLists.txt
    $cmakeContent = Get-Content -Raw (Join-Path $repoRoot "CMakeLists.txt")
    if ($cmakeContent -notmatch 'project\s*\(\s*spindlr\s+VERSION\s+(\d+\.\d+\.\d+)') {
        throw "Could not parse version from CMakeLists.txt"
    }
    $version = $Matches[1]
    Write-Host "Packaging Spindlr v$version..."

    if (-not $SkipBuild) {
        cmake --preset msvc-x64-release
        if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

        cmake --build --preset msvc-x64-release
        if ($LASTEXITCODE -ne 0) { throw "CMake build failed" }

        $unitTests = Join-Path $repoRoot "build\msvc-x64-release\Release\spindlr_unittests.exe"
        if (Test-Path $unitTests) {
            & $unitTests
            if ($LASTEXITCODE -ne 0) { throw "Unit tests failed" }
        }
    }

    $exePath = Join-Path $repoRoot "build\msvc-x64-release\Release\spindlr.exe"
    if (-not (Test-Path $exePath)) {
        throw "Built executable not found at $exePath"
    }

    $distDir = Join-Path $repoRoot "dist"
    if (Test-Path $distDir) {
        Remove-Item -Recurse -Force $distDir
    }
    New-Item -ItemType Directory -Path $distDir | Out-Null

    # 1. Single-file portable executable
    $portableExe = Join-Path $distDir "Spindlr-$version-x64-Portable.exe"
    Copy-Item $exePath $portableExe

    # 2. Portable ZIP (includes portable.flag so config.ini is kept alongside spindlr.exe)
    $stageDir = Join-Path $distDir "stage_portable"
    New-Item -ItemType Directory -Path $stageDir | Out-Null
    Copy-Item $exePath (Join-Path $stageDir "spindlr.exe")
    Copy-Item (Join-Path $repoRoot "LICENSE") (Join-Path $stageDir "LICENSE")
    Copy-Item (Join-Path $repoRoot "README.md") (Join-Path $stageDir "README.md")
    Set-Content -NoNewline -Path (Join-Path $stageDir "portable.flag") -Value "Keep Spindlr config.ini in this folder."

    $portableZip = Join-Path $distDir "Spindlr-$version-x64-Portable.zip"
    Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $portableZip -CompressionLevel Optimal
    Remove-Item -Recurse -Force $stageDir

    # 3. Inno Setup installer executable
    $isccCandidates = @(@(
        (Get-Command "ISCC.exe" -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source -ErrorAction SilentlyContinue),
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
        "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
    ) | Where-Object { $_ -and (Test-Path $_) })

    if ($isccCandidates.Count -eq 0) {
        throw "Inno Setup 6 (ISCC.exe) not found. Install it via: winget install JRSoftware.InnoSetup"
    }
    $iscc = $isccCandidates[0]
    $issPath = Join-Path $repoRoot "packaging\spindlr.iss"
    & $iscc "/DAppVersion=$version" $issPath
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup build failed" }

    # 4. SHA-256 checksums
    $artifacts = Get-ChildItem -Path $distDir -File | Sort-Object Name
    $hashLines = foreach ($f in $artifacts) {
        $h = (Get-FileHash -Algorithm SHA256 -Path $f.FullName).Hash.ToLowerInvariant()
        "$h  $($f.Name)"
    }
    $sumsPath = Join-Path $distDir "SHA256SUMS.txt"
    Set-Content -Encoding Ascii -Path $sumsPath -Value $hashLines

    Write-Host "`nRelease artifacts built in ${distDir}:"
    Get-ChildItem -Path $distDir -File | Select-Object Name, Length | Format-Table -AutoSize
}
finally {
    Pop-Location
}
