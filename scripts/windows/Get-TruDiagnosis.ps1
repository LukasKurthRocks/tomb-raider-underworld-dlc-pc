<#
.SYNOPSIS
    Troubleshooting report for Tomb Raider: Underworld with the DLC port: hardware, game folder, saves, crashes - one
    text report plus a zip to send. Read only.
.DESCRIPTION
    Collects what is usually asked first when the game does not start, crashes or looks wrong:
      System   Windows version, CPU and logical CPU count (32 or more needs exe stage 51 or /affinity), RAM, graphics
               card and driver, display refresh rates, free space on the game drive
      Game     game folder (found in the Steam libraries or GOG, or -GameDir), tru.exe md5 and exe chain stage, d3d9.dll
               wrapper, plugin loader and .asi plugins with version and md5, mods folder size, save folder (names, sizes,
               dates only - files are not opened)
      Crashes  crash dumps of tru.exe (list; copies with -IncludeDumps), Windows events for tru.exe (application error /
               hang) and display driver resets of the last -Days days, whether Windows writes full dumps for tru.exe
      Frames   bonus while the game runs and ffmpeg is on PATH: -FpsSeconds of the game window recorded, the images
               that differ from the one before counted = real frames per second (overlays may show twice that)
    Nothing in the game folder, the saves or the registry is changed. The only change, and only with -Apply:
      -EnableCrashDumps   HKLM\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\tru.exe: DumpType 2 (full),
                          DumpCount 5, DumpFolder %LOCALAPPDATA%\CrashDumps (needs an administrator PowerShell)
      -DisableCrashDumps  removes that key again
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Get-TruDiagnosis.ps1
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Get-TruDiagnosis.ps1 -GameDir 'D:\Games\Tomb Raider Underworld' -IncludeDumps
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Get-TruDiagnosis.ps1 -EnableCrashDumps -Apply
#>
[CmdletBinding()]
param(
    [string]$GameDir = '',
    [string]$OutDir = '',
    [ValidateRange(1, 365)][int]$Days = 30,
    [switch]$IncludeDumps,
    [ValidateRange(1, 20)][int]$DumpCount = 3,
    [string[]]$ExcludeName = @(),
    [string]$HashList = '',
    [switch]$NoZip,
    [switch]$SkipFps,
    [ValidateRange(5, 120)][int]$FpsSeconds = 15,
    [switch]$EnableCrashDumps,
    [switch]$DisableCrashDumps,
    [switch]$Apply,
    [switch]$Trace
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if ($Trace) {
    Set-PSDebug -Trace 1
}
[System.Threading.Thread]::CurrentThread.CurrentCulture = [System.Globalization.CultureInfo]::InvariantCulture

$LocalDumpsKey = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\tru.exe'
# md5 of tru.exe -> what it is; more from -HashList (tab separated: md5, name), e.g. the exe hash list of the port
$KnownExe = @{
    '817b2ddc362bb9adc85177b892589704' = 'exe chain stage 49 (mission)'
    '31e73fc7ce89edb1233c24658ef6aa69' = 'exe chain stage 50 (continue)'
    '6751d4f8532d387b5da06d10d5912eea' = 'exe chain stage 51 (threadcap)'
}

$Stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
if (!$OutDir) {
    $OutDir = Join-Path ([System.IO.Path]::GetTempPath()) ('TruDiagnosis_' + $Stamp)
}
$null = New-Item -ItemType Directory -Force -Path $OutDir
$script:LogFile = Join-Path $OutDir ('Get-TruDiagnosis_{0}.log' -f $Stamp)
$script:Report = New-Object System.Collections.Generic.List[string]
$script:Warnings = New-Object System.Collections.Generic.List[string]

function Write-Log {
    param([string]$Message)
    $Line = '{0} {1}' -f (Get-Date -Format 'HH:mm:ss'), $Message
    Add-Content -LiteralPath $script:LogFile -Value $Line -Encoding UTF8
    Write-Verbose $Line
}

function Add-Line {
    param([string]$Text = '')
    $script:Report.Add($Text)
    Write-Host $Text
}

function Add-Warning {
    param([string]$Text)
    $script:Warnings.Add($Text)
    Add-Line ('  [!] ' + $Text)
}

function Invoke-Section {
    param([string]$Title, [scriptblock]$Body)
    Add-Line ''
    Add-Line ('== ' + $Title + ' ==')
    Write-Log "section $Title"
    try {
        & $Body
    } catch {
        Add-Line ('  (section failed: ' + $_.Exception.Message + ')')
        Write-Log ("section $Title failed: " + $_.Exception.Message)
    }
}

function Test-Excluded {
    param([string]$Name)
    foreach ($Pattern in $ExcludeName) {
        if ($Name -like $Pattern) {
            return $true
        }
    }
    return $false
}

function Get-Md5 {
    param([string]$Path)
    return (Get-FileHash -Algorithm MD5 -LiteralPath $Path).Hash.ToLowerInvariant()
}

function Format-Bytes {
    param([double]$Bytes)
    if ($Bytes -ge 1GB) {
        return '{0:N1} GB' -f ($Bytes / 1GB)
    }
    return '{0:N0} MB' -f ($Bytes / 1MB)
}

function Get-SteamLibraryFolders {
    $SteamPath = $null
    foreach ($Key in @('HKCU:\Software\Valve\Steam', 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam')) {
        $Item = Get-ItemProperty -LiteralPath $Key -ErrorAction SilentlyContinue
        if (!$Item) {
            continue
        }
        foreach ($Name in @('SteamPath', 'InstallPath')) {
            if ($Item.PSObject.Properties[$Name] -and $Item.$Name) {
                $SteamPath = $Item.$Name
                break
            }
        }
        if ($SteamPath) {
            break
        }
    }
    if (!$SteamPath) {
        return @()
    }
    $Folders = New-Object System.Collections.Generic.List[string]
    $Folders.Add(($SteamPath -replace '/', '\'))
    $Vdf = Join-Path $SteamPath 'steamapps\libraryfolders.vdf'
    if (Test-Path -LiteralPath $Vdf) {
        foreach ($Match in [regex]::Matches((Get-Content -LiteralPath $Vdf -Raw), '"path"\s+"([^"]+)"')) {
            $Folders.Add(($Match.Groups[1].Value -replace '\\\\', '\'))
        }
    }
    return @($Folders | Select-Object -Unique)
}

function Find-GameDir {
    if ($GameDir) {
        return $GameDir
    }
    foreach ($Library in Get-SteamLibraryFolders) {
        $Candidate = Join-Path $Library 'steamapps\common\Tomb Raider Underworld'
        if (Test-Path -LiteralPath (Join-Path $Candidate 'tru.exe')) {
            return $Candidate
        }
    }
    foreach ($Key in @('HKLM:\SOFTWARE\WOW6432Node\GOG.com\Games', 'HKLM:\SOFTWARE\GOG.com\Games')) {
        foreach ($Game in @(Get-ChildItem -LiteralPath $Key -ErrorAction SilentlyContinue)) {
            $Item = Get-ItemProperty -LiteralPath $Game.PSPath -ErrorAction SilentlyContinue
            if (!$Item -or !$Item.PSObject.Properties['path']) {
                continue
            }
            if (Test-Path -LiteralPath (Join-Path $Item.path 'tru.exe')) {
                return $Item.path
            }
        }
    }
    return ''
}

function Read-HashList {
    if (!$HashList) {
        return
    }
    if (!(Test-Path -LiteralPath $HashList)) {
        Add-Warning "hash list not found: $HashList"
        return
    }
    foreach ($Row in Get-Content -LiteralPath $HashList) {
        $Parts = $Row -split "`t"
        if ($Parts.Count -lt 2 -or $Parts[0] -notmatch '^[0-9a-fA-F]{32}$') {
            continue
        }
        $KnownExe[$Parts[0].ToLowerInvariant()] = $Parts[1]
    }
}

function Write-SystemSection {
    $Os = Get-CimInstance Win32_OperatingSystem
    Add-Line ('  Windows      {0} {1} (build {2}), {3}' -f $Os.Caption, $Os.Version, $Os.BuildNumber, $Os.OSArchitecture)
    foreach ($Cpu in @(Get-CimInstance Win32_Processor)) {
        Add-Line ('  CPU          {0} - {1} cores, {2} logical CPUs' -f $Cpu.Name.Trim(), $Cpu.NumberOfCores, $Cpu.NumberOfLogicalProcessors)
    }
    $Logical = [Environment]::ProcessorCount
    if ($Logical -ge 32) {
        Add-Warning ("$Logical logical CPUs: the original exe crashes at start with 32 or more; use exe chain stage 51 " +
            'or start with: start "" /affinity FFFF tru.exe')
    }
    Add-Line ('  RAM          {0}' -f (Format-Bytes ([double]$Os.TotalVisibleMemorySize * 1KB)))
    foreach ($Gpu in @(Get-CimInstance Win32_VideoController)) {
        $DriverDate = ''
        if ($Gpu.DriverDate) {
            $DriverDate = $Gpu.DriverDate.ToString('yyyy-MM-dd')
        }
        Add-Line ('  GPU          {0} - driver {1} ({2}), {3}x{4} at {5} Hz' -f $Gpu.Name, $Gpu.DriverVersion, $DriverDate,
            $Gpu.CurrentHorizontalResolution, $Gpu.CurrentVerticalResolution, $Gpu.CurrentRefreshRate)
    }
}

function Write-GameSection {
    param([string]$Dir)
    if (!$Dir) {
        Add-Warning 'game folder not found (Steam libraries, GOG) - pass -GameDir'
        return
    }
    Add-Line "  folder       $Dir"
    $Drive = Get-PSDrive -Name $Dir.Substring(0, 1) -ErrorAction SilentlyContinue
    if ($Drive) {
        Add-Line ('  free space   {0} on {1}:' -f (Format-Bytes $Drive.Free), $Drive.Name)
    }
    $Exe = Join-Path $Dir 'tru.exe'
    if (!(Test-Path -LiteralPath $Exe)) {
        Add-Warning 'tru.exe missing in the game folder'
        return
    }
    $Md5 = Get-Md5 $Exe
    $What = 'unknown (not in the list; pass -HashList with the exe hash list)'
    if ($KnownExe.ContainsKey($Md5)) {
        $What = $KnownExe[$Md5]
    }
    Add-Line "  tru.exe      $Md5 = $What"
    foreach ($Name in @('d3d9.dll', 'dinput8.dll', 'binkw32.dll', 'dxgi.dll', 'd3d11.dll', 'dgVoodoo.conf', 'dxvk.conf')) {
        $Path = Join-Path $Dir $Name
        if (!(Test-Path -LiteralPath $Path)) {
            continue
        }
        $Info = (Get-Item -LiteralPath $Path).VersionInfo
        $Label = (@($Info.ProductName, $Info.FileDescription, $Info.FileVersion) | Where-Object { $_ }) -join ' | '
        Add-Line ('  {0,-12} {1} {2}' -f $Name, (Get-Md5 $Path), $Label)
    }
    $Plugins = @(Get-ChildItem -LiteralPath $Dir -Filter '*.asi' -File -ErrorAction SilentlyContinue)
    $Plugins += @(Get-ChildItem -LiteralPath (Join-Path $Dir 'scripts') -Filter '*.asi' -File -ErrorAction SilentlyContinue)
    $Shown = 0
    foreach ($Plugin in $Plugins) {
        if (Test-Excluded $Plugin.Name) {
            continue
        }
        Add-Line ('  plugin       {0,-28} {1} {2}' -f $Plugin.Name, (Get-Md5 $Plugin.FullName), $Plugin.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))
        $Shown++
    }
    if ($Shown -eq 0) {
        Add-Line '  plugin       none (.asi in the game folder or scripts\)'
    }
    $Mods = Join-Path $Dir 'mods'
    if (Test-Path -LiteralPath $Mods) {
        $Files = @(Get-ChildItem -LiteralPath $Mods -Recurse -File -ErrorAction SilentlyContinue)
        $Size = ($Files | Measure-Object -Property Length -Sum).Sum
        Add-Line ('  mods\        {0} files, {1}' -f $Files.Count, (Format-Bytes ([double]$Size)))
    }
}

function Write-SavesSection {
    $Dir = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Eidos\Tomb Raider - Underworld'
    if (!(Test-Path -LiteralPath $Dir)) {
        Add-Line "  no save folder at $Dir"
        return
    }
    Add-Line "  folder       $Dir"
    # names, sizes and dates only: never open the files (cloud placeholders would be downloaded)
    foreach ($File in @(Get-ChildItem -LiteralPath $Dir -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending)) {
        $Cloud = ''
        # Offline (0x1000) or RecallOnDataAccess (0x400000, OneDrive files on demand)
        if (([int]$File.Attributes -band 0x401000) -ne 0) {
            $Cloud = '  (cloud placeholder, not on this PC)'
        }
        Add-Line ('  {0,-28} {1,10:N0} B  {2}{3}' -f $File.Name, $File.Length, $File.LastWriteTime.ToString('yyyy-MM-dd HH:mm'), $Cloud)
    }
}

function Write-CrashSection {
    $DumpDir = Join-Path $env:LOCALAPPDATA 'CrashDumps'
    $Dumps = @(Get-ChildItem -LiteralPath $DumpDir -Filter 'tru.exe*.dmp' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending)
    Add-Line ('  crash dumps  {0} in {1}' -f $Dumps.Count, $DumpDir)
    foreach ($Dump in ($Dumps | Select-Object -First $DumpCount)) {
        Add-Line ('    {0}  {1}  {2}' -f $Dump.LastWriteTime.ToString('yyyy-MM-dd HH:mm'), (Format-Bytes $Dump.Length), $Dump.Name)
        if ($IncludeDumps) {
            Copy-Item -LiteralPath $Dump.FullName -Destination (Join-Path $OutDir $Dump.Name)
        }
    }
    $Local = Get-ItemProperty -LiteralPath $LocalDumpsKey -ErrorAction SilentlyContinue
    if ($Local) {
        Add-Line ('  full dumps   on for tru.exe (DumpType {0})' -f $Local.DumpType)
    } else {
        Add-Line '  full dumps   off (Windows keeps only small reports; -EnableCrashDumps -Apply turns them on)'
    }
    $Since = (Get-Date).AddDays(-$Days)
    $AppEvents = @(Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000, 1002; StartTime = $Since } -ErrorAction SilentlyContinue |
            Where-Object { $_.Message -match 'tru\.exe' })
    Add-Line ('  tru.exe events (application error 1000 / hang 1002) in {0} days: {1}' -f $Days, $AppEvents.Count)
    foreach ($Event in ($AppEvents | Select-Object -First 10)) {
        $Module = ''
        if ($Event.Message -match '(?m)(Faulting module name|Name des fehlerhaften Moduls):\s*([^,\r\n]+)') {
            $Module = ' module ' + $Matches[2].Trim()
        }
        if ($Event.Message -match '(?m)(Exception code|Ausnahmecode):\s*(0x[0-9a-fA-F]+)') {
            $Module += ' code ' + $Matches[2]
        }
        Add-Line ('    {0}  id {1}{2}' -f $Event.TimeCreated.ToString('yyyy-MM-dd HH:mm'), $Event.Id, $Module)
    }
    $DriverResets = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; Id = 4101; StartTime = $Since } -ErrorAction SilentlyContinue)
    Add-Line ('  display driver resets (event 4101) in {0} days: {1}' -f $Days, $DriverResets.Count)
    foreach ($Event in ($DriverResets | Select-Object -First 5)) {
        Add-Line ('    {0}' -f $Event.TimeCreated.ToString('yyyy-MM-dd HH:mm'))
    }
}

function Get-LastFrameCount {
    param([string]$ProgressFile)
    $Hits = @(Select-String -LiteralPath $ProgressFile -Pattern '^frame=(\d+)\s*$')
    if ($Hits.Count -eq 0) {
        return 0
    }
    return [int]$Hits[-1].Matches[0].Groups[1].Value
}

function Invoke-FfmpegQuiet {
    param([string]$Ffmpeg, [string[]]$Arguments)
    $OldPreference = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $Output = @(& $Ffmpeg @Arguments 2>&1)
    $ExitCode = $LASTEXITCODE
    $ErrorActionPreference = $OldPreference
    foreach ($Line in $Output) {
        Add-Content -LiteralPath $script:LogFile -Value ('    ffmpeg: ' + $Line) -Encoding UTF8
    }
    return $ExitCode
}

function Write-FpsSection {
    # bonus: the real frame rate from a short window capture (same method as tools/win_diag/fps_check.py)
    if ($SkipFps) {
        Add-Line '  skipped (-SkipFps)'
        return
    }
    if (!(Get-Process -Name 'tru' -ErrorAction SilentlyContinue)) {
        Add-Line '  game not running - start it, load a level and run this again for a frame rate measurement'
        return
    }
    $Command = Get-Command 'ffmpeg' -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (!$Command) {
        Add-Line '  ffmpeg not found (on PATH) - no frame rate measurement'
        return
    }
    Write-Host ("  recording the game window for $FpsSeconds s: switch to the game now and move the camera the whole time")
    Start-Sleep -Seconds 5
    $Video = Join-Path $OutDir 'fps_check.mp4'
    $ProgressRecord = Join-Path $OutDir 'fps_check.record.txt'
    $ProgressCount = Join-Path $OutDir 'fps_check.count.txt'
    $RecordExit = Invoke-FfmpegQuiet -Ffmpeg $Command.Source -Arguments @('-hide_banner', '-nostats', '-loglevel', 'error', '-y',
        '-progress', $ProgressRecord, '-f', 'gdigrab', '-framerate', '60', '-t', "$FpsSeconds", '-i', 'title=Tomb Raider: Underworld',
        '-c:v', 'libx264', '-preset', 'ultrafast', '-crf', '12', '-pix_fmt', 'yuv420p', $Video)
    if ($RecordExit -ne 0) {
        Add-Line "  recording failed (ffmpeg exit $RecordExit, see the log)"
        return
    }
    $CountExit = Invoke-FfmpegQuiet -Ffmpeg $Command.Source -Arguments @('-hide_banner', '-nostats', '-loglevel', 'error', '-y',
        '-progress', $ProgressCount, '-i', $Video, '-vf', 'mpdecimate', '-fps_mode', 'vfr', '-f', 'null', 'NUL')
    $Captured = Get-LastFrameCount -ProgressFile $ProgressRecord
    $Distinct = Get-LastFrameCount -ProgressFile $ProgressCount
    Remove-Item -LiteralPath $Video, $ProgressRecord, $ProgressCount -ErrorAction SilentlyContinue
    if ($CountExit -ne 0 -or $Captured -eq 0) {
        Add-Line "  counting failed (ffmpeg exit $CountExit, captured $Captured)"
        return
    }
    $CapturedPerSecond = $Captured / [double]$FpsSeconds
    $DistinctPerSecond = $Distinct / [double]$FpsSeconds
    Add-Line ('  captured     {0:N1} images per second (the limit of this measurement)' -f $CapturedPerSecond)
    Add-Line ('  distinct     {0:N1} per second = frames the game really showed' -f $DistinctPerSecond)
    if ($DistinctPerSecond / $CapturedPerSecond -ge 0.9) {
        Add-Line '  the game is at least this fast; the capture is the limit'
    }
    if ($DistinctPerSecond -lt 25) {
        Add-Warning ('only {0:N0} real frames per second' -f $DistinctPerSecond)
    }
}

function Test-Administrator {
    $Principal = New-Object Security.Principal.WindowsPrincipal ([Security.Principal.WindowsIdentity]::GetCurrent())
    return $Principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Set-CrashDumpSetting {
    $Action = 'remove the key'
    if ($EnableCrashDumps) {
        $Action = 'DumpType 2, DumpCount 5, DumpFolder %LOCALAPPDATA%\CrashDumps'
    }
    Write-Host "Change: $LocalDumpsKey -> $Action"
    if (!$Apply) {
        Write-Host 'Dry run: nothing changed. Add -Apply in an administrator PowerShell.'
        return 0
    }
    if (!(Test-Administrator)) {
        Write-Host 'Needs an administrator PowerShell (HKLM). Nothing changed.'
        return 1
    }
    if ($DisableCrashDumps) {
        Remove-Item -LiteralPath $LocalDumpsKey -ErrorAction SilentlyContinue
        Write-Log 'LocalDumps key for tru.exe removed'
        Write-Host 'Done: full dumps for tru.exe are off.'
        return 0
    }
    $null = New-Item -Path $LocalDumpsKey -Force
    New-ItemProperty -LiteralPath $LocalDumpsKey -Name DumpType -PropertyType DWord -Value 2 -Force | Out-Null
    New-ItemProperty -LiteralPath $LocalDumpsKey -Name DumpCount -PropertyType DWord -Value 5 -Force | Out-Null
    New-ItemProperty -LiteralPath $LocalDumpsKey -Name DumpFolder -PropertyType ExpandString -Value '%LOCALAPPDATA%\CrashDumps' -Force | Out-Null
    Write-Log 'LocalDumps key for tru.exe written (DumpType 2)'
    Write-Host 'Done: the next crash of tru.exe writes a full dump. Undo with -DisableCrashDumps -Apply.'
    return 0
}

if ($EnableCrashDumps -and $DisableCrashDumps) {
    Write-Host '-EnableCrashDumps and -DisableCrashDumps exclude each other.'
    exit 2
}
if ($EnableCrashDumps -or $DisableCrashDumps) {
    exit (Set-CrashDumpSetting)
}

Write-Log "Get-TruDiagnosis start, out $OutDir"
Read-HashList
$FoundGameDir = Find-GameDir
Add-Line ('Tomb Raider: Underworld - troubleshooting report, {0}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm'))
Invoke-Section 'System' { Write-SystemSection }
Invoke-Section 'Game' { Write-GameSection -Dir $FoundGameDir }
Invoke-Section 'Saves' { Write-SavesSection }
Invoke-Section 'Crashes' { Write-CrashSection }
Invoke-Section 'Frame rate (bonus, only while the game runs)' { Write-FpsSection }
Add-Line ''
Add-Line ('== Summary: {0} warning(s) ==' -f $script:Warnings.Count)
foreach ($Warning in $script:Warnings) {
    Add-Line ('  - ' + $Warning)
}
$ReportFile = Join-Path $OutDir 'TruDiagnosis.txt'
Set-Content -LiteralPath $ReportFile -Value $script:Report -Encoding UTF8
Write-Host ''
Write-Host "report: $ReportFile"
if (!$NoZip) {
    $ZipFile = Join-Path (Split-Path -Parent $OutDir) ('TruDiagnosis_{0}.zip' -f $Stamp)
    Compress-Archive -Path (Join-Path $OutDir '*') -DestinationPath $ZipFile -Force
    Write-Host "zip (send this file): $ZipFile"
}
Write-Log 'Get-TruDiagnosis end'
exit 0
