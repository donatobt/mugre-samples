// Generador de loops oscuros: acordes, melodia y bajo originales. Con la misma
// semilla y los mismos ajustes sale siempre lo mismo, asi el proyecto lo recuerda.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mel {
struct Note { double start, len; int pitch, vel, layer; }; // en negras; capa 0 acordes, 1 melodia, 2 bajo
struct Settings {
    int root = 2, mood = 0, bars = 8;
    int every = 4; // compases entre acordes; 0 = sin parar (el generador de la 0.2, para no cambiar proyectos viejos)
    float dissonance = 0.5f, motion = 0.4f;
    uint32_t chordSeed = 1, melodySeed = 1;
};
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t x) : s(x * 2654435761u + 0x9E3779B9u) { for (int i = 0; i < 4; ++i) next(); }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; if (!s) s = 1; return s; }
    double u() { return (next() >> 8) / 16777216.0; }
    int i(int n) { return (int)(u() * n) % n; }
    bool p(double c) { return u() < c; }
};
struct Chord { int off; std::vector<int> iv; };
struct Pattern { std::vector<Note> notes; double beats = 16; std::vector<Chord> chords; };

namespace q { // cualidades de acorde
const std::vector<int> m{0,3,7}, m7{0,3,7,10}, mM7{0,3,7,11}, m9{0,3,7,10,14}, add9{0,3,7,14}, M{0,4,7}, M7{0,4,7,11}, lyd{0,4,7,11,18},
    dim{0,3,6,9}, hd{0,3,6,10}, alt{0,4,10,13}, m6{0,3,7,9}, mb6{0,3,7,8}, aug{0,4,8,11};
}
inline const std::vector<std::vector<Chord>>& progressions(int mood) {
    using namespace q;
    static const std::vector<std::vector<Chord>> P[4] = {
        { // Suspenso: cine negro, el semitono que baja, dominantes alterados
          {{0,add9},{0,add9},{8,M7},{7,alt}}, {{0,m},{0,mM7},{0,m7},{0,m6}}, {{0,mb6},{0,m},{5,m6},{7,alt}},
          {{0,m9},{2,hd},{7,alt},{0,mM7}}, {{0,mM7},{8,lyd}}, {{0,add9},{6,hd},{5,m6},{7,alt}} },
        { // Siniestro: segundo grado bemol y tritono
          {{0,m},{1,M7}}, {{0,mM7},{1,M},{0,m},{11,dim}}, {{0,mb6},{6,dim}}, {{0,m},{1,lyd},{0,mb6},{8,m}},
          {{0,m},{0,mb6},{6,hd},{1,M7}}, {{0,add9},{3,dim},{1,M7},{0,mM7}} },
        { // Melancolico: jazz triste de vinilo
          {{0,m9},{5,m7},{8,M7},{7,m7}}, {{0,add9},{8,M7},{3,M7},{7,alt}}, {{5,m9},{0,m9},{5,m7},{7,alt}},
          {{0,m7},{10,M},{8,M7},{7,alt}}, {{0,m9},{8,lyd}}, {{8,M7},{7,m7},{5,m9},{0,m9}} },
        { // Pesadilla: menores sin parentesco, disminuidos y aumentados
          {{0,m},{8,m},{0,m},{6,m}}, {{0,mM7},{3,mM7},{0,mM7},{11,dim}}, {{0,m},{11,m},{0,mb6},{1,m}},
          {{0,dim},{11,dim},{10,dim},{1,aug}}, {{0,aug},{6,m}}, {{0,mb6},{4,m},{1,dim},{0,mM7}} } };
    return P[mood & 3];
}
inline const std::vector<int>& scale(int mood) {
    static const std::vector<int> S[4] = {{0,2,3,5,7,8,11}, {0,1,3,5,7,8,11}, {0,2,3,5,7,8,10}, {0,2,3,5,6,8,9,11}};
    return S[mood & 3];
}

class Generator {
public:
    static Pattern make(const Settings& s) {
        Pattern p; p.beats = s.bars * 4;
        if (s.every == 0) { chords(p, s); melody(p, s); bass(p, s); }
        else { marks(p, s); phrase(p, s); lowNotes(p, s); }
        for (auto& n : p.notes) n.len = std::max(0.1, std::min(n.len, p.beats - n.start));
        std::sort(p.notes.begin(), p.notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
        return p;
    }
private:
    static double chordLen(const Pattern& p) { return p.beats / (double)p.chords.size(); }

    // --- Pocos acordes que marcan: un golpe, tres notas y la raiz grave, y se dejan morir
    static void marks(Pattern& p, const Settings& s) {
        Rng r(s.chordSeed); const auto& all = progressions(s.mood); const auto& src = all[(size_t)r.i((int)all.size())];
        const int count = std::max(1, s.bars / s.every); p.chords.clear();
        for (int c = 0; c < count; ++c) { // siempre arranca en la tonica; los demas salen de la progresion
            if (c == 0) { Chord h = src[0]; for (auto& x : src) if (x.off == 0) { h = x; break; } h.off = 0; p.chords.push_back(h); }
            else if (count <= 2) { std::vector<Chord> o; for (auto& x : src) if (x.off != 0) o.push_back(x); p.chords.push_back(o.empty() ? src.back() : o[(size_t)r.i((int)o.size())]); }
            else p.chords.push_back(src[(size_t)c % src.size()]);
        }
        const double L = chordLen(p); const int T[4] = {1, 11, 6, 8}, pick = T[r.i(4)]; const bool tense = r.p(0.15 + 0.8 * s.dissonance), roll = r.p(0.35), echo = r.p(0.15 + 0.6 * s.motion);
        std::vector<int> prev;
        for (int c = 0; c < count; ++c) {
            const auto& ch = p.chords[(size_t)c]; const int b = s.root + ch.off; std::vector<int> pc{(b + ch.iv[1]) % 12, (b + (ch.iv.size() > 3 ? ch.iv[3] : ch.iv[2])) % 12};
            const int t = (b + pick) % 12; if (tense && t != pc[0] && t != pc[1]) pc.push_back(t); else { const int f = (b + ch.iv[2]) % 12; if (f != pc[1]) pc.push_back(f); }
            const auto v = voice(pc, prev, s.dissonance); prev = v; const double t0 = c * L, len = std::min(L * 0.98, 7.0); const int low = 36 + (b % 12 + 12) % 12, vel = 80 + r.i(10);
            p.notes.push_back({t0, len, low, vel, 0}); double k = roll ? 0.09 : 0.012;
            for (int n : v) { p.notes.push_back({t0 + k, len - k, n, vel - 6 + r.i(8), 0}); k += roll ? 0.09 : 0.015; }
            if (echo && L >= 8) { p.notes.push_back({t0 + L - 1.5, 1.4, v[0], 50, 0}); p.notes.push_back({t0 + L - 1.49, 1.4, v.back(), 46, 0}); } // sombra antes del proximo
        }
    }
    // --- La melodia lleva el loop: frase de dos compases, pocas notas, siempre igual salvo el cierre
    static void phrase(Pattern& p, const Settings& s) {
        Rng r(s.melodySeed ^ 0x2f6e2b1u); const auto& sc = scale(s.mood); const int N = (int)sc.size(), dens = s.motion < 0.3f ? 0 : s.motion < 0.65f ? 1 : 2;
        static const std::vector<std::vector<double>> A[3] = {{{0,2.5},{0,1.5},{1,3},{0,3}}, {{0,1,2.5},{0,1.5,3},{0,0.5,2.5},{0,1.5,2,3},{0.5,1.5,2.5}}, {{0,0.5,1.5,2.5,3},{0,1,1.5,2.5,3.5},{0,0.75,1.5,2.5,3},{0,0.5,1,2,3}}};
        static const std::vector<std::vector<double>> B[3] = {{{0},{1.5},{0.5}}, {{0,1.5},{0,2.5},{0.5,1.5},{1}}, {{0,1,2.5},{0,0.5,1.5},{0,1.5,3}}};
        auto rh = A[dens][(size_t)r.i((int)A[dens].size())]; for (double x : B[dens][(size_t)r.i((int)B[dens].size())]) rh.push_back(4 + x);
        const int base = 57 + ((s.root + 3) % 12); // tonica entre 57 y 68: registro con cuerpo
        auto pitch = [&](int d) { const int o = (int)floor((double)d / N); return base + sc[(size_t)(d - o * N)] + 12 * o; };
        const int home = r.p(0.5) ? 4 : r.p(0.5) ? 2 : 7; // nota a la que vuelve: quinta, tercera u octava
        int d = home; std::vector<int> pit; 
        for (size_t i = 0; i < rh.size(); ++i) {
            if (i) { if (d != home && r.p(0.38)) d = home; else d += (r.p(0.6) ? -1 : 1) * (r.p(0.72) ? 1 : 2 + r.i(2)); }
            d = std::clamp(d, 0, N + 3); pit.push_back(pitch(d));
        }
        pit.back() = pitch(r.p(0.55) ? 0 : r.p(0.5) ? 2 : N); // descansa
        // Una sola nota "mala", siempre en el mismo lugar: ahi vive el suspenso
        const int bad = 1 + r.i((int)rh.size() - 1); const bool hasBad = r.p(0.2 + 0.8 * s.dissonance); const int kind = r.i(3);
        const bool dyad = r.p(s.dissonance * 0.7); const int dy = r.i((int)rh.size()), gap = r.p(0.5) ? 6 : 11;
        if (hasBad) pit[(size_t)bad] = kind == 0 ? base + 6 : kind == 1 ? base + 1 + (home >= 7 ? 12 : 0) : base + 11;
        const int reps = std::max(1, s.bars / 2), change = r.i(3);
        for (int k = 0; k < reps; ++k) {
            const bool close = reps > 1 && k % 2 == 1 && (reps == 2 || k == reps - 1);
            for (size_t i = 0; i < rh.size(); ++i) {
                double len = (i + 1 < rh.size() ? rh[i + 1] : 8.0) - rh[i]; int n = pit[i];
                if (close && i + 1 == rh.size()) { if (change == 0) continue; n += change == 1 ? 1 : -1; }
                const double t = k * 8 + rh[i]; len = std::min(len * 0.98, 4.0);
                p.notes.push_back({t + (rh[i] > 0 ? r.u() * 0.03 : 0), len, n, (i == 0 ? 92 : 80) + r.i(10) - 5, 1});
                if (dyad && (int)i == dy) p.notes.push_back({t + 0.015, len, n - gap, 62 + r.i(8), 1});
            }
        }
    }
    static void lowNotes(Pattern& p, const Settings& s) { // una nota por acorde y, a veces, un empujon
        Rng r(s.chordSeed ^ 0xabcdu); const double L = chordLen(p); const bool push = r.p(0.3 + 0.4 * s.motion);
        for (size_t c = 0; c < p.chords.size(); ++c) { const int n = 28 + ((s.root + p.chords[c].off - 4) % 12 + 12) % 12;
            for (double b = 0; b < L - 0.01; b += 8) { const double k = std::min(8.0, L - b); p.notes.push_back({c * L + b, std::min(3.6, k), n, 98, 2}); if (push && k >= 4) p.notes.push_back({c * L + b + k - 1.5, 1.4, n, 84, 2}); } }
    }

    static void chords(Pattern& p, const Settings& s) {
        Rng r(s.chordSeed); const auto& all = progressions(s.mood); p.chords = all[(size_t)r.i((int)all.size())];
        if (s.bars == 2 && p.chords.size() > 2) p.chords = {p.chords[0], p.chords[(size_t)(1 + r.i((int)p.chords.size() - 1))]};
        if (s.bars == 8) { // segunda vuelta igual, salvo el final
            auto two = p.chords; two.insert(two.end(), p.chords.begin(), p.chords.end());
            if (r.p(0.35 + 0.5 * s.dissonance)) two.back() = r.p(0.5) ? Chord{1, q::M7} : Chord{11, q::dim};
            p.chords = two;
        }
        const double L = chordLen(p);
        const int style = s.motion < 0.12f ? 0 : r.i(100) < 100 * s.motion ? 2 + r.i(3) : r.i(2);
        const int clusterPick = r.i(4); std::vector<int> prev;
        for (size_t c = 0; c < p.chords.size(); ++c) {
            auto& ch = p.chords[c]; std::vector<int> pc;
            for (int v : ch.iv) pc.push_back((s.root + ch.off + v) % 12);
            // Tension: una nota a semitono de otra. Siempre la misma idea en todo el loop
            if (r.p(s.dissonance * 0.9)) {
                static const int T[4] = {1, 11, 6, 8}; const int t = (s.root + ch.off + T[(clusterPick + (r.p(0.2) ? 1 : 0)) & 3]) % 12;
                if (std::find(pc.begin(), pc.end(), t) == pc.end()) pc.push_back(t);
            }
            const auto v = voice(pc, prev, s.dissonance); prev = v;
            const int low = 36 + ((s.root + ch.off) % 12 + 12) % 12; // la izquierda del piano: raiz grave
            const double t0 = (double)c * L;
            auto put = [&](double t, double len, int n, int vel) { p.notes.push_back({t0 + std::max(0.0, t + (t > 0 ? (r.u() - 0.35) * 0.035 : 0)), len, n, std::clamp(vel + r.i(13) - 6, 25, 118), 0}); };
            auto stab = [&](double t, double len, int vel) { double k = 0; put(t, len, low, vel - 4); for (int n : v) { put(t + k, len - k, n, vel); k += 0.012 + 0.018 * r.u(); } };
            if (style == 0) stab(0, L * 0.98, 84);
            else if (style == 1) { stab(0, L * 0.6, 88); stab(L * 0.625, L * 0.36, 70); }
            else if (style == 2) { for (double b = 0; b < L - 0.01; b += 4) { stab(b, 1.4, 90); if (L - b > 1.6) stab(b + 1.5, 1.4, 72); if (L - b > 3.1) stab(b + 3, 0.95, 80); } }
            else if (style == 3) { // arpegio roto en corcheas, con la izquierda sosteniendo
                put(0, L * 0.98, low, 86); std::vector<int> o = v; o.push_back(v[v.size() / 2] + 12); const int n = (int)o.size();
                for (int k = 0; k * 0.5 < L - 0.01; ++k) { const int z = k % std::max(1, 2 * n - 2); put(k * 0.5, 1.3, o[(size_t)(z < n ? z : 2 * n - 2 - z)], k % 4 == 0 ? 84 : 66); }
            } else { for (double b = 0; b < L - 0.01; b += 1) { if (((int)b & 3) == 0) put(b, std::min(4.0, L - b), low, 86); for (int n : v) put(b, 0.8, n, ((int)b & 1) ? 62 : 80); } }
        }
    }
    // Reparte las notas entre 50 y 74 con el menor movimiento respecto del acorde anterior
    static std::vector<int> voice(std::vector<int> pc, const std::vector<int>& prev, float diss) {
        if (pc.size() > 5) pc.erase(pc.begin() + 2); // sin quinta: deja lugar a la tension
        std::vector<int> best; double bc = 1e9; const int n = (int)pc.size(); int combos = 1; for (int i = 0; i < n; ++i) combos *= 2;
        for (int m = 0; m < combos; ++m) {
            std::vector<int> v; for (int i = 0; i < n; ++i) v.push_back(50 + ((pc[(size_t)i] - 2) % 12 + 12) % 12 + ((m >> i) & 1) * 12);
            std::sort(v.begin(), v.end()); double cost = 0;
            for (int i = 1; i < n; ++i) { const int g = v[(size_t)i] - v[(size_t)i - 1]; if (g == 1) cost += v[(size_t)i] < 57 ? 14 : 5 * (1 - diss); if (g > 9) cost += (g - 9) * 2; if (g == 2 && v[(size_t)i] < 55) cost += 5; }
            if (prev.empty()) cost += fabs(v[0] - 54) * 0.5 + fabs(v.back() - 67) * 0.4;
            else { for (int x : v) { int d = 99; for (int y : prev) d = std::min(d, abs(x - y)); cost += d; } cost += 0.8 * abs(v.back() - prev.back()); }
            if (cost < bc) { bc = cost; best = v; }
        }
        return best;
    }

    static bool inChord(int n, const Chord& c, int root) { for (int v : c.iv) if (((n - root - c.off - v) % 12 + 12) % 12 == 0) return true; return false; }
    static int snap(int n, const Chord& c, int root) { for (int d = 0; d < 7; ++d) { if (inChord(n - d, c, root)) return n - d; if (inChord(n + d, c, root)) return n + d; } return n; }

    static void melody(Pattern& p, const Settings& s) {
        Rng r(s.melodySeed ^ 0x5bd1e995u); const auto& sc = scale(s.mood); const int N = (int)sc.size();
        auto pitch = [&](int d) { int o = (int)floor((double)d / N), i = d - o * N; return 60 + s.root % 12 + sc[(size_t)i] + 12 * o; };
        // Motivo de un compas: ritmo y contorno. La repeticion es lo que lo hace loop.
        struct M { double t, len; int deg; bool tense; }; std::vector<M> a;
        static const std::vector<std::vector<double>> R[3] = {
            {{0,2.5},{0,1.5},{0.5,3},{0,3}}, {{0,0.75,1.5},{0,1.5,2,3},{0.5,1,2.5},{0,1,2.5,3},{0,1.5,3}}, {{0,0.5,1,1.5,2.5},{0,0.75,1.5,2,2.75,3.5},{0,0.5,1.5,2,3,3.5},{0.5,1,1.5,2.5,3}} };
        const int dens = s.motion < 0.33f ? 0 : s.motion < 0.7f ? 1 : 2; const auto& set = R[dens]; const auto rh = set[(size_t)r.i((int)set.size())];
        int d = r.i(3) * 2 + (r.p(0.4) ? N : 0);
        for (size_t i = 0; i < rh.size(); ++i) {
            const double nx = i + 1 < rh.size() ? rh[i + 1] : 4.0; a.push_back({rh[i], (nx - rh[i]) * (r.p(0.75) ? 0.95 : 0.5), d, r.p(s.dissonance * 0.55)});
            d += r.p(0.22 + 0.25 * s.dissonance) ? (r.p(0.5) ? 1 : -1) * (3 + r.i(3)) : (r.p(0.62) ? -1 : 1) * (1 + r.i(2));
            d = std::clamp(d, -1, N + 5);
        }
        const bool leaveSpace = r.p(0.55); const int answer = r.p(0.5) ? -1 : -2; const double L = chordLen(p);
        for (int b = 0; b < s.bars; ++b) {
            const bool reply = b & 1, last = b == s.bars - 1;
            if (reply && leaveSpace && !last && dens == 0) continue;
            for (size_t i = 0; i < a.size(); ++i) {
                if (reply && leaveSpace && i > (a.size() + 1) / 2) break;
                auto m = a[i]; const double t = b * 4 + m.t; const auto& c = p.chords[std::min(p.chords.size() - 1, (size_t)(t / L + 1e-6))];
                if (reply && i + 1 >= a.size() - (a.size() > 2)) m.deg += answer;
                int n = pitch(m.deg);
                if (m.len > 0.9 || m.t == 0) n = snap(n, c, s.root);
                while (n > 87) n -= 12;
                while (n < 62) n += 12;
                const int vel = (m.t == 0 ? 92 : 78) + r.i(12) - 6; const double tt = t + (t > 0 ? r.u() * 0.04 : 0);
                if (m.tense && m.len > 0.7) { // apoyatura: choca a un semitono y resuelve (o no)
                    const int up = r.p(0.6) ? 1 : -1; const bool stay = r.p(s.dissonance * 0.45);
                    if (stay) { p.notes.push_back({tt, m.len, n, vel, 1}); p.notes.push_back({tt + 0.01, m.len, n + (up > 0 ? 13 : 6) - (n > 80 ? 12 : 0), vel - 18, 1}); }
                    else { const double h = std::min(0.5, m.len * 0.4); p.notes.push_back({tt, h, n + up, vel, 1}); p.notes.push_back({tt + h, m.len - h, n, vel - 10, 1}); }
                } else p.notes.push_back({tt, m.len, n, vel, 1});
            }
            if (last && r.p(0.3 + 0.5 * s.dissonance)) { // remate: tritono sobre la tonica antes de volver
                const double t = b * 4 + 3.5; bool busy = false; for (auto& n : p.notes) busy |= n.layer == 1 && fabs(n.start - t) < 0.3;
                if (!busy) p.notes.push_back({t, 0.48, 60 + s.root % 12 + 6 + (r.p(0.5) ? 12 : 0), 74, 1});
            }
        }
    }
    static void bass(Pattern& p, const Settings& s) {
        Rng r(s.chordSeed ^ 0xabcdu); const double L = chordLen(p); const bool pedal = r.p(0.35), pick = r.p(0.25 + 0.5 * s.motion);
        for (size_t c = 0; c < p.chords.size(); ++c) {
            const int n = 28 + ((s.root + (pedal ? 0 : p.chords[c].off) - 4) % 12 + 12) % 12; const double t = c * L;
            for (double b = 0; b < L - 0.01; b += 4) {
                const double k = std::min(4.0, L - b); const bool two = pick && k > 2.4;
                p.notes.push_back({t + b, two ? 2.3 : k * 0.95, n, 96 + r.i(8), 2});
                if (two) p.notes.push_back({t + b + 2.5, k - 2.6, n, 82 + r.i(8), 2});
            }
        }
    }
};
} // namespace mel
