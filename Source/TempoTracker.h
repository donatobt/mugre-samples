// Sigue el pulso de musica tocada en vivo: BPM con decimales y como se mueve. Sin JUCE.
#pragma once
#include "KeyDetector.h"
#include <functional>
#include <numeric>

namespace beat {
struct Fit { double bpm = 0, plusMinus = 0, start = 0; }; // recta que mejor pasa por los pulsos
struct Track {
    std::vector<double> beats;   // segundos
    std::vector<float> curve;    // BPM alrededor de cada pulso
    Fit all; double lo = 0, hi = 0; float conf = 0; bool steady = false;
};

inline Fit fit(const std::vector<double>& b, size_t i0, size_t i1) { // regresion robusta entre dos pulsos
    Fit f; if (i1 <= i0 || i1 >= b.size()) return f; const size_t n = i1 - i0 + 1; if (n == 2) { f.bpm = 60 / (b[i1] - b[i0]); f.start = b[i0]; f.plusMinus = f.bpm * 0.02; return f; }
    std::vector<double> w(n, 1.0); double sl = 0, ic = 0, se = 0;
    for (int it = 0; it < 6; ++it) {
        double S = 0, X = 0, Y = 0; for (size_t i = 0; i < n; ++i) { S += w[i]; X += w[i] * i; Y += w[i] * b[i0 + i]; } X /= S; Y /= S; double A = 0, B = 0; for (size_t i = 0; i < n; ++i) { A += w[i] * (i - X) * (i - X); B += w[i] * (i - X) * (b[i0 + i] - Y); } sl = B / A; ic = Y - sl * X;
        std::vector<double> r(n); double e = 0; for (size_t i = 0; i < n; ++i) { r[i] = fabs(b[i0 + i] - ic - sl * i); e += w[i] * r[i] * r[i]; } auto q = r; std::nth_element(q.begin(), q.begin() + (long)n / 2, q.end()); const double c = std::max(0.004, 2.5 * q[n / 2]); for (size_t i = 0; i < n; ++i) w[i] = r[i] <= c ? 1 : c / r[i]; se = sqrt(e / S / A);
    }
    f.bpm = 60 / sl; f.start = ic; f.plusMinus = 2 * f.bpm * se / sl; return f;
}

class Tracker {
public:
    // Paso 1, una vez por archivo: donde "ataca" algo
    bool prepare(const std::vector<float>& x, double fs, const std::atomic<bool>* quit = nullptr) {
        const int F = 1024, B = 28; hop = fs / kRate; const long n = (long)(x.size() / hop); env.assign((size_t)std::max(0L, n), 0.0); if (n < 300) return false;
        double lv = 0; for (float v : x) lv += v * v; lv = sqrt(lv / x.size()) + 1e-9; std::vector<int> edge; for (int b = 0; b <= B; ++b) edge.push_back(std::min(F / 2 - 1, (int)ceil((40 * pow(12000. / 40, (double)b / B)) * F / fs) + 1)); for (int b = 1; b <= B; ++b) edge[(size_t)b] = std::max(edge[(size_t)b], edge[(size_t)b - 1] + 1);
        std::vector<std::complex<double>> z; std::vector<std::vector<double>> h(4, std::vector<double>((size_t)B, 0.0)); std::vector<double> win((size_t)F); for (int i = 0; i < F; ++i) win[(size_t)i] = 0.5 - 0.5 * cos(2 * sp::kPi * i / F);
        for (long f = 0; f < n; f += 2) { // dos cuadros por transformada: uno en la parte real y otro en la imaginaria
            if (quit && (f & 1023) == 0 && *quit) return false; z.assign((size_t)F, 0.0); const long a = (long)(f * hop) - F / 2, c = (long)((f + 1) * hop) - F / 2;
            for (int i = 0; i < F; ++i) z[(size_t)i] = win[(size_t)i] / lv * std::complex<double>(a + i >= 0 && a + i < (long)x.size() ? x[(size_t)(a + i)] : 0.f, c + i >= 0 && c + i < (long)x.size() ? x[(size_t)(c + i)] : 0.f);
            sp::KeyDetector::transform(z);
            for (int k = 0; k < 2 && f + k < n; ++k) { double flux = 0; std::vector<double> now((size_t)B); for (int b = 0; b < B; ++b) { double e = 0; for (int i = edge[(size_t)b]; i < edge[(size_t)b + 1]; ++i) { const auto p = z[(size_t)i], q = std::conj(z[(size_t)(F - i)]); e += std::norm(k == 0 ? (p + q) * 0.5 : (p - q) * 0.5); } now[(size_t)b] = log(1 + 0.4 * sqrt(e)); flux += std::max(0.0, now[(size_t)b] - h[0][(size_t)b]) * (b < 6 ? 1.5 : 1); } h.erase(h.begin()); h.push_back(now); env[(size_t)(f + k)] = flux; }
        }
        std::vector<double> pre((size_t)n + 1, 0.0); for (long i = 0; i < n; ++i) pre[(size_t)i + 1] = pre[(size_t)i] + env[(size_t)i]; std::vector<double> d((size_t)n); double s = 0; const long W = (long)(0.4 * kRate);
        for (long i = 0; i < n; ++i) { const long a = std::max(0L, i - W), b = std::min(n, i + W + 1); d[(size_t)i] = std::max(0.0, env[(size_t)i] - (pre[(size_t)b] - pre[(size_t)a]) / (b - a)); s += d[(size_t)i] * d[(size_t)i]; } s = sqrt(s / n) + 1e-9;
        env.assign((size_t)n, 0.0); static const double g[5] = {.1, .22, .36, .22, .1}; for (long i = 0; i < n; ++i) for (int k = -2; k <= 2; ++k) if (i + k >= 0 && i + k < n) env[(size_t)i] += g[k + 2] * std::min(6.0, d[(size_t)(i + k)] / s); return true;
    }
    // Paso 2: elige el tempo general. hint = BPM aproximado que ya se conoce (0 = ninguno)
    double guess(double hint = 0) const {
        const auto ac = acf(0, (long)env.size()); double best = 0, bs = -1;
        for (double b = hint > 0 ? hint * .94 : 56; b <= (hint > 0 ? hint * 1.06 : 172); b *= 1.002) { const double q = kRate * 60 / b, pr = hint > 0 ? 0 : log2(b / 86) / 0.55; const double s = (at(ac, q) + .8 * at(ac, 2 * q) + .5 * at(ac, 3 * q) + .9 * at(ac, 4 * q) + .3 * at(ac, q / 2) + .5 * at(ac, 8 * q)) * exp(-.5 * pr * pr); if (s > bs) { bs = s; best = b; } } return best;
    }
    // Paso 3: sigue cada pulso, permitiendo que el tempo respire
    Track follow(double bpm) const {
        Track t; const long n = (long)env.size(); if (n < 300 || bpm < 25) return t; const long step = (long)(2 * kRate), half = (long)(7 * kRate); std::vector<double> loc; // tempo local cada 2 s
        for (long c = 0; c < n; c += step) { const auto ac = acf(std::max(0L, c - half), std::min(n, c + half)); double b0 = bpm, bs = -1; for (double b = bpm * .90; b <= bpm * 1.10; b *= 1.003) { const double q = kRate * 60 / b, s = (at(ac, q) + at(ac, 2 * q) + .8 * at(ac, 4 * q)) * exp(-.5 * pow(log2(b / bpm) / .09, 2)); if (s > bs) { bs = s; b0 = b; } } loc.push_back(b0); }
        std::vector<double> sm(loc); for (size_t i = 0; i < loc.size(); ++i) { std::vector<double> q; for (long k = -2; k <= 2; ++k) if ((long)i + k >= 0 && i + (size_t)k < loc.size()) q.push_back(loc[(size_t)((long)i + k)]); std::nth_element(q.begin(), q.begin() + (long)q.size() / 2, q.end()); sm[i] = q[q.size() / 2]; }
        auto period = [&](long i) { const double p = (double)i / step; const size_t a = std::min(sm.size() - 1, (size_t)p), b = std::min(sm.size() - 1, a + 1); return kRate * 60 / (sm[a] + (p - (double)a) * (sm[b] - sm[a])); };
        std::vector<double> sc((size_t)n); std::vector<long> from((size_t)n, -1);
        for (long i = 0; i < n; ++i) { const double P = period(i); double b = 0; long w = -1; const long a = std::max(0L, i - (long)(1.5 * P)), z = i - (long)(.6 * P); for (long j = a; j <= z; ++j) { const double r = log((i - j) / P), s = sc[(size_t)j] - 260 * r * r; if (w < 0 || s > b) { b = s; w = j; } } sc[(size_t)i] = env[(size_t)i] + (w >= 0 ? std::max(0.0, b) : 0); from[(size_t)i] = w >= 0 && b > 0 ? w : -1; }
        long e = n - 1; const long tail = std::max(0L, n - (long)(1.2 * period(n - 1))); for (long i = tail; i < n; ++i) if (sc[(size_t)i] > sc[(size_t)e]) e = i; std::vector<double> b; std::vector<double> str; for (long i = e; i >= 0; i = from[(size_t)i]) { b.push_back((double)i); if (from[(size_t)i] < 0) break; } std::reverse(b.begin(), b.end());
        for (auto& p : b) { // afina cada pulso contra el ataque mas cercano
            const long c = (long)p; long m = c; double mv = -1; const long R = (long)(.045 * kRate); for (long k = std::max(1L, c - R); k <= std::min(n - 2, c + R); ++k) { const double v = env[(size_t)k] * exp(-.5 * pow((k - c) / (.6 * R), 2)); if (v > mv) { mv = v; m = k; } } str.push_back(env[(size_t)m]);
            if (env[(size_t)m] > .5) { const double l = env[(size_t)m - 1], o = env[(size_t)m], r = env[(size_t)m + 1], den = l - 2 * o + r; p = m + (fabs(den) > 1e-9 ? std::clamp(.5 * (l - r) / den, -.5, .5) : 0); } else p = -1; }
        fill(b); double mean = std::accumulate(env.begin(), env.end(), 0.0) / n, on = 0; for (double v : str) on += v; on /= std::max<size_t>(1, str.size());
        for (double p : b) t.beats.push_back(p / kRate); while (!str.empty() && str.back() < .3 && t.beats.size() > 8) { str.pop_back(); t.beats.pop_back(); } finish(t); t.conf = (float)std::clamp((on / (mean + 1e-9) - 1.6) / 2.6, 0.0, 1.0); return t;
    }
    static void finish(Track& t) { // promedio, limites y si es parejo
        const auto& b = t.beats; const size_t n = b.size(); t.curve.assign(n, 0.f); if (n < 4) return; t.all = fit(b, 0, n - 1); const size_t H = std::min<size_t>(6, (n - 1) / 2); t.lo = 1e9; t.hi = 0;
        for (size_t i = 0; i < n; ++i) { size_t a = i > H ? i - H : 0, z = std::min(n - 1, a + 2 * H); a = z > 2 * H ? z - 2 * H : 0; const double v = fit(b, a, z).bpm; t.curve[i] = (float)v; t.lo = std::min(t.lo, v); t.hi = std::max(t.hi, v); }
        double worst = 0; for (size_t i = 0; i < n; ++i) { std::vector<double> q; for (long k = -4; k <= 4; ++k) { const long j = (long)i + k; if (j >= 0 && j < (long)n) q.push_back(b[(size_t)j] - (t.all.start + j * 60 / t.all.bpm)); } std::nth_element(q.begin(), q.begin() + (long)q.size() / 2, q.end()); worst = std::max(worst, fabs(q[q.size() / 2])); }
        t.steady = worst < .022; if (!t.steady) t.all.bpm = 60 * (n - 1) / (b[n - 1] - b[0]);
    }
private:
    static constexpr double kRate = 200; double hop = 220.5; std::vector<double> env;
    static void fill(std::vector<double>& b) { // los pulsos sin ataque claro se reparten entre sus vecinos
        const long n = (long)b.size(); long a = -1; for (long i = 0; i < n; ++i) if (b[(size_t)i] >= 0) { if (a >= 0) for (long k = a + 1; k < i; ++k) b[(size_t)k] = b[(size_t)a] + (b[(size_t)i] - b[(size_t)a]) * (k - a) / (i - a); a = i; }
        long f = 0; while (f < n && b[(size_t)f] < 0) ++f; if (f >= n) { b.clear(); return; } if (a >= f + 1) { const double p = (b[(size_t)a] - b[(size_t)f]) / (a - f); for (long i = f - 1; i >= 0; --i) b[(size_t)i] = b[(size_t)i + 1] - p; for (long i = a + 1; i < n; ++i) b[(size_t)i] = b[(size_t)i - 1] + p; while (!b.empty() && b[0] < 0) b.erase(b.begin()); }
    }
    std::vector<double> acf(long a, long b) const { const long n = b - a, L = std::min(n - 1, (long)(kRate * 60 / 56 * 8)); std::vector<double> r((size_t)std::max(1L, L + 2), 0.0); double z = 1e-9; for (long i = a; i < b; ++i) z += env[(size_t)i] * env[(size_t)i]; for (long l = 10; l <= L; ++l) { double s = 0; const double* p = env.data() + a; for (long i = 0; i + l < n; ++i) s += p[i] * p[i + l]; r[(size_t)l] = s / z * n / (n - l * .7); } return r; }
    static double at(const std::vector<double>& r, double l) { double m = 0; const double w = 1 + l * .006; for (double j = -w; j <= w; j += .5) { const double p = l + j; const long i = (long)p; if (i >= 1 && i + 1 < (long)r.size()) m = std::max(m, r[(size_t)i] + (p - i) * (r[(size_t)i + 1] - r[(size_t)i])); } return m; }
};
} // namespace beat
