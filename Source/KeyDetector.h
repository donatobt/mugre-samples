// Detector de tonalidad para audio con acordes. El audio solo escribe en un
// anillo; el analisis corre en la ventana del plugin, sin tocar la CPU de audio.
#pragma once
#include "SPEngine.h"
#include <atomic>
#include <complex>

namespace sp {
struct KeyResult {
    bool ok = false;
    int key[2] = {0, 0};      // 0-11 mayor (Do = 0), 12-23 menor
    float confidence = 0;     // 0..1
    float cents = 0;          // desafinacion global respecto de La 440
    float chroma[12] = {};    // presencia de cada nota, 0..1
    float low[12] = {};       // lo mismo, solo para los graves
};

class KeyDetector {
public:
    void prepare(double fs) {
        dec = std::max(1, (int)lround(fs / 11025)); rate = fs / dec;
        lp[0] = Cheby::pair(2600, 0.5412, fs); lp[1] = Cheby::pair(2600, 1.3066, fs);
        cnt = 0; w = 0; readAt = 0; clear();
    }
    void push(float x) { // hilo de audio
        const double y = lp[1].run(lp[0].run(x));
        if (++cnt >= dec) { cnt = 0; const int i = w.load(std::memory_order_relaxed); buf[i & (N - 1)].store((float)y, std::memory_order_relaxed); w.store(i + 1, std::memory_order_release); }
    }
    void clear() { for (auto& h : hist) h = 0; for (auto& h : bass) h = 0; frames = 0; silent = 0; }

    double keep = 0.994; // memoria: 1 = todo el audio pesa igual
    static void transform(std::vector<std::complex<double>>& a) { fft(a); }

    // Llamar varias veces por segundo; analiza solo cuando hay audio nuevo
    KeyResult analyse() {
        const int end = w.load(std::memory_order_acquire);
        if (end < readAt) readAt = 0;
        if (end >= F && end - readAt >= F / 4) { readAt = end; frame(end); }
        return result();
    }

private:
    static constexpr int N = 32768, F = 8192, R = 10, B = 12 * R; // R: divisiones por semitono
    void frame(int end) {
        z.resize(F); m.resize(F / 2);
        double e = 0;
        for (int i = 0; i < F; ++i) {
            const double x = buf[(end - F + i) & (N - 1)].load(std::memory_order_relaxed), t = 2 * kPi * i / F; e += x * x;
            z[(size_t)i] = x * (0.42 - 0.5 * cos(t) + 0.08 * cos(2 * t));
        }
        if (e / F < 1e-7) { if (++silent > 40) clear(); return; } // ~8 s de silencio: empieza de cero
        silent = 0; fft(z);
        const int lo = (int)(55 * F / rate), hi = std::min(F / 2 - 30, (int)(2000 * F / rate));
        double mx = 0;
        for (int i = 0; i < F / 2; ++i) { m[(size_t)i] = std::abs(z[(size_t)i]); if (i >= lo && i <= hi) mx = std::max(mx, m[(size_t)i]); }
        double tot = 0, h[B] = {}, b[B] = {};
        for (int i = std::max(lo, 4); i <= hi; ++i) {
            const double v = m[(size_t)i];
            if (v < mx * 0.004 || v <= m[(size_t)i - 1] || v < m[(size_t)i + 1]) continue;
            double floor = 0; int c = 0; // descarta ruido y bateria: el pico tiene que sobresalir
            for (int j = i - 24; j <= i + 24; ++j) if (j > 0 && abs(j - i) > 3) { floor += m[(size_t)j]; ++c; }
            if (v < 2.5 * floor / c) continue;
            const double la = log(m[(size_t)i - 1] + 1e-12), lb = log(v), lc = log(m[(size_t)i + 1] + 1e-12);
            const double f = (i + 0.5 * (la - lc) / (la - 2 * lb + lc)) * rate / F, wgt = sqrt(v / mx);
            const double p = 12 * log2(f / 440) + 9; // Do = 0
            const double roll = f > 1000 ? 1000 / f : 1;
            put(h, p, wgt * roll); put(h, p - 19.02, 0.35 * wgt * roll); put(h, p - 27.86, 0.12 * wgt * roll); // puede ser el 3er o 5to armonico de otra nota
            if (f < 220) put(b, p, wgt);
            tot += wgt;
        }
        if (tot <= 0) return;
        for (int i = 0; i < B; ++i) { hist[i] = hist[i] * keep + h[i] / tot; bass[i] = bass[i] * keep + b[i] / tot; }
        ++frames;
    }
    static void put(double* h, double p, double v) {
        double x = p * R; x -= B * floor(x / B); const int i = (int)x; const double q = x - i;
        h[i % B] += v * (1 - q); h[(i + 1) % B] += v * q;
    }
    KeyResult result() const {
        KeyResult r; if (frames < 4) return r;
        double re = 0, im = 0; // afinacion: hacia donde caen, en promedio, todas las notas
        for (int i = 0; i < B; ++i) { const double a = 2 * kPi * i / R; re += hist[i] * cos(a); im += hist[i] * sin(a); }
        const double tune = atan2(im, re) / (2 * kPi); r.cents = (float)(100 * tune);
        double c[12] = {}, l[12] = {}, mx = 0;
        for (int i = 0; i < B; ++i) {
            const double p = (double)i / R - tune; const int n = (int)lround(p); const double d = fabs(p - n), g = std::max(0.0, 1 - 2 * d * d * 2);
            c[(n + 12) % 12] += g * hist[i]; l[(n + 12) % 12] += g * bass[i];
        }
        for (double v : c) mx = std::max(mx, v);
        if (mx <= 0) return r;
        double lt = 1e-9; for (double v : l) lt += v;
        for (int i = 0; i < 12; ++i) { r.chroma[i] = (float)(c[i] / mx); r.low[i] = (float)(l[i] / lt); }
        double s[24], best = -9, second = -9;
        for (int k = 0; k < 24; ++k) {
            const int t = k % 12, third = (t + (k < 12 ? 4 : 3)) % 12, fifth = (t + 7) % 12;
            // pesos elegidos con 480 loops de prueba (ver test/tono.cpp)
            s[k] = corr(c, k) - 0.15 * (c[t] + 0.5 * c[third] + 0.5 * c[fifth]) / mx + 0.161 * l[t] / lt + 0.224 * l[fifth] / lt
                 + (k < 12 ? 0.0 : 0.07) - 0.086 * c[fifth] / mx;
            if (s[k] > best) { second = best; r.key[1] = r.key[0]; best = s[k]; r.key[0] = k; } else if (s[k] > second) { second = s[k]; r.key[1] = k; }
        }
        const double margin = std::clamp((best - second) / 0.16, 0.0, 1.0), fit = std::clamp((corr(c, r.key[0]) - 0.45) / 0.35, 0.0, 1.0);
        r.confidence = (float)(margin * fit * std::min(1.0, frames / 24.0)); r.ok = true;
        return r;
    }
    static double corr(const double* x, int k) {
        static const double P[2][12] = {{6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88}, {6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17}};
        const double* p = P[k / 12]; double mx = 0, mp = 0, a = 0, b = 0, c = 0;
        for (int i = 0; i < 12; ++i) { mx += x[i] / 12; mp += p[i] / 12; }
        for (int i = 0; i < 12; ++i) { const double u = x[(i + k) % 12] - mx, v = p[i] - mp; a += u * v; b += u * u; c += v * v; }
        return a / sqrt(b * c + 1e-15);
    }
    static void fft(std::vector<std::complex<double>>& a) {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
        for (size_t len = 2; len <= n; len <<= 1) {
            const std::complex<double> wl = std::polar(1.0, -2 * kPi / (double)len);
            for (size_t i = 0; i < n; i += len) { std::complex<double> q = 1; for (size_t j = 0; j < len / 2; ++j) { const auto u = a[i + j], v = a[i + j + len / 2] * q; a[i + j] = u + v; a[i + j + len / 2] = u - v; q *= wl; } }
        }
    }
    std::atomic<float> buf[N] {}; std::atomic<int> w {0};
    std::vector<std::complex<double>> z; std::vector<double> m; // memoria de trabajo del analisis
    Biquad lp[2]; double rate = 11025, hist[B] = {}, bass[B] = {}; int dec = 4, cnt = 0, readAt = 0, frames = 0, silent = 0;
};
} // namespace sp
