#!/usr/bin/env pwsh
# One-click runner: build (gcc or cl) and run Ascii01.exe
# Examples:
#   ./run.ps1 --demo 120 60 15 0
#   ./run.ps1 "video.mp4" 120 60 15 0

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Write-Info($msg) { Write-Host "[INFO] $msg" -ForegroundColor Cyan }
function Write-Warn($msg) { Write-Host "[WARN] $msg" -ForegroundColor Yellow }
function Write-Err($msg)  { Write-Host "[ERR ] $msg" -ForegroundColor Red }

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $ScriptDir

$Exe = Join-Path $ScriptDir 'Ascii01.exe'
$Src = Join-Path $ScriptDir 'main.c'

# Defaults
$Width = 120
$Height = 60
$Fps = 15
$Invert = 0
$Mode = $null       # 'demo' or 'video'
$Video = $null
$PlayAudio = $true   # in video mode, play original audio (8-bit) by default

function Show-Usage {
    Write-Host "Usage:"
    Write-Host "  ./run.ps1 --demo [width height fps [invert]]"
    Write-Host "  ./run.ps1 <video_path> [width height fps [invert]]"
    Write-Host ""
    Write-Host "Notes:"
    Write-Host "  - Auto-detect gcc (preferred) or cl to build main.c to Ascii01.exe."
    Write-Host "  - When a video path is provided, ffmpeg availability is required."
    Write-Host "  - invert defaults to 0; set to 1 to invert."
}

if ($args.Count -lt 1) {
    # No args: if BadApple.mp4 exists in script dir, default to play it
    $candidate = Join-Path $ScriptDir 'BadApple.mp4'
    if (Test-Path $candidate) {
        $Mode = 'video'
        $Video = $candidate
    } else {
        Show-Usage
        exit 1
    }
}

# optional global flag to disable audio
if ($args -contains '--noaudio') { $PlayAudio = $false }

if ($args[0] -eq '--demo') {
    $Mode = 'demo'
    if ($args.Count -ge 2) { $Width  = [int]$args[1] }
    if ($args.Count -ge 3) { $Height = [int]$args[2] }
    if ($args.Count -ge 4) { $Fps    = [int]$args[3] }
    if ($args.Count -ge 5) { $Invert = [int]$args[4] }
} elseif ($args[0] -eq '--badapple') {
    $Mode = 'video'
    $Video = Join-Path $ScriptDir 'BadApple.mp4'
    if ($args.Count -ge 2) { $Width  = [int]$args[1] }
    if ($args.Count -ge 3) { $Height = [int]$args[2] }
    if ($args.Count -ge 4) { $Fps    = [int]$args[3] }
    if ($args.Count -ge 5) { $Invert = [int]$args[4] }
} else {
    $Mode = 'video'
    $Video = $args[0]
    if ($args.Count -ge 2) { $Width  = [int]$args[1] }
    if ($args.Count -ge 3) { $Height = [int]$args[2] }
    if ($args.Count -ge 4) { $Fps    = [int]$args[3] }
    if ($args.Count -ge 5) { $Invert = [int]$args[4] }
}

if ($Width -le 0) { $Width = 120 }
if ($Height -le 0) { $Height = 60 }
if ($Fps -le 0) { $Fps = 15 }
if ($Invert -ne 0 -and $Invert -ne 1) { $Invert = 0 }

# Build if needed: when exe missing or older than source
$needBuild = $true
if (Test-Path $Exe) {
    $exeTime = (Get-Item $Exe).LastWriteTimeUtc
    $srcTime = (Get-Item $Src).LastWriteTimeUtc
    if ($exeTime -gt $srcTime) { $needBuild = $false }
}

if ($needBuild) {
    Write-Info 'Building main.c -> Ascii01.exe'
    $gcc = Get-Command gcc -ErrorAction SilentlyContinue
    if ($gcc) {
        & $gcc.Source -O2 -std=c11 -Wall -Wextra -o $Exe $Src -lwinmm
    } else {
        $cl = Get-Command cl -ErrorAction SilentlyContinue
        if (-not $cl) {
            Write-Err 'gcc or cl not found. Please install MinGW-w64 or MSVC and try again.'
            exit 2
        }
        # build with cl
        & $cl.Source /nologo /O2 /EHsc $Src winmm.lib /Fe:$Exe
    }
    if (-not (Test-Path $Exe)) {
        Write-Err 'Build failed: Ascii01.exe not produced.'
        exit 3
    }
    Write-Info 'Build complete'
} else {
    Write-Info 'Ascii01.exe is up to date'
}

# Check ffmpeg in video mode
if ($Mode -eq 'video') {
    if (-not (Test-Path $Video)) {
        Write-Err "Video file not found: $Video"
        exit 4
    }
    if (-not (Get-Command ffmpeg -ErrorAction SilentlyContinue)) {
        Write-Err 'ffmpeg not found. Install it and ensure it is in PATH (check with: ffmpeg -version)'
        exit 5
    }
}

# Run
if ($Mode -eq 'demo') {
    Write-Info "Running demo: ${Width}x${Height} @ ${Fps}fps invert=$Invert"
    & $Exe --demo $Width $Height $Fps $Invert
} else {
    Write-Info "Running video: '$Video' -> ${Width}x${Height} @ ${Fps}fps invert=$Invert"
    $argsExe = @($Video, $Width, $Height, $Fps, $Invert)
    if (-not $PlayAudio) { $argsExe += '--noaudio' }
    & $Exe @argsExe
}

# For double-click, run.bat will pause at the end.
