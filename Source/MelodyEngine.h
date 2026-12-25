// Toca el loop con samples de instrumentos y los trata como un vinilo viejo:
// se tocan mas agudos y se frenan, igual que se hace al bajarle el pitch a un sample.
#pragma once
#include "MelodyGen.h"
#include "SPEngine.h"
#include <array>
#include <atomic>

namespace mel {
constexpr int kInstr = 13, kBankNotes = 18, kBankLow = 28, kBankStep = 4; constexpr double kBankRate = 32000, kSlot = 6.0;
inline bool sustains(int i) { return (i >= 4 && i <= 7) || i == 9 || i >= 11; } // cuerdas, tremolo, organo, coro, flauta, violin y chelo
struct Bank { std::array<std::vector<float>, kInstr> d; std::atomic<bool> ready{false}; };

struct Sound {
    int chordInstr = 0, melodyInstr = 1; bool chords = true, melody = true, bass = true;
    int slow = 5; float vinyl = 0.2f, space = 0.25f, body = 0.5f, dark = 7000, mugre = 0, melodyVol = 0.85f, chordVol = 0.4f, volumeDb = 0; bool sp = true, tension = false, grimy = false;
};

class Engine {
public:
    explicit Engine(const Bank& b) : bank(b) {}
    void prepare(double rate) {
        fs = rate; for (auto& v : voices) v = Voice(); updateFx(); fx.prepare(fs, 2);
        for (auto& w : wow) w.assign((size_t)(0.05 * fs) + 8, 0.f);
        static const double T[4] = {0.0297, 0.0371, 0.0411, 0.0437};
        for (int i = 0; i < 4; ++i) { line[i].assign((size_t)(T[i] * 1.7 * fs), 0.f); lp[i] = 0; ix[i] = 0; }
        wi = 0; ph1 = ph2 = 0; bodyLp[0] = bodyLp[1] = hp[0] = hp[1] = air[0] = air[1] = 0; pop = 0; rng = Rng(7); lastPpq = -1; hiss = 0; act = 0;
    }
    int latency() const { return fx.latency() + (int)(kWow * fs); }
    void set(const Sound& s) { p = s; updateFx(); }
    void noteOn(int pitch, int vel, int layer, double len, int offset, float cents = 0, bool held = false) { // len en segundos; < 0: hasta noteOff
        Voice* v = &voices[0]; for (auto& x : voices) { if (!x.on) { v = &x; break; } if (x.age > v->age) v = &x; }
        const int ins = layer == 1 ? p.melodyInstr : layer == 2 ? 10 : p.chordInstr;
        const int src = pitch + p.slow; // elige la muestra mas aguda y la frena
        const int k = std::clamp((int)lround((src - kBankLow) / (double)kBankStep), 0, kBankNotes - 1);
        *v = Voice(); v->on = true; v->pitch = pitch; v->key = len < 0; v->wait = offset; v->src = &bank.d[(size_t)ins]; v->base = (size_t)k * (size_t)(kSlot * kBankRate);
        v->inc = kBankRate / fs * exp2((pitch - (kBankLow + k * kBankStep)) / 12.0) * exp2((rng.u() - 0.5) * 0.10 / 12);
        v->gain = pow(vel / 100.0, 1.4) * (layer == 1 ? p.melodyVol * 1.05 : layer == 2 ? 0.95 : p.chordVol);
        const double pan = layer == 1 ? 0.18 : layer == 0 ? -0.12 : 0; v->l = 1 - pan; v->r = 1 + pan;
        v->left = len < 0 ? 1e12 : len * fs; v->rel = 1 / (0.12 * fs); v->cut = 1 - exp(-2 * sp::kPi * (3500 + 130.0 * vel) / fs);
        if (p.tension && layer == 0) { // solo en la seccion Tension: notas que no se apagan y crecen de a poco
            v->gain *= 1.7; v->inc *= exp2(cents / 1200.0);
            if (sustains(ins) && (held || v->key)) { v->loop = true; v->att = 1 / ((held ? 0.5 : 0.05) * fs); v->rel = 1 / ((held ? 0.7 : 0.25) * fs); if (held) { v->sw = 0.6; v->swInc = 0.4 / std::max(1.0, 0.8 * len * fs); } }
        }
    }
    void noteOff(int pitch) { for (auto& v : voices) if (v.on && v.key && v.pitch == pitch) v.left = 0; }
    void release() { for (auto& v : voices) v.left = 0; lastPpq = -1; }

    // Dispara las notas del patron que caen en este bloque (ppq en negras)
    void sequence(const Pattern& pt, double ppq, double bpm, int n) {
        if (pt.notes.empty() || bpm < 20) return;
        const bool jump = lastPpq < 0 || fabs(ppq - lastPpq) > 0.02; const double per = bpm / 60 / fs, L = pt.beats; if (lastPpq >= 0 && fabs(ppq - lastPpq) > 0.02) for (auto& v : voices) if (!v.key) v.left = 0;
        const double end = ppq + n * per; lastPpq = end;
        for (auto& e : pt.notes) {
            if (!(e.layer == 0 ? p.chords : e.layer == 1 ? p.melody : p.bass)) continue;
            if (e.held && jump) { // si se entra por la mitad del loop, la nota larga tiene que estar sonando
                const double in = ppq - L * std::floor(ppq / L) - e.start; if (in > 0.01 && in < e.len - 0.1) noteOn(e.pitch, e.vel, e.layer, (e.len - in) / per / fs, 0, e.cents, true);
            }
            for (double t = e.start + std::ceil((ppq - e.start) / L - 1e-9) * L; t < end - 1e-9; t += L) noteOn(e.pitch, e.vel, e.layer, e.len / per / fs, std::clamp((int)((t - ppq) / per), 0, n - 1), e.cents, e.held);
        }
    }
    void render(float* L, float* R, int n) {
        const double wowAmt = p.vinyl * 0.00055 * fs, hum = exp(-1 / (0.4 * fs)); double sum = 0;
        for (int i = 0; i < n; ++i) {
            double l = 0, r = 0;
            for (auto& v : voices) if (v.on) {
                if (v.wait > 0) { --v.wait; continue; }
                const double e = kSlot * kBankRate - 4; if (v.pos >= e || v.src->empty()) { v.on = false; continue; }
                const size_t a = v.base + (size_t)v.pos; const double f = v.pos - floor(v.pos); const float* d = v.src->data() + a;
                const double x0 = v.pos >= 1 ? d[-1] : 0, x1 = d[0], x2 = d[1], x3 = d[2];
                double x = x1 + 0.5 * f * (x2 - x0 + f * (2 * x0 - 5 * x1 + 4 * x2 - x3 + f * (3 * (x1 - x2) + x3 - x0)));
                if (v.loop) { // sostiene: funde el final de la muestra con su propia parte estable
                    const double z = (v.pos - (kLoopB - kLoopX)) / kLoopX;
                    if (z > 0) { const size_t a2 = a - (size_t)(kLoopB - kLoopA); const float* e2 = v.src->data() + a2; const double y = e2[0] + f * (e2[1] - e2[0]), c = std::min(1.0, z) * sp::kPi / 2; x = x * cos(c) + y * sin(c); }
                    if (v.pos + v.inc >= kLoopB) v.pos -= kLoopB - kLoopA;
                }
                if (v.att > 0) { v.in = std::min(1.0, v.in + v.att); v.sw = std::min(1.0, v.sw + v.swInc); x *= v.in * v.in * v.sw; }
                v.pos += v.inc; v.lp += v.cut * (x - v.lp); x = v.lp * v.gain * v.env;
                if (--v.left <= 0) { v.env -= v.rel; if (v.env <= 0) v.on = false; }
                ++v.age; l += x * v.l; r += x * v.r;
            }
            // Cuerpo: refuerza graves-medios y satura parejo
            double* ch[2] = {&l, &r}; const double k = 1 - exp(-2 * sp::kPi * 260 / fs), kh = 1 - exp(-2 * sp::kPi * 38 / fs);
            for (int c = 0; c < 2; ++c) { double& x = *ch[c]; hp[c] += kh * (x - hp[c]); x -= hp[c]; bodyLp[c] += k * (x - bodyLp[c]); x += p.body * 0.9 * bodyLp[c]; const double g = (1 + 1.6 * p.body) * (p.sp ? 1 : 0.45), z = p.sp ? 0.12 : 0.04; x = (tanh(g * x + z) - tanh(z)) / g * 1.05; }
            // Presencia: el raspado que tienen los vinilos entre 2 y 8 kHz
            for (int c = 0; c < 2; ++c) { double& x = *ch[c]; air[c] += (1 - exp(-2 * sp::kPi * 2200 / fs)) * (x - air[c]); x += 1.4 * (x - air[c]); }
            // Sala oscura
            const double in = 0.5 * (l + r); double o[4], s = 0; for (int q = 0; q < 4; ++q) { o[q] = line[q][ix[q]]; lp[q] += 0.28 * (44100 / fs) * (o[q] - lp[q]); s += lp[q]; }
            for (int q = 0; q < 4; ++q) { line[q][ix[q]] = (float)(in * 0.5 + (lp[q] - 0.5 * s) * 0.83); if (++ix[q] >= line[q].size()) ix[q] = 0; }
            l += p.space * 0.9 * (o[0] + o[2]); r += p.space * 0.9 * (o[1] + o[3]);
            // Vinilo: el tono flota, con polvo y siseo solo mientras suena algo
            ph1 += 2 * sp::kPi * 0.556 / fs; ph2 += 2 * sp::kPi * 5.3 / fs; if (ph1 > 6.283185307) ph1 -= 6.283185307; if (ph2 > 6.283185307) ph2 -= 6.283185307;
            act = std::max(std::min(1.0, fabs(in) * 12), act * hum);
            if (rng.u() < p.vinyl * 5.0 / fs) pop = (rng.u() - 0.5) * 0.22 * rng.u();
            pop *= exp(-1 / (0.00025 * fs)); hiss += 0.25 * ((rng.u() - 0.5) - hiss); const double dust = act * p.vinyl * (pop + hiss * 0.010);
            const double dly = kWow * fs + wowAmt * 8 * sin(ph1) + wowAmt * 0.5 * sin(ph2); const int W = (int)wow[0].size();
            wow[0][(size_t)wi] = (float)(l + dust); wow[1][(size_t)wi] = (float)(r + dust);
            double rp = wi - dly; if (rp < 0) rp += W; const int a = (int)rp, b = (a + 1) % W; const double f = rp - a;
            L[i] = (float)(wow[0][(size_t)a] * (1 - f) + wow[0][(size_t)b] * f); R[i] = (float)(wow[1][(size_t)a] * (1 - f) + wow[1][(size_t)b] * f);
            if (++wi >= W) wi = 0;
            sum += fabs(L[i]);
        }
        float* io[2] = {L, R}; fx.process(io, 2, n);
        if (p.grimy) for (int i = 0; i < n; ++i) { // polvo de vinilo por encima del filtro; sigue a la musica y calla con ella
            gAct = std::max(std::min(1.0, 0.5 * (fabs(L[i]) + fabs(R[i])) * 5), gAct * exp(-1 / (0.5 * fs)));
            if (dustRng.u() < 14.0 * p.vinyl / fs) gPop = (dustRng.u() - 0.5) * (0.15 + 0.85 * dustRng.u() * dustRng.u());
            gPop *= exp(-1 / (0.00018 * fs)); const double w = dustRng.u() - 0.5; gLp += 0.55 * (w - gLp); gHp += 0.16 * (gLp - gHp);
            const double d = gAct * p.vinyl * (0.095 * (gLp - gHp) + 0.55 * gPop) * pow(10, p.volumeDb / 20); L[i] += (float)d; R[i] += (float)d;
        }
        for (int i = 0; i < n; ++i) for (float* x : io) { const double a = fabs(x[i]); if (a > 0.8) x[i] = (float)std::copysign(0.8 + 0.19 * tanh((a - 0.8) / 0.19), x[i]); }
    }
private:
    static constexpr double kWow = 0.012, kLoopA = 1.8 * kBankRate, kLoopB = 5.5 * kBankRate, kLoopX = 1.2 * kBankRate;
    struct Voice { bool on = false, key = false, loop = false; double att = 0, in = 0, sw = 1, swInc = 0; int pitch = 0, wait = 0; const std::vector<float>* src = nullptr; size_t base = 0; double pos = 0, inc = 1, gain = 0, env = 1, rel = 0, left = 0, lp = 0, cut = 1, l = 1, r = 1; long age = 0; };
    void updateFx() {
        sp::Params f; f.spOn = p.sp; f.gradual = true; f.mugre = (int)lround(p.mugre); f.channel = 2; f.filterOn = true; f.filterPre = true; f.cutoff = p.dark; f.reso = 0.08f; f.move = 0; f.drive = p.sp ? 0.35f : 0.08f;
        f.airOn = false; f.analog = p.sp ? 1.f : 0.25f; f.inputDb = p.sp ? 3.f : 0.f; // sin SP: limpio de verdad
        f.outputDb = p.volumeDb - (p.sp ? 1.f : 2.5f); fx.set(f);
    }
    const Bank& bank; Sound p; sp::Engine fx; std::array<Voice, 48> voices; double fs = 44100, lastPpq = -1;
    std::vector<float> wow[2], line[4]; size_t ix[4] = {}; double lp[4] = {}; int wi = 0; double ph1 = 0, ph2 = 0, bodyLp[2] = {}, hp[2] = {}, air[2] = {}, pop = 0, hiss = 0, act = 0, gAct = 0, gPop = 0, gLp = 0, gHp = 0; Rng rng{7}, dustRng{91};
};
} // namespace mel
