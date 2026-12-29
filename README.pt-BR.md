<div align="center">

**🌐 Idioma / Language:** [**🇺🇸 English (Default)**](README.md) · [**🇪🇸 Español**](README.es.md) · **🇧🇷 Português (BR)**

<br>

<img src="resources/pa_analyzer.png" alt="PA Analyzer Pro Logo" width="110" />

# 🎛️ PA Analyzer Pro

**Analisador de Espectro FFT em Tempo Real, RTA, Espectrograma, Função de Transferência Dual-Channel $H_1(f)$, Decibelímetro FOH e Assistente de Alinhamento de Sistemas de Sonorização (PA)**

[![Version](https://img.shields.io/badge/vers%C3%A3o-1.1.3-29B6F6?style=for-the-badge)](https://github.com/leandrop2103/PA-Analyzer/releases)
[![Platform](https://img.shields.io/badge/plataforma-Windows%2010%2F11%20%7C%20Debian%2013%20(.deb)-0078D6?style=for-the-badge&logo=windows)](https://github.com/leandrop2103/PA-Analyzer/releases)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=cplusplus)](CMakeLists.txt)
[![Qt 6](https://img.shields.io/badge/UI-Qt%206.8%20%2B%20Direct2D-41CD52?style=for-the-badge&logo=qt)](CMakeLists.txt)
[![i18n](https://img.shields.io/badge/i18n-EN--US%20%7C%20ES%20%7C%20PT--BR-AB47BC?style=for-the-badge)](#)
[![License: MIT](https://img.shields.io/badge/licen%C3%A7a-MIT-00E676?style=for-the-badge)](LICENSE)

[**⬇ Baixar Instalador / Portátil (Releases)**](https://github.com/leandrop2103/PA-Analyzer/releases) · [**📖 Limitações Técnicas**](docs/TECHNICAL_LIMITATIONS.md) · [**🐛 Reportar Bug**](https://github.com/leandrop2103/PA-Analyzer/issues)

</div>

---

## 🎯 O que o PA Analyzer Pro faz?

O **PA Analyzer Pro** transforma qualquer PC/Notebook Windows ou Linux Debian/Ubuntu (com microfone ou **interface de áudio USB profissional**) em uma estação de medição acústica de baixa latência a **60 FPS**, unindo a leitura imediata de picos inspirada no *Spectroid* às ferramentas de engenharia de campo consagradas pelo *Smaart* e *Open Sound Meter*:

| Módulo | O que entrega na prática |
| :--- | :--- |
| 📊 **RTA & FFT de Alta Resolução** | FFT de `2048` a `16384` pontos (`20 Hz – 20 kHz` log), barras ISO **1/1** e **1/3 de oitava**, curvas suavizadas (**1/6 a 1/48 oitava**), *Peak Hold* configurável e detector sub-bin de frequência dominante. |
| 🌈 **Espectrograma 2D (Waterfall)** | Mapa térmico `Frequência × Tempo` rolando a 60 FPS e sincronizado com o zoom do RTA para enxergar ressonâncias de sala e *feedbacks* passageiros. |
| 🔗 **Função de Transferência Dual-Channel $H_1(f)$** | Compara **Canal 1 (Microfone)** vs **Canal 2 (Referência da Mesa/Processador)** em tempo real: **Magnitude (`dB`)**, **Fase (`-180° a +180°`)**, **Coerência (`0–100%`)** com *Coherence Blanking* e mini-janela **Live IR** — funciona inclusive com música ao vivo! |
| ⏱️ **Auto Delay Finder (GCC-PHAT)** | Calcula em 1 clique o atraso acústico sub-amostra em **milissegundos (`ms`)** e **metros (`m`)**, detecta **polaridade invertida (`-180°`)** e alinha a referência para ajuste preciso de crossover entre **Subwoofer + Top** e **Torres de Delay**. |
| 🚦 **Decibelímetro / Sonômetro FOH & Alarme Configurável** | Painel gigante estilo House Mix (integrado ou em **Janela Flutuante**), mostrador em arco de `220°`, **LIMITE ALARME configurável na tela** com alarme visual piscante (100% seguro sem bipes no PA!) e contador de ultrapassagens, `MÍNIMO / LAeq / MÁXIMO / Peak`, balanço **`dBC − dBA`**, gráfico histórico (`1m/5m/15m`), exportação `.csv`, calibrador `94/114 dB` e sincronização rápida com decibelímetro externo. |
| 🧭 **Assistente PA (Método Aguinaldo Ramos) & Caça-Microfonia** | **Checklist Guiado de 5 Etapas**, calculadoras de **Delay (`3,0 ms/m` + temperatura °C)** e **Sub Cardioide**, comparador A/B de **Polaridade Sub+Top (`0°` vs `180°`)**, diagnóstico de **Buraco no Crossover** e **Parede/Canto (*Boundary Loading*)**, **Uniformidade Frente/Centro/Fundo** e **Caça-Microfonia (`F1..F5`)** com mapeamento direto para o fader **GEQ 31 bandas (ISO 1/3 oitava)**. |
| 🧪 **Laboratório Acústico Avançado (Paridade Open Sound Meter)** | **Soma/Subtração Vetorial Virtual (`A ± B`)** com delay/ganho/polaridade offline, **Modelador EQ / Crossover Virtual** (3 estágios: Peaking, HPF/LPF 12/24 LR, Shelf), **IR Linear + ETC (`dB`) + Group Delay (`ms`) + Export `.WAV`**, **Projetos `.paproj`**, exportação **`.FRD`** e **API Remota Wi-Fi** (painel web ao vivo para iPad/Android/Celular). |
| 🔍 **Gráfico Interativo: Zoom por Retângulo & Réguas** | **Zoom por retângulo** clicando e arrastando sobre qualquer região (RTA, Magnitude ou Fase da TF) e **linhas-guia arrastáveis estilo Adobe Photoshop** puxadas direto das escalas dB e Hz para referências precisas de frequência/nível. |
| 🔊 **Gerador de Sinais Seguro para PA** | Thread de áudio independente com **Pink Noise (`-3 dB/oct`)**, **P-Noise Periódico** (sincronizado com a FFT, zero *leakage*), **Senoide (`20 Hz–20 kHz`)** e **Sweep Log**, iniciando sempre em `-24 dBFS` com rampas de `50 ms` e limitador em `-0.5 dBFS`. |
| 🌐 **Internacionalização Automática (i18n)** | Seleciona automaticamente o idioma com base no sistema operacional (**Inglês Americano `en-US`**, **Espanhol `es`** ou **Português `pt-BR`**), permitindo também trocar em 1 clique pelo botão **`🌐`** na barra superior ou em **Configurações**. |
| 🔄 **Auto-Update Hot-Swap via GitHub** | Verifica automaticamente novas releases deste repositório e substitui o executável a quente com validação **SHA-256** e *rollback* automático. |

---

## 📦 Edições Disponíveis

| Pacote | Descrição | Quando escolher |
| :--- | :--- | :--- |
| **`PAAnalyzer.exe`** | **Qt 6.8 Single-File Autônomo** (DLLs Qt6 + CRT embutidas no próprio `.exe`) | Copiar apenas 1 arquivo `.exe` para qualquer PC Windows 10/11 com a interface completa Qt 6 |
| **`PAAnalyzer_Setup.exe`** | Instalador completo Windows (Qt 6.8 + atalhos + idioma automático) | Instalação permanente em notebooks de alinhamento e house mix |
| **`PAAnalyzer_Qt_Portatil/`** | Pasta portátil descompactada (`PAAnalyzer.exe` + DLLs visíveis) | Inspecionar DLLs ou rodar direto de pasta descompactada |
| **`pa-analyzer_*_amd64.deb`** | Pacote nativo **Debian 13 / Ubuntu / Parrot OS** (Qt 6 + ALSA direto `hw:`) | Rodar com acesso direto via ALSA em Linux / mesas USB class-compliant (ex.: Yamaha MG20XU) |

---

## 🧭 Guias Interativos de Uso em Campo

<details>
<summary><b>🔌 1. Conectando Interface de Áudio USB e Microfone de Medição (Hot-Plug)</b></summary>

<br>

1. Plugue sua interface de áudio USB (ex.: *Focusrite Scarlett, Behringer UMC, M-Audio, PreSonus, RME, Yamaha MG-XU*) ou microfone USB de medição.
2. O **PA Analyzer Pro** detecta conexões e desconexões **automaticamente em tempo real** via `IMMNotificationClient` do WASAPI (ou clique no botão **`⟳`** na barra superior).
3. Selecione sua interface em **MICROFONE / INTERFACE**.
4. Em **Configurações**:
   - Use **`Shared [RAW]`** (desativa supressão de ruído/AGC do Windows) ou **`Exclusive`** (acesso direto ao hardware da interface).
   - Escolha o **Canal de Medição** (ex.: `Canal 1 (L)` onde está o microfone RTA com +48V) e, para Função de Transferência, o **Canal de Referência** (ex.: `Canal 2 (R)` recebendo uma cópia da saída Master/Matrix da mesa).

</details>

<details>
<summary><b>📐 2. Passo a Passo: Alinhando Fase e Delay (Subwoofer + PA / Delay Tower)</b></summary>

<br>

1. Conecte o microfone de medição no **Canal 1** da interface e o sinal elétrico da mesa no **Canal 2**.
2. Mude o seletor para **`Modo: Transfer Function H1 (Dual-CH)`**.
3. Ligue apenas o **PA Principal (Top)** com *Pink Noise* (ou música) e clique em **`Auto Delay (Find)`** — o app mede o tempo de voo em `ms` e `metros` e estabiliza a fase.
4. Pressione **`Espaço`** para salvar o trace do PA Principal (`TF #1`).
5. Mute o Top, ligue o **Subwoofer** e observe a curva de **Fase (`°`)** ao vivo exatamente na frequência do crossover (ex.: `80 Hz` ou `90 Hz`):
   - Ajuste o delay/polaridade no processador (ou simule antes offline em **`Lab OSM` → `1. Soma Virtual (A ± B)`**) até as duas curvas de fase ficarem **sobrepostas com a mesma inclinação** na região de crossover.
   - Ligue Sub + Top juntos e confirme o ganho de soma acústica (`~ +6 dB`) na região de transição!

</details>

<details>
<summary><b>🎚️ 3. Calibrando dB SPL Real (`94 / 114 dB` ou Igualando com Decibelímetro Externo)</b></summary>

<br>

> **Responsabilidade Técnica:** Sem calibração física, nenhum software sabe o ganho do pré-amplificador da sua interface nem a sensibilidade mV/Pa do microfone. Por isso o app exibe **`MODO dBFS (NÃO CAL)`** até ser calibrado.

1. Inicie a captura e clique em **`Calibrar SPL`** (barra superior) ou **`Calibrar / Igualar dB`** (no Decibelímetro).
2. Escolha uma das opções:
   - **Calibrador Acústico Oficial:** encaixe um calibrador (`94.0 dB` ou `114.0 dB SPL @ 1 kHz`) no microfone e clique em **`Capturar Tom do Calibrador (1 kHz)`** → exibe **`● SPL CALIBRADO (IEC)`**.
   - **Igualar com Decibelímetro Externo:** com som constante tocando, digite quantos `dB` (`dBA` ou `dBC`) seu medidor de mão está marcando e clique em **`Igualar Leitura Agora`** → exibe **`● SPL ESTIMADO (REF. EXTERNA)`**.

</details>

<details>
<summary><b>⌨️ 4. Atalhos Rápidos de Teclado e Mouse</b></summary>

<br>

- **`Barra de Espaço`**: Captura e congela um novo *Trace* na tela (RTA ou Função de Transferência).
- **`Roda do Mouse` sobre o gráfico**: Zoom horizontal logarítmico (`Hz`) centralizado no cursor.
- **`Shift + Roda do Mouse`**: Zoom vertical (`dB`) centralizado no cursor.
- **`Arrastar com Botão Esquerdo` dentro do gráfico**: **Zoom por Retângulo** — desenha um retângulo de seleção e dá zoom exatamente naquela região de frequência × nível ao soltar (`Esc` ou botão direito cancela).
- **`Arrastar com Botão Direito/Meio`** ou **`Ctrl + Arrastar`**: Desloca (*Pan*) o gráfico.
- **`Clique Direito`**, **`Duplo Clique`** no gráfico ou **`Resetar Gráfico`**: Restaura o zoom original (`Arrastar com botão direito` ou `Ctrl + Arrastar` desloca).
- **Réguas estilo Photoshop**: puxe da **escala dB (esquerda)** para criar uma **guia vertical de frequência**, ou da **escala Hz (inferior)** para uma **guia horizontal de nível** (com leitura ao vivo em `Hz` / `dB`). Arraste a guia para movê-la; devolva-a para a régua ou clique com o botão direito para apagá-la; **`Limpar Guias`** remove todas.
- **`Clique no Medidor de Entrada (IN)`**: Limpa o indicador travado de **`CLIP`**.

</details>

---

## 🏗️ Arquitetura em Tempo Real (Zero-Lock / Zero-Malloc no Loop de Áudio)

```mermaid
flowchart LR
    MIC["Captura WASAPI / ALSA\nCh1 Medição + Ch2 Referência"] --> RB["LockFreeRingBuffer<float>\n(SPSC alignas 64)"]
    GEN["Thread Gerador de Sinais\nPink / P-Noise / Sine / Sweep"] --> OUT["Saída Áudio + Loopback Tap"]
    RB --> DSP["Thread DSP\nFFT + RTA 1/3 + TF H1(f) + GCC-PHAT + IEC 61672 SPL"]
    OUT -.-> DSP
    DSP --> TB["TripleBuffer Lock-Free"]
    TB --> UI["UI Qt 6 (60 FPS) + API Web Wi-Fi\nRTA + Fase/Coh + Waterfall + Decibelímetro FOH"]
```

---

## 🔢 Política de Versionamento e Build

- Versão inicial publicada: **`1.0.1`**
- Incremento a cada entrega: `+0.0.1` até `x.y.9`, virando para **`x.(y+1).1`** (ex.: `1.0.1 → ... → 1.0.9 → 1.1.1`).
- Use `python scripts/bump_version.py` para incrementar automaticamente `Version.hpp`, `CMakeLists.txt`, recursos `.rc`/`.manifest` e instalador Inno Setup.

### Compilando no Windows 10/11 (x64)
```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_all_releases.ps1
```

### Compilando pacote `.deb` no Debian 13 / Ubuntu Linux
```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev libasound2-dev libgl1-mesa-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel && ctest --test-dir build --output-on-failure
cd build && cpack -G DEB
```

---

## 👤 Autor e Licença

Desenvolvido por **Leandro Pinheiro** ([@leandrop2103](https://github.com/leandrop2103)).  
Distribuído sob a licença **[MIT](LICENSE)** — livre para uso pessoal, educacional e profissional.
