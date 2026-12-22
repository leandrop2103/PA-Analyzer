param(
    [int]$QtLaunches = 5,
    [int]$NativeLaunches = 3,
    [int]$AliveWaitMs = 1500
)

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path "$PSScriptRoot\..").Path
$StartTime = Get-Date
$Failures = @()

function Write-Pass([string]$Msg) { Write-Host "[PASS] $Msg" -ForegroundColor Green }
function Write-Fail([string]$Msg) {
    Write-Host "[FAIL] $Msg" -ForegroundColor Red
    $script:Failures += $Msg
}

function Test-Pe32Plus([string]$Path) {
    if (-not (Test-Path $Path)) { return $false }
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 4096) { return $false }
    if ($bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) { return $false }
    $peOff = [BitConverter]::ToInt32($bytes, 0x3C)
    if ($peOff -lt 0 -or ($peOff + 6) -ge $bytes.Length) { return $false }
    if ($bytes[$peOff] -ne 0x50 -or $bytes[$peOff + 1] -ne 0x45 -or $bytes[$peOff + 2] -ne 0 -or $bytes[$peOff + 3] -ne 0) {
        return $false
    }
    $machine = [BitConverter]::ToUInt16($bytes, $peOff + 4)
    return ($machine -eq 0x8664) # IMAGE_FILE_MACHINE_AMD64
}

Write-Host ""
Write-Host "==========================================================" -ForegroundColor Cyan
Write-Host "  PA ANALYZER — BUILD & LAUNCH VERIFICATION AGENT" -ForegroundColor Cyan
Write-Host "==========================================================" -ForegroundColor Cyan

# 1. Read expected version from Version.hpp
$verHpp = Get-Content (Join-Path $Root "include\pa_analyzer\core\Version.hpp") -Raw
if ($verHpp -match 'kAppVersion\s*=\s*"([^"]+)"') {
    $ExpectedVersion = $matches[1]
    Write-Pass "Expected version from Version.hpp: v$ExpectedVersion"
} else {
    Write-Fail "Could not read kAppVersion from Version.hpp"
    $ExpectedVersion = ""
}

# 2. Check PE32+ integrity & file version on all executables
$ExeTargets = @(
    @{ Name = "Qt6 Root";     Path = (Join-Path $Root "PAAnalyzer.exe");                         Launches = $QtLaunches },
    @{ Name = "Qt6 Portable"; Path = (Join-Path $Root "PAAnalyzer_Qt_Portatil\PAAnalyzer.exe");  Launches = $QtLaunches },
    @{ Name = "Native 0-DLL"; Path = (Join-Path $Root "PAAnalyzer_Native.exe");                  Launches = $NativeLaunches }
)

foreach ($t in $ExeTargets) {
    if (-not (Test-Path $t.Path)) {
        Write-Fail "$($t.Name): file not found ($($t.Path))"
        continue
    }
    if (Test-Pe32Plus $t.Path) {
        Write-Pass "$($t.Name): valid PE32+ x64 header"
    } else {
        Write-Fail "$($t.Name): INVALID PE32+ header!"
    }
    if ($ExpectedVersion) {
        $prodVer = (Get-Item $t.Path).VersionInfo.ProductVersion
        if ($prodVer -eq $ExpectedVersion) {
            Write-Pass "$($t.Name): embedded version matches v$ExpectedVersion"
        } else {
            Write-Fail "$($t.Name): version mismatch (expected $ExpectedVersion, got '$prodVer')"
        }
    }
}

# 3. Check required Qt 6 + MSVC runtime DLLs in both Root and Portable folders
$RequiredDlls = @(
    "Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll", "Qt6Network.dll", "Qt6Svg.dll",
    "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll",
    "platforms\qwindows.dll"
)
foreach ($folder in @($Root, (Join-Path $Root "PAAnalyzer_Qt_Portatil"))) {
    $folderLabel = if ($folder -eq $Root) { "Root" } else { "PAAnalyzer_Qt_Portatil" }
    $missing = @()
    foreach ($rel in $RequiredDlls) {
        if (-not (Test-Path (Join-Path $folder $rel))) { $missing += $rel }
    }
    if ($missing.Count -eq 0) {
        Write-Pass "${folderLabel}: all $($RequiredDlls.Count) required runtime DLLs present"
    } else {
        Write-Fail "${folderLabel}: missing DLLs -> $($missing -join ', ')"
    }
}

# 4. Check Qt6 Root & Portable EXEs match identically by SHA-256
$rootHash = (Get-FileHash (Join-Path $Root "PAAnalyzer.exe") -Algorithm SHA256).Hash
$portHash = (Get-FileHash (Join-Path $Root "PAAnalyzer_Qt_Portatil\PAAnalyzer.exe") -Algorithm SHA256).Hash
if ($rootHash -eq $portHash) {
    Write-Pass "Qt6 Root and Portable PAAnalyzer.exe SHA-256 match"
} else {
    Write-Fail "Qt6 Root and Portable PAAnalyzer.exe SHA-256 MISMATCH!"
}

# 5. Multi-Launch Stability Stress Test
Write-Host "`n--- Running Launch Stability Smoke Tests ---" -ForegroundColor Yellow
foreach ($t in $ExeTargets) {
    if (-not (Test-Path $t.Path)) { continue }
    $okCount = 0
    for ($i = 1; $i -le $t.Launches; $i++) {
        $proc = $null
        try {
            $proc = Start-Process -FilePath $t.Path -PassThru -ErrorAction Stop
            Start-Sleep -Milliseconds $AliveWaitMs
            if ($proc.HasExited) {
                $hexCode = "0x{0:X8}" -f ($proc.ExitCode -band 0xFFFFFFFFL)
                Write-Fail "$($t.Name) launch #$i/$($t.Launches) CRASHED with ExitCode $hexCode"
            } else {
                $okCount++
                Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
            }
        } catch {
            Write-Fail "$($t.Name) launch #$i/$($t.Launches) threw exception: $($_.Exception.Message)"
        }
    }
    if ($okCount -eq $t.Launches) {
        Write-Pass "$($t.Name): $okCount/$($t.Launches) launches stayed alive cleanly"
    }
}

# 6. Scan Windows Application Event Log for any crash (ID 1000) during test window
$recentCrashes = Get-WinEvent -FilterHashtable @{
    LogName = 'Application'
    Id = 1000
    StartTime = $StartTime.AddSeconds(-2)
} -ErrorAction SilentlyContinue | Where-Object { $_.Message -match "PAAnalyzer" }

if ($recentCrashes) {
    foreach ($ev in $recentCrashes) {
        Write-Fail "Event Log crash detected at $($ev.TimeCreated): $(($ev.Message -split "`n")[0..3] -join ' | ')"
    }
} else {
    Write-Pass "Windows Event Log: zero PAAnalyzer crash events during verification"
}

Write-Host "`n==========================================================" -ForegroundColor Cyan
if ($Failures.Count -eq 0) {
    Write-Host "  RESULT: VERIFICATION PASSED (ALL CHECKS GREEN)" -ForegroundColor Green
    Write-Host "==========================================================" -ForegroundColor Cyan
    exit 0
} else {
    Write-Host "  RESULT: VERIFICATION FAILED ($($Failures.Count) issue(s))" -ForegroundColor Red
    Write-Host "==========================================================" -ForegroundColor Cyan
    exit 1
}
