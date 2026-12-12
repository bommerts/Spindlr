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
        cmake --preset msvc-x64-release -DSPINDLR_BUILD_TESTS=ON
        if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

        cmake --build --preset msvc-x64-release
        if ($LASTEXITCODE -ne 0) { throw "CMake build failed" }

        ctest --test-dir build\msvc-x64-release -C Release --no-tests=error --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "Release tests failed" }
    }

    $exePath = Join-Path $repoRoot "build\msvc-x64-release\Release\spindlr.exe"
    if (-not (Test-Path $exePath)) {
        throw "Built executable not found at $exePath"
    }

    if ((Get-Item -LiteralPath $exePath).VersionInfo.ProductVersion -ne "$version.0") {
        throw "Executable version does not match the project version"
    }

    # Preserve previous releases and any unrelated files in dist.
    $distDir = Join-Path $repoRoot "dist"
    New-Item -ItemType Directory -Path $distDir -Force | Out-Null

    # 1. Single-file portable executable
    $portableExe = Join-Path $distDir "Spindlr-$version-x64-Portable.exe"
    Copy-Item $exePath $portableExe

    # 2. Portable ZIP (includes portable.flag so config.ini is kept alongside spindlr.exe)
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $portableZip = Join-Path $distDir "Spindlr-$version-x64-Portable.zip"
    $stream = [IO.File]::Create($portableZip)
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create)
        try {
            [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $exePath, "spindlr.exe") | Out-Null
            foreach ($name in @("LICENSE", "README.md", "docs/screenshot.png")) {
                [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $repoRoot $name), $name) | Out-Null
            }
            $zip.CreateEntry("portable.flag") | Out-Null
        } finally {
            $zip.Dispose()
        }
    } finally {
        $stream.Dispose()
    }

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
    $installer = Join-Path $distDir "Spindlr-$version-x64-Setup.exe"
    $artifacts = Get-Item -LiteralPath $portableExe, $portableZip, $installer | Sort-Object Name
    $hashLines = foreach ($f in $artifacts) {
        $h = (Get-FileHash -Algorithm SHA256 -Path $f.FullName).Hash.ToLowerInvariant()
        "$h  $($f.Name)"
    }
    $sumsPath = Join-Path $distDir "SHA256SUMS.txt"
    Set-Content -Encoding Ascii -Path $sumsPath -Value $hashLines

    Write-Host "`nRelease artifacts built in ${distDir}:"
    $artifacts | Select-Object Name, Length | Format-Table -AutoSize
}
finally {
    Pop-Location
}
