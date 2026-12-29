param(
    [int]$QtLaunches = 5,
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

# 2. Check PE32+ integrity & file version on Qt 6 executables & Setup installer
$ExeTargets = @(
    @{ Name = "Qt6 Root";     Path = (Join-Path $Root "PAAnalyzer.exe");                         Launches = $QtLaunches },
    @{ Name = "Qt6 Portable"; Path = (Join-Path $Root "PAAnalyzer_Qt_Portatil\PAAnalyzer.exe");  Launches = $QtLaunches }
)

$SetupPath = Join-Path $Root "PAAnalyzer_Setup.exe"
if (Test-Path $SetupPath) {
    Write-Pass "Windows Installer present: PAAnalyzer_Setup.exe ($([math]::Round((Get-Item $SetupPath).Length / 1MB, 2)) MB)"
} else {
    Write-Fail "Windows Installer missing: PAAnalyzer_Setup.exe"
}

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

# 3. Check required Qt 6 + MSVC runtime DLLs in PAAnalyzer_Qt_Portatil and build folders
$RequiredDlls = @(
    "Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll", "Qt6Network.dll", "Qt6Svg.dll",
    "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll",
    "platforms\qwindows.dll"
)
foreach ($folder in @((Join-Path $Root "PAAnalyzer_Qt_Portatil"), (Join-Path $Root "build"))) {
    if (-not (Test-Path $folder)) { continue }
    $folderLabel = Split-Path $folder -Leaf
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

# 4. Isolated Zero-DLL Single-File Qt6 Test (copies ONLY PAAnalyzer.exe to empty folder with clean PATH!)
$IsoDir = Join-Path $env:TEMP "pa_zero_dll_isolated_test"
if (Test-Path $IsoDir) { Remove-Item -Recurse -Force $IsoDir -ErrorAction SilentlyContinue }
New-Item -ItemType Directory -Path $IsoDir -Force | Out-Null
$IsoExe = Join-Path $IsoDir "PAAnalyzer.exe"
Copy-Item -Force (Join-Path $Root "PAAnalyzer.exe") $IsoExe

$savedPath = $env:PATH
try {
    # Strip Qt/compiler paths so any missing embedded DLL would fail immediately!
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $isoOk = 0
    for ($i = 1; $i -le 3; $i++) {
        $beforePids = @(Get-Process -Name "PAAnalyzer_QtCore" -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Id)
        $p = Start-Process -FilePath $IsoExe -WorkingDirectory $IsoDir -PassThru -ErrorAction Stop
        Start-Sleep -Milliseconds ($AliveWaitMs + 500)
        $qtChild = Get-Process -Name "PAAnalyzer_QtCore" -ErrorAction SilentlyContinue | Where-Object { $_.Id -notin $beforePids }
        if ($p.HasExited -or -not $qtChild) {
            $hex = if ($p.HasExited) { "0x{0:X8}" -f ($p.ExitCode -band 0xFFFFFFFFL) } else { "NO_QT_CHILD" }
            Write-Fail "Isolated Zero-DLL Qt6 PAAnalyzer.exe launch #$i/3 FAILED ($hex)"
        } else {
            if ($i -eq 1 -and $ExpectedVersion) {
                $title = ""
                for ($w = 0; $w -lt 20; $w++) {
                    $qtChild = Get-Process -Name "PAAnalyzer_QtCore" -ErrorAction SilentlyContinue | Where-Object { $_.Id -notin $beforePids }
                    if ($qtChild) {
                        $t = ($qtChild | Sort-Object StartTime -Descending | Select-Object -First 1).MainWindowTitle
                        if ($t) { $title = $t; break }
                    }
                    Start-Sleep -Milliseconds 250
                }
                if ($title -and $title -match [regex]::Escape("v$ExpectedVersion")) {
                    Write-Pass "Qt6 live window title matches v$ExpectedVersion ('$title')"
                } else {
                    Write-Fail "Qt6 live window title VERSION MISMATCH! Expected v$ExpectedVersion, got '$title'"
                }
            }
            $isoOk++
        }
        if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
        Get-Process -Name "PAAnalyzer_QtCore" -ErrorAction SilentlyContinue | Where-Object { $_.Id -notin $beforePids } | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 200
    }
    if ($isoOk -eq 3) {
        Write-Pass "Isolated Zero-DLL Qt6 PAAnalyzer.exe: 3/3 launches in empty folder succeeded with zero external DLLs"
    }

    # Verify live i18n startup in English (en-US) and Spanish (es) via --lang=<tag> forwarded across UAC/stub
    foreach ($tc in @(
        @{ Lang = "en"; Needle = "Spectrogram, Transfer Function" },
        @{ Lang = "es"; Needle = "Función de Transferencia" }
    )) {
        $beforePids = @(Get-Process -Name "PAAnalyzer_QtCore" -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Id)
        $pLang = Start-Process -FilePath $IsoExe -ArgumentList "--lang=$($tc.Lang)" -WorkingDirectory $IsoDir -PassThru -ErrorAction Stop
        $tFound = ""
        for ($w = 0; $w -lt 24; $w++) {
            $qc = Get-Process -Name "PAAnalyzer_QtCore" -ErrorAction SilentlyContinue | Where-Object { $_.Id -notin $beforePids }
            if ($qc) {
                $cand = ($qc | Sort-Object StartTime -Descending | Select-Object -First 1).MainWindowTitle
                if ($cand) { $tFound = $cand; break }
            }
            Start-Sleep -Milliseconds 250
        }
        if (-not $pLang.HasExited) { Stop-Process -Id $pLang.Id -Force -ErrorAction SilentlyContinue }
        Get-Process -Name "PAAnalyzer_QtCore" -ErrorAction SilentlyContinue | Where-Object { $_.Id -notin $beforePids } | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 200

        if ($tFound -match [regex]::Escape($tc.Needle)) {
            Write-Pass "I18n locale ($($tc.Lang)) verified live: '$tFound'"
        } else {
            Write-Fail "I18n locale ($($tc.Lang)) title mismatch: got '$tFound'"
        }
    }
} finally {
    $env:PATH = $savedPath
    Remove-Item -Recurse -Force $IsoDir -ErrorAction SilentlyContinue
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
