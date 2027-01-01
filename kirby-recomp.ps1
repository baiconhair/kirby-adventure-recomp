# kirby-recomp.ps1 — Portable RecompLauncher & standalone entrypoint for Kirby's Adventure Recomp on Windows.
#
# Modes:
#   Prepare (Easy Setup):
#     powershell -NoProfile -NonInteractive -InputFormat None -ExecutionPolicy Bypass -File kirby-recomp.ps1 --prepare --game <rom.nes> [--data <data_dir>]
#   Play (Start):
#     powershell -NoProfile -NonInteractive -InputFormat None -ExecutionPolicy Bypass -File kirby-recomp.ps1 [--game <rom.nes>] [--data <data_dir>] [extra args...]

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)

$InstallDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Mode = "start"
$RomPath = ""
$DataDir = if ($env:RECOMPLAUNCHER_DATA) { $env:RECOMPLAUNCHER_DATA } else { "" }
$InstallW64DevKit = $false
$InstallPython = $false
$ShowHelp = $false
$MissingValueFlag = ""
$ExtraArgs = New-Object System.Collections.Generic.List[string]
$ValidPrepareOptions = "--prepare, --game <path>, --data <dir>, --install-w64devkit, --install-python, --help, -h"

$W64DevKitVersion = "2.12.1"
$W64DevKitUrl = "https://github.com/skeeto/w64devkit/releases/download/v2.12.1/w64devkit-x64-2.12.1.7z.exe"
$W64DevKitSha256 = "4b83a2d99084cd47a63d7845cfcf6cb21423a2b941ef59f7b17d152d82e3333a"

$PythonEmbedVersion = "3.12.10"
$PythonEmbedUrl = "https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip"
$PythonEmbedSha256 = "4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3"

function Write-Usage {
    [Console]::Out.WriteLine(@"
Usage:
  Prepare (Easy Setup):
    kirby-recomp.cmd --prepare --game <rom.nes> [--data <data_dir>] [--install-w64devkit] [--install-python]
  Play (Start):
    kirby-recomp.cmd [--game <rom.nes>] [--data <data_dir>] [extra args...]

Options:
  --prepare             Build Kirby's Adventure Recomp from the ROM into <data_dir>\build.
  --game <path>         Path to Kirby's Adventure (USA) PRG0 or Rev 1 ROM (.nes).
  --data <dir>          Data directory (defaults to %RECOMPLAUNCHER_DATA% or .\recompdata).
  --install-w64devkit   Download portable w64devkit if MinGW-w64 gcc/make is missing.
  --install-python      Download portable Python 3 if Python 3 is missing.
  -h, --help            Show this help message and exit.
"@)
}

function Format-ArgForError([string]$Value) {
    if ([string]::IsNullOrEmpty($Value)) {
        return '""'
    }
    if ($Value -match '\s') {
        return "'$Value'"
    }
    return $Value
}

$i = 0
while ($i -lt $args.Count) {
    $arg = [string]$args[$i]
    if ($arg -eq "--prepare") {
        $Mode = "prepare"
        $i += 1
    } elseif ($arg -eq "--help" -or $arg -eq "-h") {
        $ShowHelp = $true
        $i += 1
    } elseif ($arg -eq "--install-w64devkit") {
        $InstallW64DevKit = $true
        $i += 1
    } elseif ($arg -eq "--install-python") {
        $InstallPython = $true
        $i += 1
    } elseif ($arg -eq "--game") {
        if ($i + 1 -lt $args.Count) {
            $RomPath = [string]$args[$i + 1]
            $i += 2
        } else {
            $MissingValueFlag = "--game"
            $i += 1
        }
    } elseif ($arg -like "--game=*") {
        $RomPath = $arg.Substring(7)
        $i += 1
    } elseif ($arg -eq "--data") {
        if ($i + 1 -lt $args.Count) {
            $DataDir = [string]$args[$i + 1]
            $i += 2
        } else {
            $MissingValueFlag = "--data"
            $i += 1
        }
    } elseif ($arg -like "--data=*") {
        $DataDir = $arg.Substring(7)
        $i += 1
    } else {
        $ExtraArgs.Add($arg)
        $i += 1
    }
}

if ($ShowHelp) {
    Write-Usage
    exit 0
}

if ($MissingValueFlag -and $Mode -ne "prepare") {
    [Console]::Error.WriteLine("Error: option '$MissingValueFlag' requires a value.")
    [Console]::Error.WriteLine("Use --help for usage.")
    exit 1
}

if ([string]::IsNullOrWhiteSpace($DataDir)) {
    $DataDir = Join-Path $InstallDir "recompdata"
}
New-Item -ItemType Directory -Force -Path $DataDir | Out-Null
$DataDir = (Resolve-Path -LiteralPath $DataDir).Path

$BuildDir = Join-Path $DataDir "build"
$BinPath = Join-Path $BuildDir "kirby_recomp.exe"
$ToolchainDir = Join-Path $DataDir "toolchain"
$LogFile = Join-Path $DataDir "prepare.log"

function Write-Log([string]$Message) {
    try {
        $ts = (Get-Date).ToString("yyyy-MM-dd HH:mm:ss")
        Add-Content -LiteralPath $LogFile -Value "[$ts] $Message" -Encoding UTF8 -ErrorAction SilentlyContinue
    } catch {}
}

function Write-ProgressLine([string]$Pct, [string]$Message) {
    $line = "progress $Pct $Message"
    [Console]::Out.WriteLine($line)
    [Console]::Out.Flush()
    Write-Log $line
}

function Get-ExtraToolDirs {
    $dirs = New-Object System.Collections.Generic.List[string]
    foreach ($d in @(
        "C:\msys64\ucrt64\bin",
        "C:\msys64\mingw64\bin",
        "C:\msys64\clang64\bin",
        "C:\w64devkit\bin"
    )) {
        if (Test-Path -LiteralPath $d -PathType Container) {
            $dirs.Add($d)
        }
    }
    $pyRoots = @()
    if ($env:LOCALAPPDATA) {
        $pyRoots += (Join-Path $env:LOCALAPPDATA "Programs\Python")
    }
    if ($env:ProgramFiles) {
        $pyRoots += $env:ProgramFiles
    }
    $pyRoots += "C:\"
    foreach ($root in $pyRoots) {
        if (Test-Path -LiteralPath $root -PathType Container) {
            Get-ChildItem -LiteralPath $root -Directory -Filter "Python3*" -ErrorAction SilentlyContinue |
                Sort-Object Name -Descending |
                ForEach-Object { $dirs.Add($_.FullName) }
        }
    }
    foreach ($portable in @(
        (Join-Path $ToolchainDir "w64devkit\bin"),
        (Join-Path $ToolchainDir "python")
    )) {
        if (Test-Path -LiteralPath $portable -PathType Container) {
            $dirs.Add($portable)
        }
    }
    return $dirs
}

function Test-WorkingPython([string]$ExePath) {
    if ([string]::IsNullOrWhiteSpace($ExePath) -or -not (Test-Path -LiteralPath $ExePath -PathType Leaf)) {
        return $false
    }
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $null = & $ExePath -c "import sys, pathlib; sys.exit(0 if sys.version_info >= (3, 6) else 1)" 2>&1
        return ($LASTEXITCODE -eq 0)
    } catch {
        return $false
    } finally {
        $ErrorActionPreference = $prevEap
    }
}

function Find-WorkingPython([string[]]$ExtraDirs) {
    $fallback = $null
    foreach ($cand in @("python3", "python")) {
        $cmds = Get-Command $cand -All -ErrorAction SilentlyContinue
        foreach ($cmd in $cmds) {
            if ($cmd -and $cmd.Source -and (Test-WorkingPython $cmd.Source)) {
                if ($cmd.Source -notmatch '\\WindowsApps\\') {
                    return $cmd.Source
                }
                if (-not $fallback) { $fallback = $cmd.Source }
            }
        }
    }
    foreach ($dir in $ExtraDirs) {
        foreach ($exe in @("python3.exe", "python.exe")) {
            $p = Join-Path $dir $exe
            if (Test-WorkingPython $p) {
                if ($p -notmatch '\\WindowsApps\\') {
                    return $p
                }
                if (-not $fallback) { $fallback = $p }
            }
        }
    }
    return $fallback
}

function Test-MingwCompiler([string]$Exe) {
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $out = @(& $Exe -dumpmachine 2>$null)
        $m = if ($out.Count -gt 0) { [string]$out[0] } else { "" }
        return ($LASTEXITCODE -eq 0 -and $m -match '^x86_64.*(mingw|windows-gnu)')
    } catch {
        return $false
    } finally {
        $ErrorActionPreference = $prevEap
    }
}

function Test-GnuMake([string]$Exe) {
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $out = @(& $Exe --version 2>$null)
        $v = if ($out.Count -gt 0) { [string]$out[0] } else { "" }
        return ($LASTEXITCODE -eq 0 -and $v -match 'GNU Make (\d+)\.' -and [int]$Matches[1] -ge 4)
    } catch {
        return $false
    } finally {
        $ErrorActionPreference = $prevEap
    }
}
$CcValidator = { param($p) Test-MingwCompiler $p }
$MakeValidator = { param($p) Test-GnuMake $p }

function Find-Tool([string[]]$Names, [string[]]$ExtraDirs, [scriptblock]$Validate = $null) {
    foreach ($name in $Names) {
        foreach ($cmd in @(Get-Command $name -All -ErrorAction SilentlyContinue)) {
            if ($cmd.Source -and (Test-Path -LiteralPath $cmd.Source -PathType Leaf) -and
                (-not $Validate -or (& $Validate $cmd.Source))) {
                return $cmd.Source
            }
        }
    }
    foreach ($dir in $ExtraDirs) {
        foreach ($name in $Names) {
            $fileName = if ($name.EndsWith(".exe")) { $name } else { "$name.exe" }
            $p = Join-Path $dir $fileName
            if ((Test-Path -LiteralPath $p -PathType Leaf) -and (-not $Validate -or (& $Validate $p))) {
                return $p
            }
        }
    }
    return $null
}

function Get-SpaceFreeBaseTemp {
    $baseTmp = [System.IO.Path]::GetTempPath().TrimEnd('\')
    if ($baseTmp -match '\s') {
        try {
            $fso = New-Object -ComObject Scripting.FileSystemObject
            $short = $fso.GetFolder($baseTmp).ShortPath
            if (-not [string]::IsNullOrWhiteSpace($short) -and -not ($short -match '\s') -and (Test-Path -LiteralPath $short)) {
                return $short
            }
        } catch {}
    } else {
        return $baseTmp
    }

    $candidates = @()
    if ($env:SystemDrive) { $candidates += "$($env:SystemDrive)\Temp" }
    if ($env:ProgramData) { $candidates += (Join-Path $env:ProgramData "kirby-recomp-tmp") }
    foreach ($cand in $candidates) {
        if ($cand -match '\s') { continue }
        try {
            New-Item -ItemType Directory -Force -Path $cand | Out-Null
            return $cand
        } catch {}
    }
    return $baseTmp
}

function Move-DirectorySafe([string]$SourceDir, [string]$DestDir) {
    $destParent = Split-Path -Parent $DestDir
    if ($destParent -and -not (Test-Path -LiteralPath $destParent -PathType Container)) {
        New-Item -ItemType Directory -Force -Path $destParent | Out-Null
    }
    # Stage next to the destination (same volume) so the final swap is an atomic rename
    # and an existing install survives a failed copy.
    $suffix = [Guid]::NewGuid().ToString("N").Substring(0, 8)
    $stage = "$DestDir.new-$suffix"
    $old = "$DestDir.old-$suffix"
    try {
        Move-Item -LiteralPath $SourceDir -Destination $stage -Force -ErrorAction Stop
    } catch {
        Write-Log "Move-Item failed ($($_.Exception.Message)); staging recursive copy into $stage"
        New-Item -ItemType Directory -Force -Path $stage | Out-Null
        Get-ChildItem -LiteralPath $SourceDir -Force | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $stage -Recurse -Force
        }
        Remove-Item -LiteralPath $SourceDir -Recurse -Force -ErrorAction SilentlyContinue
    }
    $hadOld = Test-Path -LiteralPath $DestDir
    if ($hadOld) {
        Move-Item -LiteralPath $DestDir -Destination $old -Force -ErrorAction Stop
    }
    try {
        Move-Item -LiteralPath $stage -Destination $DestDir -Force -ErrorAction Stop
    } catch {
        if ($hadOld) { Move-Item -LiteralPath $old -Destination $DestDir -Force -ErrorAction SilentlyContinue }
        throw
    }
    if ($hadOld) {
        Remove-Item -LiteralPath $old -Recurse -Force -ErrorAction SilentlyContinue
    }
}

function Download-FileWithProgress(
    [string]$Url,
    [string]$OutPath,
    [double]$PctStart,
    [double]$PctEnd,
    [string]$Label
) {
    $prevProgress = $ProgressPreference
    $ProgressPreference = "SilentlyContinue"
    $resp = $null
    $respStream = $null
    $fileStream = $null
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        Write-Log "Downloading $Label from $Url -> $OutPath"
        $req = [System.Net.HttpWebRequest]::Create($Url)
        $req.AllowAutoRedirect = $true
        $req.Timeout = 30000
        $req.ReadWriteTimeout = 60000
        $req.UserAgent = "KirbyAdventureRecomp-Setup/1.0"
        $resp = $req.GetResponse()
        $totalBytes = [int64]$resp.ContentLength
        $respStream = $resp.GetResponseStream()
        $fileStream = [System.IO.File]::Create($OutPath)

        $buffer = New-Object byte[] 65536
        $downloaded = [int64]0
        $lastReported = -1.0
        while ($true) {
            $read = $respStream.Read($buffer, 0, $buffer.Length)
            if ($read -le 0) { break }
            $fileStream.Write($buffer, 0, $read)
            $downloaded += $read
            if ($totalBytes -gt 0) {
                $ratio = [Math]::Min([double]$downloaded / [double]$totalBytes, 1.0)
                if (($ratio - $lastReported) -ge 0.05 -or $ratio -ge 1.0) {
                    $lastReported = $ratio
                    $pct = ($PctStart + ($PctEnd - $PctStart) * $ratio).ToString("F2", [System.Globalization.CultureInfo]::InvariantCulture)
                    $mbDone = ($downloaded / 1MB).ToString("F1", [System.Globalization.CultureInfo]::InvariantCulture)
                    $mbTot = ($totalBytes / 1MB).ToString("F1", [System.Globalization.CultureInfo]::InvariantCulture)
                    Write-ProgressLine $pct "Downloading $Label ($mbDone / $mbTot MB)..."
                }
            }
        }
        $fileStream.Flush()
        if ($totalBytes -gt 0 -and $downloaded -ne $totalBytes) {
            throw "Incomplete download for ${Label}: got $downloaded bytes, expected $totalBytes bytes."
        }
        Write-Log "Downloaded $Label ($downloaded bytes)"
    } finally {
        if ($fileStream) { $fileStream.Dispose() }
        if ($respStream) { $respStream.Dispose() }
        if ($resp) { $resp.Close() }
        $ProgressPreference = $prevProgress
    }
}

function Assert-FileSha256([string]$FilePath, [string]$ExpectedSha256, [string]$Label) {
    $actual = (Get-FileHash -LiteralPath $FilePath -Algorithm SHA256).Hash.ToLowerInvariant()
    $expected = $ExpectedSha256.ToLowerInvariant()
    Write-Log "SHA256($Label): actual=$actual expected=$expected"
    if ($actual -ne $expected) {
        throw "SHA-256 verification failed for $Label (expected $expected, got $actual)."
    }
}

function Install-PortableW64DevKit {
    $destDir = Join-Path $ToolchainDir "w64devkit"
    $baseTmp = Get-SpaceFreeBaseTemp
    $tmpRoot = Join-Path $baseTmp ("kirby-w64devkit-" + [Guid]::NewGuid().ToString("N").Substring(0, 8))
    $archivePath = Join-Path $tmpRoot "w64devkit-x64-$W64DevKitVersion.7z.exe"
    $extractDir = Join-Path $tmpRoot "ext"
    New-Item -ItemType Directory -Force -Path $extractDir | Out-Null
    try {
        Write-ProgressLine "0.06" "Downloading portable w64devkit $W64DevKitVersion (~66 MB)..."
        Download-FileWithProgress $W64DevKitUrl $archivePath 0.06 0.16 "w64devkit $W64DevKitVersion"
        Write-ProgressLine "0.17" "Verifying w64devkit checksum..."
        Assert-FileSha256 $archivePath $W64DevKitSha256 "w64devkit $W64DevKitVersion"

        Write-ProgressLine "0.18" "Extracting w64devkit into data/toolchain..."
        Write-Log "Extracting $archivePath -> $extractDir"
        $proc = Start-Process -FilePath $archivePath -ArgumentList @("-y", "-o$extractDir") -Wait -PassThru
        if ($proc.ExitCode -ne 0) {
            throw "w64devkit extractor exited with code $($proc.ExitCode)."
        }

        $extractedRoot = Join-Path $extractDir "w64devkit"
        if (-not (Test-Path -LiteralPath (Join-Path $extractedRoot "bin\gcc.exe") -PathType Leaf)) {
            if (Test-Path -LiteralPath (Join-Path $extractDir "bin\gcc.exe") -PathType Leaf) {
                $extractedRoot = $extractDir
            } else {
                throw "w64devkit extraction did not produce bin\gcc.exe."
            }
        }
        if (-not (Test-Path -LiteralPath (Join-Path $extractedRoot "bin\make.exe") -PathType Leaf)) {
            throw "w64devkit extraction did not produce bin\make.exe."
        }

        Move-DirectorySafe $extractedRoot $destDir
        Write-Log "Installed portable w64devkit $W64DevKitVersion at $destDir"
    } catch {
        if (Test-Path -LiteralPath $archivePath) {
            Remove-Item -LiteralPath $archivePath -Force -ErrorAction SilentlyContinue
        }
        throw
    } finally {
        if (Test-Path -LiteralPath $tmpRoot) {
            Remove-Item -LiteralPath $tmpRoot -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}

function Install-PortablePython {
    $destDir = Join-Path $ToolchainDir "python"
    $baseTmp = Get-SpaceFreeBaseTemp
    $tmpRoot = Join-Path $baseTmp ("kirby-python-" + [Guid]::NewGuid().ToString("N").Substring(0, 8))
    $archivePath = Join-Path $tmpRoot "python-$PythonEmbedVersion-embed-amd64.zip"
    $extractDir = Join-Path $tmpRoot "ext"
    New-Item -ItemType Directory -Force -Path $extractDir | Out-Null
    try {
        Write-ProgressLine "0.20" "Downloading portable Python $PythonEmbedVersion (~11 MB)..."
        Download-FileWithProgress $PythonEmbedUrl $archivePath 0.20 0.23 "Python $PythonEmbedVersion"
        Write-ProgressLine "0.24" "Verifying Python checksum..."
        Assert-FileSha256 $archivePath $PythonEmbedSha256 "Python $PythonEmbedVersion"

        Write-ProgressLine "0.25" "Extracting Python into data/toolchain..."
        Write-Log "Extracting $archivePath -> $extractDir"
        Expand-Archive -LiteralPath $archivePath -DestinationPath $extractDir -Force

        $pyExe = Join-Path $extractDir "python.exe"
        if (-not (Test-WorkingPython $pyExe)) {
            throw "Extracted portable Python failed self-test ($pyExe)."
        }

        Move-DirectorySafe $extractDir $destDir
        Write-Log "Installed portable Python $PythonEmbedVersion at $destDir"
    } catch {
        if (Test-Path -LiteralPath $archivePath) {
            Remove-Item -LiteralPath $archivePath -Force -ErrorAction SilentlyContinue
        }
        throw
    } finally {
        if (Test-Path -LiteralPath $tmpRoot) {
            Remove-Item -LiteralPath $tmpRoot -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}

function Split-OutputLines($Record) {
    $raw = if ($Record -is [System.Management.Automation.ErrorRecord]) {
        $Record.Exception.Message
    } else {
        [string]$Record
    }
    if ($null -eq $raw) { return @() }
    return ($raw -split "`r?`n")
}

function Write-FailureDiagnostics(
    [string]$StepName,
    [string]$ExePath,
    [string[]]$ArgList,
    [int]$ExitCode,
    [System.Collections.Generic.List[string]]$Lines
) {
    [Console]::Error.WriteLine("=== Setup Step Failed ===")
    [Console]::Error.WriteLine("Step: $StepName (exit code $ExitCode)")
    [Console]::Error.WriteLine("InstallDir: $InstallDir")
    [Console]::Error.WriteLine("DataDir: $DataDir")
    [Console]::Error.WriteLine("RomPath: $RomPath")
    [Console]::Error.WriteLine("SafeInstallDir: $SafeInstallDir")
    [Console]::Error.WriteLine("WorkRoot: $WorkRoot")
    [Console]::Error.WriteLine("Tools: CC=$CcBin | Make=$MakeBin | Python=$PythonBin")
    [Console]::Error.WriteLine("Command: $ExePath")
    for ($k = 0; $k -lt $ArgList.Count; $k++) {
        [Console]::Error.WriteLine("  arg[$k]: $($ArgList[$k])")
    }
    if ($Lines -and $Lines.Count -gt 0) {
        [Console]::Error.WriteLine("--- Output ($($Lines.Count) line(s)) ---")
        if ($Lines.Count -le 100) {
            foreach ($l in $Lines) { [Console]::Error.WriteLine($l) }
        } else {
            for ($k = 0; $k -lt 30; $k++) { [Console]::Error.WriteLine($Lines[$k]) }
            [Console]::Error.WriteLine("... ($($Lines.Count - 90) line(s) omitted) ...")
            for ($k = $Lines.Count - 60; $k -lt $Lines.Count; $k++) { [Console]::Error.WriteLine($Lines[$k]) }
        }
    }
    [Console]::Error.WriteLine("Full log: $LogFile")
}

function Invoke-LoggedProcess(
    [string]$StepName,
    [string]$ExePath,
    [string[]]$ArgList,
    [string]$WorkingDir
) {
    Write-Log "STEP=$StepName Exec=$ExePath WorkingDir=$WorkingDir"
    for ($k = 0; $k -lt $ArgList.Count; $k++) {
        Write-Log "  arg[$k]=$(([string]$ArgList[$k]))"
    }
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $lines = New-Object System.Collections.Generic.List[string]
    if ($WorkingDir) { Push-Location -LiteralPath $WorkingDir }
    try {
        & $ExePath @ArgList 2>&1 | ForEach-Object {
            foreach ($line in (Split-OutputLines $_)) {
                Write-Log $line
                $lines.Add($line)
            }
        }
        $code = $LASTEXITCODE
    } finally {
        if ($WorkingDir) { Pop-Location }
        $ErrorActionPreference = $prevEap
    }
    if ($code -ne 0) {
        Write-FailureDiagnostics $StepName $ExePath $ArgList $code $lines
    }
    return $code
}

function Initialize-PrepareLog {
    try {
        Set-Content -LiteralPath $LogFile -Value "" -Encoding UTF8 -ErrorAction SilentlyContinue
    } catch {}
    $appVersion = "unknown"
    try {
        $manifestPath = Join-Path $InstallDir "recomplauncher.json"
        if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
            $m = Get-Content -LiteralPath $manifestPath -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json
            if ($m -and $m.version) { $appVersion = [string]$m.version }
        }
    } catch {}
    Write-Log "Starting Kirby's Adventure Recomp Windows prepare (version=$appVersion)"
    Write-Log "OS=$([Environment]::OSVersion.VersionString) Arch=$env:PROCESSOR_ARCHITECTURE"
    Write-Log "InstallDir=$InstallDir"
    Write-Log "DataDir=$DataDir"
}

if ($Mode -eq "prepare") {
    Initialize-PrepareLog

    if ($MissingValueFlag) {
        $msg = "Error: option '$MissingValueFlag' requires a value."
        $validMsg = "Valid --prepare options: $ValidPrepareOptions"
        Write-Log $msg
        Write-Log $validMsg
        [Console]::Error.WriteLine($msg)
        [Console]::Error.WriteLine($validMsg)
        exit 1
    }

    if ($ExtraArgs.Count -gt 0) {
        $badArgs = ($ExtraArgs | ForEach-Object { Format-ArgForError $_ }) -join " "
        $msg = "Error: unrecognized argument(s) for --prepare: $badArgs"
        $validMsg = "Valid --prepare options: $ValidPrepareOptions"
        Write-Log $msg
        Write-Log $validMsg
        [Console]::Error.WriteLine($msg)
        [Console]::Error.WriteLine($validMsg)
        exit 1
    }

    Write-ProgressLine "0.05" "Checking build tools and ROM..."
    if ([string]::IsNullOrWhiteSpace($RomPath) -or -not (Test-Path -LiteralPath $RomPath -PathType Leaf)) {
        $shown = if ([string]::IsNullOrWhiteSpace($RomPath)) { "<none>" } else { $RomPath }
        $err = "ROM file not found: $shown"
        Write-Log "Error: $err"
        [Console]::Error.WriteLine("Error: $err")
        [Console]::Error.WriteLine("wrong-input game $err")
        exit 2
    }
    $RomPath = (Resolve-Path -LiteralPath $RomPath).Path
    Write-Log "RomPath=$RomPath"

    $ExtraDirs = Get-ExtraToolDirs

    $PythonBin = Find-WorkingPython $ExtraDirs
    $MakeBin = Find-Tool @("mingw32-make", "make") $ExtraDirs $MakeValidator
    $CcBin = $null
    if ($env:CC) {
        $CcBin = Find-Tool @($env:CC) $ExtraDirs $CcValidator
    }
    if (-not $CcBin) {
        $CcBin = Find-Tool @("gcc", "x86_64-w64-mingw32-gcc", "clang") $ExtraDirs $CcValidator
    }
    $W64Installed = $false

    if ((-not $CcBin -or -not $MakeBin) -and $InstallW64DevKit) {
        try {
            Install-PortableW64DevKit
        } catch {
            $msg = "Error installing portable w64devkit: $($_.Exception.Message)"
            Write-Log $msg
            [Console]::Error.WriteLine($msg)
            [Console]::Error.WriteLine("Full log: $LogFile")
            exit 1
        }
        $ExtraDirs = Get-ExtraToolDirs
        $W64Installed = $true
        if (-not $MakeBin) {
            $MakeBin = Find-Tool @("mingw32-make", "make") $ExtraDirs $MakeValidator
        }
        if (-not $CcBin) {
            $CcBin = Find-Tool @("gcc", "x86_64-w64-mingw32-gcc", "clang") $ExtraDirs $CcValidator
        }
    }

    # Never mix portable w64devkit with system tools: if either tool comes from w64devkit
    # (or it was just installed), use its gcc.exe and mingw32-make.exe together.
    $W64Bin = Join-Path $ToolchainDir "w64devkit\bin"
    $W64Gcc = Join-Path $W64Bin "gcc.exe"
    $W64Make = Join-Path $W64Bin "mingw32-make.exe"
    if ((Test-Path -LiteralPath $W64Gcc -PathType Leaf) -and (Test-Path -LiteralPath $W64Make -PathType Leaf)) {
        $usesW64 = ($CcBin -and $CcBin.StartsWith($W64Bin, [StringComparison]::OrdinalIgnoreCase)) -or
                   ($MakeBin -and $MakeBin.StartsWith($W64Bin, [StringComparison]::OrdinalIgnoreCase))
        if ($W64Installed -or $usesW64) {
            $CcBin = $W64Gcc
            $MakeBin = $W64Make
        }
    }

    if (-not $PythonBin -and $InstallPython) {
        try {
            Install-PortablePython
        } catch {
            $msg = "Error installing portable Python 3: $($_.Exception.Message)"
            Write-Log $msg
            [Console]::Error.WriteLine($msg)
            [Console]::Error.WriteLine("Full log: $LogFile")
            exit 1
        }
        $ExtraDirs = Get-ExtraToolDirs
        $PythonBin = Find-WorkingPython $ExtraDirs
    }

    if (-not $PythonBin) {
        $msg = "Error: Python 3 was not found. Enable 'Download portable Python 3' in Easy Setup (or pass --install-python), or install Python 3 / MSYS2 manually."
        Write-Log $msg
        [Console]::Error.WriteLine($msg)
        exit 3
    }

    # Validate ROM early: Kirby's Adventure (USA) PRG0 or Rev 1, iNES header + 786448 bytes.
    $romCode = "import sys,zlib;d=open(sys.argv[1],'rb').read();f=zlib.crc32(d)&0xffffffff;b=zlib.crc32(d[16:])&0xffffffff;rev=('prg0' if (f==0x4F20B058 or b==0xD7794AFC) else ('rev1' if (f==0xC68F0885 or b==0x5ED6F221) else '')) if (d[:4]==b'NES\x1a' and len(d)==786448) else '';print('%08x %08x %d %s'%(f,b,len(d),rev or 'unknown'));sys.exit(0 if rev else 4)"
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $romOut = @(& $PythonBin -c $romCode $RomPath 2>&1)
        $romRc = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $prevEap
    }
    $romLine = if ($romOut.Count -gt 0) { [string]$romOut[0] } else { "" }
    $romParts = @($romLine.Trim() -split '\s+')
    $romCrc = if ($romParts.Count -ge 1 -and $romParts[0]) { $romParts[0] } else { "unknown" }
    $romBodyCrc = if ($romParts.Count -ge 2 -and $romParts[1]) { $romParts[1] } else { "" }
    $romSize = if ($romParts.Count -ge 3) { $romParts[2] } else { "unknown" }
    $RomRev = if ($romParts.Count -ge 4 -and $romParts[3]) { $romParts[3] } else { "unknown" }
    if ($romRc -ne 0) {
        $romHint = ""
        if ($romBodyCrc -eq "2c088dc5") { $romHint = " (looks like the Europe release)" }
        elseif ($romCrc -eq "d7794afc" -or $romCrc -eq "5ed6f221") { $romHint = " (looks like a headerless ROM missing the 16-byte iNES header)" }
        $reason = "unsupported ROM. Kirby's Adventure (USA) PRG0 (CRC32 4f20b058) or Rev 1 (CRC32 c68f0885) is required. Detected CRC32 $romCrc, $romSize bytes$romHint. Europe, Japan, headerless or modified dumps are not supported."
        $msg = "Error: $reason"
        Write-Log $msg
        [Console]::Error.WriteLine($msg)
        [Console]::Error.WriteLine("wrong-input game $reason")
        exit 4
    }
    $GameTomlName = if ($RomRev -eq "rev1") { "game_rev1.toml" } else { "game.toml" }
    Write-Log "Detected ROM revision: $RomRev (crc=$romCrc, body=$romBodyCrc) -> $GameTomlName"

    if (-not $MakeBin) {
        $msg = "Error: GNU Make (mingw32-make or make) was not found. Enable 'Download portable C compiler & Make (w64devkit)' in Easy Setup (or pass --install-w64devkit), or install MSYS2 MinGW-w64 / w64devkit manually."
        Write-Log $msg
        [Console]::Error.WriteLine($msg)
        exit 3
    }

    if (-not $CcBin) {
        $msg = "Error: a C11 MinGW-w64 compiler (gcc or clang) was not found. Enable 'Download portable C compiler & Make (w64devkit)' in Easy Setup (or pass --install-w64devkit), or install MSYS2 MinGW-w64 / w64devkit manually."
        Write-Log $msg
        [Console]::Error.WriteLine($msg)
        exit 3
    }

    Write-Log "PythonBin=$PythonBin"
    Write-Log "MakeBin=$MakeBin"
    Write-Log "CcBin=$CcBin"
    try {
        $ccVer = @(& $CcBin --version 2>$null)
        if ($ccVer.Count -gt 0 -and $ccVer[0]) {
            Write-Log "CcVersion=$([string]$ccVer[0])"
        }
    } catch {}

    # Prepend verified tool directories to PATH (compiler/make first so MinGW runtime DLLs
    # and binutils are always resolved; Python is pinned by full path below if shadowed) and pass
    # bare executable names to Make to avoid backslash/space quoting issues.
    $prependDirs = @(
        (Split-Path -Parent $CcBin),
        (Split-Path -Parent $MakeBin),
        (Split-Path -Parent $PythonBin)
    ) | Select-Object -Unique
    $env:PATH = ($prependDirs -join ";") + ";" + $env:PATH
    $CcMakeName = Split-Path -Leaf $CcBin
    $PythonMakeArg = Split-Path -Leaf $PythonBin
    if ($PythonBin -match '\\WindowsApps\\') {
        $prevEap = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        try {
            $pyOut = @(& $PythonBin -c "import os,sys; print(os.path.realpath(sys.executable))" 2>$null)
            $realPy = if ($pyOut.Count -gt 0) { [string]$pyOut[0] } else { "" }
            if ($LASTEXITCODE -eq 0 -and $realPy -and (Test-Path -LiteralPath $realPy.Trim() -PathType Leaf)) {
                $PythonMakeArg = $realPy.Trim() -replace '\\', '/'
            }
        } finally {
            $ErrorActionPreference = $prevEap
        }
    }

    # If a bare python name would resolve to a different executable than $PythonBin
    # (e.g. shadowed by a python.exe in the compiler/make dir), pass the full path.
    if ($PythonMakeArg -notmatch '/') {
        $resolvedPy = (Get-Command $PythonMakeArg -ErrorAction SilentlyContinue | Select-Object -First 1).Source
        if (-not $resolvedPy -or ($resolvedPy -ine $PythonBin)) {
            $PythonMakeArg = $PythonBin -replace '\\', '/'
        }
    }

    # Isolate Make from any inherited jobserver flags.
    $env:MAKEFLAGS = $null
    $env:MFLAGS = $null

    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

    $BaseTmp = Get-SpaceFreeBaseTemp
    $WorkRoot = Join-Path $BaseTmp ("kirby-recomp-build-" + [Guid]::NewGuid().ToString("N").Substring(0, 8))
    $WorkTmp = Join-Path $WorkRoot "tmp"
    $WorkBuildDir = Join-Path $WorkRoot "b"
    $WorkInstallLink = $null
    $SafeInstallDir = $InstallDir

    New-Item -ItemType Directory -Force -Path $WorkTmp | Out-Null
    New-Item -ItemType Directory -Force -Path $WorkBuildDir | Out-Null
    $env:TMPDIR = $WorkTmp
    $env:TEMP = $WorkTmp
    $env:TMP = $WorkTmp

    if ($InstallDir -match '[\s''&()!#%$^]|[^\x20-\x7E]') {
        try {
            $WorkInstallLink = Join-Path $WorkRoot "s"
            New-Item -ItemType Junction -Path $WorkInstallLink -Target $InstallDir | Out-Null
            $SafeInstallDir = $WorkInstallLink
        } catch {
            $WorkInstallLink = $null
            $SafeInstallDir = $InstallDir
        }
    }

    Write-Log "WorkRoot=$WorkRoot SafeInstallDir=$SafeInstallDir"

    try {
        $RecompilerBin = Join-Path $SafeInstallDir "nesrecomp\NESRecomp.exe"
        if (-not (Test-Path -LiteralPath $RecompilerBin -PathType Leaf)) {
            Write-ProgressLine "0.15" "Building NESRecomp static recompiler..."
            $RecompilerMakePath = (Join-Path $WorkBuildDir "NESRecomp.exe") -replace '\\', '/'
            $RecompilerBin = Join-Path $WorkBuildDir "NESRecomp.exe"
            $rc = Invoke-LoggedProcess "Build NESRecomp" $MakeBin @(
                "-C", $SafeInstallDir,
                "TARGET_OS=windows",
                "CC=$CcMakeName",
                "PYTHON=$PythonMakeArg",
                "RECOMPILER=$RecompilerMakePath",
                "recompiler"
            ) $null
            if ($rc -ne 0) { exit $(if ($rc -eq 2 -or $rc -eq 3 -or $rc -eq 4) { 1 } else { $rc }) }
        }

        Write-ProgressLine "0.30" "Recompiling 6502 ROM into C11 translation units..."
        $GenDir = Join-Path $WorkBuildDir "generated"
        if (Test-Path -LiteralPath $GenDir) {
            Remove-Item -LiteralPath $GenDir -Recurse -Force
        }
        $GameToml = Join-Path $SafeInstallDir $GameTomlName
        if (-not (Test-Path -LiteralPath $GameToml -PathType Leaf)) {
            Write-FailureDiagnostics "NESRecomp" $RecompilerBin @($RomPath, "--game", $GameToml) 1 (
                [System.Collections.Generic.List[string]]@("Error: $GameTomlName not found at $GameToml")
            )
            exit 1
        }
        # Copy the ROM to a clean ASCII path so Unicode/spaces/quotes never break ANSI fopen.
        $SafeRom = Join-Path $WorkRoot "input.nes"
        Copy-Item -LiteralPath $RomPath -Destination $SafeRom -Force
        $rc = Invoke-LoggedProcess "NESRecomp" $RecompilerBin @($SafeRom, "--game", $GameToml) $WorkBuildDir
        if ($rc -ne 0) { exit $(if ($rc -eq 2 -or $rc -eq 3 -or $rc -eq 4) { 1 } else { $rc }) }

        Write-ProgressLine "0.50" "Applying enhancement hooks (WideActors, Spatial SFX, Jump Assist)..."
        $PatchScript = Join-Path $SafeInstallDir "patches\patch_generated.py"
        $rc = Invoke-LoggedProcess "Patch Generated Sources" $PythonBin @($PatchScript, "--dir", $GenDir) $null
        if ($rc -ne 0) { exit $(if ($rc -eq 2 -or $rc -eq 3 -or $rc -eq 4) { 1 } else { $rc }) }

        $Jobs = [Environment]::ProcessorCount
        if (-not $Jobs -or $Jobs -lt 1) { $Jobs = 4 }
        if ($Jobs -gt 16) { $Jobs = 16 }

        $BankCount = @(Get-ChildItem -LiteralPath $GenDir -Filter "kirby_full_bank*.c" -ErrorAction SilentlyContinue).Count
        $TotalSteps = $BankCount + 47
        $DoneSteps = 0

        Write-ProgressLine "0.60" "Compiling native Windows binary ($Jobs threads, $TotalSteps units)..."
        $GenMakePath = $GenDir -replace '\\', '/'
        $ObjMakePath = (Join-Path $WorkBuildDir "obj") -replace '\\', '/'
        $BinMakePath = (Join-Path $WorkBuildDir "kirby_recomp.exe") -replace '\\', '/'

        $makeArgs = @(
            "-C", $SafeInstallDir,
            "-j$Jobs",
            "TARGET_OS=windows",
            "CC=$CcMakeName",
            "ROM_REV=$RomRev",
            "PYTHON=$PythonMakeArg",
            "SKIP_PATCHES=1",
            "GEN_DIR=$GenMakePath",
            "OBJ_DIR=$ObjMakePath",
            "TARGET=$BinMakePath",
            "all"
        )

        Write-Log "STEP=Compile Exec=$MakeBin"
        for ($k = 0; $k -lt $makeArgs.Count; $k++) {
            Write-Log "  arg[$k]=$(([string]$makeArgs[$k]))"
        }
        $prevEap = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        $buildLines = New-Object System.Collections.Generic.List[string]
        try {
            & $MakeBin @makeArgs 2>&1 | ForEach-Object {
                foreach ($line in (Split-OutputLines $_)) {
                    Write-Log $line
                    $buildLines.Add($line)

                    if ($line -match '^"?Compiling ') {
                        $DoneSteps += 1
                        $frac = [Math]::Min($DoneSteps / [Math]::Max($TotalSteps, 1), 1.0)
                        $pct = (0.60 + 0.32 * $frac).ToString("F2", [System.Globalization.CultureInfo]::InvariantCulture)
                        Write-ProgressLine $pct "Compiling native Windows binary ($DoneSteps/$TotalSteps)..."
                    } elseif ($line -match '^"?Linking ') {
                        Write-ProgressLine "0.93" "Linking kirby_recomp.exe..."
                    }
                }
            }
            $rc = $LASTEXITCODE
        } finally {
            $ErrorActionPreference = $prevEap
        }

        if ($rc -ne 0) {
            Write-FailureDiagnostics "Compile kirby_recomp.exe" $MakeBin $makeArgs $rc $buildLines
            exit $(if ($rc -eq 2 -or $rc -eq 3 -or $rc -eq 4) { 1 } else { $rc })
        }

        $BuiltExe = Join-Path $WorkBuildDir "kirby_recomp.exe"
        if (-not (Test-Path -LiteralPath $BuiltExe -PathType Leaf)) {
            $msg = "Error: build completed without producing $BuiltExe. See $LogFile"
            Write-Log $msg
            [Console]::Error.WriteLine($msg)
            exit 1
        }

        Write-ProgressLine "0.95" "Copying executable and runtime files..."
        Copy-Item -LiteralPath $BuiltExe -Destination $BinPath -Force

        $BuiltDll = Join-Path $WorkBuildDir "SDL2.dll"
        $FallbackDll = Join-Path $SafeInstallDir "nesrecomp\runner\external\SDL2\lib\x64\SDL2.dll"
        $DstDll = Join-Path $BuildDir "SDL2.dll"
        if (Test-Path -LiteralPath $BuiltDll -PathType Leaf) {
            Copy-Item -LiteralPath $BuiltDll -Destination $DstDll -Force
        } elseif (Test-Path -LiteralPath $FallbackDll -PathType Leaf) {
            Copy-Item -LiteralPath $FallbackDll -Destination $DstDll -Force
        } else {
            $msg = "Error: SDL2.dll was not found (looked in $BuiltDll and $FallbackDll). See $LogFile"
            Write-Log $msg
            [Console]::Error.WriteLine($msg)
            exit 1
        }
    } finally {
        # Delete the NTFS junction directly BEFORE recursive cleanup so PowerShell 5.1
        # never traverses into $InstallDir.
        if ($WorkInstallLink -and (Test-Path -LiteralPath $WorkInstallLink)) {
            try { [System.IO.Directory]::Delete($WorkInstallLink, $false) } catch {}
        }
        if ($WorkRoot -and (Test-Path -LiteralPath $WorkRoot)) {
            Remove-Item -LiteralPath $WorkRoot -Recurse -Force -ErrorAction SilentlyContinue
        }
    }

    # Remove any legacy intermediate folders inside $BuildDir from older releases.
    foreach ($legacyDir in @("obj", "generated")) {
        $p = Join-Path $BuildDir $legacyDir
        if (Test-Path -LiteralPath $p) {
            Remove-Item -LiteralPath $p -Recurse -Force -ErrorAction SilentlyContinue
        }
    }

    New-Item -ItemType Directory -Force -Path (Join-Path $DataDir "saves") | Out-Null
    New-Item -ItemType Directory -Force -Path (Join-Path $DataDir "savestates") | Out-Null
    $RomCfgPath = Join-Path $DataDir "rom.cfg"
    [System.IO.File]::WriteAllText($RomCfgPath, "$RomPath`n", [System.Text.UTF8Encoding]::new($false))
    Write-Log "Saved ROM path to $RomCfgPath"

    Write-ProgressLine "1.00" "Kirby's Adventure Recomp is ready to play."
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

$prevEap = $ErrorActionPreference
$ErrorActionPreference = "Continue"
try {
    if (-not [string]::IsNullOrWhiteSpace($RomPath)) {
        & $BinPath $RomPath @ExtraArgs
    } else {
        & $BinPath @ExtraArgs
    }
    $exitCode = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $prevEap
}
exit $exitCode
