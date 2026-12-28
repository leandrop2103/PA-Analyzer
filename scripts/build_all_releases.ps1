$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot\..

$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
$qtRoot = "C:\Qt\6.8.3\msvc2022_64"
$windeployqt = "$qtRoot\bin\windeployqt.exe"
$crtDir = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Redist\MSVC\14.52.37025\x64\Microsoft.VC145.CRT"
$iscc = "C:\Program Files (x86)\Inno Setup 6\ISCC.exe"

Write-Host "=== [1/6] Clean Building Qt 6 Edition + Unit Tests (CMake + Ninja Release) ==="
cmd /c "call `"$vcvars`" >nul && cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=`"$qtRoot`" && cmake --build build --clean-first --parallel"
if ($LASTEXITCODE -ne 0) { throw "Qt 6 CMake build failed" }

Write-Host "=== [2/5] Running Automated DSP/Audio/Versioning Tests (CTest) ==="
$env:PATH = "$qtRoot\bin;$env:PATH"
ctest --test-dir build --output-on-failure -V
if ($LASTEXITCODE -ne 0) { throw "Automated unit tests failed" }

Write-Host "=== [3/6] Updating build/, PAAnalyzer_Qt_Portatil/ & Single-File Qt6 PAAnalyzer.exe ==="
if (Test-Path "dist") {
    Remove-Item -Recurse -Force "dist"
}
# Ensure build\PAAnalyzer.exe also has full Qt6 + CRT DLLs if clicked directly
if (Test-Path "build\PAAnalyzer.exe") {
    if (Test-Path $crtDir) { Copy-Item -Force "$crtDir\*.dll" "build\" }
    & $windeployqt --release --no-translations --no-compiler-runtime "build\PAAnalyzer.exe" | Out-Null
}

$portDir = "PAAnalyzer_Qt_Portatil"
if (-not (Test-Path $portDir)) { New-Item -ItemType Directory -Path $portDir | Out-Null }
Copy-Item -Force "build\PAAnalyzer.exe" "$portDir\PAAnalyzer.exe"
if (Test-Path $crtDir) {
    Copy-Item -Force "$crtDir\*.dll" "$portDir\"
}
foreach ($extra in @("dxcompiler.dll", "dxil.dll", "d3dcompiler_47.dll")) {
    if (Test-Path $extra) { Copy-Item -Force $extra "$portDir\$extra" }
}
& $windeployqt --release --no-translations --no-compiler-runtime "$portDir\PAAnalyzer.exe" | Out-Null

# Pack Self-Contained Single-File Qt 6 PAAnalyzer.exe in project root (zero external DLLs required!)
if (-not (Test-Path "build_native")) { New-Item -ItemType Directory -Path "build_native" | Out-Null }
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul && rc /nologo /fo build_native\app.res resources\app.rc && cl /nologo /std:c++20 /O2 /MT /utf-8 /EHsc /W3 tools\single_exe_stub.cpp build_native\app.res /Fe:"build_native\single_exe_stub.exe" /Fo:"build_native/" /link /SUBSYSTEM:WINDOWS cabinet.lib user32.lib shell32.lib /MANIFEST:EMBED /MANIFESTUAC:NO /MANIFESTINPUT:"resources\app.manifest" && cl /nologo /std:c++20 /O2 /MT /utf-8 /EHsc /W3 tools\pack_single_exe.cpp /Fe:"build_native\pack_single_exe.exe" /Fo:"build_native/" /link /SUBSYSTEM:CONSOLE cabinet.lib'
if ($LASTEXITCODE -ne 0) { throw "Single-File Qt6 bundler compilation failed" }

& "build_native\pack_single_exe.exe" "build_native\single_exe_stub.exe" "$portDir" "PAAnalyzer.exe"
if ($LASTEXITCODE -ne 0) { throw "Packing Single-File Qt6 PAAnalyzer.exe failed" }

Write-Host "=== [4/6] Building Native Zero-DLL Single-File Edition (PAAnalyzer_Native.exe) ==="
if (-not (Test-Path "build_native")) { New-Item -ItemType Directory -Path "build_native" | Out-Null }
cmd /c 'call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul && rc /nologo /fo build_native\app.res resources\app.rc && cl /nologo /std:c++20 /O2 /MT /utf-8 /EHsc /W3 /Iinclude /Fe:"PAAnalyzer_Native.exe" /Fo:"build_native/" src\native\main_native.cpp src\core\I18n.cpp src\core\HotSwapUpdater.cpp src\dsp\BuiltInFFTEngine.cpp src\dsp\WindowFunctions.cpp src\dsp\PeakHold.cpp src\dsp\PinkNoiseGenerator.cpp src\dsp\FFTAnalyzer.cpp src\dsp\filters\WeightingCurves.cpp src\audio\AudioDeviceManager.cpp src\audio\AudioInput.cpp src\audio\AudioOutput.cpp build_native\app.res /link /STACK:4194304 /SUBSYSTEM:WINDOWS ole32.lib uuid.lib avrt.lib winmm.lib d2d1.lib dwrite.lib dwmapi.lib comctl32.lib winhttp.lib bcrypt.lib advapi32.lib shell32.lib user32.lib gdi32.lib /MANIFEST:EMBED /MANIFESTUAC:NO /MANIFESTINPUT:"resources\app.manifest"'
if ($LASTEXITCODE -ne 0) { throw "Native Zero-DLL build failed" }

Write-Host "=== [5/6] Building Windows Installer (PAAnalyzer_Setup.exe) ==="
if (Test-Path $iscc) {
    & $iscc /Q "installer\PAAnalyzer.iss"
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup build failed" }
}

Write-Host "=== [6/6] Running Automated Build & Launch Verification Agent ==="
powershell -ExecutionPolicy Bypass -File "$PSScriptRoot\verify_launch_agent.ps1"
if ($LASTEXITCODE -ne 0) { throw "Launch Verification Agent FAILED — build NOT cleared for release!" }

Write-Host "=== ALL 4 DELIVERABLES UPDATED & VERIFIED SUCCESSFULLY ==="
Get-Item "PAAnalyzer.exe", "PAAnalyzer_Qt_Portatil\PAAnalyzer.exe", "PAAnalyzer_Native.exe", "PAAnalyzer_Setup.exe" |
    Select-Object FullName, @{N='SizeMB';E={[math]::Round($_.Length/1MB,2)}}, LastWriteTime | Format-Table -AutoSize
