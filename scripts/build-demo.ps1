param(
    [string]$QtKit = $env:QT_KIT,
    [string]$MingwBin = $env:MINGW_BIN,
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [string]$Dsn,
    [switch]$Run
)

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $PSScriptRoot
$workspaceRoot = Split-Path -Parent $projectRoot
$buildRoot = Join-Path $workspaceRoot "build-LibraryManager"

function Test-QtKit {
    param([string]$Candidate)
    return (
        (Test-Path (Join-Path $Candidate "bin\qmake.exe")) -and
        (Test-Path (Join-Path $Candidate "bin\windeployqt.exe")) -and
        (Test-Path (Join-Path $Candidate "mkspecs\win32-g++"))
    )
}

function Resolve-QtKit {
    param([string]$Explicit)
    if ($Explicit) {
        $resolved = (Resolve-Path -LiteralPath $Explicit -ErrorAction Stop).ProviderPath
        if (-not (Test-QtKit $resolved)) {
            throw "Qt kit is incomplete: $resolved (need bin\qmake.exe, bin\windeployqt.exe and mkspecs\win32-g++)"
        }
        return $resolved
    }

    # Prefer real Qt kits before consulting PATH. PATH commonly contains
    # Anaconda or MSYS qmake, which can generate a Qt 5/foreign-toolchain Makefile.
    foreach ($drive in @("E", "C", "D")) {
        $qtRoot = "${drive}:\Qt"
        if (-not (Test-Path $qtRoot)) { continue }
        $kits = Get-ChildItem -Path $qtRoot -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match '^\d+\.\d+\.\d+$' } |
            Sort-Object { [version]$_.Name } -Descending
        foreach ($versionDir in $kits) {
            $candidate = Join-Path $versionDir.FullName "mingw_64"
            if (Test-QtKit $candidate) { return $candidate }
        }
    }

    $qmakeCmd = Get-Command qmake.exe -ErrorAction SilentlyContinue
    if ($qmakeCmd) {
        $candidate = Split-Path -Parent (Split-Path -Parent $qmakeCmd.Source)
        if (Test-QtKit $candidate) { return $candidate }
        throw "PATH 中的 qmake 不是可用的 Qt MinGW kit: $($qmakeCmd.Source)。请设置 QT_KIT，或传入 -QtKit。"
    }
    throw "找不到 Qt kit。请设置 QT_KIT，或传入 -QtKit。"
}

function Test-MingwBin {
    param([string]$Candidate)
    return (
        (Test-Path (Join-Path $Candidate "mingw32-make.exe")) -and
        (Test-Path (Join-Path $Candidate "g++.exe")) -and
        (Test-Path (Join-Path $Candidate "gdb.exe"))
    )
}

function Resolve-MingwBin {
    param([string]$Explicit, [string]$ResolvedQtKit)
    if ($Explicit) {
        $resolved = (Resolve-Path -LiteralPath $Explicit -ErrorAction Stop).ProviderPath
        if (-not (Test-MingwBin $resolved)) {
            throw "MinGW bin is incomplete: $resolved (need mingw32-make.exe, g++.exe and gdb.exe)"
        }
        return $resolved
    }

    $qtBase = Split-Path -Parent (Split-Path -Parent $ResolvedQtKit)
    $toolRoots = @()
    $localTools = Join-Path $qtBase "Tools"
    if (Test-Path $localTools) { $toolRoots += $localTools }
    foreach ($drive in @("E", "C", "D")) {
        $candidateTools = "${drive}:\Qt\Tools"
        if ((Test-Path $candidateTools) -and ($toolRoots -notcontains $candidateTools)) {
            $toolRoots += $candidateTools
        }
    }
    foreach ($toolsRoot in $toolRoots) {
        $mingwDirs = Get-ChildItem -Path $toolsRoot -Directory -Filter "mingw*_64" -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending
        foreach ($mingw in $mingwDirs) {
            $candidate = Join-Path $mingw.FullName "bin"
            if (Test-MingwBin $candidate) { return $candidate }
        }
    }

    $makeCmd = Get-Command mingw32-make.exe -ErrorAction SilentlyContinue
    if ($makeCmd) {
        $candidate = Split-Path -Parent $makeCmd.Source
        # Do not silently mix Qt with an MSYS/UCRT or Anaconda toolchain.
        if (($candidate -match '(?i)mingw') -and (Test-MingwBin $candidate)) {
            return $candidate
        }
        throw "PATH 中的 mingw32-make 不是可确认匹配 Qt 的 MinGW 工具链: $($makeCmd.Source)。请设置 MINGW_BIN，或传入 -MingwBin。"
    }
    throw "找不到 Qt MinGW 工具链。请设置 MINGW_BIN，或传入 -MingwBin。"
}

$QtKit = Resolve-QtKit -Explicit $QtKit
$MingwBin = Resolve-MingwBin -Explicit $MingwBin -ResolvedQtKit $QtKit
$configName = $Configuration.ToLowerInvariant()
# This Qt kit ships release Qt DLLs/plugins only. The application still has
# debug symbols, so use release deployment unless debug Qt runtimes exist.
$hasDebugQt = Test-Path (Join-Path $QtKit "bin\Qt6Cored.dll")
$deployMode = if (($Configuration -eq "Debug") -and $hasDebugQt) { "--debug" } else { "--release" }

New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null
$env:Path = "$(Join-Path $QtKit 'bin');$MingwBin;$env:Path"

Push-Location $buildRoot
try {
    Get-ChildItem -File -Filter "Makefile*" -ErrorAction SilentlyContinue | Remove-Item -Force
    Remove-Item -Force .qmake.stash, .qmake.cache -ErrorAction SilentlyContinue
    & (Join-Path $QtKit "bin\qmake.exe") -spec win32-g++ "..\LibraryManager\LibraryManager.pro" "CONFIG+=$configName"
    if ($LASTEXITCODE -ne 0) {
        throw "qmake failed"
    }
    & (Join-Path $MingwBin "mingw32-make.exe") -j4
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed"
    }

    $executable = Join-Path $buildRoot "$configName\LibraryManager.exe"
    & (Join-Path $QtKit "bin\windeployqt.exe") $deployMode --no-translations $executable
    if ($LASTEXITCODE -ne 0) {
        throw "windeployqt failed"
    }

    Write-Host "$Configuration demo ready: $executable"
    if ($Run) {
        if ($Dsn) { $env:LIBRARYMANAGER_DSN = $Dsn }
        Start-Process -FilePath $executable
    }
}
finally {
    Pop-Location
}
