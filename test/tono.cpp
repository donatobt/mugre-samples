// uso: tono archivo.f32(estereo) fs [...]  -> tonalidad, alternativa, confianza, cents
#include "../Source/KeyDetector.h"
#include <cstdio>
#include <cstdlib>
int main(int c, char** v) {
    static const char* n[] = {"Do","Do#","Re","Re#","Mi","Fa","Fa#","Sol","Sol#","La","La#","Si"};
    for (int a = 2; a < c; ++a) {
        auto* d = new sp::KeyDetector; const double fs = atof(v[1]); d->prepare(fs); FILE* f = fopen(v[a], "rb"); float b[2]; long i = 0; sp::KeyResult r;
        while (fread(b, 4, 2, f) == 2) { d->push(.5f * (b[0] + b[1])); if (++i % (long)(fs / 10) == 0) r = d->analyse(); }
        printf("%d %d %.2f %.0f %s_%s %s_%s", r.key[0], r.key[1], r.confidence, r.cents, n[r.key[0] % 12], r.key[0] < 12 ? "mayor" : "menor", n[r.key[1] % 12], r.key[1] < 12 ? "mayor" : "menor"); for (float q : r.chroma) printf(" %.4f", q); for (float q : r.low) printf(" %.4f", q); puts(""); fclose(f); delete d;
    }
}
