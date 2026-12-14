#!/usr/bin/env python3
"""Renderiza os pacotes de pad (drone por tom) da versao PC a partir de
samples CC0 do VCSL (Versilian Community Sample Library).

Cada tom e um drone de fundamental + quinta + oitavas (sem terca: serve
para tom maior e menor), sustentado por sobreposicao de trechos da parte
estavel de cada nota e passado pelo reverb de ambiencia do motor (pad_fx).

Uso:
  clang++ -O2 -std=c++17 tools/pad_fx.cpp -o /tmp/pad_fx
  python3 tools/render_pads.py <pasta_VCSL> /tmp/pad_fx desktop/pads

Samples: https://github.com/sgossner/VCSL (CC0). Orgao de tubos gravado por
Simon Dalzell (Ivy Audio); tacas de cristal e salterio de arco do VCSL.
"""
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np

SR = 48000
SECONDS = 62            # renderizado; o arquivo final usa um trecho de 45 s
KEEP = (12.0, 57.0)
DISPLAY = {"Orgao Ambiente": "Órgão Ambiente", "Salterio Etereo": "Saltério Etéreo"}
KEY_NAMES = ["C", "Cs", "D", "Ds", "E", "F", "Fs", "G", "Gs", "A", "As", "B"]
NOTE = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def midi_of(name):
    m = re.search(r"([A-G])(#?)(-?\d)", name)
    return NOTE[m[1]] + (1 if m[2] else 0) + 12 * (int(m[3]) + 1)


def load(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ar", str(SR), "-ac", "2", "-f", "f32le", "-"],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype=np.float32).reshape(-1, 2).astype(np.float64)


def sample_set(folder, pattern):
    files = {}
    for f in sorted(os.listdir(folder)):
        if f.lower().endswith(".wav") and re.search(pattern, f):
            files.setdefault(midi_of(f), os.path.join(folder, f))
    return files


def measure_f0(x, nominal_midi):
    """Altura real (Hz) por autocorrelacao, procurada a +-1 semitom da nota nominal.
    O VCSL chama o do central de C3 (nominal = nome + 12) e algumas tacas estao fora do
    temperamento, por isso a afinacao vem da medicao e nao do nome do arquivo."""
    seg = x[int(1.0 * SR):int(4.0 * SR)].mean(axis=1)
    seg = seg - seg.mean()
    ac = np.fft.irfft(np.abs(np.fft.rfft(seg, 2 * len(seg))) ** 2)
    f_nom = 440.0 * 2 ** ((nominal_midi - 69) / 12.0)
    lo = int(SR / (f_nom * 2 ** (1 / 12)))
    hi = int(SR / (f_nom / 2 ** (1 / 12))) + 1
    lag = lo + int(np.argmax(ac[lo:hi]))
    a, b, c = ac[lag - 1], ac[lag], ac[lag + 1]
    den = a - 2 * b + c
    if den < 0:  # refina com interpolacao parabolica no pico
        lag = lag + 0.5 * (a - c) / den
    return SR / lag


class Layer:
    def __init__(self, files, start_s, end_trim_s, segment_s):
        self.files = files
        self.start_s = start_s
        self.end_trim_s = end_trim_s
        self.segment_s = segment_s
        self.cache = {}

    def source(self, name_midi):
        if name_midi not in self.cache:
            x = load(self.files[name_midi])
            f0 = measure_f0(x, name_midi + 12)
            self.cache[name_midi] = (x, 69 + 12 * np.log2(f0 / 440.0))
        return self.cache[name_midi]

    def texture(self, midi, seconds, rng):
        # o arquivo cuja altura medida e a mais proxima do alvo
        best = min(self.files, key=lambda k: abs(self.source(k)[1] - midi))
        x, real_midi = self.source(best)
        ratio = 2.0 ** ((midi - real_midi) / 12.0)
        idx = np.arange(0, len(x) - 1, ratio)  # transposicao por reamostragem (afina exatamente)
        y = np.stack([np.interp(idx, np.arange(len(x)), x[:, c]) for c in range(2)], axis=1)

        # Regiao estavel: blocos de 100 ms acima de -4 dB do pico, entre os cortes de inicio e fim.
        w = SR // 10
        a0, b0 = int(self.start_s * SR), len(y) - int(self.end_trim_s * SR)
        nb = (b0 - a0) // w
        rms = np.sqrt((y[a0:a0 + nb * w] ** 2).mean(axis=1).reshape(nb, w).mean(axis=1))
        good = rms >= rms.max() * 0.63
        best_run, run_start = (0, 0), None
        for i, g in enumerate(list(good) + [False]):
            if g and run_start is None:
                run_start = i
            elif not g and run_start is not None:
                if i - run_start > best_run[1] - best_run[0]:
                    best_run = (run_start, i)
                run_start = None
        a = a0 + best_run[0] * w
        b = a0 + best_run[1] * w
        seg = min(int(self.segment_s * SR), max((b - a) * 2 // 3, SR // 2))
        hop = seg // 2
        if b - a < seg:  # regiao curta: usa o trecho inteiro disponivel
            a, b = a0, b0
        period = SR / (440.0 * 2 ** ((midi - 69) / 12.0))
        target = float(np.sqrt(np.mean(y[a:b] ** 2)))

        n = int(seconds * SR)
        out = np.zeros((n + seg, 2))
        win = np.hanning(seg)[:, None]  # trechos em fase: janela de amplitude constante
        pos = 0
        hi = max(a, b - seg)
        while pos < n:
            # Inicio sorteado e arredondado para manter s - pos constante modulo o periodo:
            # todos os trechos ficam na mesma fase e somam sem cancelar.
            c = rng.integers(a, hi + 1)
            k = round((c - (a + pos)) / period)
            s = int(round(a + pos + k * period))
            while s > hi:
                s = int(round(s - period))
            while s < a:
                s = int(round(s + period))
            s = min(s, hi)
            grain = y[s:s + seg]
            g = target / (np.sqrt(np.mean(grain ** 2)) + 1e-9)
            out[pos:pos + seg] += grain * np.clip(g, 0.5, 2.0) * win
            pos += hop
        return out[:n]


def level(y, window_s=2.0, amount=0.7):
    """Nivelador lento: reduz ~70% das oscilacoes de volume (janela de 2 s), mantendo o
    movimento natural do pad sem 'respirar' a cada trecho."""
    def moving_avg(v, w):  # media movel centrada, linear (soma acumulada)
        c = np.cumsum(np.concatenate([[0.0], v]))
        lo = np.clip(np.arange(len(v)) - w // 2, 0, len(v))
        hi = np.clip(np.arange(len(v)) + w // 2, 0, len(v))
        return (c[hi] - c[lo]) / np.maximum(hi - lo, 1)

    env = np.sqrt(moving_avg((y ** 2).sum(axis=1), int(window_s * SR)) + 1e-12)
    target = np.median(env[len(env) // 4: 3 * len(env) // 4])
    gain = moving_avg((target / env) ** amount, SR // 2)  # suaviza 0,5 s
    return y * gain[:, None]


def render_key(args):
    pack, key, layers, fx, pad_fx, outdir = args
    rng = np.random.default_rng(1000 * key + sum(map(ord, pack)) % 1000)
    root = 36 + key  # C2..B2
    mix = np.zeros((SECONDS * SR, 2))
    for layer, offset, gain in layers:
        mix += layer.texture(root + offset, SECONDS, rng) * gain
    dry = mix.astype(np.float32).tobytes()
    wet = subprocess.run([pad_fx] + [str(v) for v in fx], input=dry, capture_output=True, check=True).stdout
    y = np.frombuffer(wet, dtype=np.float32).reshape(-1, 2).astype(np.float64)
    y = level(y)[int(KEEP[0] * SR):int(KEEP[1] * SR)]
    y *= 10 ** (-20 / 20) / np.sqrt(np.mean(y ** 2))  # mesma loudness em todos os tons
    y = np.clip(y, -1, 1).astype(np.float32)
    path = os.path.join(outdir, pack, KEY_NAMES[key] + ".ogg")
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(SR), "-ac", "2", "-i", "-",
                    "-c:a", "libvorbis", "-q:a", "5", path], input=y.tobytes(), check=True)
    return path


def main():
    vcsl, pad_fx, outdir = sys.argv[1], sys.argv[2], sys.argv[3]
    organ = Layer(sample_set(os.path.join(vcsl, "Aerophones/Edge-blown Aerophones/Pipe Organ/Quiet"), "Man3Quiet"),
                  0.6, 1.8, 6.0)
    glass = Layer(sample_set(os.path.join(vcsl, "Idiophones/Friction Idiophones/Wine Glasses/Sustains/Slow"), "glass"),
                  2.0, 2.0, 6.0)
    psaltery = Layer(sample_set(os.path.join(vcsl, "Chordophones/Zithers/Psaltery, Bowed and Plucked/LongBow"),
                                "BowedPsaltery"), 0.8, 1.2, 3.0)

    # (camada, intervalo a partir da fundamental grave, ganho)
    packs = {
        "Orgao Ambiente": (
            [(organ, 0, 0.8), (organ, 7, 0.55), (organ, 12, 0.7), (organ, 19, 0.35), (organ, 24, 0.3)],
            [4, 0.75, 0.45, 3200, 60, 9.0, 0.0, 0.08]),   # Worship Ambient, pouca modulacao (sem batimento)
        "Shimmer Cristal": (
            [(organ, 0, 0.6), (organ, 7, 0.4), (organ, 12, 0.35), (glass, 36, 0.45), (glass, 43, 0.3)],
            [5, 0.85, 0.4, 6000, 70, 11.0, 0.45, 0.12]),  # Shimmer
        "Salterio Etereo": (
            [(organ, 0, 0.45), (organ, 12, 0.3), (psaltery, 31, 0.5), (psaltery, 36, 0.6), (psaltery, 43, 0.45)],
            [2, 0.9, 0.35, 4500, 80, 8.0, 0.15, 0.08]),   # Catedral
    }
    jobs = []
    for pack, (layers, fx) in packs.items():
        os.makedirs(os.path.join(outdir, pack), exist_ok=True)
        with open(os.path.join(outdir, pack, "pack.txt"), "w", encoding="utf-8") as f:
            f.write(f"nome={DISPLAY.get(pack, pack)}\n")
            f.write("creditos=Samples CC0 do VCSL (orgao: Simon Dalzell / Ivy Audio). Renderizado por tools/render_pads.py.\n")
        jobs += [(pack, k, layers, fx, pad_fx, outdir) for k in range(12)]
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        for p in ex.map(render_key, jobs):
            print(p)


if __name__ == "__main__":
    main()
