// Generador de loops oscuros: acordes, melodia y bajo originales. Con la misma
// semilla y los mismos ajustes sale siempre lo mismo, asi el proyecto lo recuerda.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mel {
struct Note { double start, len; int pitch, vel, layer; float cents = 0; bool held = false; }; // en negras; capa 0 acordes, 1 melodia, 2 bajo
struct Settings {
    int root = 2, mood = 0, bars = 8;
    int every = 4; // compases entre acordes; 0 = sin parar (el generador de la 0.2, para no cambiar proyectos viejos)
    int mode = 0, type = 0;  // modo 1 = Tension, 2 = Grimy; tipo 0 sorpresa, 1 una nota, 2 dos notas, 3 acorde, 4 pulso, 5 nota fija y golpe
    bool sustains = false;   // el instrumento puede sostener (cuerdas, organo) o se apaga solo (piano)
    float dissonance = 0.5f, motion = 0.4f;
    int bassStyle = 0;       // 0 notas largas, 1 grimy, 2 caminando, 3 rebotado, 4 melodico
    uint32_t chordSeed = 1, melodySeed = 1, bassSeed = 1;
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
        if (s.mode == 1) tension(p, s);
        else if (s.mode == 2) grimy(p, s);
        else if (s.every == 0) { chords(p, s); melody(p, s); bass(p, s); }
        else { marks(p, s); phrase(p, s); lowNotes(p, s); }
        if (s.bassStyle > 0) bassLine(p, s);
        for (auto& n : p.notes) n.len = std::max(0.1, std::min(n.len, p.beats - n.start));
        std::sort(p.notes.begin(), p.notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
        return p;
    }
private:
    static double chordLen(const Pattern& p) { return p.beats / (double)p.chords.size(); }

    // --- Bajo con vida propia: un riff de dos compases que sigue a los acordes, con un cierre cada cuatro
    static void bassLine(Pattern& p, const Settings& s) {
        p.notes.erase(std::remove_if(p.notes.begin(), p.notes.end(), [](const Note& n) { return n.layer == 2; }), p.notes.end());
        Rng r(s.bassSeed ^ 0x8a55u); const double L = chordLen(p); const float ds = s.dissonance, mo = s.motion; const int st = s.bassStyle;
        auto rootAt = [&](double t) { const auto& c = p.chords[std::min(p.chords.size() - 1, (size_t)(std::fmod(t, p.beats) / L + 1e-6))]; return 28 + ((s.root + c.off - 4) % 12 + 12) % 12; };
        auto fit = [](int n) { while (n > 50) n -= 12; while (n < 26) n += 12; return n; };
        struct E { double t, len; int step, vel; bool toNext; }; std::vector<E> f; // step: distancia a la raiz del acorde que suena
        using V = std::vector<double>;
        if (st == 1 || st == 3) {
            static const std::vector<V> A1{{0,0.75,2.5}, {0,1.5,2.5,3.5}, {0,0.75,1.5,2.75}, {0,2.25,2.75,3.5}, {0,0.5,1.75,3}}, B1{{0,1.75,2.5}, {0,0.75,3,3.5}, {0.5,1.5,3.25}, {0,2.5,3,3.5}, {0,1.25,2.75}},
                                        A3{{0,0.5,1.5,2,3.5}, {0,0.75,1.5,2.5,3.25}, {0,0.5,1.75,2.5,3}}, B3{{0,0.5,1.5,3,3.5}, {0,1.5,2.25,3,3.5}, {0,0.75,2,2.75,3.5}};
            const auto& A = st == 1 ? A1 : A3; const auto& B = st == 1 ? B1 : B3; const V ra = A[(size_t)r.i((int)A.size())], rb = B[(size_t)r.i((int)B.size())];
            static const int dark[5] = {1, 6, 10, 3, 13}, plain[5] = {0, 7, 10, 0, 3}; const int hook = r.p(0.25 + 0.6 * ds) ? dark[r.i(5)] : plain[r.i(5)];
            for (int b = 0; b < 2; ++b) { const V& q = b ? rb : ra;
                for (size_t i = 0; i < q.size(); ++i) {
                    int step = q[i] < 0.01 ? 0 : st == 3 ? ((i & 1) ? 12 : r.p(0.3) ? 7 : 0) : r.p(0.42) ? 0 : r.p(0.5) ? hook : plain[r.i(5)];
                    const double gap = (i + 1 < q.size() ? q[i + 1] : 4.0) - q[i]; const bool dead = st == 3 || r.p(0.35);
                    f.push_back({b * 4 + q[i], gap * (dead ? 0.55 : 0.94), step, q[i] < 0.01 ? 104 : 86 + r.i(12), b == 1 && i + 1 == q.size()});
                } }
            if (r.p(0.15 + 0.7 * mo)) f.push_back({r.p(0.5) ? 1.25 : 3.25, 0.18, r.p(0.6) ? 0 : 12, 58, false}); // nota fantasma
        } else if (st == 2) { // contrabajo caminando: negras que buscan la raiz siguiente
            static const std::vector<std::vector<int>> W{{0,3,7}, {0,7,10}, {0,3,5}, {0,10,7}, {0,7,6}, {0,12,10}, {0,2,3}}; const auto w0 = W[(size_t)r.i((int)W.size())], w1 = W[(size_t)r.i((int)W.size())]; const bool skip = r.p(0.2 + 0.6 * mo);
            for (int b = 0; b < 2; ++b) { for (int i = 0; i < 3; ++i) f.push_back({b * 4.0 + i, 0.88, (b ? w1 : w0)[(size_t)i], i == 0 ? 100 : 86 + r.i(8), false}); f.push_back({b * 4 + 3.0, skip && b ? 0.6 : 0.88, 0, 90, true}); if (skip && b) f.push_back({b * 4 + 2.67, 0.25, 0, 62, false}); }
        } else { // melodico: una frase que canta y deja aire
            static const std::vector<V> R{{0,1.5,2,2.5,4,5.5}, {0,0.5,1.5,3,4,4.5,6}, {0,2,2.5,3,4.5,5}, {0.5,1,1.5,3,4,5.5}, {0,0.75,1.5,2.25,3,4}}; static const int sc[7] = {0, 3, 5, 6, 7, 10, 12}; const V q = R[(size_t)r.i((int)R.size())]; int d = r.i(2) * 4;
            for (size_t i = 0; i < q.size(); ++i) { const bool on = i == 0 || i + 1 == q.size(); int k = on ? 0 : sc[d]; if (k == 6 && !r.p(0.25 + 0.7 * ds)) k = 7; const double gap = i + 1 < q.size() ? q[i + 1] - q[i] : 2.0; f.push_back({q[i], gap * (r.p(0.7) ? 0.92 : 0.5), k, i == 0 ? 102 : 86 + r.i(12), false}); d = std::clamp(d + (r.p(0.55) ? -1 : 1) * (1 + r.i(2)), 0, 6); }
            if (r.p(0.35 + 0.4 * mo)) f.push_back({7.5, 0.42, 0, 82, true});
        }
        const int ap = r.p(0.5 + 0.3 * ds) ? 1 : -1, fill = r.i(3); std::vector<Note> out;
        for (double b = 0; b < p.beats - 0.01; b += 8) {
            const bool closing = std::fmod(b + 8, 16) < 0.01 && p.beats > 8; double lastRoot = -1;
            for (const auto& e : f) {
                double t = b + e.t; if (t >= p.beats - 0.05) continue; const int root = rootAt(t); const double bar = std::floor(t / 4) * 4; int n = root + e.step;
                if (e.toNext) { const int nx = rootAt(bar + 4); n = nx + (nx == root && r.p(0.3) ? 7 : ap); } // empuja hacia el acorde que viene
                (void)lastRoot; const double off = std::fmod(t * 4 + 1e-6, 2) >= 0.99 ? 0.055 : 0; // swing de MPC en las semicorcheas
                out.push_back({t + off, e.len, fit(n), e.vel, 2});
            }
            if (closing && fill < 2 && st != 2) { // cierre: dos o tres notas que caen antes de volver a empezar
                const double t = b + 7; const int nx = rootAt(b + 8); out.erase(std::remove_if(out.begin(), out.end(), [&](const Note& n) { return n.start >= t - 0.3; }), out.end());
                static const int F[2][3] = {{3, 2, 1}, {-2, -1, -1}}; const bool trip = r.p(0.4); for (int i = 0; i < (trip ? 3 : 2); ++i) out.push_back({t + i * (trip ? 0.33 : 0.5), trip ? 0.28 : 0.42, fit(nx + F[fill][trip ? i : i + 1 - (fill == 0 ? 1 : 0)]), 90 - i * 3, 2});
            }
        }
        // Cada acorde nuevo entra con su raiz
        for (size_t c = 0; c < p.chords.size(); ++c) { const double t = c * L; if (t > p.beats - 0.5) break; bool has = false; for (auto& n : out) if (fabs(n.start - t) < 0.3) { n.pitch = fit(rootAt(t)); has = true; break; } if (!has && st != 4) out.push_back({t, 0.7, fit(rootAt(t)), 98, 2}); }
        std::sort(out.begin(), out.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
        for (size_t i = 0; i < out.size(); ++i) { if (i + 1 < out.size()) { if (out[i + 1].start - out[i].start < 0.12) continue; out[i].len = std::min(out[i].len, out[i + 1].start - out[i].start - 0.01); } p.notes.push_back(out[i]); } // una nota por vez
    }
    // --- Grimy: gestos de dos o tres notas y silencio. La ultima nota queda resonando
    static void grimy(Pattern& p, const Settings& s) {
        Rng r(s.chordSeed ^ 0x6121u), m(s.melodySeed ^ 0x33b5u); const float ds = s.dissonance; const int root = s.root % 12, base = 52 + ((root - 4) % 12 + 12) % 12;
        static const std::vector<std::vector<int>> soft{{0,3,7,8}, {0,2,3,7}, {0,3,5,7}, {0,3,7,10}}, hard{{0,1,5,7}, {0,3,6,11}, {0,1,6,8}, {0,1,3,6}, {0,3,4,11}, {0,6,7,8}};
        const auto pal = r.p(0.2 + 0.8 * ds) ? hard[(size_t)r.i((int)hard.size())] : soft[(size_t)r.i((int)soft.size())]; const int N = (int)pal.size(); p.chords = {{0, q::m}};
        auto pitch = [&](int d) { const int o = (int)floor((double)d / N); return base + pal[(size_t)(d - o * N)] + 12 * o; };
        const double W = std::min(16.0, p.beats), k = W / 16; // la frase dura cuatro compases
        static const double second[4] = {5.5, 6, 8, 9}, third[3] = {11, 12, 13}, gaps[4] = {0.5, 0.75, 0.5, 1};
        std::vector<double> at{0, second[m.i(4)] * k}; if (m.p(s.motion * 0.9)) at.push_back(third[m.i(3)] * k);
        struct G { double t, len; int n, vel, layer; }; std::vector<G> f; const bool lowFifth = r.p(0.4); int d = 2 + m.i(3);
        for (size_t g = 0; g < at.size(); ++g) {
            const double end = g + 1 < at.size() ? at[g + 1] : W, gap = gaps[m.i(4)]; const int cnt = std::min(2 + (m.p(0.25 + 0.5 * s.motion) ? 1 : 0) + (s.motion > 0.7f && m.p(0.5) ? 1 : 0), (int)((end - at[g]) / gap)); double t = at[g];
            for (int i = 0; i < std::max(1, cnt); ++i) {
                const bool ring = i + 1 >= cnt; const double len = ring ? std::min(end - t, 6.5) * 0.97 : gap * 1.6; const int n = pitch(d); f.push_back({t, len, n, (i == 0 ? 94 : 82) + m.i(8) - 4, 1});
                if (m.p(ring ? 0.25 + 0.5 * ds : 0.15 + 0.2 * ds)) { int o = pitch(d - 1); if (m.p(ds * 0.8)) o = n - (m.p(0.6) ? 1 : 6); f.push_back({t + 0.012, len, o, 74, 1}); } // la nota que roza
                t += gap; d += m.p(0.72) ? -1 : 1 + m.i(2);
            }
            f.push_back({at[g], std::min(end - at[g], 5.0) * 0.97, 36 + (g == 1 && r.p(0.45) ? (root + pal[1]) % 12 : root), 84, 0}); if (lowFifth && g == 0) f.push_back({at[g] + 0.015, 4.5, 43 + root, 66, 0});
            d = std::clamp(d + 1 + m.i(3), 1, N + 2);
        }
        const int turn = m.i(3); // en la ultima vuelta cambia solo la nota final, o no cambia nada
        for (double b = 0; b < p.beats - 0.01; b += W) {
            const bool last = b > 0 && b + W >= p.beats - 0.01; double lt = -1; for (auto& x : f) if (x.layer == 1 && x.t < W) lt = std::max(lt, std::floor(x.t * 16) / 16);
            for (auto& x : f) p.notes.push_back({b + x.t + (x.t > 0.1 ? r.u() * 0.03 : 0), x.len, x.n + (last && turn && x.layer == 1 && x.t >= lt ? (turn == 1 ? 1 : -1) : 0), x.vel, x.layer});
        }
        for (double b = 0; b < p.beats; b += 8) p.notes.push_back({b, std::min(6.0, p.beats - b), 28 + ((root - 4) % 12 + 12) % 12, 98, 2});
    }
    // --- Tension: casi nada. Una nota, un choque o un acorde estirado durante todo el loop
    static void tension(Pattern& p, const Settings& s) {
        Rng r(s.chordSeed ^ 0x7e57u); const double B = p.beats; const int type = s.type ? s.type : 1 + r.i(5), root = s.root % 12; const float ds = s.dissonance;
        p.chords = {{0, q::m}};
        const int reg = 48 + 12 * (r.p(0.3) ? 0 : r.p(0.6) ? 1 : 2); // grave, medio o agudo
        auto hold = [&](double t, double len, int n, int vel, float cents) { // sostenida, o golpes cada dos compases si el instrumento se apaga
            if (s.sustains) { p.notes.push_back({t, len, n, vel, 0, cents, true}); return; }
            for (double b = 0; b < len - 0.5; b += 8) p.notes.push_back({t + b, std::min(8.0, len - b), n, vel - (b > 0 ? 5 : 0), 0, cents, false});
        };
        static const int calm[4] = {0, 7, 3, 0}, harsh[4] = {8, 11, 6, 1}; const int top = reg + root + (r.p(ds * 0.55) ? harsh[r.i(4)] : calm[r.i(4)]);
        // El unico movimiento posible: al final se corre un semitono, y vuelve al empezar
        const bool slide = r.p(0.2 + 0.4 * ds) && s.bars > 2; const double cut = slide ? B * 0.75 : B; const int step = r.p(0.6) ? 1 : -1;
        if (type == 1) {
            const bool oct = r.p(0.5); hold(0, cut, top, 92, 0); if (oct) hold(0, B, top - 12, 74, -6); if (slide) hold(cut, B - cut, top + step, 90, 0);
        } else if (type == 2) { // la segunda nota roza a la primera, apenas desafinada
            static const int soft[3] = {7, 3, 5}, hard[4] = {1, 6, 13, 11}; const int gap = r.p(0.25 + 0.75 * ds) ? hard[r.i(4)] : soft[r.i(3)]; const double in = r.p(0.45) ? B / 2 : 0; const float off = (float)(ds * (6 + 12 * r.u()));
            hold(0, B, top, 90, 0); hold(in, B - in, top + gap - (top + gap > 86 ? 12 : 0), 80, off);
        } else if (type == 3) {
            const auto& all = progressions(s.mood); const auto& src = all[(size_t)r.i((int)all.size())]; Chord ch = src[0]; ch.off = 0; p.chords = {ch}; static const int T[4] = {1, 11, 6, 8};
            std::vector<int> pc{(root + ch.iv[1]) % 12, (root + ch.iv[2]) % 12}; if (r.p(0.15 + 0.8 * ds)) { const int t = (root + T[r.i(4)]) % 12; if (t != pc[0] && t != pc[1]) pc.push_back(t); }
            const auto v = voice(pc, {}, ds); hold(0, B, 36 + root, 88, 0); hold(0, B, 43 + root, 70, 0);
            for (size_t i = 0; i < v.size(); ++i) { const bool mv = slide && i + 1 == v.size(); hold(0, mv ? cut : B, v[i], 80, (float)(r.u() * 8 - 4)); if (mv) hold(cut, B - cut, v[i] + step, 80, 0); }
        } else if (type == 5) { // una nota que no para nunca y, cada dos compases, un golpe grave que se apaga
            const int n = 60 + root - (root > 7 ? 12 : 0) + (r.p(ds * 0.4) ? harsh[r.i(4)] : r.p(0.6) ? 0 : 7); hold(0, B, n, 84, 0); if (r.p(0.6)) hold(0, B, n + 12 > 84 ? n - 12 : n + 12, 66, 5);
            static const int T[4] = {1, 6, 11, 8}; const int t = T[r.i(4)]; const bool cl = r.p(0.25 + 0.7 * ds), third = r.p(0.6); const int lo = 36 + root;
            for (double b = 0; b < B - 0.5; b += 8) {
                const int mv = slide && b + 8 >= B ? step : 0; const double len = std::min(6.0, B - b);
                p.notes.push_back({b, len, lo + mv, 96, 1}); p.notes.push_back({b + 0.02, len, lo + 7 + mv, 82, 1}); if (third) p.notes.push_back({b + 0.03, len, lo + 15 + mv, 78, 1}); if (cl) p.notes.push_back({b + 0.04, len, lo + 12 + t + mv, 74, 1});
            }
        } else { // pulso: el mismo golpe, siempre igual
            static const std::vector<std::vector<double>> R[2] = {{{0}, {0, 2.5}, {0, 3}}, {{0, 1.5, 3}, {0, 2}, {0, 1, 2, 3}}}; const auto& rh = R[s.motion > 0.5f][(size_t)r.i(3)]; const bool dy = r.p(0.3 + 0.6 * ds); const int g = r.p(ds) ? (r.p(0.5) ? 6 : 11) : 12;
            for (int b = 0; b < s.bars; ++b) for (size_t i = 0; i < rh.size(); ++i) { const double len = (i + 1 < rh.size() ? rh[i + 1] : 4.0) - rh[i]; const int n = top + (slide && b == s.bars - 1 ? step : 0), vl = (i ? 74 : 90) + r.i(8) - 4; const double t = b * 4 + rh[i] + (i ? r.u() * 0.03 : 0); p.notes.push_back({t, len * 0.96, n, vl, 0}); if (dy) p.notes.push_back({t + 0.01, len * 0.96, n - g, vl - 14, 0}); }
        }
        if (s.motion >= 0.3f) { // detalle: una nota suelta, lejos, siempre en el mismo lugar
            Rng m(s.melodySeed ^ 0x11d7u); const auto& sc = scale(s.mood); const int n = 72 + (root > 6 ? root - 12 : root) + (m.p(ds * 0.6) ? harsh[m.i(4)] : sc[(size_t)m.i((int)sc.size())]); const int every = s.motion > 0.65f ? 2 : 4; const double at = 1 + 0.5 * m.i(5); const bool two = m.p(0.4);
            for (int b = std::min(every, s.bars) - 1; b < s.bars; b += every) { p.notes.push_back({b * 4 + at, 2.5, n, 76, 1}); if (two) p.notes.push_back({b * 4 + at + 0.5, std::min(2.0, 3.4 - at), n + (m.p(0.5) ? 1 : -1), 64, 1}); }
        }
        for (double b = 0; b < B; b += 16) p.notes.push_back({b, std::min(8.0, B - b), 28 + ((root - 4) % 12 + 12) % 12, 96, 2});
    }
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
