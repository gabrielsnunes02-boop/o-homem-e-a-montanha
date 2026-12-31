# Piano MIDI (Android)

App de piano nativo para Android feito para tocar com teclado controlador MIDI
via cabo USB (OTG), com o menor atraso possível entre a tecla e o som.

## Instalar

1. No celular, abra a página de releases do repositório e baixe o
   `app-release.apk` da release **apk-latest** (atualizada a cada push).
2. Permita "instalar apps desconhecidos" para o navegador e instale.
3. Conecte o teclado com um adaptador OTG. O app detecta o teclado sozinho
   (e pode abrir automaticamente quando o teclado é conectado).

Requisitos: Android 10 ou mais novo (API nativa de MIDI).

## Por que a latência é baixa

| Etapa | O que o app faz |
|---|---|
| Entrada MIDI | API nativa **AMidi**, lida *dentro* do callback de áudio: sem troca de thread, sem Java/Kotlin no caminho da nota |
| Saída de áudio | **Oboe/AAudio** em modo `LowLatency` + `Exclusive` (MMAP quando o aparelho suporta), buffer de 2 bursts ajustado pelo `LatencyTuner` só se houver underrun |
| CPU | `PerformanceHint` (ADPF) pede clock maior quando a carga sobe (acordes, pedal) |
| Samples | o silêncio/pré-ataque do início de cada sample (3–17 ms) foi removido |
| Motor | C++ sem alocação nem locks na thread de áudio; flush-to-zero contra denormais |

A tela mostra a taxa, o tamanho do buffer, a API em uso, o intervalo real
entre callbacks ("bloco real"), a latência de saída estimada e os underruns.

### Ajustes de latência (seção "Latência")

- **Procurar menor latência**: testa AAudio e OpenSL ES com uso Game e Media
  (cada aparelho libera o caminho rápido para uma combinação diferente),
  mede o intervalo real entre callbacks e fica com a mais rápida. Roda
  sozinho na primeira abertura.
- **Buffer 1 bloco / 2 blocos**: 1 bloco é o mínimo possível; se houver
  underrun, o buffer cresce 1 bloco por vez automaticamente.
- **Modo leve**: interpolação linear e até 40 vozes (~4x menos CPU), para
  aparelhos fracos aguentarem o buffer mínimo sem estalar.

## Recursos

- Timbres: **piano de cauda**, **Rhodes** e **piano completo** (só o timbre
  ativo fica na memória; o Rhodes usa ~33 MB de RAM e 4 MB no APK, graças aos
  samples com loop)
- **Piano completo**: as 16 camadas de velocity do Salamander, caudas de até
  20 s e o som dos abafadores ao soltar as teclas. Na primeira vez os samples
  são descompactados num cache de ~1,2 GB no armazenamento interno; depois
  ele é lido por *streaming* (arquivo mapeado com `mmap`, só os primeiros
  0,3 s de cada nota em RAM, e uma thread de prefetch carrega o próximo
  segundo de cada voz antes da thread de áudio precisar). Usa ~35 MB de RAM.

- Piano Salamander Grand (Yamaha C5), 4 ou 8 camadas de velocity, 30 notas
  amostradas (interpolação cúbica entre elas)
- Pedal de sustain (CC64), una corda (CC67), volume (CC7), all notes off
- Abafadores realistas (agudos a partir de F6 sem abafador)
- Reverb de ambiência (rede de 8 linhas realimentadas com modulação), curva de velocity (5 níveis),
  transposição ±12, afinação A4 415–466 Hz
- Nota repetida como num piano de verdade: uma repetição mais fraca não abafa a nota que já está
  soando (só uma mais forte faz a anterior sumir, devagar)
- Continua tocando em segundo plano (serviço em primeiro plano), opcional

## Versão para PC (Windows)

`desktop/` tem a versão para Windows, com o mesmo motor de áudio do app:

- saída de áudio por **WASAPI** ([miniaudio](https://github.com/mackron/miniaudio)), compartilhado ou **exclusivo**
  (menor latência), buffer de 2 a 20 ms e escolha do dispositivo de saída;
- entrada MIDI pelo **winmm** (todas as entradas abertas automaticamente, detecta teclado conectado depois);
- os três timbres; no PC o **piano completo** fica inteiro em RAM (~1,2 GB), sem o cache do Android;
- interface em [Dear ImGui](https://github.com/ocornut/imgui) (Direct3D 11) e opção de tocar pelo teclado do computador;
- interface no estilo de plugin: knobs, painéis (Piano, Pad, Efeitos), navegador de **presets** (de fábrica e
  do usuário), medidor de saída e teclado na tela;
- **pad de worship (drone por tom)**: 12 tons com troca suave (crossfade de potência constante), play/stop com
  fade, opção de **seguir o baixo** (mão esquerda), brilho, corte de graves e envios de reverb/delay;
  3 pacotes embutidos (Órgão Ambiente, Shimmer Cristal, Saltério Etéreo) e **importação de qualquer pacote**
  (pasta com um WAV/MP3/FLAC/OGG por tom; o tom é lido do nome do arquivo, ex. `Pad C#.wav`, `Warm Pad in Bb.mp3`);
- **reverbs** Sala, Hall, Catedral, Plate, **Worship** e **Shimmer** (oitava acima realimentada),
  com duração, pré-delay, tamanho, brilho, modulação e corte de graves; **delay** ping-pong com
  tempo por BPM (1/4, 1/8 pontuada, 1/8);
- configurações em `%APPDATA%\PianoMIDI\config.ini`.

Compilar (Linux, com MinGW-w64): `./desktop/build-windows.sh` gera `desktop/dist/PianoMIDI-Windows.zip`.
O workflow `.github/workflows/windows.yml` compila, roda `PianoMIDI.exe --selftest` num Windows real,
captura a tela e publica o zip na release **pc-latest**.

## Estrutura

```
app/src/main/cpp/engine/     motor portável (sampler, parser MIDI, reverb)
app/src/main/cpp/android/    Oboe + AMidi + JNI
app/src/main/java/...        UI (Jetpack Compose), conexão MIDI, serviço
app/src/main/assets/samples  piano (Ogg Vorbis já processado)
app/src/main/assets/rhodes   Rhodes (Ogg + regions.txt com loops)
app/src/main/assets/piano_full  piano completo (16 camadas + soltura, para streaming)
desktop/                     versão para Windows (WASAPI + winmm + Dear ImGui)
engine-tests/                testes do motor que rodam no PC
tools/prepare_samples.py     gera os samples a partir dos FLACs originais (--full: piano completo)
```

## Compilar

- APK: `./gradlew assembleRelease` (requer Android SDK + NDK), ou deixe o
  GitHub Actions compilar (`.github/workflows/android.yml`).
- Testes do motor no PC:
  ```
  cmake -S engine-tests -B build-host && cmake --build build-host
  ./build-host/host_test app/src/main/assets demo.wav
  ```

O APK é assinado com `app/piano.keystore` (chave de desenvolvimento
versionada de propósito, para que cada build instale por cima do anterior).

## Créditos e licenças

- Samples: **Salamander Grand Piano V3** por Alexander Holm, licença
  [CC-BY 3.0](https://creativecommons.org/licenses/by/3.0/). Mapeamento de
  [sfzinstruments/SalamanderGrandPiano](https://github.com/sfzinstruments/SalamanderGrandPiano).
  Os samples foram cortados no início, encurtados na cauda e recodificados.
- Rhodes: **jRhodes3c** (Rhodes Mark I Stage 73, 1977) por Jeff Learman,
  [sfzinstruments/jlearman.jRhodes3c](https://github.com/sfzinstruments/jlearman.jRhodes3c),
  licença [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/):
  **uso não comercial**. Os samples processados em `app/src/main/assets/rhodes`
  seguem a mesma licença. Gerados com `tools/prepare_rhodes.py`.
- [Oboe](https://github.com/google/oboe), Apache 2.0.
- [stb_vorbis](https://github.com/nothings/stb), domínio público / MIT.
- Pads da versão PC: renderizados por `tools/render_pads.py` a partir de samples **CC0** do
  [VCSL](https://github.com/sgossner/VCSL) (órgão de tubos gravado por Simon Dalzell / Ivy Audio,
  taças de cristal e saltério de arco).
- Versão PC: [miniaudio](https://github.com/mackron/miniaudio) (domínio público / MIT-0) e
  [Dear ImGui](https://github.com/ocornut/imgui) (MIT).

## Partitura MIDI (Windows): aprender a ler partitura

Programa separado, em `leitura/`, com o mesmo motor de som e a mesma entrada MIDI.

- Trilha de 12 módulos (48 lições), da pauta e do Dó central até swing, blues e ii–V–I.
- Correção ao vivo, que pode ser desligada: verde (nota e tempo certos), amarelo (fora do tempo), vermelho (perdida).
- "Play" anda no andamento e para em cada nota sua até você acertar; "Sem pressa" não tem relógio; "Tocar no tempo" usa contagem, metrônomo e cursor.
- Mão direita, esquerda ou as duas (o programa toca a outra), andamento de 50% a 130%.
- Treino livre: leitura à primeira vista gerada na hora (8 níveis) e notas sorteadas que insistem nas mais erradas.

As lições são texto: `leitura/conteudo/moduloNN.txt` (formato em `FORMATO.md`, currículo em `GRADE.md`).

```
./leitura/tests/rodar.sh       # testes no Linux, com teclado simulado
./leitura/build-windows.sh     # gera leitura/dist/PartituraMIDI-Windows.zip
```

Notação: fonte Bravura (Steinberg, SIL OFL 1.1). Texto: IBM Plex Sans (SIL OFL 1.1).

## Voz no Tom (Android): aprender a cantar afinado

App separado, em `vocal/`, para quem está começando a cantar.

- Escuta ao vivo: a voz vira uma linha sobre as notas, com "suba" e "desça". Análise no próprio aparelho; o app não tem permissão de internet.
- Mede a extensão da voz e põe os exercícios no tom da pessoa. Perfis separados.
- "Play" espera cada nota ser cantada afinada; "No tempo" não espera. Aquecimento que sobe de meio em meio tom.
- Dois módulos (8 lições): respiração e primeira nota; afinar uma nota.

O código das telas e da lógica fica em `vocal/comum` e roda também no computador:

```
./gradlew -p vocal/pc run --args="/tmp/telas"   # cantor simulado faz o curso inteiro e grava as telas
./gradlew -p vocal assembleRelease              # APK (precisa do SDK do Android)
```
