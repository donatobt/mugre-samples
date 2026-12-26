// Analisis de loops enteros (tonalidad, BPM) y cambio de tono y tempo. Sin JUCE.
#pragma once
#include "KeyDetector.h"
#include "signalsmith-stretch/signalsmith-stretch.h"
#include <memory>

namespace loop {
struct Tempo { double bpm = 0; float conf = 0; int beats = 0; }; // beats > 0: dura una cantidad exacta de pulsos
struct Info { int key[2] = {-1, -1}; float keyConf = 0, cents = 0; Tempo tempo; };

// hint: BPM leido del nombre (0 si no hay)
inline Tempo findTempo(const float* x, long n, double fs, double total, double hint) {
    const int hop = std::max(1, (int)(fs / 100)); const long F = n / hop; Tempo r; if (F < 200) { r.bpm = hint; r.conf = hint > 0 ? 1.f : 0.f; return r; }
    std::vector<double> o((size_t)F, 0.0); double lp[3] = {}, prev[4] = {}; const double k[3] = {1 - exp(-2 * sp::kPi * 150 / fs), 1 - exp(-2 * sp::kPi * 800 / fs), 1 - exp(-2 * sp::kPi * 3000 / fs)};
    double level = 0; for (long i = 0; i < n; ++i) level += x[i] * x[i]; level = sqrt(level / n) + 1e-9;
    for (long f = 0; f < F; ++f) {
        double e[4] = {}; for (int i = 0; i < hop; ++i) { const double v = x[f * hop + i] / level; for (int b = 0; b < 3; ++b) lp[b] += k[b] * (v - lp[b]); const double q[4] = {lp[0], lp[1] - lp[0], lp[2] - lp[1], v - lp[2]}; for (int b = 0; b < 4; ++b) e[b] += q[b] * q[b]; }
        for (int b = 0; b < 4; ++b) { const double l = log(1 + 300 * e[b] / hop); o[(size_t)f] += std::max(0.0, l - prev[b]); prev[b] = l; }
    }
    std::vector<double> d(o); for (long i = 0; i < F; ++i) { double m = 0; int c = 0; for (long j = std::max(0L, i - 40); j <= std::min(F - 1, i + 40); ++j) { m += o[(size_t)j]; ++c; } d[(size_t)i] = std::max(0.0, o[(size_t)i] - m / c); }
    double z = 0; for (double v : d) z += v * v; if (z < 1e-9) { r.bpm = hint; return r; }
    const double rate = fs / hop; const long LM = std::min(F - 1, (long)(rate * 60 / 50 * 8) + 2); std::vector<double> ac((size_t)LM + 1);
    for (long l = 1; l <= LM; ++l) { double s = 0; for (long i = 0; i + l < F; ++i) s += d[(size_t)i] * d[(size_t)(i + l)]; ac[(size_t)l] = s / z * F / (double)(F - l); }
    auto at = [&](double lag) { double m = 0; const double w = 1 + lag * 0.003; for (double j = -w; j <= w; j += 0.5) { const double p = lag + j; const long i = (long)p; if (i >= 1 && i + 1 <= LM) m = std::max(m, ac[(size_t)i] * (1 - (p - i)) + ac[(size_t)i + 1] * (p - i)); } return m; };
    auto score = [&](double b) { const double q = rate * 60 / b, pr = log2(b / 88) / 0.6; return (at(q) + 0.8 * at(2 * q) + 0.9 * at(4 * q) + 0.35 * at(q / 2) + 0.6 * at(8 * q)) * exp(-0.5 * pr * pr); };
    double fb = 0, fs0 = -1; for (double b = 58; b <= 185; b += 0.25) { const double s = score(b); if (s > fs0) { fs0 = s; fb = b; } }
    double cb = 0, cs = -1; int beats = 0; static const int N[] = {4, 8, 12, 16, 24, 32, 48, 64, 96, 128};
    for (int c : N) { const double b = 60 * c / total; if (b < 58 || b > 185) continue; const double s = score(b) * (c % 3 == 0 ? 0.82 : 1); if (s > cs) { cs = s; cb = b; beats = c; } }
    if (hint > 0) { r.bpm = hint; r.conf = 1; const double q = total * hint / 60; const int w = (int)lround(q); if (w >= 2 && fabs(q - w) < 0.06 + 0.004 * w) { r.beats = w; r.bpm = 60 * w / total; } return r; }
    if (cs > 0.72 * fs0) { r.bpm = cb; r.beats = beats; r.conf = (float)std::clamp(cs / fs0, 0.0, 1.0) * (float)std::clamp(fs0 / 0.7, 0.3, 1.0); }
    else { r.bpm = fb; r.conf = (float)std::clamp(fs0 / 2.0, 0.0, 0.5); }
    return r;
}

inline Info analyse(const float* x, long n, double fs, double total, double bpmHint, const std::atomic<bool>* quit = nullptr) {
    Info r; auto d = std::make_unique<sp::KeyDetector>(); d->prepare(fs); sp::KeyResult k; const long step = (long)(fs / 6);
    for (int pass = 0; pass < (n < 6 * fs ? 3 : 1); ++pass) for (long i = 0; i < n; ++i) { d->push(x[i]); if ((i + 1) % step == 0) { k = d->analyse(); if (quit && *quit) return r; } } // los cortos se repiten para juntar evidencia
    if (k.ok) { r.key[0] = k.key[0]; r.key[1] = k.key[1]; r.keyConf = k.confidence; r.cents = k.cents; }
    r.tempo = findTempo(x, n, fs, total, bpmHint); return r;
}

// Semitonos que hay que mover el sample para que comparta las notas de la capela (misma tonalidad o su relativa)
inline int family(int key) { return key < 12 ? key : (key - 12 + 3) % 12; }
inline double shiftTo(int sampleKey, float sampleCents, int voiceKey, float voiceCents) {
    int k = ((family(voiceKey) - family(sampleKey)) % 12 + 12) % 12; double s = k + (voiceCents - sampleCents) / 100; while (s > 6) s -= 12; while (s < -6) s += 12; return s;
}
// Tempo del sample leido normal, al doble o a la mitad: el que menos obligue a estirar
inline double bestMultiple(double bpm, double target) { double b = 1, c = 9; for (double m : {0.5, 1.0, 2.0}) { const double q = fabs(log2(target / (bpm * m))) + (m == 1 ? 0 : 0.02); if (q < c) { c = q; b = m; } } return b; }

// Devuelve el loop afinado y con largo exacto. Empalma consigo mismo.
inline std::vector<std::vector<float>> render(const std::vector<std::vector<float>>& in, double fs, long outLen, double semis) {
    const long n = (long)in[0].size(); const int C = (int)in.size(); if (n < 64 || outLen < 64) return in; if (fabs(semis) < 0.005 && labs(outLen - n) < 3) return in;
    signalsmith::stretch::SignalsmithStretch<float> st; st.presetDefault(C, (float)fs); st.setTransposeSemitones((float)semis, (float)(8000 / fs));
    // Antes va el final del loop y despues su comienzo: el procesador llega "caliente" y las puntas coinciden
    const long pre = (long)(1.2 * fs), post = (long)(1.2 * fs), N = pre + n + post, M = lround((double)N * outLen / n); std::vector<std::vector<float>> t((size_t)C), o((size_t)C);
    for (int c = 0; c < C; ++c) { t[(size_t)c].resize((size_t)N); for (long i = 0; i < N; ++i) t[(size_t)c][(size_t)i] = in[(size_t)c][(size_t)((((i - pre) % n) + n) % n)]; o[(size_t)c].resize((size_t)M); }
    st.process(t, (int)N, o, (int)M);
    const long at = lround((double)pre * outLen / n + st.outputLatency() + st.inputLatency() * (double)outLen / n); std::vector<std::vector<float>> r((size_t)C);
    for (int c = 0; c < C; ++c) { r[(size_t)c].resize((size_t)outLen); for (long i = 0; i < outLen; ++i) r[(size_t)c][(size_t)i] = o[(size_t)c][(size_t)std::min(M - 1, at + i)]; }
    return r;
}

// Lleva musica tocada en vivo a un tempo fijo: cada pulso termina durando lo mismo. beats en segundos.
inline std::vector<std::vector<float>> straighten(const std::vector<std::vector<float>>& in, double fs, std::vector<double> b, double outPerBeat, const std::atomic<bool>* quit = nullptr) {
    const int C = (int)in.size(); const long n = (long)in[0].size(); if (b.size() < 2) return in; auto s = b; for (size_t i = 1; i + 1 < b.size(); ++i) s[i] = .25 * b[i - 1] + .5 * b[i] + .25 * b[i + 1]; b = s; // no perseguir cada microtiempo del musico
    const double first = b[1] - b[0], last = b[b.size() - 1] - b[b.size() - 2]; const size_t N = b.size() - 1;
    auto pos = [&](double out) { const double q = out / outPerBeat; if (q <= 0) return (b[0] + q * first) * fs; if (q >= (double)N) return (b[N] + (q - (double)N) * last) * fs; const size_t i = (size_t)q; return (b[i] + (q - (double)i) * (b[i + 1] - b[i])) * fs; };
    signalsmith::stretch::SignalsmithStretch<float> st; st.presetDefault(C, (float)fs); const double iL = st.inputLatency(), oL = st.outputLatency(); const long total = lround(N * outPerBeat), pre = (long)(.6 * fs), hop = 256; std::vector<std::vector<float>> r((size_t)C, std::vector<float>((size_t)total, 0.f)), ib((size_t)C), ob((size_t)C, std::vector<float>((size_t)hop)); long fed = lround(pos(-pre + oL) + iL);
    for (long t = -pre; t < total; t += hop) { if (quit && *quit) return r; const long to = std::max(fed, lround(pos(t + hop + oL) + iL)), k = to - fed; for (int c = 0; c < C; ++c) { auto& v = ib[(size_t)c]; v.resize((size_t)std::max(1L, k)); for (long i = 0; i < k; ++i) { const long p = fed + i; v[(size_t)i] = p >= 0 && p < n ? in[(size_t)c][(size_t)p] : 0.f; } } st.process(ib, (int)k, ob, (int)hop); fed = to; for (int c = 0; c < C; ++c) for (long i = 0; i < hop; ++i) if (t + i >= 0 && t + i < total) r[(size_t)c][(size_t)(t + i)] = ob[(size_t)c][(size_t)i]; }
    return r;
}
} // namespace loop
