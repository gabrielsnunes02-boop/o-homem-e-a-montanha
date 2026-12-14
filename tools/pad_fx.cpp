// Aplica a cadeia de efeitos usada para renderizar os pacotes de pad:
// passa-altas, passa-baixas e o reverb de ambiencia do motor (Effects.h).
// Le audio float32 estereo 48 kHz da entrada padrao e escreve na saida.
//
//   pad_fx <preset_reverb> <wet> <dry> <lowpass_hz> <highpass_hz> [decay_s] [shimmer] [modulacao] < in.f32 > out.f32

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../app/src/main/cpp/engine/Effects.h"

int main(int argc, char** argv) {
    if (argc < 6) {
        std::fprintf(stderr, "uso: pad_fx preset wet dry lowpass_hz highpass_hz [decay] [shimmer]\n");
        return 1;
    }
    const float sr = 48000.f;
    AmbienceReverb::Params p = AmbienceReverb::preset(std::atoi(argv[1]));
    const float wet = std::atof(argv[2]), dry = std::atof(argv[3]);
    const float lowpass = std::atof(argv[4]), highpass = std::atof(argv[5]);
    if (argc > 6) p.decaySec = std::atof(argv[6]);
    if (argc > 7) p.shimmer = std::atof(argv[7]);
    if (argc > 8) p.modulation = std::atof(argv[8]);

    std::vector<float> in;
    float buf[4096];
    size_t n;
    while ((n = std::fread(buf, sizeof(float), 4096, stdin)) > 0) in.insert(in.end(), buf, buf + n);
    const size_t frames = in.size() / 2;

    // Filtros de 1 polo (2 em serie = 12 dB/oitava) antes do reverb.
    const float lpA = 1.f - std::exp(-6.2831853f * lowpass / sr);
    const float hpA = std::exp(-6.2831853f * highpass / sr);
    float lp1[2] = {}, lp2[2] = {}, hpY[2] = {}, hpX[2] = {};
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < 2; ++c) {
            float x = in[2 * i + c];
            lp1[c] += lpA * (x - lp1[c]);
            lp2[c] += lpA * (lp1[c] - lp2[c]);
            hpY[c] = hpA * (hpY[c] + lp2[c] - hpX[c]);
            hpX[c] = lp2[c];
            in[2 * i + c] = hpY[c];
        }

    AmbienceReverb rv;
    rv.setSampleRate(sr);
    rv.setParams(p);
    std::vector<float> out(in.size());
    const int block = 512;
    std::vector<float> l(block), r(block), ol(block), orr(block);
    for (size_t off = 0; off < frames; off += block) {
        const int m = static_cast<int>(std::min<size_t>(block, frames - off));
        for (int i = 0; i < m; ++i) { l[i] = in[2 * (off + i)]; r[i] = in[2 * (off + i) + 1]; ol[i] = orr[i] = 0.f; }
        rv.process(l.data(), r.data(), ol.data(), orr.data(), m);
        for (int i = 0; i < m; ++i) {
            out[2 * (off + i)] = l[i] * dry + ol[i] * wet;
            out[2 * (off + i) + 1] = r[i] * dry + orr[i] * wet;
        }
    }
    std::fwrite(out.data(), sizeof(float), out.size(), stdout);
    return 0;
}
