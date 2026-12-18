# kirby-recomp.ps1 — Portable RecompLauncher & standalone entrypoint for Kirby's Adventure Recomp on Windows.
#
# Modes:
#   Prepare (Easy Setup):
#     powershell -ExecutionPolicy Bypass -File kirby-recomp.ps1 --prepare --game <rom.nes> --data <data_dir>
#   Play (Start):
#     powershell -ExecutionPolicy Bypass -File kirby-recomp.ps1 --game <rom.nes> --data <data_dir> [extra args...]

$ErrorActionPreference = "Stop"

$InstallDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Mode = "start"
$RomPath = ""
$DataDir = if ($env:RECOMPLAUNCHER_DATA) { $env:RECOMPLAUNCHER_DATA } else { "" }
$ExtraArgs = New-Object System.Collections.Generic.List[string]

$i = 0
while ($i -lt $args.Count) {
    $arg = [string]$args[$i]
    if ($arg -eq "--prepare") {
        $Mode = "prepare"
        $i += 1
    } elseif ($arg -eq "--game") {
        if ($i + 1 -lt $args.Count) { $RomPath = [string]$args[$i + 1] }
        $i += 2
    } elseif ($arg -like "--game=*") {
        $RomPath = $arg.Substring(7)
        $i += 1
    } elseif ($arg -eq "--data") {
        if ($i + 1 -lt $args.Count) { $DataDir = [string]$args[$i + 1] }
        $i += 2
    } elseif ($arg -like "--data=*") {
        $DataDir = $arg.Substring(7)
        $i += 1
    } else {
        $ExtraArgs.Add($arg)
        $i += 1
    }
}

if ([string]::IsNullOrWhiteSpace($DataDir)) {
    $DataDir = Join-Path $InstallDir "recompdata"
}
New-Item -ItemType Directory -Force -Path $DataDir | Out-Null
$DataDir = (Resolve-Path $DataDir).Path

$BuildDir = Join-Path $DataDir "build"
$BinPath = Join-Path $BuildDir "kirby_recomp.exe"

function Find-WorkingPython {
    foreach ($cand in @("python3", "python")) {
        $cmd = Get-Command $cand -ErrorAction SilentlyContinue
        if ($cmd) {
            try {
                & $cmd.Source -c "import sys" 2>$null | Out-Null
                if ($LASTEXITCODE -eq 0) {
                    return $cmd.Source
                }
            } catch {}
        }
    }
    return $null
}

function Find-Command($names) {
    foreach ($name in $names) {
        $cmd = Get-Command $name -ErrorAction SilentlyContinue
        if ($cmd) { return $cmd.Source }
    }
    return $null
}

if ($Mode -eq "prepare") {
    Write-Output "progress 0.05 Checking build tools and ROM..."
    if ([string]::IsNullOrWhiteSpace($RomPath) -or -not (Test-Path -LiteralPath $RomPath -PathType Leaf)) {
        $shown = if ([string]::IsNullOrWhiteSpace($RomPath)) { "<none>" } else { $RomPath }
        [Console]::Error.WriteLine("Error: ROM file not found: $shown")
        exit 2
    }
    $RomPath = (Resolve-Path -LiteralPath $RomPath).Path

    $PythonBin = Find-WorkingPython
    if (-not $PythonBin) {
        [Console]::Error.WriteLine("Error: Python 3 was not found in PATH. Install Python 3 or MSYS2 (mingw-w64-ucrt-x86_64-python).")
        exit 3
    }

    $MakeBin = Find-Command @("mingw32-make", "make")
    if (-not $MakeBin) {
        [Console]::Error.WriteLine("Error: GNU Make (mingw32-make or make) was not found in PATH. Install MSYS2 MinGW-w64 or w64devkit.")
        exit 3
    }

    $CcBin = if ($env:CC) { $env:CC } else { Find-Command @("gcc", "x86_64-w64-mingw32-gcc", "clang") }
    if (-not $CcBin) {
        [Console]::Error.WriteLine("Error: a C11 MinGW-w64 compiler (gcc or clang) was not found in PATH. Install MSYS2 MinGW-w64 or w64devkit.")
        exit 3
    }

    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

    $RecompilerBin = Join-Path $InstallDir "nesrecomp\NESRecomp.exe"
    if (-not (Test-Path -LiteralPath $RecompilerBin -PathType Leaf)) {
        Write-Output "progress 0.15 Building NESRecomp static recompiler..."
        $RecompilerBin = Join-Path $BuildDir "NESRecomp.exe"
        $RecompilerMakePath = $RecompilerBin -replace '\\', '/'
        & $MakeBin -C $InstallDir TARGET_OS=windows "CC=$CcBin" "PYTHON=$PythonBin" "RECOMPILER=$RecompilerMakePath" recompiler
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    Write-Output "progress 0.30 Recompiling 6502 ROM into C11 translation units..."
    $GenDir = Join-Path $BuildDir "generated"
    if (Test-Path -LiteralPath $GenDir) {
        Remove-Item -LiteralPath $GenDir -Recurse -Force
    }
    $GameToml = Join-Path $InstallDir "game.toml"
    Push-Location $BuildDir
    try {
        & $RecompilerBin $RomPath --game $GameToml
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    } finally {
        Pop-Location
    }

    Write-Output "progress 0.50 Applying enhancement hooks (WideActors, Spatial SFX, Jump Assist)..."
    $PatchScript = Join-Path $InstallDir "patches\patch_generated.py"
    & $PythonBin $PatchScript --dir $GenDir
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $Jobs = [Environment]::ProcessorCount
    if (-not $Jobs -or $Jobs -lt 1) { $Jobs = 4 }

    Write-Output "progress 0.60 Compiling native Windows binary ($Jobs threads)..."
    $GenMakePath = $GenDir -replace '\\', '/'
    $ObjMakePath = (Join-Path $BuildDir "obj") -replace '\\', '/'
    $BinMakePath = $BinPath -replace '\\', '/'
    & $MakeBin -C $InstallDir "-j$Jobs" `
        TARGET_OS=windows `
        "CC=$CcBin" `
        "PYTHON=$PythonBin" `
        "GEN_DIR=$GenMakePath" `
        "OBJ_DIR=$ObjMakePath" `
        "TARGET=$BinMakePath" `
        all
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $SdlDllSrc = Join-Path $InstallDir "nesrecomp\runner\external\SDL2\lib\x64\SDL2.dll"
    $SdlDllDst = Join-Path $BuildDir "SDL2.dll"
    if ((Test-Path -LiteralPath $SdlDllSrc) -and -not (Test-Path -LiteralPath $SdlDllDst)) {
        Copy-Item -LiteralPath $SdlDllSrc -Destination $SdlDllDst -Force
    }

    Write-Output "progress 0.95 Cleaning intermediate build objects..."
    $ObjDir = Join-Path $BuildDir "obj"
    if (Test-Path -LiteralPath $ObjDir) {
        Remove-Item -LiteralPath $ObjDir -Recurse -Force
    }
    if (Test-Path -LiteralPath $GenDir) {
        Remove-Item -LiteralPath $GenDir -Recurse -Force
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $DataDir "saves") | Out-Null
    New-Item -ItemType Directory -Force -Path (Join-Path $DataDir "savestates") | Out-Null

    Write-Output "progress 1.00 Kirby's Adventure Recomp is ready to play."
    exit 0
}

# Start / Play mode
if (-not (Test-Path -LiteralPath $BinPath -PathType Leaf)) {
    $FallbackBin = Join-Path $InstallDir "kirby_recomp.exe"
    if (Test-Path -LiteralPath $FallbackBin -PathType Leaf) {
        $BinPath = $FallbackBin
    } else {
        [Console]::Error.WriteLine("Error: compiled binary not found at $BinPath. Please run Easy Setup (--prepare) first.")
        exit 1
    }
}

$env:RECOMPLAUNCHER_DATA = $DataDir
$env:NESRECOMP_NO_LAUNCHER = "1"
New-Item -ItemType Directory -Force -Path (Join-Path $DataDir "saves") | Out-Null

if (-not [string]::IsNullOrWhiteSpace($RomPath)) {
    & $BinPath $RomPath @ExtraArgs
} else {
    & $BinPath @ExtraArgs
}
exit $LASTEXITCODE
