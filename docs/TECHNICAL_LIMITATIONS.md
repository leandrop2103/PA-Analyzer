# Limitações Técnicas e Responsabilidade de Medição

Este documento descreve as limitações inerentes à análise espectral em tempo real em computadores Windows e orienta o uso técnico correto do **PA Analyzer** durante o alinhamento de sistemas de sonorização (PA).

## 1. dBFS vs. dB SPL
- O aplicativo exibe **exclusivamente dBFS** (*Decibels Relative to Full Scale*), onde `0 dBFS` representa o teto digital antes do clipping do conversor A/D.
- **dB SPL** (*Sound Pressure Level*) requer uma curva de calibração física usando um calibrador acústico de referência (por exemplo, `94 dB SPL` ou `114 dB SPL @ 1 kHz`). O PA Analyzer não rotula leituras sem calibração como dB SPL.

## 2. Microfone Integrado de Notebook vs. Microfone de Medição
- Microfones integrados em notebooks possuem resposta de frequência não-linear, ruído próprio elevado e frequentemente sofrem processamento oculto do Windows (*Audio Processing Objects* — supressão de ruído, AGC, cancelamento de eco).
- O aplicativo solicita `AUDCLNT_STREAMOPTIONS_RAW` no modo **WASAPI Shared [RAW]** para minimizar interferência de APOs, mas alguns drivers ignoram essa flag. Sempre que possível, utilize uma **interface de áudio USB** com **microfone de medição omnidirecional** (e modo **WASAPI Exclusive**).

## 3. Análise Espectral (RTA/FFT) vs. Função de Transferência
- Uma análise FFT de canal único mostra o espectro de energia capturado pelo microfone, **não** a resposta de frequência isolada do sistema de PA nem a resposta da sala separadamente.
- Medições de **fase**, **atraso (delay)** e **coerência** entre vias exigem captura **dual-channel** (um canal captando o sinal de referência elétrico diretamente do console/processador e outro canal captando o microfone de medição). A arquitetura do PA Analyzer já separa os módulos para suportar essa evolução futuramente.

## 4. Segurança ao Gerar Pink Noise
- O gerador inicia sempre em nível seguro (**-24 dBFS**).
- Inclui filtro passa-alta de proteção DC em `15 Hz`, rampas suaves de `fade-in / fade-out` de `50 ms` e limitador de pico em `-0.5 dBFS`.
- Mantenha sempre o fader do console/processador baixo ao ativar o gerador e evite microfonia (realimentação acústica) posicionando o microfone fora da linha direta dos monitores quando necessário.
