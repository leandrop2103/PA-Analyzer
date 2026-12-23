<div align="center">

<img src="resources/pa_analyzer.png" alt="PA Analyzer Pro Logo" width="110" />

# 🎛️ PA Analyzer Pro

**Analisador de Espectro FFT em Tempo Real, RTA, Espectrograma, Função de Transferência Dual-Channel e Monitor SPL/Leq para Alinhamento de Sistemas de Sonorização (PA)**

[![Version](https://img.shields.io/badge/vers%C3%A3o-1.0.6-29B6F6?style=for-the-badge)](https://github.com/leandrop2103/PA-Analyzer/releases)
[![Platform](https://img.shields.io/badge/plataforma-Windows%2010%2F11%20%7C%20Debian%2013%20(.deb)-0078D6?style=for-the-badge&logo=windows)](https://github.com/leandrop2103/PA-Analyzer/releases)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=cplusplus)](CMakeLists.txt)
[![Qt 6](https://img.shields.io/badge/UI-Qt%206.8%20%2B%20Direct2D-41CD52?style=for-the-badge&logo=qt)](CMakeLists.txt)
[![License: MIT](https://img.shields.io/badge/licen%C3%A7a-MIT-00E676?style=for-the-badge)](LICENSE)

[**⬇ Baixar Instalador / Portátil (Releases)**](https://github.com/leandrop2103/PA-Analyzer/releases) · [**📖 Limitações Técnicas**](docs/TECHNICAL_LIMITATIONS.md) · [**🐛 Reportar Bug**](https://github.com/leandrop2103/PA-Analyzer/issues)

</div>

---

## 🎯 O que o PA Analyzer Pro faz?

O **PA Analyzer Pro** transforma qualquer PC/Notebook Windows (com microfone ou **interface de áudio USB profissional**) em uma estação de medição acústica de baixa latência a **60 FPS**, unindo a leitura imediata de picos inspirada no *Spectroid* às ferramentas de engenharia de campo consagradas pelo *Smaart LE*:

| Módulo | O que entrega na prática |
| :--- | :--- |
| 📊 **RTA & FFT de Alta Resolução** | FFT de `2048` a `16384` pontos (`20 Hz – 20 kHz` log), barras ISO **1/1** e **1/3 de oitava**, curvas suavizadas (**1/6 a 1/48 oitava**), *Peak Hold* configurável e detector sub-bin de frequência dominante (caça microfonias instantaneamente). |
| 🌈 **Espectrograma 2D (Waterfall)** | Mapa térmico `Frequência × Tempo` rolando a 60 FPS e sincronizado com o zoom do RTA para enxergar ressonâncias de sala e *feedbacks* passageiros. |
| 🔗 **Função de Transferência Dual-Channel $H_1(f)$** | Compara **Canal 1 (Microfone)** vs **Canal 2 (Referência da Mesa/Processador)** em tempo real: **Magnitude (`dB`)**, **Fase (`-180° a +180°`)**, **Coerência (`0–100%`)** com *Coherence Blanking* e mini-janela **Live IR** — funciona inclusive com música ao vivo! |
| ⏱️ **Auto Delay Finder (GCC-PHAT)** | Calcula em 1 clique o atraso acústico sub-amostra em **milissegundos (`ms`)** e **metros (`m`)**, detecta **polaridade invertida (`-180°`)** e alinha a linha de referência para ajuste preciso de crossover entre **Subwoofer + Top** e **Torres de Delay**. |
| 🚦 **Decibelímetro / Sonômetro FOH & Alarme Configurável** | Painel gigante estilo House Mix (integrado ou em **Janela Flutuante**), mostrador em arco, **LIMITE ALARME configurável na tela** com alarme visual piscante e contador de ultrapassagens, `MIN / LAeq / MAX / Peak`, balanço **`dBC − dBA`**, gráfico histórico (`1m/5m/15m`), exportação `.csv`, calibrador `94/114 dB` e sincronização rápida com decibelímetro externo. |
| 🔊 **Gerador de Sinais Seguro para PA** | Thread WASAPI independente com **Pink Noise (`-3 dB/oct`)**, **P-Noise Periódico** (sincronizado com a FFT, zero *leakage*), **Senoide (`20 Hz–20 kHz`)** e **Sweep Log**, iniciando sempre em `-24 dBFS` com rampas de `50 ms` e limitador em `-0.5 dBFS`. |
| 💾 **Memória de Traces, Média Espacial & CSV** | Pressione **`Espaço`** para congelar curvas coloridas, calcule **Média Espacial** real em potência linear entre posições da plateia, sobreponha **House Curve PA** e importe/exporte `.csv`. |
| 🧭 **Assistente PA (Método Aguinaldo Ramos) & Caça-Microfonia** | **Checklist Guiado de 5 Etapas**, calculadoras de **Delay (`3,0 ms/m` + temperatura °C)** e **Sub Cardioide**, comparador A/B de **Polaridade Sub+Top (`0°` vs `180°`)**, diagnóstico de **Buraco no Crossover** e **Parede/Canto (*Boundary Loading*)**, **Uniformidade Frente/Centro/Fundo** e **Caça-Microfonia (`F1..F5`)** com mapeamento direto para o fader **GEQ 31 bandas (ISO 1/3 oitava)**. |
| 🧪 **Laboratório Acústico Avançado (Paridade Open Sound Meter)** | **Soma/Subtração Vetorial Virtual (`A ± B`)** com delay/ganho/polaridade offline, **Modelador EQ / Crossover Virtual** (3 estágios: Peaking, HPF/LPF 12/24 LR, Shelf), **IR Linear + ETC (`dB`) + Group Delay (`ms`) + Export `.WAV`**, **Projetos `.paproj`**, exportação **`.FRD`** e **API Remota Wi-Fi** (painel web ao vivo para iPad/Android/Celular). |
| 🔄 **Auto-Update Hot-Swap via GitHub** | Verifica automaticamente novas releases deste repositório e substitui o executável a quente com validação SHA-256 e rollback automático. |

---

## 📦 Edições Disponíveis

| Pacote | Descrição | Quando escolher |
| :--- | :--- | :--- |
| **`PAAnalyzer.exe`** | **Qt 6.8 Single-File Autônomo** (DLLs Qt6 + CRT embutidas no próprio `.exe`) | Copiar apenas 1 arquivo `.exe` para qualquer PC Windows 10/11 com a interface completa Qt 6 |
| **`PAAnalyzer_Setup.exe`** | Instalador completo Windows (Qt 6.8 + atalhos + elevação) | Instalação permanente em notebooks de alinhamento e house mix |
| **`PAAnalyzer_Qt_Portatil/`** | Pasta portátil descompactada (`PAAnalyzer.exe` + DLLs visíveis) | Inspecionar DLLs ou rodar direto de pasta descompactada |
| **`PAAnalyzer_Native.exe`** | Edição **Zero-DLL Nativa** (~500 KB, Win32 + Direct2D `/MT`) | Arquivo `.exe` ultracompacto sem dependência de framework |
| **`pa-analyzer_*_amd64.deb`** | Pacote nativo **Debian 13 / Ubuntu / Parrot OS** (Qt 6 + ALSA direto `hw:`) | Rodar com acesso direto via ALSA em Linux / mesas USB class-compliant (ex.: Yamaha MG20XU) |

---

## 🧭 Guias Interativos de Uso em Campo

<details>
<summary><b>🔌 1. Conectando Interface de Áudio USB e Microfone de Medição (Hot-Plug)</b></summary>

<br>

1. Plugue sua interface de áudio USB (ex.: *Focusrite Scarlett, Behringer UMC, M-Audio, PreSonus, RME*) ou microfone USB de medição no Windows.
2. O **PA Analyzer Pro** detecta conexões e desconexões **automaticamente em tempo real** via `IMMNotificationClient` do WASAPI (ou clique no botão **`⟳`** na barra superior).
3. Selecione sua interface em **MICROFONE / INTERFACE**.
4. Em **Configurações**:
   - Use **`Shared [RAW]`** (desativa supressão de ruído/AGC do Windows) ou **`Exclusive`** (acesso direto ao hardware da interface).
   - Escolha o **Canal de Medição** (ex.: `Canal 1 (L)` onde está o microfone RTA com Phantom Power +48V) e, para Função de Transferência, o **Canal de Referência** (ex.: `Canal 2 (R)` recebendo uma cópia da saída Master/Matrix da mesa).

</details>

<details>
<summary><b>📐 2. Passo a Passo: Alinhando Fase e Delay (Subwoofer + PA / Delay Tower)</b></summary>

<br>

1. Conecte o microfone de medição no **Canal 1** da interface e o sinal elétrico da mesa no **Canal 2**.
2. Mude o seletor para **`Modo: Transfer Function H1 (Dual-CH)`**.
3. Ligue apenas o **PA Principal (Top)** com *Pink Noise* (ou música) e clique em **`Auto Delay (Find)`** — o app mede o tempo de voo em `ms` e `metros` e estabiliza a fase.
4. Pressione **`Espaço`** para salvar o trace do PA Principal (ex.: `TF #1`).
5. Mute o Top, ligue o **Subwoofer** e observe a curva de **Fase (`°`)** ao vivo exatamente na frequência do crossover (ex.: `80 Hz` ou `100 Hz`):
   - Ajuste o delay/polaridade no processador do PA até as duas curvas de fase ficarem **sobrepostas com a mesma inclinação** na região de crossover.
   - Ligue Sub + Top juntos e confirme o ganho de soma acústica (`~ +6 dB`) na região de transição!

</details>

<details>
<summary><b>🎚️ 3. Calibrando dB SPL Real (94 / 114 dB SPL @ 1 kHz)</b></summary>

<br>

> **Responsabilidade Técnica:** Sem calibração física, nenhum software sabe o ganho do pré-amplificador da sua interface nem a sensibilidade mV/Pa do microfone. Por isso o app exibe **`MODO dBFS (NÃO CAL)`** até ser calibrado.

1. Inicie a captura e encaixe um calibrador acústico (`94.0 dB` ou `114.0 dB SPL @ 1 kHz`) no microfone.
2. Clique em **`Calibrar SPL`** na barra do semáforo `LAeq`.
3. Selecione o nível do seu calibrador e clique em **`Capturar Tom de Calibração`**.
4. O indicador mudará para **`● SPL CALIBRADO`**, habilitando leituras reais em **`dB SPL`** tanto no semáforo de show (`LAeq`, `LAF`, `LCF`, `LCpk`) quanto no eixo vertical do RTA.

</details>

<details>
<summary><b>⌨️ 4. Atalhos Rápidos de Teclado e Mouse</b></summary>

<br>

- **`Barra de Espaço`**: Captura e congela um novo *Trace* na tela (RTA ou Função de Transferência).
- **`Roda do Mouse` sobre o gráfico**: Zoom horizontal logarítmico (`Hz`) centralizado no cursor.
- **`Shift + Roda do Mouse`**: Zoom vertical (`dB`) centralizado no cursor.
- **`Arrastar com Botão Esquerdo`**: Desloca (*Pan*) o gráfico em frequência e nível.
- **`Clique no Medidor de Entrada (IN)`**: Limpa o indicador travado de **`CLIP`**.

</details>

---

## 🏗️ Arquitetura em Tempo Real (Zero-Lock / Zero-Malloc no Loop de Áudio)

```mermaid
flowchart LR
    MIC["WASAPI Capture (MMCSS Pro Audio)\nCh1 Medição + Ch2 Referência"] --> RB["LockFreeRingBuffer<float>\n(SPSC alignas 64)"]
    GEN["Signal Generator Thread\nPink / P-Noise / Sine / Sweep"] --> OUT["WASAPI Render + Loopback Tap"]
    RB --> DSP["DSP Worker Thread\nFFT + RTA 1/3 + TF H1(f) + GCC-PHAT + IEC 61672 SPL"]
    OUT -.-> DSP
    DSP --> TB["TripleBuffer Lock-Free"]
    TB --> UI["Qt 6 UI (60 FPS)\nSpectrum + Phase/Coh + Waterfall + LAeq"]
```

---

## 🔢 Política de Versionamento e Build

O projeto segue a regra de incremento contínuo:
- Versão inicial publicada: **`1.0.1`**
- Incremento a cada entrega: `+0.0.1` até `x.y.9`, virando para **`x.(y+1).1`** (ex.: `1.0.1 → ... → 1.0.9 → 1.1.1`).
- Use `python scripts/bump_version.py` para incrementar automaticamente todos os manifestos, recursos `.rc`, CMake e instalador Inno Setup.

### Compilando do Código-Fonte (Windows 10/11 x64)
Requisitos: **Visual Studio 2022/2026 Build Tools (MSVC C++20)**, **CMake 3.22+**, **Ninja**, **Qt 6.8 (MSVC x64)** e opcionalmente **Inno Setup 6**.

```powershell
# Compilar tudo, rodar os 56 testes automatizados e atualizar todos os pacotes (Raiz, Portátil, Nativo e Setup)
powershell -ExecutionPolicy Bypass -File scripts/build_all_releases.ps1
```

---

## 👤 Autor e Licença

Desenvolvido por **Leandro Pinheiro** ([@leandrop2103](https://github.com/leandrop2103)).  
Distribuído sob a licença **[MIT](LICENSE)** — livre para uso pessoal, educacional e profissional.
