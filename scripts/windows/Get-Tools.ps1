<#
.SYNOPSIS
    Downloads the portable tools (Ghidra, Temurin JDK 25, Xenia Canary, Yura, ffmpeg, TRAWindowed, LLVM) into
    <workspace>\bin and verifies SHA-256.

.DESCRIPTION
    Zips go to <workspace>\bin\_download, are checked against the official SHA-256 and only then unpacked into <workspace>\bin.
    Single files (TRAWindowed's d3d9.dll) are copied into their folder instead of unpacked.
    Existing verified zips are not downloaded again; already unpacked tools are left alone.
    Every run writes <workspace>\logs\Get-Tools_<time>.log. -Verbose shows steps, -Debug URLs/paths/hashes,
    -Trace adds a PowerShell line trace.

.PARAMETER Name
    Only the tools whose name matches one of these wildcards, e.g. 'ffmpeg*' (Install-TruAll.ps1 fetches only ffmpeg).
.PARAMETER Check
    Lists every selected tool with URL, target and SHA-256 and whether it is already there; downloads and unpacks
    nothing.

.EXAMPLE
    .\Get-Tools.ps1 -Verbose
.EXAMPLE
    .\Get-Tools.ps1 -Name 'ffmpeg*' -Check
#>
[CmdletBinding()]
param(
    [string[]]$Name,
    [switch]$Check,
    [switch]$Trace
)

$ErrorActionPreference = 'Stop'
if ($PSBoundParameters.ContainsKey('Debug')) { $DebugPreference = 'Continue' }
# shared helpers: Write-Log, Set-TruLogFile, Get-TruWorkspacePath, ...
Import-Module (Join-Path $PSScriptRoot 'TruCommon.psm1') -Force -Verbose:$false

# <workspace> = the folder that holds the repository (see Get-TruWorkspacePath)
$paths  = Get-TruWorkspacePath -ScriptRoot $PSScriptRoot
$root   = $paths.Workspace
$binDir = Join-Path $root 'bin'
$dlDir  = Join-Path $binDir '_download'
$logDir = $paths.Logs

$tools = @(
    @{
        Name   = 'Ghidra 12.2'
        Url    = 'https://github.com/NationalSecurityAgency/ghidra/releases/download/Ghidra_12.2_build/ghidra_12.2_PUBLIC_20261016.zip'
        File   = 'ghidra_12.2_PUBLIC_20261016.zip'
        Sha256 = '2c2cd776db3c1f6a097ba418922378ac3649cadd5e844a6f5f088ae628a7be67'
        Folder = 'ghidra_12.2_PUBLIC'
    },
    @{
        # Ghidra 12.2 requires Java 25 (application.java.min=25)
        Name   = 'Temurin JDK 25.0.5+8'
        Url    = 'https://github.com/adoptium/temurin25-binaries/releases/download/jdk-25.0.5%2B8/OpenJDK25U-jdk_x64_windows_hotspot_25.0.5_8.zip'
        File   = 'OpenJDK25U-jdk_x64_windows_hotspot_25.0.5_8.zip'
        Sha256 = '636bdc13dc649ddc7d5921c5c7d23cca6e44fd19d662b45cc9c02135a6c96c42'
        Folder = 'jdk-25.0.5+8'
    },
    @{
        # Xbox 360 emulator, used to look at the original DLC screens; the zip has no top folder
        Name      = 'Xenia Canary 02d2cb5'
        Url       = 'https://github.com/xenia-canary/xenia-canary-releases/releases/download/02d2cb5/xenia_canary_windows_.zip'
        File      = 'xenia_canary_windows_02d2cb5.zip'
        Sha256    = '1adbb2c1c69cbd5fabadb43d03b4c407db3b245de922e11aba699867c68d0796'
        Folder    = 'xenia-canary'
        OwnFolder = $true
    },
    @{
        # bigfile browser; its FileLists map name hashes to file names (trudlcport expects ref/yura-release/FileLists)
        Name      = 'Yura 1.7.2'
        Url       = 'https://github.com/TheIndra55/Yura/releases/download/v1.7.2/Yura.zip'
        File      = 'Yura-1.7.2.zip'
        Sha256    = '4e482042b9be526de02216145458816145dda10c8a09a56c45871f652458df07'
        Folder    = 'yura-1.7.2'
        OwnFolder = $true
    },
    @{
        # XMA1/XMA2 decoding for the audio conversion (tools/audio_parse.py via TRUDLC_FFMPEG)
        Name   = 'ffmpeg 9.0.2 essentials (gyan.dev)'
        Url    = 'https://github.com/GyanD/codexffmpeg/releases/download/9.0.2/ffmpeg-9.0.2-essentials_build.zip'
        File   = 'ffmpeg-9.0.2-essentials_build.zip'
        Sha256 = '60f467265b1e312373dbcd92200c2618a74850f98d3d078e94296bb3fa2047ba'
        Folder = 'ffmpeg-9.0.2-essentials_build'
    },
    @{
        # windowed mode for the game (d3d9.dll proxy by chreden, MIT); a single dll, no zip.
        # Set-TruDisplay.ps1 -Windowed copies it next to tru.exe, -Fullscreen removes it again.
        Name       = 'TRAWindowed 1.9.0'
        Url        = 'https://github.com/chreden/trawindowed/releases/download/v1.9.0/d3d9.dll'
        File       = 'trawindowed-1.9.0-d3d9.dll'
        Sha256     = '437476c61915675952686fcf72cad6607431a0389e62ae44b80383c7d84fc0ad'
        Folder     = 'trawindowed-1.9.0'
        PlainFile  = 'd3d9.dll'
    },
    @{
        # clang for the exe chain rebuild (upstream work/ws/exe_chain, asmx.py: clang -target i386-pc-linux-gnu);
        # use with CLANG_DIR=<workspace>\bin\llvm-23.1.7\bin. Official release asset, sha256 = GitHub asset digest.
        Name   = 'LLVM 23.1.7'
        Url    = 'https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.7/clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.xz'
        File   = 'clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.xz'
        Sha256 = '3e54d03209f260e806a303304766ce1c8451b931f846fbfb94938416c632eac0'
        Folder = 'llvm-23.1.7'
        TarTop = 'clang+llvm-23.1.7-x86_64-pc-windows-msvc'
    }
)

if ($Name) {
    $tools = @($tools | Where-Object { $toolName = $_.Name; @($Name | Where-Object { $toolName -like $_ }).Count })
}

if ($Check) { New-Item -ItemType Directory -Force -Path $logDir | Out-Null }
else { New-Item -ItemType Directory -Force -Path $dlDir, $logDir | Out-Null }
$logFile = Join-Path $logDir ('Get-Tools_{0}.log' -f (Get-Date -Format 'yyyyMMdd_HHmmss'))
Set-TruLogFile -Path $logFile

function Get-Sha256 {
    param([string]$Path)
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLower()
}

function Expand-TarTool {
    # .tar.xz archives (LLVM): Windows tar.exe into a temp folder next to the target, then the archive's top folder
    # is renamed to the tool folder
    param([hashtable]$Tool, [string]$Archive, [string]$Target)
    $temp = Join-Path $binDir ('_unpack_' + $Tool.Folder)
    New-Item -ItemType Directory -Force -Path $temp | Out-Null
    Write-Log "Unpacking $($Tool.File) with tar.exe (a few minutes) ..."
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        & "$env:SystemRoot\System32\tar.exe" -xf $Archive -C $temp 2>&1 | ForEach-Object { Write-Log ('tar: ' + [string]$_) -Level WARN }
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previous
    }
    if ($code -ne 0) { throw "tar failed for $($Tool.File) (exit code $code); partial files in $temp" }
    $top = Join-Path $temp $Tool.TarTop
    if (!(Test-Path -LiteralPath $top)) { throw "Expected folder not found after unpacking: $top" }
    Move-Item -LiteralPath $top -Destination $Target
    Remove-Item -LiteralPath $temp
    $count = @(Get-ChildItem -LiteralPath $Target -Recurse -File).Count
    Write-Log "$($Tool.Name): unpacked to $Target ($count files)"
}

if ($Trace) { Set-PSDebug -Trace 1 }
try {
    Write-Log "Get-Tools log=$logFile check=$([bool]$Check)" -Level VERBOSE
    if (!$tools.Count) { throw "No tool matches -Name $($Name -join ', ')." }
    foreach ($tool in $tools) {
        $zip    = Join-Path $dlDir $tool.File
        $target = Join-Path $binDir $tool.Folder
        Write-Log "== $($tool.Name)" -Level VERBOSE
        Write-Log "url=$($tool.Url) zip=$zip target=$target" -Level DEBUG

        if (Test-Path -LiteralPath $target) {
            Write-Log "$($tool.Name): already unpacked in $target"
            continue
        }

        $haveValidZip = (Test-Path -LiteralPath $zip) -and ((Get-Sha256 $zip) -eq $tool.Sha256)
        if ($Check) {
            $what = if ($haveValidZip) { "verified zip already there: $zip" } else { "would download $($tool.Url) -> $zip" }
            Write-Log ('Check: {0}: {1}, sha256 {2}, then unpack to {3}' -f $tool.Name, $what, $tool.Sha256, $target)
            continue
        }
        if (!$haveValidZip) {
            Write-Log "Downloading $($tool.File) ..." -Level VERBOSE
            $previous = $ErrorActionPreference
            $ErrorActionPreference = 'Continue'
            try {
                & curl.exe -sSL --fail -o $zip $tool.Url 2>&1 | ForEach-Object { Write-Log ('curl: ' + [string]$_) -Level WARN }
                $code = $LASTEXITCODE
            } finally {
                $ErrorActionPreference = $previous
            }
            if ($code -ne 0) { throw "Download of $($tool.File) failed (curl exit code $code)." }
        }

        $hash = Get-Sha256 $zip
        Write-Log "sha256 $hash (expected $($tool.Sha256)), size $((Get-Item -LiteralPath $zip).Length)" -Level DEBUG
        if ($hash -ne $tool.Sha256) { throw "SHA-256 mismatch for $($tool.File): $hash" }
        Write-Log "$($tool.Name): SHA-256 ok"

        if ($tool.PlainFile) {
            New-Item -ItemType Directory -Force -Path $target | Out-Null
            Copy-Item -LiteralPath $zip -Destination (Join-Path $target $tool.PlainFile)
            Write-Log "$($tool.Name): copied to $(Join-Path $target $tool.PlainFile)"
            continue
        }
        if ($tool.TarTop) {
            Expand-TarTool -Tool $tool -Archive $zip -Target $target
            continue
        }
        $destination = if ($tool.OwnFolder) { $target } else { $binDir }
        Write-Log "Unpacking to $destination ..." -Level VERBOSE
        Expand-Archive -LiteralPath $zip -DestinationPath $destination
        if (!(Test-Path -LiteralPath $target)) { throw "Expected folder not found after unpacking: $target" }
        $count = @(Get-ChildItem -LiteralPath $target -Recurse -File).Count
        Write-Log "$($tool.Name): unpacked to $target ($count files)"
    }
}
catch {
    Write-Log "FAILED: $($_.Exception.Message)" -Level ERROR
    Write-Log ($_.ScriptStackTrace) -Level DEBUG
    throw
}
finally {
    if ($Trace) { Set-PSDebug -Off }
    Write-Host "Log: $logFile"
}
