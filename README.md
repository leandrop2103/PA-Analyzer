<div align="center">

**🌐 Language / Idioma:** **🇺🇸 English (Default)** · [**🇪🇸 Español**](README.es.md) · [**🇧🇷 Português (BR)**](README.pt-BR.md)

<br>

<img src="resources/pa_analyzer.png" alt="PA Analyzer Pro Logo" width="110" />

# 🎛️ PA Analyzer Pro

**Real-Time FFT Spectrum Analyzer, Fractional-Octave RTA, Waterfall Spectrogram, Dual-Channel Transfer Function $H_1(f)$, FOH Decibel Meter, and PA System Alignment Suite**

[![Version](https://img.shields.io/badge/version-1.1.3-29B6F6?style=for-the-badge)](https://github.com/leandrop2103/PA-Analyzer/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20%7C%20Debian%2013%20(.deb)-0078D6?style=for-the-badge&logo=windows)](https://github.com/leandrop2103/PA-Analyzer/releases)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=cplusplus)](CMakeLists.txt)
[![Qt 6](https://img.shields.io/badge/UI-Qt%206.8%20%2B%20Direct2D-41CD52?style=for-the-badge&logo=qt)](CMakeLists.txt)
[![i18n](https://img.shields.io/badge/i18n-EN--US%20%7C%20ES%20%7C%20PT--BR-AB47BC?style=for-the-badge)](#)
[![License: MIT](https://img.shields.io/badge/license-MIT-00E676?style=for-the-badge)](LICENSE)

[**⬇ Download Latest Release**](https://github.com/leandrop2103/PA-Analyzer/releases) · [**📖 Technical Limitations**](docs/TECHNICAL_LIMITATIONS.md) · [**🐛 Report an Issue**](https://github.com/leandrop2103/PA-Analyzer/issues)

</div>

---

## 🎯 Overview

**PA Analyzer Pro** turns any Windows 10/11 or Debian/Ubuntu Linux computer (with a built-in mic or a **multi-channel USB audio interface**) into a low-latency **60 FPS** acoustic measurement and sound-system tuning workstation. It combines the instant peak readability of *Spectroid* with field-proven system engineering workflows from *Smaart* and *Open Sound Meter*:

| Module | What It Delivers in the Field |
| :--- | :--- |
| 📊 **High-Resolution RTA & FFT** | Configurable `2048` to `16384`-point FFT (`20 Hz – 20 kHz` log scale), ISO **1/1** and **1/3-octave** bars, fractional-octave smoothing (**1/6 to 1/48 octave**), configurable *Peak Hold*, and sub-bin dominant frequency tracking. |
| 🌈 **2D Waterfall Spectrogram** | `Frequency × Time` thermal map scrolling at 60 FPS and pixel-locked to the RTA zoom range to spot room resonances and transient feedback rings. |
| 🔗 **Dual-Channel Transfer Function $H_1(f)$** | Compares **Ch 1 (Measurement Mic)** vs. **Ch 2 (Console/DSP Reference)** in real time: **Magnitude (`dB`)**, **Wrapped Phase (`-180° to +180°`)**, **Coherence (`0–100%`)** with *Coherence Blanking*, and a **Live IR** inset — works even using live music! |
| ⏱️ **Auto Delay Finder (GCC-PHAT)** | 1-click sub-sample propagation delay measurement in **milliseconds (`ms`)** and **meters (`m`)**, **polarity inversion (`-180°`)** detection, and automatic reference delay alignment for **Subwoofer + Top** crossovers and **Delay Towers**. |
| 🚦 **FOH Decibel Meter & Configurable Alarm** | High-contrast House-Mix gauge (`220°` radial speedometer + giant LED digits + **Floating Window** mode), IEC 61672 Class 1 **A / C / Z** filters (`Fast 125 ms`, `Slow 1 s`, `Peak`, rolling `LAeq / LCeq`), **on-screen user-defined Alarm Limit** with live-PA-safe flashing strobe, `MIN / MAX / Over-Limit` counter, **`dBC − dBA`** sub/vocal balance, scrolling `1m / 5m / 15m` history logger, `.csv` export, `94 / 114 dB SPL` calibrator wizard, and 1-click **External Handheld Meter Match**. |
| 🧭 **PA Alignment Assistant & Feedback Finder** | **Guided 5-Step Alignment Checklist**, **Acoustic Delay (`3.0 ms/m` field rule + ambient temperature `°C`)** & **Cardioid Subwoofer** calculators, **Sub+Top `0°` vs. `180°` Polarity Comparator**, automatic **Crossover Hole** & **Wall/Corner Boundary Loading** diagnostics, **Front / Center / Rear / Empty vs. Full Venue** coverage analyzer, and **Pre-Show Feedback Finder (`F1..F5`)** mapped directly to **31-band ISO 1/3-octave GEQ faders**. |
| 🧪 **Advanced Acoustic Lab (OSM Parity)** | **Offline Vector Math (`A + B` / `A − B`)** with virtual per-trace Delay (`ms`), Gain (`dB`), and Polarity (`180°`); **3-Stage Virtual EQ / Crossover Modeler** (`Peaking`, `HPF/LPF 12/24 dB/oct Linkwitz-Riley`, `Low/High Shelf`); full-screen **Linear IR**, **Energy Time Curve (`ETC dB`)**, **Group Delay (`ms`)**, **`.WAV` IR export**, **`.FRD` export**, full **`.paproj` JSON projects**, and an embedded **Wi-Fi Remote Web API** for live monitoring on any iPad, Android tablet, or phone browser. |
| 🔍 **Interactive Plot: Box Zoom & Ruler Guides** | Click-and-drag **rubber-band Box Zoom** on any region (RTA, TF Magnitude, or Phase) plus **Adobe Photoshop-style draggable guides** pulled straight out of the dB and Hz scales for precise frequency/level references. |
| 🔊 **Safe Built-In Signal Generator** | Independent audio thread generating **Pink Noise (`-3 dB/oct`)**, **FFT-Synced Periodic P-Noise** (zero spectral leakage), **Sine (`20 Hz–20 kHz`)**, and **Log Sweep**, always starting safely at `-24 dBFS` with `50 ms` fade ramps and a `-0.5 dBFS` brickwall ceiling. |
| 🌐 **Automatic Multi-Language i18n** | Automatically detects your operating system language on startup (**American English `en-US`**, **Spanish `es`**, or **Brazilian Portuguese `pt-BR`**), with instant 1-click live switching via the **`🌐`** top-bar button or **Settings**. |
| 🔄 **Atomic Hot-Swap Auto-Update** | Checks GitHub Releases automatically, verifies **SHA-256** integrity and PE32+ headers, swaps the running binary in place, and rolls back automatically on failure. |

---

## 📦 Available Editions

| Package | Description | Best For |
| :--- | :--- | :--- |
| **`PAAnalyzer.exe`** | **Self-Contained Single-File Qt 6.8 Edition** (all Qt6 + MSVC CRT DLLs embedded inside the `.exe`) | Copying a single `.exe` file to any Windows 10/11 PC with zero external DLLs |
| **`PAAnalyzer_Setup.exe`** | Full Windows Installer (Qt 6.8 + shortcuts + Start Menu + auto-language) | Permanent installation on FOH & system-tuning laptops |
| **`PAAnalyzer_Qt_Portatil/`** | Unpacked portable folder (`PAAnalyzer.exe` + visible Qt 6 DLLs) | Running from an unpacked directory or inspecting runtime libraries |
| **`pa-analyzer_*_amd64.deb`** | Native **Debian 13 / Ubuntu / Parrot OS** package (Qt 6 + direct ALSA `hw:`) | Direct hardware audio capture on Linux & class-compliant USB consoles (e.g., Yamaha MG20XU) |

---

## 🧭 Quick Field Guides

<details>
<summary><b>🔌 1. Connecting a USB Audio Interface & Measurement Mic (Hot-Plug)</b></summary>

<br>

1. Plug your USB audio interface (e.g., *Focusrite Scarlett, Behringer UMC, PreSonus, RME, Yamaha MG-XU*) or USB measurement mic into your computer.
2. **PA Analyzer Pro** detects hot-plug connections and disconnections **in real time** via WASAPI `IMMNotificationClient` (or click **`⟳`** on the top bar).
3. Select your interface under **MICROPHONE / INTERFACE**.
4. In **Settings**:
   - Use **`Shared [RAW]`** (bypasses Windows voice noise-suppression/AGC APOs) or **`Exclusive`** (direct hardware access).
   - Pick your **Measurement Channel** (e.g., `Channel 1 (L)` for your +48V RTA mic) and, for Transfer Function, your **Reference Channel** (e.g., `Channel 2 (R)` fed from your console's Master/Matrix output).

</details>

<details>
<summary><b>📐 2. Aligning Phase & Delay (Subwoofer + Main PA / Delay Towers)</b></summary>

<br>

1. Connect your measurement mic to **Channel 1** and a direct console loopback cable to **Channel 2**.
2. Switch the mode selector to **`Mode: Transfer Function H1 (Dual-CH)`**.
3. Unmute only the **Main PA (Tops)** with *Pink Noise* (or program music) and click **`Auto Delay (Find)`** — the app locks onto the flight time in `ms` and `meters` and stabilizes the phase trace.
4. Press **`Spacebar`** to freeze the Main PA trace (`TF #1`).
5. Mute Tops, unmute the **Subwoofer**, and read the live **Phase (`°`)** curve right at the crossover frequency (e.g., `80 Hz` or `90 Hz`):
   - Adjust processor delay/polarity (or simulate offline first inside **`OSM Lab` → `1. Virtual Vector Sum (A ± B)`**) until both phase curves overlap with matching slope through the crossover band.
   - Unmute Sub + Tops together and verify constructive summation (`~ +6 dB`) across the transition!

</details>

<details>
<summary><b>🎚️ 3. Calibrating Real dB SPL (`94 / 114 dB` or External Handheld Meter Match)</b></summary>

<br>

> **Technical Honesty:** Without physical calibration, no software knows your preamp gain or mic sensitivity (mV/Pa). That is why the analyzer honestly displays **`dBFS MODE (UNCAL)`** until calibrated.

1. Start capture and click **`Calibrate SPL`** (top strip) or **`Calibrate / Match dB`** (inside the Decibel Meter).
2. Choose either:
   - **Official Acoustic Calibrator:** place a `94.0` or `114.0 dB SPL @ 1 kHz` calibrator on the mic and click **`Capture Calibrator Tone (1 kHz)`** → displays **`● CALIBRATED SPL (IEC)`**.
   - **External Handheld Meter Match:** with steady sound in the room, enter the reading from an external decibel meter (`dBA` or `dBC`) and click **`Match Reading Now`** → displays **`● ESTIMATED SPL (EXT REF)`**.

</details>

<details>
<summary><b>⌨️ 4. Keyboard & Mouse Shortcuts</b></summary>

<br>

- **`Spacebar`**: Captures and freezes a new *Trace* snapshot on screen (RTA or Transfer Function).
- **`Mouse Wheel` over plot**: Logarithmic horizontal frequency zoom (`Hz`) centered at the cursor.
- **`Shift + Mouse Wheel`**: Vertical level zoom (`dB`) centered at the cursor.
- **`Left-Click Drag` inside plot**: **Box Zoom** — draws a selection rectangle and zooms into that exact frequency × level region on release (`Esc` or right-click cancels).
- **`Right/Middle-Button Drag`** or **`Ctrl + Left Drag`**: Pans across frequency and level.
- **`Right-Click`** or **`Double-Click`** inside plot or **`Reset Graph`**: Restores the default zoom (`Right-drag` or `Ctrl + Left Drag` pans).
- **Photoshop-style Guides**: drag out of the **left dB scale** to create a **vertical frequency guide**, or out of the **bottom Hz scale** to create a **horizontal level guide** (with live `Hz` / `dB` readouts). Drag a guide to move it; drag it back onto the ruler or right-click it to delete; **`Clear Guides`** removes all.
- **`Click Input Level Meter (IN)`**: Clears the latched **`CLIP`** indicator.

</details>

---

## 🏗️ Real-Time Lock-Free Architecture

```mermaid
flowchart LR
    MIC["WASAPI / ALSA Capture\nCh1 Measurement + Ch2 Reference"] --> RB["LockFreeRingBuffer<float>\n(SPSC alignas 64)"]
    GEN["Signal Generator Thread\nPink / P-Noise / Sine / Sweep"] --> OUT["Audio Render + Loopback Tap"]
    RB --> DSP["DSP Worker Thread\nFFT + 1/3 RTA + TF H1(f) + GCC-PHAT + IEC 61672 SPL"]
    OUT -.-> DSP
    DSP --> TB["Lock-Free TripleBuffer"]
    TB --> UI["Qt 6 UI (60 FPS) + Wi-Fi Web API\nRTA + Phase/Coh + Waterfall + FOH Decibel Meter"]
```

---

## 🔢 Versioning Policy & Building from Source

Continuous release numbering policy:
- Initial public release: **`1.0.1`**
- Increments by `+0.0.1` up to `x.y.9`, rolling over to **`x.(y+1).1`** (e.g., `1.0.1 → ... → 1.0.9 → 1.1.1`).
- Run `python scripts/bump_version.py` to synchronize `Version.hpp`, `CMakeLists.txt`, Win32 `.rc`/`.manifest`, and Inno Setup `.iss`.

### Build on Windows 10/11 (x64)
Requirements: **Visual Studio 2022/2026 Build Tools (MSVC C++20)**, **CMake 3.22+**, **Ninja**, **Qt 6.8 (MSVC x64)**, and optionally **Inno Setup 6**.

```powershell
# Clean build, run automated CTest suite, pack Single-File Qt6 + Portable + Installer, and run Launch Verifier
powershell -ExecutionPolicy Bypass -File scripts/build_all_releases.ps1
```

### Build `.deb` Package on Debian 13 / Ubuntu Linux
```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev libasound2-dev libgl1-mesa-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel && ctest --test-dir build --output-on-failure
cd build && cpack -G DEB
```

---

## 👤 Author & License

Developed by **Leandro Pinheiro** ([@leandrop2103](https://github.com/leandrop2103)).  
Distributed under the **[MIT License](LICENSE)** — free for personal, educational, and professional live-sound use.
