// Motor de sonido compartido: conversion SP (26,04 kHz / 12 bits), filtro
// tipo SSM2044 y Aire. No depende de JUCE, asi lo reutilizan los otros plugins.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace sp {
constexpr double kPi = 3.14159265358979323846;
constexpr double kSampleRate = 26040.0;

struct Params {
    bool spOn = true, filterOn = true, airOn = true, mono = false;
    bool gradual = false;   // true: la suciedad del pitch crece de a poco (1 a 8) en vez de entrar de golpe
    bool filterPre = false; // true: el SSM2044 oscurece antes de la SP y la mugre queda arriba
    float inputDb = 0, outputDb = 0, mix = 1;
    int mugre = 0;          // semitonos del truco 33->45 RPM (0..12)
    int channel = 0;        // 0: salidas 1-2, 1: 3-4, 2: 5-6, 3: 7-8
    float cutoff = 1150, reso = 0, move = 3.62f, decayMs = 85, drive = 0.3f;
    float air = 0.6f, airFrom = 7000;
    float analog = 1.0f;    // ruido, saturacion, deriva y redondeo de circuito real
};

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double run(double x) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    double phase(double w) const { // fase en radianes a la frecuencia w
        double nr = b0 + b1 * cos(w) + b2 * cos(2 * w), ni = -b1 * sin(w) - b2 * sin(2 * w);
        double dr = 1 + a1 * cos(w) + a2 * cos(2 * w), di = -a1 * sin(w) - a2 * sin(2 * w);
        return atan2(ni, nr) - atan2(di, dr);
    }
};

// Pasabajos Chebyshev I de orden impar
struct Cheby {
    std::vector<Biquad> s;
    void design(int order, double rippleDb, double fc, double fs) {
        s.resize((size_t)(order + 1) / 2);
        const double eps = sqrt(pow(10, rippleDb / 10) - 1), a = asinh(1 / eps) / order;
        const double k = tan(kPi * std::min(fc, fs * 0.45) / fs);
        for (int i = 0; i < (order - 1) / 2; ++i) {
            const double th = kPi * (2 * i + 1) / (2.0 * order);
            const double re = sinh(a) * sin(th) * k, im = cosh(a) * cos(th) * k;
            const double w2 = re * re + im * im, n = 1 / (1 + 2 * re + w2);
            auto& q = s[(size_t)i];
            q.b0 = w2 * n; q.b1 = 2 * q.b0; q.b2 = q.b0;
            q.a1 = 2 * (w2 - 1) * n; q.a2 = (1 - 2 * re + w2) * n;
        }
        auto& q = s.back();
        const double p = sinh(a) * k;
        q.b0 = q.b1 = p / (1 + p); q.b2 = 0; q.a1 = (p - 1) / (1 + p); q.a2 = 0;
    }
    static Biquad pair(double fc, double q, double fs) {
        const double k = tan(kPi * fc / fs), n = 1 / (1 + k / q + k * k);
        Biquad b; b.b0 = b.b2 = k * k * n; b.b1 = 2 * b.b0; b.a1 = 2 * (k * k - 1) * n; b.a2 = (1 - k / q + k * k) * n;
        return b;
    }
    static Biquad pole(double fc, double fs) {
        const double k = tan(kPi * fc / fs);
        Biquad b; b.b0 = b.b1 = k / (1 + k); b.a1 = (k - 1) / (1 + k);
        return b;
    }
    // Salidas 3-4: ajustado a la respuesta medida (-5 dB a 8 kHz, -23 a 13 kHz)
    void outputs34(double fs) { s = {pole(5303, fs), pair(9376, 0.898, fs), pair(7299, 1.265, fs)}; }
    // Salidas 5-6: Butterworth de orden 7 en 10 kHz
    void outputs56(double fs) { s = {pole(10000, fs), pair(10000, 0.55496, fs), pair(10000, 0.80194, fs), pair(10000, 2.24698, fs)}; }
    double run(double x) { for (auto& q : s) x = q.run(x); return x; }
    double delay(double f, double fs) const {
        double ph = 0, w = 2 * kPi * f / fs;
        for (auto& q : s) ph += q.phase(w);
        return -ph / w;
    }
    void reset() { for (auto& q : s) q.z1 = q.z2 = 0; }
};

inline double bessel0(double x) {
    double s = 1, t = 1;
    for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; }
    return s;
}
inline void lowpassFir(std::vector<double>& h, int n, double fcNorm, double beta) {
    h.resize((size_t)n); // no reserva memoria si ya tiene ese tamano
    double c = (n - 1) / 2.0, sum = 0;
    for (int i = 0; i < n; ++i) {
        double t = i - c, r = t / c;
        double v = fabs(t) < 1e-9 ? 2 * fcNorm : sin(2 * kPi * fcNorm * t) / (kPi * t);
        h[(size_t)i] = v * bessel0(beta * sqrt(std::max(0.0, 1 - r * r))) / bessel0(beta);
        sum += h[(size_t)i];
    }
    for (auto& v : h) v /= sum;
}

struct Ring { // historial contiguo para FIR y demoras
    std::vector<double> d; int n = 0, p = 0;
    void init(int size) { n = size; d.assign((size_t)n * 2, 0.0); p = 0; }
    void push(double x) { p = (p == 0 ? n : p) - 1; d[(size_t)p] = d[(size_t)(p + n)] = x; }
    const double* data() const { return d.data() + p; }  // [0] = mas nuevo
    void clear() { std::fill(d.begin(), d.end(), 0.0); }
};

// Ladder de 4 polos con pares diferenciales (tanh en cada etapa) y
// realimentacion sin retardo. 1.0 de entrada equivale al nivel nominal.
struct Ladder2044 {
    double y[4] = {}, last = 0;
    static double sat(double x) { // tanh(x)/x
        const double a = x * x;
        return a < 1e-8 ? 1.0 : tanh(x) / x;
    }
    double run(double in, double g, double k) {
        const double u = in - k * y[3];
        const double t0 = sat(u), t1 = sat(y[0]), t2 = sat(y[1]), t3 = sat(y[2]), t4 = sat(y[3]);
        // integracion trapezoidal, con las ganancias tanh congeladas por muestra
        const double t[4] = {t1, t2, t3, t4}, src[4] = {t0, t1, t2, t3};
        double A = 1, B = 0; // salida de etapa = A*u + B
        double a[4], b[4];
        for (int i = 0; i < 4; ++i) {
            const double d = 1 / (1 + g * t[i]);
            const double prevIn = i == 0 ? last : y[i - 1];
            const double s = y[i] + g * (src[i] * prevIn - t[i] * y[i]);
            a[i] = g * src[i] * d * A;
            b[i] = (g * src[i] * B + s) * d;
            A = a[i]; B = b[i];
        }
        const double un = (in - k * B) / (1 + k * A);
        for (int i = 0; i < 4; ++i) y[i] = a[i] * un + b[i];
        last = un;
        return y[3];
    }
    void reset() { y[0] = y[1] = y[2] = y[3] = last = 0; }
};

class Engine {
public:
    void prepare(double sampleRate, int channels) {
        fs = sampleRate; os = fs < 80000 ? 4 : 2; fsOs = fs * os;
        lowpassFir(fir, kTaps * os, 0.455 / os, 7.5);
        ch.assign((size_t)channels, Chan());
        for (auto& c : ch) {
            c.up.init(kTaps); c.down.init(kTaps * os);
            c.airHist.init(kAir); c.dry.init(1024); c.high.init(1024);
            c.out[0].outputs34(fsOs);
            c.out[1].outputs56(fsOs);
            for (auto& y : c.vcf.y) y = kBias / (1 + 4.1 * p.reso); // arranca en reposo, sin click
            c.vcf.last = c.vcf.y[0];
            c.round = Cheby::pair(17000, 0.62, fsOs);
            c.seed = 0x9E3779B9u * (unsigned)(&c - ch.data() + 1);
        }
        mugreNow = -1; airNow = -1; first = true; env = fast = slow = 0; hold = 0;
        setMugre(p.mugre); setAir(p.airFrom);
    }
    void reset() { prepare(fs, (int)ch.size()); }
    void set(const Params& np) { p = np; }
    // Retardo que se informa al DAW, en muestras
    int latency() const { return baseDelay() + (int)lround(analogDelay0); }

    void process(float* const* io, int channels, int n) {
        channels = std::min(channels, (int)ch.size());
        if (p.mugre != mugreNow) setMugre(p.mugre);
        if (fabs(p.airFrom - airNow) > 1) setAir(p.airFrom);
        const double sm = 1 - exp(-1 / (0.015 * fs));
        const double tIn = pow(10, p.inputDb / 20), tOut = pow(10, p.outputDb / 20);
        const double tAir = p.airOn ? p.air : 0, tMix = p.mix;
        const double tDrive = 0.38 * pow(10, p.drive * 1.2);
        const double tCut = log2(std::clamp((double)p.cutoff, 40.0, 18000.0));
        if (first) { gIn = tIn; gOut = tOut; gAir = tAir; gMix = tMix; gDrive = tDrive; gCut = tCut; gRes = p.reso; gAn = p.analog; first = false; }
        bodyK = 1 - exp(-2 * kPi * 1800 / fsOs);
        const double dec = exp(-1 / (0.001 * std::max(5.f, p.decayMs) * fs));
        const double att = 1 - exp(-1 / (0.0015 * fs));
        const double fR = exp(-1 / (0.012 * fs)), sA = 1 - exp(-1 / (0.030 * fs)), sR = 1 - exp(-1 / (0.120 * fs));

        for (int i = 0; i < n; ++i) {
            gIn += sm * (tIn - gIn); gOut += sm * (tOut - gOut); gAir += sm * (tAir - gAir);
            gMix += sm * (tMix - gMix); gDrive += sm * (tDrive - gDrive);
            gCut += sm * (tCut - gCut); gRes += sm * (p.reso - gRes); gAn += sm * (p.analog - gAn);

            if (p.mono && channels > 1) { float m = 0.5f * (io[0][i] + io[1][i]); io[0][i] = io[1][i] = m; }

            // Cada golpe dispara el barrido del filtro, igual en ambos canales
            double pk = 0;
            for (int c = 0; c < channels; ++c) pk = std::max(pk, (double)fabs(io[c][i]));
            fast = std::max(pk, fast * fR);
            slow += (fast > slow ? sA : sR) * (fast - slow);
            if (hold > 0) --hold;
            else if (fast > 0.004 && fast > slow * 1.7) { target = 1; hold = (int)(0.06 * fs); }
            if (target > 0.5) { env += att * (1.05 - env); if (env >= 1) { env = 1; target = 0; } }
            else env *= dec;
            // Barrido como el medido: exponencial en Hz desde el pico hasta el corte
            const double base = exp2(gCut), top = std::min(19000.0, base * exp2(p.move));
            const double hz = std::clamp(base + (top - base) * env, 40.0, 19000.0);
            const double g0 = tan(kPi * hz / fsOs);
            // el ruido acompana a la senal: en silencio el plugin queda mudo
            noiseAmp += 0.002 * (gAn * 1.1 / 2048 * std::min(1.0, fast / 0.01) - noiseAmp);
            const double k = 4.1 * gRes, comp = 1 + 0.5 * k;

            for (int c = 0; c < channels; ++c) {
                Chan& s = ch[(size_t)c];
                const double x = io[c][i];
                // deriva lenta del filtro y tolerancia entre canales
                s.drift += (s.rnd() * 14 - s.drift) * (2 * kPi * 0.5 / fs);
                const double g = g0 * (1 + gAn * (s.drift + (c ? 0.012 : -0.012)));
                // Aire: separa los agudos con fase lineal antes de ensuciar
                s.airHist.push(x);
                const double* h = s.airHist.data();
                double low = 0;
                for (int j = 0; j < kAir; ++j) low += airFir[(size_t)j] * h[j];
                const double centre = h[kAir / 2], high = centre - low;
                s.dry.push(centre); s.high.push(high);
                const double toSp = centre - std::min(gAir, 1.0) * high;

                s.up.push(toSp * gIn);
                const double* u = s.up.data();
                for (int o = 0; o < os; ++o) {
                    double v = 0;
                    for (int j = 0; j < kTaps; ++j) v += fir[(size_t)(j * os + o)] * u[j];
                    s.down.push(tick(s, v * os, g, k, comp));
                }
                const double* q = s.down.data();
                double wet = 0;
                for (int j = 0; j < kTaps * os; ++j) wet += fir[(size_t)j] * q[j];
                // sin continua
                const double y = wet - s.dcX + (1 - 2 * kPi * 8 / fs) * s.dcY;
                s.dcX = wet; s.dcY = y;
                wet = y / std::max(1.0, std::pow(gIn, 0.7)) + gAir * s.high.data()[wetDelay];
                io[c][i] = (float)(gOut * (gMix * wet + (1 - gMix) * s.dry.data()[wetDelay]));
            }
        }
    }

private:
    static constexpr int kTaps = 48, kAir = 129;
    static constexpr double kBias = 0.03; // leve asimetria del filtro
    struct Chan {
        Ring up, down, airHist, dry, high;
        Cheby aa, out[2];
        Ladder2044 vcf;
        Biquad round;
        double body = 0, drift = 0;
        unsigned seed = 1;
        double rnd() { seed = seed * 1664525u + 1013904223u; return (int)seed / 2147483648.0; }
        double h[4] = {}, capPh = 0, dacPh = 0, cap = 0, capOld = 0, dac = 0, pend = 0, dcX = 0, dcY = 0;
    };

    static double softIn(double x) { // preamplificador: limpio hasta -3 dB y despues redondea
        const double a = fabs(x);
        if (a < 0.7) return x;
        return std::copysign(0.7 + 0.3 * tanh((a - 0.7) / 0.3), x);
    }

    double vcf(Chan& s, double x, double g, double k, double comp) const {
        return (s.vcf.run(x * gDrive * comp + kBias, g, k) - kBias / (1 + k)) / gDrive;
    }

    // Etapa de entrada: satura el cuerpo y deja pasar los agudos sin ensuciarlos,
    // con algo de asimetria para que domine el segundo armonico
    double warm(Chan& s, double x) const {
        if (gAn < 1e-3) return x;
        s.body += bodyK * (x - s.body);
        const double d = 0.9 * gAn, b = 0.35 * gAn, tb = tanh(b);
        return x - s.body + (tanh(d * s.body + b) - tb) / (d * (1 - tb * tb));
    }

    // Muestra que sale al DAC: repetida tal cual (roto) o acercada a la interpolada (suave)
    double held(const Chan& s) const {
        if (!p.gradual || mugreNow <= 0 || mugreNow >= 8) return s.cap;
        const double w = 0.1 * pow(10, mugreNow / 8.0), v = w * s.cap + (1 - w) * (s.capOld + (s.cap - s.capOld) * s.capPh);
        return std::floor(v * 2048 + 0.5) / 2048;
    }

    double tick(Chan& s, double x, double g, double k, double comp) {
        double y = warm(s, x);
        if (p.filterOn && p.filterPre) y = vcf(s, y, g, k, comp);
        if (p.spOn) {
            const double f = s.aa.run(softIn(y));
            s.h[3] = s.h[2]; s.h[2] = s.h[1]; s.h[1] = s.h[0]; s.h[0] = f;
            // Muestreo: con Mugre el disco entra acelerado, o sea que a tiempo
            // real se capturan menos muestras por segundo
            const double capInc = kSampleRate / ratio / fsOs;
            const double before = s.capPh;
            s.capPh += capInc;
            if (s.capPh >= 1) {
                s.capPh -= 1;
                const double t = std::clamp((1 - before) / capInc, 0.0, 1.0); // entre h[2] y h[1]
                const double a = s.h[3], b = s.h[2], c = s.h[1], d = s.h[0];
                const double v = s.rnd() * 1.732 * noiseAmp + b + 0.5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
                s.capOld = s.cap;
                s.cap = std::clamp(std::floor(v * 2048 + 0.5), -2048.0, 2047.0) / 2048; // 12 bits, sin dither
            }
            // DAC a 26,04 kHz fijos: repite la ultima muestra (drop-sample).
            // Escalon con polyBLEP para no agregar aliasing propio del plugin.
            const double inc = kSampleRate / fsOs;
            const double b4 = s.dacPh;
            double out = s.pend, now = s.dac;
            s.dacPh += inc;
            if (s.dacPh >= 1) {
                s.dacPh -= 1;
                const double t = std::clamp((1 - b4) / inc, 0.0, 1.0), next = held(s), step = next - s.dac;
                const double r = 1 - t; // tiempo transcurrido desde el escalon
                out += step * 0.5 * r * r;
                s.dac = next;
                now = s.dac - step * 0.5 * t * t;
            }
            s.pend = now;
            y = out;
        }
        if (p.filterOn) {
            if (p.channel == 0) { if (!p.filterPre) y = vcf(s, y, g, k, comp);
            } else if (p.channel < 3) y = s.out[p.channel - 1].run(y);
        }
        const double ro = s.round.run(y);
        return y + std::min(gAn, 1.0) * (ro - y);
    }
    void setMugre(int m) {
        mugreNow = m; ratio = exp2(m / 12.0);
        for (auto& c : ch) c.aa.design(11, 0.1, 12600 / ratio, fsOs);
        if (ch.empty()) return;
        auto d = [&](double r) { return ch[0].aa.delay(800, fsOs) / os + 0.5 * r * fs / kSampleRate + 2.0 / os; };
        const double now = d(ratio);
        if (m == 0) analogDelay0 = now;
        else if (analogDelay0 == 0) { Cheby t; t.design(11, 0.1, 12600, fsOs); analogDelay0 = t.delay(800, fsOs) / os + 0.5 * fs / kSampleRate + 2.0 / os; }
        wetDelay = std::clamp((int)lround((kTaps * os - 1) / (double)os + now), 0, 1000);
    }
    void setAir(float f) { airNow = f; lowpassFir(airFir, kAir, std::min(0.45, f / fs), 5.0); }
    int baseDelay() const { return kAir / 2 + (int)lround((kTaps * os - 1) / (double)os); }

    Params p;
    double fs = 48000, fsOs = 192000, ratio = 1, analogDelay0 = 0;
    int os = 4, mugreNow = -1, wetDelay = 0, hold = 0;
    float airNow = -1;
    bool first = true;
    double env = 0, target = 0, fast = 0, slow = 0;
    double gIn = 1, gOut = 1, gAir = 0, gMix = 1, gDrive = 0.4, gCut = 13, gRes = 0, gAn = 0, bodyK = 0, noiseAmp = 0;
    std::vector<double> fir, airFir;
    std::vector<Chan> ch;
};
} // namespace sp
