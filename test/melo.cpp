// Genera muchos loops y revisa que esten sanos; opcionalmente renderiza uno.
#include "../Source/MelodyEngine.h"
#include <cstdio>
#include <cstdlib>
#include <string>
static double rough(const mel::Pattern& p) { double a = 0, t = 0; for (double b = 0.05; b < p.beats; b += 0.25) { std::vector<int> v; for (auto& n : p.notes) if (n.layer < 2 && n.start <= b && n.start + n.len > b) v.push_back(n.pitch); for (size_t i = 0; i < v.size(); ++i) for (size_t j = i + 1; j < v.size(); ++j) { static const double w[12] = {0,1,.45,.1,.1,.05,.6,0,.1,.1,.35,.8}; a += w[abs(v[i] - v[j]) % 12]; t += 1; } } return t ? a / t : 0; }
int main(int c, char** v) {
    if (c < 3) {
        for (int type = 0; type < 5; ++type) for (float dis : {0.f, .5f, 1.f}) { int bad = 0, K = 0, lo = 200, hi = 0; double r = 0, nn = 0; std::vector<uint64_t> h; for (int s = 1; s <= 300; ++s) for (int bars : {2, 4, 8}) for (int su : {0, 1}) { mel::Settings q; q.mode = 1; q.type = type; q.sustains = su; q.mood = s % 4; q.root = s % 12; q.bars = bars; q.dissonance = dis; q.motion = (s % 11) / 10.f; q.chordSeed = s; q.melodySeed = s * 7; auto p = mel::Generator::make(q); uint64_t k = 5; int c0 = 0; for (auto& x : p.notes) { bad += x.start < 0 || x.len <= 0 || x.start + x.len > p.beats + 1e-6 || x.pitch < 24 || x.pitch > 96 || x.vel < 1 || x.vel > 127; c0 += x.layer == 0; if (x.layer < 2) { lo = std::min(lo, x.pitch); hi = std::max(hi, x.pitch); } k = k * 1099511628211ull ^ (uint64_t)((x.pitch - q.root) * 1000 + (int)(x.start * 8)); } bad += !c0; r += rough(p); nn += c0; ++K; h.push_back(k); } std::sort(h.begin(), h.end()); long u = std::unique(h.begin(), h.end()) - h.begin(); printf("tension tipo %d dis %.1f: rugosidad %.3f, notas %.1f, rango %d-%d, malos %d, distintos %ld/%d\n", type, dis, r / K, nn / K, lo, hi, bad, u, K); }
        for (int mood = 0; mood < 4; ++mood) for (float dis : {0.f, .5f, 1.f}) { double r = 0, m = 0, n = 0; int bad = 0, K = 0; int lo = 200, hi = 0; std::vector<uint64_t> h;
            for (int s = 1; s <= 200; ++s) for (int ev : {4, 2, 1}) for (int bars : {2, 4, 8}) { mel::Settings q; q.mood = mood; q.dissonance = dis; q.bars = bars; q.every = ev; q.root = s % 12; q.chordSeed = s; q.melodySeed = s * 7; q.motion = (s % 11) / 10.f; auto p = mel::Generator::make(q);
                int mc = 0, cc = 0; uint64_t k = 5; for (auto& x : p.notes) { bad += x.start < 0 || x.start >= p.beats || x.len <= 0 || x.start + x.len > p.beats + 1e-9 || x.vel < 1 || x.vel > 127 || x.pitch < 24 || x.pitch > 100; mc += x.layer == 1; cc += x.layer == 0 && x.pitch < 48; if (x.layer < 2) { lo = std::min(lo, x.pitch); hi = std::max(hi, x.pitch); } k = k * 1099511628211ull ^ (uint64_t)((x.pitch - q.root) * 1000 + (int)(x.start * 8)); }
                bad += !mc || !cc; r += rough(p); m += mc / (double)bars; n += cc / (double)bars; ++K; h.push_back(k); }
            std::sort(h.begin(), h.end()); long u = std::unique(h.begin(), h.end()) - h.begin(); printf("clima %d disonancia %.1f: rugosidad %.3f, melodia %.1f/compas, acordes %.1f/compas, rango %d-%d, malos %d, distintos %ld/%d\n", mood, dis, r / K, m / K, n / K, lo, hi, bad, u, K); }
        return 0;
    }
    // melo banco salida fs bpm vueltas clave=valor...
    static const char* N[] = {"piano","celesta","vibra","rhodes","cuerdas","tremolo","organo","coro","guitarra","flauta","bajo","violin","chelo"}; static mel::Bank bk;
    for (int i = 0; i < mel::kInstr; ++i) { FILE* f = fopen((std::string(v[1]) + "/" + N[i] + "_b.f32").c_str(), "rb"); fseek(f, 0, SEEK_END); bk.d[i].resize(ftell(f) / 4 + 8); rewind(f); if (!fread(bk.d[i].data(), 4, bk.d[i].size(), f)) return 1; fclose(f); }
    double fs = atof(v[3]), bpm = atof(v[4]); int loops = atoi(v[5]); mel::Settings s; mel::Sound o;
    for (int i = 6; i < c; ++i) { std::string a = v[i]; auto e = a.find('='); auto k = a.substr(0, e); double x = atof(a.c_str() + e + 1);
        if (k == "root") s.root = x; if (k == "mood") s.mood = x; if (k == "bars") s.bars = x; if (k == "dis") s.dissonance = x; if (k == "mot") s.motion = x; if (k == "cs") s.chordSeed = x; if (k == "ms") s.melodySeed = x; if (k == "ci") o.chordInstr = x; if (k == "mi") o.melodyInstr = x;
        if (k == "slow") o.slow = x; if (k == "vinyl") o.vinyl = x; if (k == "space") o.space = x; if (k == "body") o.body = x; if (k == "dark") o.dark = x; if (k == "mugre") o.mugre = x; if (k == "sp") o.sp = x; if (k == "mode") { s.mode = x; o.tension = x > 0; } if (k == "type") s.type = x; if (k == "every") s.every = x; if (k == "cv") o.chordVol = x; if (k == "mv") o.melodyVol = x; if (k == "chords") o.chords = x; if (k == "melody") o.melody = x; if (k == "bass") o.bass = x; }
    s.sustains = mel::sustains(o.chordInstr); auto p = mel::Generator::make(s); mel::Engine e(bk); e.set(o); e.prepare(fs); long n = (long)(loops * p.beats * 60 / bpm * fs) + fs; std::vector<float> L(n), R(n);
    for (long i = 0; i < n; i += 512) { int m = std::min(512l, n - i); double q = i / fs * bpm / 60; if (q < loops * p.beats) e.sequence(p, q, bpm, m); else e.release(); e.render(&L[i], &R[i], m); }
    FILE* f = fopen(v[2], "wb"); double pk = 0, rm = 0; for (long i = 0; i < n; ++i) { fwrite(&L[i], 4, 1, f); fwrite(&R[i], 4, 1, f); pk = std::max(pk, (double)fabs(L[i])); rm += L[i] * L[i]; } fclose(f);
    fprintf(stderr, "pico %.2f rms %.1f dB, notas %zu, acordes", pk, 10 * log10(rm / n), p.notes.size()); for (auto& ch : p.chords) { fprintf(stderr, " ["); for (int q : ch.iv) fprintf(stderr, "%d ", (s.root + ch.off + q) % 12); fprintf(stderr, "]"); } fprintf(stderr, "\n");
}
