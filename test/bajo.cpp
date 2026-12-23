#include "../Source/BassEngine.h"
#include <cstdio>
#include <map>
#include <string>
#include <cstdlib>
// uso: bajo in.f32 kick.f32 out.f32 fs clave=valor ...
static std::vector<float> rd(const char* n) { std::vector<float> d; float b[4096]; if (FILE* f = fopen(n, "rb")) { size_t r; while ((r = fread(b, 4, 4096, f))) d.insert(d.end(), b, b + r); fclose(f); } return d; }
int main(int c, char** v) {
    auto d = rd(v[1]), k = rd(v[2]); double fs = atof(v[4]); std::map<std::string, float> m;
    for (int i = 5; i < c; ++i) { std::string s = v[i]; auto e = s.find('='); m[s.substr(0, e)] = atof(s.c_str() + e + 1); }
    auto g = [&](const char* n, float def) { return m.count(n) ? m[n] : def; };
    sp::BassParams p; auto& b = p.base; b.inputDb = g("in", 0); b.mugre = (int)g("mugre", 3); b.channel = (int)g("ch", 0); b.spOn = g("sp", 1); b.filterOn = g("filter", 1); b.filterPre = g("pre", 0);
    b.cutoff = g("cut", 1200); b.reso = g("res", .1f); b.move = g("move", 1); b.decayMs = g("decay", 180); b.drive = g("drive", .4f); b.airOn = g("airon", 0); b.air = g("air", .5f); b.analog = g("an", 1);
    p.subOn = g("sub", 1); p.subHz = g("subhz", 90); p.punch = g("punch", .4f); p.phone = g("phone", .4f); p.duck = g("duck", .6f); p.duckMs = g("vel", 120); p.outputDb = g("out", 0);
    sp::BassEngine e; e.set(p); e.prepare(fs, 2); e.phoneMonitor = g("mon", 0) > 0; sp::NoteDetector nd; nd.prepare(fs);
    int lat = e.latency(); size_t n = d.size() / 2 + lat; d.resize(n * 2); k.resize(n); std::vector<float> L(n), R(n);
    for (size_t i = 0; i < n; ++i) { L[i] = d[2*i]; R[i] = d[2*i+1]; }
    static const char* N[] = {"Do","Do#","Re","Re#","Mi","Fa","Fa#","Sol","Sol#","La","La#","Si"};
    for (size_t i = 0; i < n; i += 480) { int z = (int)std::min<size_t>(480, n - i); for (int j = 0; j < z; ++j) nd.push(.5f * (L[i+j] + R[i+j]));
        if (g("nota", 0) > 0 && (i / 480) % 5 == 0) { auto r = nd.analyse(); if (r.ok && (i / 480) % 25 == 0) printf("%.2fs %s%d %+.0f\n", i / fs, N[r.midi % 12], r.midi / 12 - 1, r.cents); }
        float* io[2] = {&L[i], &R[i]}; e.process(io, 2, k.size() ? &k[i] : nullptr, z); }
    int ks[2]; if (g("nota", 0) > 0 && nd.keys(ks)) printf("tonalidad: %s %s / %s %s\n", N[ks[0] % 12], ks[0] < 12 ? "mayor" : "menor", N[ks[1] % 12], ks[1] < 12 ? "mayor" : "menor");
    for (size_t i = 0; i < n; ++i) { d[2*i] = L[i]; d[2*i+1] = R[i]; }
    FILE* f = fopen(v[3], "wb"); fwrite(d.data() + 2 * lat, 4, d.size() - 2 * lat, f); fclose(f);
}
