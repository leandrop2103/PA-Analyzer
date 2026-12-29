<div align="center">

**🌐 Idioma / Language:** [**🇺🇸 English (Default)**](README.md) · **🇪🇸 Español** · [**🇧🇷 Português (BR)**](README.pt-BR.md)

<br>

<img src="resources/pa_analyzer.png" alt="PA Analyzer Pro Logo" width="110" />

# 🎛️ PA Analyzer Pro

**Analizador de Espectro FFT en Tiempo Real, RTA de Octava Fraccional, Espectrograma 2D, Función de Transferencia Dual-Channel $H_1(f)$, Decibelímetro FOH y Suite de Alineación de Sistemas PA**

[![Version](https://img.shields.io/badge/versi%C3%B3n-1.1.3-29B6F6?style=for-the-badge)](https://github.com/leandrop2103/PA-Analyzer/releases)
[![Platform](https://img.shields.io/badge/plataforma-Windows%2010%2F11%20%7C%20Debian%2013%20(.deb)-0078D6?style=for-the-badge&logo=windows)](https://github.com/leandrop2103/PA-Analyzer/releases)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=cplusplus)](CMakeLists.txt)
[![Qt 6](https://img.shields.io/badge/UI-Qt%206.8%20%2B%20Direct2D-41CD52?style=for-the-badge&logo=qt)](CMakeLists.txt)
[![i18n](https://img.shields.io/badge/i18n-EN--US%20%7C%20ES%20%7C%20PT--BR-AB47BC?style=for-the-badge)](#)
[![License: MIT](https://img.shields.io/badge/licencia-MIT-00E676?style=for-the-badge)](LICENSE)

[**⬇ Descargar Última Versión**](https://github.com/leandrop2103/PA-Analyzer/releases) · [**📖 Limitaciones Técnicas**](docs/TECHNICAL_LIMITATIONS.md) · [**🐛 Reportar un Problema**](https://github.com/leandrop2103/PA-Analyzer/issues)

</div>

---

## 🎯 ¿Qué hace PA Analyzer Pro?

**PA Analyzer Pro** convierte cualquier PC/Portátil con Windows 10/11 o Linux Debian/Ubuntu (con micrófono o **interfaz de audio USB profesional**) en una estación de medición acústica de baja latencia a **60 FPS**, combinando la lectura inmediata de picos inspirada en *Spectroid* con las herramientas profesionales de alineación en campo de *Smaart* y *Open Sound Meter*:

| Módulo | Qué ofrece en la práctica |
| :--- | :--- |
| 📊 **RTA y FFT de Alta Resolución** | FFT configurable de `2048` a `16384` puntos (`20 Hz – 20 kHz` log), barras ISO de **1/1** y **1/3 de octava**, curvas suavizadas (**1/6 a 1/48 de octava**), *Peak Hold* configurable y detector sub-bin de frecuencia dominante. |
| 🌈 **Espectrograma 2D (Waterfall)** | Mapa térmico `Frecuencia × Tiempo` a 60 FPS sincronizado con el zoom del RTA para visualizar resonancias de sala y acoples (*feedbacks*) transitorios. |
| 🔗 **Función de Transferencia Dual-Channel $H_1(f)$** | Compara **Canal 1 (Micrófono)** vs. **Canal 2 (Referencia de Consola/Procesador)** en tiempo real: **Magnitud (`dB`)**, **Fase (`-180° a +180°`)**, **Coherencia (`0–100%`)** con *Coherence Blanking* y mini-ventana **Live IR** — ¡funciona incluso con música en vivo! |
| ⏱️ **Auto Delay Finder (GCC-PHAT)** | Calcula en 1 clic el retardo acústico sub-muestra en **milisegundos (`ms`)** y **metros (`m`)**, detecta **polaridad invertida (`-180°`)** y alinea la referencia para ajuste preciso de crossover entre **Subwoofer + Top** y **Torres de Delay**. |
| 🚦 **Decibelímetro FOH y Alarma Configurable** | Pantalla gigante estilo House Mix (velocímetro radial de `220°` + dígitos grandes + **Ventana Flotante**), filtros digitales **IEC 61672 Clase 1 (A, C y Z)** (`Fast 125 ms`, `Slow 1 s`, `Peak`, `LAeq / LCeq`), **Límite de Alarma configurable en pantalla** con alerta visual parpadeante (100% segura para PA en vivo, sin pitidos de audio), `MÍNIMO / MÁXIMO / Superaciones`, balance **`dBC − dBA`**, historial de `1m / 5m / 15m`, exportación `.csv`, calibrador `94 / 114 dB SPL` e **igualación en 1 clic con decibelímetro externo**. |
| 🧭 **Asistente de Alineación PA y Caza-Acople** | **Lista Guiada de 5 Pasos**, calculadoras de **Delay (`3,0 ms/m` + temperatura `°C`)** y **Subwoofer Cardioide**, comparador A/B de **Polaridad Sub+Top (`0°` vs. `180°`)**, diagnóstico automático de **Hueco en el Crossover** y **Pared/Esquina (*Boundary Loading*)**, analizador **Frente / Centro / Fondo / Sala Vacía vs. Llena** y **Caza-Acople (`F1..F5`)** mapeado directamente a **faders GEQ de 31 bandas (ISO 1/3 de octava)**. |
| 🧪 **Laboratorio Acústico Avanzado (Paridad OSM)** | **Suma / Resta Vectorial Virtual (`A ± B`)** con delay, ganancia y polaridad offline; **Modelador Virtual de EQ / Crossover** (3 etapas: `Peaking`, `HPF/LPF 12/24 dB/oct Linkwitz-Riley`, `Low/High Shelf`); **IR Lineal**, **Energy Time Curve (`ETC dB`)**, **Group Delay (`ms`)**, exportación **`.WAV`**, **`.FRD`**, proyectos completos **`.paproj` JSON** y **API Web Remota Wi-Fi** para monitoreo en vivo desde cualquier iPad, tablet Android o móvil. |
| 🔍 **Gráfico Interactivo: Zoom por Rectángulo y Guías** | **Zoom por rectángulo** con clic y arrastre en cualquier región (RTA, Magnitud o Fase de la TF) y **guías arrastrables estilo Adobe Photoshop** sacadas directamente de las escalas dB y Hz como referencias precisas. |
| 🔊 **Generador de Señales Seguro** | Hilo de audio independiente con **Ruido Rosa (`-3 dB/oct`)**, **P-Noise Periódico** (sincronizado con la FFT, cero *leakage*), **Onda Senoidal (`20 Hz–20 kHz`)** y **Barrido Log**, iniciando siempre en `-24 dBFS` con rampas de `50 ms` y limitador en `-0.5 dBFS`. |
| 🌐 **Internacionalización Automática (i18n)** | Detecta automáticamente el idioma del sistema operativo al iniciar (**Inglés `en-US`**, **Español `es`** o **Portugués `pt-BR`**), permitiendo también cambiar al instante desde el botón **`🌐`** de la barra superior o en **Configuración**. |
| 🔄 **Auto-Update Hot-Swap vía GitHub** | Verifica nuevas versiones automáticamente y reemplaza el ejecutable en caliente validando integridad **SHA-256** con *rollback* automático. |

---

## 📦 Ediciones Disponibles

| Paquete | Descripción | Cuándo elegirlo |
| :--- | :--- | :--- |
| **`PAAnalyzer.exe`** | **Qt 6.8 Single-File Autónomo** (todas las DLLs Qt6 + CRT integradas en el propio `.exe`) | Copiar un único archivo `.exe` a cualquier PC Windows 10/11 sin depender de DLLs externas |
| **`PAAnalyzer_Setup.exe`** | Instalador completo para Windows (Qt 6.8 + accesos directos + idioma automático) | Instalación permanente en portátiles de alineación y FOH |
| **`PAAnalyzer_Qt_Portatil/`** | Carpeta portátil descomprimida (`PAAnalyzer.exe` + DLLs visibles) | Ejecutar desde carpeta descomprimida o inspeccionar librerías |
| **`pa-analyzer_*_amd64.deb`** | Paquete nativo **Debian 13 / Ubuntu / Parrot OS** (Qt 6 + ALSA directo `hw:`) | Captura directa por ALSA en Linux y consolas USB class-compliant (ej.: Yamaha MG20XU) |

---

## 🧭 Guías Rápidas de Uso en Campo

<details>
<summary><b>🔌 1. Conexión de Interfaz de Audio USB y Micrófono de Medición (Hot-Plug)</b></summary>

<br>

1. Conecte su interfaz de audio USB (*Focusrite Scarlett, Behringer UMC, PreSonus, RME, Yamaha MG-XU*) o micrófono USB de medición.
2. **PA Analyzer Pro** detecta conexiones y desconexiones **en tiempo real** (o pulse **`⟳`** en la barra superior).
3. Seleccione su interfaz en **MICRÓFONO / INTERFAZ**.
4. En **Configuración**:
   - Utilice **`Shared [RAW]`** (desactiva supresión de ruido/AGC de Windows) o **`Exclusive`** (acceso directo al hardware).
   - Elija el **Canal de Medición** (ej.: `Canal 1 (L)` para el micrófono RTA con +48V) y, para Función de Transferencia, el **Canal de Referencia** (ej.: `Canal 2 (R)` recibiendo una copia de Master/Matrix de la consola).

</details>

<details>
<summary><b>📐 2. Alineación de Fase y Delay (Subwoofer + PA Principal / Torres de Delay)</b></summary>

<br>

1. Conecte el micrófono de medición al **Canal 1** y la referencia eléctrica de la consola al **Canal 2**.
2. Cambie al **`Modo: Función de Transferencia H1 (Dual-CH)`**.
3. Encienda solo el **PA Principal (Tops)** con *Ruido Rosa* (o música) y pulse **`Auto Delay (Buscar)`** — el software mide el tiempo de vuelo en `ms` y `metros` y estabiliza la fase.
4. Presione **`Barra Espaciadora`** para guardar el trazo del PA Principal (`TF #1`).
5. Silencie los Tops, active el **Subwoofer** y observe la curva de **Fase (`°`)** en vivo en la frecuencia de crossover (ej.: `80 Hz` o `90 Hz`):
   - Ajuste el delay/polaridad en el procesador (o simule primero offline en **`Lab OSM` → `1. Suma Virtual (A ± B)`**) hasta superponer ambas curvas de fase con la misma pendiente.
   - Active Sub + Tops juntos y verifique la suma acústica constructiva (`~ +6 dB`) en la zona de transición.

</details>

<details>
<summary><b>🎚️ 3. Calibración de dB SPL Reales (`94 / 114 dB` o Igualación con Decibelímetro Externo)</b></summary>

<br>

> **Responsabilidad Técnica:** Sin calibración física, ningún software conoce la ganancia del preamplificador ni la sensibilidad mV/Pa del micrófono. Por ello la aplicación muestra **`MODO dBFS (SIN CAL)`** hasta ser calibrada.

1. Inicie la captura y pulse **`Calibrar SPL`** (barra superior) o **`Calibrar / Igualar dB`** (dentro del Decibelímetro).
2. Elija una opción:
   - **Calibrador Acústico Oficial:** coloque un calibrador de `94.0` o `114.0 dB SPL @ 1 kHz` en el micrófono y pulse **`Capturar Tono del Calibrador (1 kHz)`** → mostrará **`● SPL CALIBRADO (IEC)`**.
   - **Igualar con Decibelímetro Externo:** con sonido constante en la sala, ingrese cuántos `dB` (`dBA` o `dBC`) marca su medidor de mano y pulse **`Igualar Lectura Ahora`** → mostrará **`● SPL ESTIMADO (REF. EXTERNA)`**.

</details>

<details>
<summary><b>⌨️ 4. Atajos Rápidos de Teclado y Ratón</b></summary>

<br>

- **`Barra Espaciadora`**: Captura y congela un nuevo *Trazo* en pantalla (RTA o Función de Transferencia).
- **`Rueda del Ratón` sobre el gráfico**: Zoom horizontal logarítmico (`Hz`) centrado en el cursor.
- **`Shift + Rueda del Ratón`**: Zoom vertical (`dB`) centrado en el cursor.
- **`Arrastrar con Clic Izquierdo` dentro del gráfico**: **Zoom por Rectángulo** — dibuja un rectángulo de selección y hace zoom en esa región de frecuencia × nivel al soltar (`Esc` o clic derecho cancela).
- **`Arrastrar con Botón Derecho/Central`** o **`Ctrl + Arrastrar`**: Desplaza (*Pan*) el gráfico.
- **`Clic Derecho`**, **`Doble Clic`** en el gráfico o **`Restablecer Gráfico`**: Restaura el zoom original (`Arrastrar con botón derecho` o `Ctrl + Arrastrar` desplaza).
- **Guías estilo Photoshop**: arrastre desde la **escala dB (izquierda)** para crear una **guía vertical de frecuencia**, o desde la **escala Hz (inferior)** para una **guía horizontal de nivel** (con lectura en vivo de `Hz` / `dB`). Arrastre la guía para moverla; devuélvala a la regla o haga clic derecho para borrarla; **`Limpiar Guías`** elimina todas.
- **`Clic en el Medidor de Entrada (IN)`**: Limpia el indicador retenido de **`CLIP`**.

</details>

---

## 🏗️ Arquitectura en Tiempo Real (Zero-Lock / Zero-Malloc en el Bucle de Audio)

```mermaid
flowchart LR
    MIC["Captura WASAPI / ALSA\nCh1 Medición + Ch2 Referencia"] --> RB["LockFreeRingBuffer<float>\n(SPSC alignas 64)"]
    GEN["Hilo Generador de Señales\nPink / P-Noise / Sine / Sweep"] --> OUT["Salida Audio + Loopback Tap"]
    RB --> DSP["Hilo DSP\nFFT + RTA 1/3 + TF H1(f) + GCC-PHAT + IEC 61672 SPL"]
    OUT -.-> DSP
    DSP --> TB["TripleBuffer Lock-Free"]
    TB --> UI["UI Qt 6 (60 FPS) + API Web Wi-Fi\nRTA + Fase/Coh + Waterfall + Decibelímetro FOH"]
```

---

## 🔢 Política de Versionado y Compilación

- Versión inicial publicada: **`1.0.1`**
- Incremento continuo: `+0.0.1` hasta `x.y.9`, pasando a **`x.(y+1).1`** (ej.: `1.0.1 → ... → 1.0.9 → 1.1.1`).
- Use `python scripts/bump_version.py` para actualizar automáticamente `Version.hpp`, `CMakeLists.txt`, recursos `.rc`/`.manifest` e instalador Inno Setup.

### Compilación en Windows 10/11 (x64)
```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_all_releases.ps1
```

### Compilación del paquete `.deb` en Debian 13 / Ubuntu Linux
```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev libasound2-dev libgl1-mesa-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel && ctest --test-dir build --output-on-failure
cd build && cpack -G DEB
```

---

## 👤 Autor y Licencia

Desarrollado por **Leandro Pinheiro** ([@leandrop2103](https://github.com/leandrop2103)).  
Distribuido bajo la licencia **[MIT](LICENSE)** — libre para uso personal, educativo y profesional.
