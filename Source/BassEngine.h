// Plugin de bajo: usa el mismo motor SP y le suma sub limpio, pegada,
// armonicos para parlantes chicos y sidechain por bandas.
#pragma once
#include "SPEngine.h"
#include <atomic>
#include <string>

namespace sp {
struct BassParams {
    Params base;
    bool subOn = true, kickOn = true;
    float subHz = 90, punch = 0.4f, phone = 0.4f, duck = 0.6f, duckMs = 120, outputDb = 0;
};

struct Svf { // filtro estable aunque se mueva muestra a muestra
    double a = 0, b = 0, g = 0, k = 1, n = 1, band = 0, low = 0, high = 0;
    void set(double hz, double q, double fs) { g = tan(kPi * std::min(hz, fs * 0.45) / fs); k = 1 / q; n = 1 / (1 + g * (g + k)); }
    void run(double x) {
        band = (a + g * (x - b)) * n; low = b + g * band; high = x - k * band - low;
        a = 2 * band - a; b = 2 * low - b;
    }
};

class BassEngine {
public:
    static constexpr int kBands = 7;
    static constexpr double kHz[kBands] = {42, 65, 100, 160, 280, 600, 2000};

    void set(const BassParams& np) { p = np; Params b = p.base; b.outputDb = 0; b.mono = false; sp.set(b); }
    void prepare(double rate, int channels) {
        fs = rate; nCh = std::min(channels, 2); sp.prepare(fs, nCh); lat = sp.latency();
        for (auto& c : ch) c = Chan();
        subD.init(4096); kickD.init(4096);
        for (auto& e : kickEnv) e = 0;
        for (auto& r : red) r = 0;
        for (int b = 0; b < kBands; ++b) { det[b] = Svf(); det[b].set(kHz[b], 1.4, fs); for (auto& c : ch) { c.bell[b] = Svf(); c.bell[b].set(kHz[b], 1.1, fs); } }
        for (auto& c : ch) {
            for (auto& f : c.x) f.set(p.subHz, 0.7071, fs);
            c.hLow.set(170, 0.7071, fs); c.hHp.set(150, 0.7071, fs); c.hLp.set(1500, 0.7071, fs);
            c.pHp1.set(380, 0.7071, fs); c.pHp2.set(300, 0.9, fs); c.pLp.set(9000, 0.7071, fs);
        }
        subNow = p.subHz; fast = slow = comp = 0; gain = 1; for (auto& r : redS) r = 0; hEnv = 0; first = true;
    }
    int latency() const { return lat; }
    std::atomic<bool> phoneMonitor { false };
    float reduction(int b) const { return red[b]; } // solo para dibujar

    // kick: senal mono del sidechain, o nullptr
    void process(float* const* io, int channels, const float* kick, int n) {
        for (int i = 0; i < n; i += kBlock) {
            float* q[2] = {io[0] + i, channels > 1 ? io[1] + i : nullptr};
            block(q, std::min(channels, nCh), kick ? kick + i : nullptr, std::min(kBlock, n - i));
        }
    }

private:
    static constexpr int kBlock = 128;
    struct Chan { Svf x[4], bell[kBands], hLow, hHp, hLp, pHp1, pHp2, pLp; };

    void block(float* const* io, int channels, const float* kick, int n) {
        if (fabs(p.subHz - subNow) > 0.5) { subNow = p.subHz; for (auto& c : ch) for (auto& f : c.x) f.set(subNow, 0.7071, fs); }
        const double sm = 1 - exp(-1 / (0.015 * fs));
        const double gi = pow(10, p.base.inputDb / 20), go = pow(10, p.outputDb / 20);
        double sub[kBlock];
        // 1) el sub se separa (Linkwitz-Riley de 4to orden), en mono, y no pasa por la SP
        for (int i = 0; i < n; ++i) {
            subMix += sm * ((p.subOn ? 1.0 : 0.0) - subMix);
            if (first) { subMix = p.subOn; gSub = 1; gOut = go; aPunch = p.punch; aPhone = p.phone; first = false; }
            double s = 0;
            for (int c = 0; c < channels; ++c) {
                auto& f = ch[c].x; const double v = io[c][i];
                f[0].run(v); f[1].run(f[0].low);
                f[2].run(v); f[3].run(f[2].high);
                s += f[1].low;
                io[c][i] = (float)(f[3].high + (1 - subMix) * f[1].low);
            }
            sub[i] = subMix * s / channels;
        }
        sp.process(io, channels, n);
        // Entrada empuja la SP; el sub la sigue con la misma compensacion de volumen
        const double subGain = gi / std::max(1.0, pow(gi, 0.7));

        const double relF = exp(-1 / (0.070 * fs)), atS = 1 - exp(-1 / (0.035 * fs)), reS = 1 - exp(-1 / (0.160 * fs));
        const double atC = 1 - exp(-1 / (0.004 * fs)), reC = 1 - exp(-1 / (0.140 * fs)), gs = 1 - exp(-1 / (0.0025 * fs));
        const double kA = 1 - exp(-1 / (0.0010 * fs)), kR = exp(-1 / (0.001 * std::max(20.f, p.duckMs) * fs));
        const double hR = exp(-1 / (0.050 * fs));
        const bool mon = phoneMonitor.load(std::memory_order_relaxed);

        for (int i = 0; i < n; ++i) {
            aPunch += sm * (p.punch - aPunch); aPhone += sm * (p.phone - aPhone); gOut += sm * (go - gOut); gSub += sm * (subGain - gSub);
            subD.push(sub[i] * gSub);
            const double low = subD.data()[lat];
            double v[2] = {}, pk = 0;
            for (int c = 0; c < channels; ++c) { v[c] = io[c][i] + low; pk = std::max(pk, fabs(v[c])); }

            // 2) Pegada: realza el ataque y comprime el cuerpo
            fast = std::max(pk, fast * relF);
            slow += (fast > slow ? atS : reS) * (fast - slow);
            comp += (fast > comp ? atC : reC) * (fast - comp);
            const double r = fast > 1e-4 ? fast / (slow + 1e-5) : 1;
            const double att = std::clamp(r / 1.25, 1.0, 1.7);
            const double over = std::max(0.0, 20 * log10(comp + 1e-9) + 20); // umbral -20 dB
            const double db = aPunch * std::min(5.0, 20 * log10(att) * 0.8 - over * 0.62 + 9); // cuerpo mas denso, ataque con techo
            gain += gs * (pow(10, db / 20) - gain);

            // 3) Kick: mide cada banda del kick, con un pelo de anticipacion
            kickD.push(kick && p.kickOn ? kick[i] : 0.0);
            const double kx = kickD.data()[std::max(0, lat - (int)(0.0015 * fs))];
            double cut[kBands];
            for (int b = 0; b < kBands; ++b) {
                det[b].run(kx);
                const double e = fabs(det[b].band * det[b].k);
                kickEnv[b] = e > kickEnv[b] ? kickEnv[b] + 0.5 * (e - kickEnv[b]) : kickEnv[b] * kR;
                const double want = std::clamp((20 * log10(kickEnv[b] + 1e-9) + 38) * 0.6, 0.0, 12.0) * p.duck;
                redS[b] += (want > redS[b] ? kA : gs) * (want - redS[b]);
                cut[b] = pow(10, -redS[b] / 20);
            }

            double mono = 0;
            for (int c = 0; c < channels; ++c) mono += v[c] * gain / channels;
            // 4) Celular: armonicos 2 a 6 de los graves, con nivel parejo.
            // Polinomios de Chebyshev: grado limitado, sin aliasing.
            auto& h = ch[0];
            h.hLow.run(mono);
            const double lx = h.hLow.low;
            hEnv = std::max(fabs(lx), hEnv * hR);
            double harm = 0;
            if (hEnv > 1e-5) {
                const double x = lx / hEnv, t2 = 2 * x * x - 1, t3 = x * (2 * t2 - 1), t4 = 2 * x * t3 - t2, t5 = 2 * x * t4 - t3, t6 = 2 * x * t5 - t4;
                harm = hEnv * (0.45 * t2 + 0.6 * t3 + 0.45 * t4 + 0.35 * t5 + 0.2 * t6);
            }
            h.hHp.run(harm); h.hLp.run(h.hHp.high);
            harm = 2.6 * h.hLp.low * aPhone;

            for (int c = 0; c < channels; ++c) {
                double y = v[c] * gain + harm;
                for (int b = 0; b < kBands; ++b) { auto& f = ch[c].bell[b]; f.run(y); y += (cut[b] - 1) * f.k * f.band; }
                y *= gOut;
                const double a = fabs(y); // techo suave: no toca nada por debajo de 0,8
                if (a > 0.8) y = std::copysign(0.8 + 0.19 * tanh((a - 0.8) / 0.19), y);
                v[c] = y;
            }
            if (mon) { // solo para escuchar: simula un parlante chico, en mono
                double m = (v[0] + (channels > 1 ? v[1] : v[0])) * 0.5;
                h.pHp1.run(m); h.pHp2.run(h.pHp1.high); h.pLp.run(h.pHp2.high);
                v[0] = v[1] = h.pLp.low * 1.6;
            }
            for (int c = 0; c < channels; ++c) io[c][i] = (float)v[c];
        }
        for (int b = 0; b < kBands; ++b) red[b] = (float)redS[b];
    }

    BassParams p; Engine sp; Chan ch[2]; Ring subD, kickD; Svf det[kBands];
    double fs = 48000, kickEnv[kBands] = {}, redS[kBands] = {}, subMix = 1, gSub = 1, gOut = 1, aPunch = 0, aPhone = 0;
    double fast = 0, slow = 0, comp = 0, gain = 1, hEnv = 0;
    std::atomic<float> red[kBands] {};
    float subNow = 90; int lat = 0, nCh = 2; bool first = true;
};

// Detector de nota (YIN). El audio escribe en un anillo y la ventana analiza.
class NoteDetector {
public:
    void prepare(double fs) { dec = std::max(1, (int)(fs / 5500)); rate = fs / dec; lp1 = lp2 = 0; k = 1 - exp(-2 * kPi * 700 / fs); w = 0; cnt = 0; }
    void push(float x) {
        lp1 += k * (x - lp1); lp2 += k * (lp1 - lp2);
        if (++cnt >= dec) { cnt = 0; int i = w.load(std::memory_order_relaxed); buf[i & (N - 1)].store((float)lp2, std::memory_order_relaxed); w.store(i + 1, std::memory_order_release); }
    }
    struct Result { bool ok = false; double hz = 0, cents = 0; int midi = 0; };
    Result analyse() {
        Result r; const int end = w.load(std::memory_order_acquire); const int W = 560, L = 200;
        if (end < W + L) return r;
        double x[W + L], e = 0;
        for (int i = 0; i < W + L; ++i) { x[i] = buf[(end - W - L + i) & (N - 1)].load(std::memory_order_relaxed); e += x[i] * x[i]; }
        if (e / (W + L) < 1e-6) return r;
        double d[L + 1]; d[0] = 1; double sum = 0;
        for (int t = 1; t <= L; ++t) { double s = 0; for (int i = 0; i < W; ++i) { const double q = x[i] - x[i + t]; s += q * q; } sum += s; d[t] = sum > 0 ? s * t / sum : 1; }
        for (int t = (int)(rate / 420); t < L; ++t) if (d[t] < 0.12) {
            while (t + 1 < L && d[t + 1] < d[t]) ++t;
            const double a = d[t - 1], b = d[t], c = d[t + 1], den = a - 2 * b + c;
            r.hz = rate / (t + (fabs(den) > 1e-12 ? 0.5 * (a - c) / den : 0));
            const double m = 69 + 12 * log2(r.hz / 440); r.midi = (int)lround(m); r.cents = 100 * (m - r.midi); r.ok = true;
            for (auto& h : hist) h *= 0.997;
            hist[((r.midi % 12) + 12) % 12] += 1; heard += 1;
            break;
        }
        return r;
    }
    // Dos tonalidades mas probables segun las notas escuchadas (perfiles de Krumhansl)
    bool keys(int out[2]) const {
        int distinct = 0; double tot = 0; for (double h : hist) tot += h; for (double h : hist) distinct += h > 0.04 * tot;
        if (heard < 40 || distinct < 3) return false;
        static const double M[12] = {6.35,2.23,3.48,2.33,4.38,4.09,2.52,5.19,2.39,3.66,2.29,2.88}, m[12] = {6.33,2.68,3.52,5.38,2.60,3.53,2.54,4.75,3.98,2.69,3.34,3.17};
        double best = -9, second = -9;
        for (int key = 0; key < 24; ++key) {
            const double* pr = key < 12 ? M : m; double mh = tot / 12, mp = 0, a = 0, b = 0, c = 0; for (int i = 0; i < 12; ++i) mp += pr[i] / 12;
            for (int i = 0; i < 12; ++i) { const double u = hist[(i + key) % 12] - mh, v = pr[i] - mp; a += u * v; b += u * u; c += v * v; }
            const double s = a / sqrt(b * c + 1e-12);
            if (s > best) { second = best; out[1] = out[0]; best = s; out[0] = key; } else if (s > second) { second = s; out[1] = key; }
        }
        return true;
    }
    void clear() { for (auto& h : hist) h = 0; heard = 0; }
private:
    static constexpr int N = 4096;
    std::atomic<float> buf[N] {}; std::atomic<int> w {0};
    int dec = 8, cnt = 0; double rate = 5500, lp1 = 0, lp2 = 0, k = 0.1, hist[12] = {}; double heard = 0;
};
} // namespace sp
