// uso: render in.f32 out.f32 fs clave=valor ...   (float32 estereo intercalado)
#include "../Source/SPEngine.h"
#include <cstdio>
#include <cstdlib>
#include <string>
int main(int c, char** v) {
    FILE* f = fopen(v[1], "rb"); std::vector<float> d; float b[4096]; size_t r;
    while ((r = fread(b, 4, 4096, f))) d.insert(d.end(), b, b + r); fclose(f);
    sp::Params p;
    for (int i = 4; i < c; ++i) { std::string s = v[i]; auto e = s.find('='); auto k = s.substr(0, e); float x = atof(s.c_str() + e + 1);
        if (k=="sp") p.spOn=x; else if (k=="filter") p.filterOn=x; else if (k=="airon") p.airOn=x; else if (k=="mono") p.mono=x;
        else if (k=="in") p.inputDb=x; else if (k=="out") p.outputDb=x; else if (k=="mix") p.mix=x; else if (k=="mugre") p.mugre=x;
        else if (k=="ch") p.channel=x; else if (k=="cut") p.cutoff=x; else if (k=="res") p.reso=x; else if (k=="move") p.move=x;
        else if (k=="decay") p.decayMs=x; else if (k=="drive") p.drive=x; else if (k=="air") p.air=x; else if (k=="grad") p.gradual=x; else if (k=="an") p.analog=x; else if (k=="pre") p.filterPre=x; else if (k=="from") p.airFrom=x;
        else { fprintf(stderr, "? %s\n", k.c_str()); return 1; } }
    sp::Engine e; e.set(p); e.prepare(atof(v[3]), 2);
    int lat = e.latency(); d.resize(d.size() + 2 * lat, 0.f); size_t n = d.size() / 2;
    std::vector<float> L(n), R(n); for (size_t i = 0; i < n; ++i) { L[i] = d[2*i]; R[i] = d[2*i+1]; }
    for (size_t i = 0; i < n; i += 256) { float* io[2] = {&L[i], &R[i]}; e.process(io, 2, (int)std::min<size_t>(256, n - i)); }
    for (size_t i = 0; i < n; ++i) { d[2*i] = L[i]; d[2*i+1] = R[i]; }
    f = fopen(v[2], "wb"); fwrite(d.data() + 2 * lat, 4, d.size() - 2 * lat, f); fclose(f);
    fprintf(stderr, "lat %d\n", lat);
}
