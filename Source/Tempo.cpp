#include <juce_audio_utils/juce_audio_utils.h>
#include <BinaryData.h>
#include "LoopTools.h"
#include "TempoTracker.h"
using namespace juce;
static const Colour cBody(0xff3d2413), cPanel(0xff52341f), cDim(0xffbf9f86), cDark(0xff1c0f07);
#include "Look.h"
#include "AudioFiles.h"

struct Song : ReferenceCountedObject { // todo lo que se sabe del sample cargado
    using Ptr = ReferenceCountedObjectPtr<Song>; String path; Audio a; std::vector<float> peaks; beat::Tracker tracker; beat::Track t; int serial = 0;
    double secs() const { return a.ch[0].size() / a.fs; }
};
struct KeyInfo { int key = -1, alt = -1; float conf = 0, cents = 0; };
static KeyInfo keyOf(const Audio& a, double from, double to, const std::atomic<bool>* quit) {
    auto d = std::make_unique<sp::KeyDetector>(); d->prepare(a.fs); d->keep = 1; const size_t i0 = (size_t)jmax(0., from * a.fs), i1 = (size_t)jmin((double)a.ch[0].size(), to * a.fs), step = (size_t)(a.fs / 6); sp::KeyResult k; const int turns = to - from < 8 ? 3 : 1; size_t c = 0;
    for (int r = 0; r < turns; ++r) for (size_t i = i0; i < i1; ++i) { d->push(.5f * (a.ch[0][i] + a.ch[1][i])); if (++c % step == 0) { k = d->analyse(); if (quit && *quit) break; } }
    KeyInfo o; if (k.ok) { o.key = k.key[0]; o.alt = k.key[1]; o.conf = k.confidence; o.cents = k.cents; } return o;
}

class Proc : public AudioProcessor, private Timer, private Thread {
public:
    Proc() : AudioProcessor(BusesProperties().withOutput("Salida", AudioChannelSet::stereo())), Thread("Mugre tempo"), st(*this, nullptr, "MUGRETEMPO", layout()) { vol = st.getRawParameterValue("volumen"); click = st.getRawParameterValue("clic"); startThread(); startTimerHz(20); }
    ~Proc() override { quit = true; stopTimer(); signalThreadShouldExit(); notify(); stopThread(20000); }
    static AudioProcessorValueTreeState::ParameterLayout layout() { AudioProcessorValueTreeState::ParameterLayout l; l.add(std::make_unique<AudioParameterFloat>(ParameterID("volumen", 1), "Volumen", NormalisableRange<float>(-30, 6, .1f), 0.f, AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB"; }).withValueFromStringFunction([](const String& s) { return s.getFloatValue(); }))); l.add(std::make_unique<AudioParameterBool>(ParameterID("clic", 1), "Clic", true)); return l; }
    // --- hilo de la ventana
    void load(const File& f) { playing = false; path = f.getFullPathName(); s0 = s1 = -1; one = 0; song = nullptr; straight = nullptr; key = {}; Job j; j.kind = 1; j.path = path; push(j); }
    void retrack(double m, double hint = 0) { if (!song || song->t.beats.size() < 4) return; Job j; j.kind = 2; j.song = song; j.bpm = hint > 0 ? hint : song->t.all.bpm * m; j.exact = hint <= 0; if (j.bpm < 30 || j.bpm > 260) return; if (hint <= 0 && s0 >= 0) { keep0 = song->t.beats[(size_t)s0]; keep1 = song->t.beats[(size_t)s1]; } push(j); }
    void select(int a, int b) { if (!song) return; const int n = (int)song->t.beats.size(); if (a > b) std::swap(a, b); a = jlimit(0, jmax(0, n - 2), a); b = jlimit(a + 1, jmax(a + 1, n - 1), b); if (n < 3) return; s0 = a; s1 = b; changed(true); }
    void all() { s0 = s1 = -1; changed(true); }
    void changed(bool newKey) { straight = nullptr; ++view; if (song) { if (newKey) askKey(); if (straightOn) askStraight(); } publish(); }
    beat::Fit fitNow() const { return s0 >= 0 ? beat::fit(song->t.beats, (size_t)s0, (size_t)s1) : song->t.all; }
    double bpmNow() const { if (!song || song->t.beats.size() < 4) return 0; if (s0 < 0) return song->t.all.bpm; const auto& b = song->t.beats; return 60. * (s1 - s0) / (b[(size_t)s1] - b[(size_t)s0]); } // para un recorte manda el largo real
    double from() const { return s0 >= 0 ? song->t.beats[(size_t)s0] : 0; }
    double to() const { return s0 >= 0 ? song->t.beats[(size_t)s1] : song->secs(); }
    double target() const { const double b = bpmNow(); return mode == 1 ? std::round(b) : mode == 2 ? hostBpm.load() : b; }
    void setStraight(bool on) { straightOn = on; changed(false); }
    void askStraight() { Job j; j.kind = 4; j.song = song; const auto& b = song->t.beats; if (b.size() < 4) return; j.beats.assign(b.begin() + jmax(0, s0), s0 >= 0 ? b.begin() + s1 + 1 : b.end()); j.bpm = askedTarget = target(); busyStraight = true; push(j); }
    File exportFile() {
        if (!song) return {}; auto d = File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Mugre Tempo"); d.createDirectory(); const bool s = straightOn && straight; const double b = s ? askedTarget : bpmNow(); auto name = File::createFileWithoutCheckingPath(path).getFileNameWithoutExtension();
        auto f = d.getChildFile(File::createLegalFileName(name + " - " + (key.key >= 0 ? shortKey(key.key) + " " : String()) + String(b, 2) + "bpm") + " " + String(Time::getCurrentTime().toMilliseconds() % 100000) + ".wav"); const auto& c = s ? straight->ch : song->a.ch; const size_t a = s ? 0 : (size_t)(from() * song->a.fs), n = s ? c[0].size() : jmin(c[0].size(), (size_t)std::llround(to() * song->a.fs)) - a; const float* p[2] = {c[0].data() + a, c[1].data() + a};
        if (auto o = f.createOutputStream()) { WavAudioFormat w; if (std::unique_ptr<AudioFormatWriter> r{w.createWriterFor(o.get(), song->a.fs, 2, 24, {}, 0)}) { o.release(); r->writeFromFloatArrays(p, 2, (int)n); } } return f;
    }
    void start() { if (!song) return; playing = !playing; restart = true; }
    void playFrom(double sec) { jump = sec; playing = true; }
    AudioProcessorValueTreeState st; String path; Song::Ptr song; Clip::Ptr straight; KeyInfo key; int s0 = -1, s1 = -1, one = 0, mode = 0, view = 0; bool straightOn = false, busyStraight = false, busyKey = false; std::atomic<bool> playing{false}, loading{false}, failed{false}; std::atomic<double> hostBpm{90}, cursor{-1}; double askedTarget = 0;

    // --- audio
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { auto o = l.getMainOutputChannelSet(); return o == AudioChannelSet::stereo() || o == AudioChannelSet::mono(); }
    void processBlock(AudioBuffer<float>& b, MidiBuffer& m) override {
        ScopedNoDenormals nd; b.clear(); m.clear(); { const SpinLock::ScopedTryLockType l(swap); if (l.isLocked() && hasNext) { std::swap(live, next); hasNext = false; } } double ppq = 0; bool host = false; if (auto* h = getPlayHead()) if (auto p = h->getPosition()) { if (auto t = p->getBpm()) if (*t > 20) hostBpm = *t; if (auto q = p->getPpqPosition()) { ppq = *q; host = p->getIsPlaying(); } }
        const bool on = playing && live.a != nullptr; if (!on && gain < .001f) { gain = 0; cursor = -1; return; } if (!live.a) return; const double fs = getSampleRate(), len = live.to - live.from; if (len < .05) return; if (restart.exchange(false)) pos = 0; const double jp = jump.exchange(-1); if (jp >= 0) pos = jlimit(0., len - .01, jp - live.from);
        if (host && live.sync && on) { pos = std::fmod(ppq * 60 / hostBpm, len); if (pos < 0) pos += len; } if (pos >= len) pos = 0; const int n = b.getNumSamples(); const float g = Decibels::decibelsToGain(vol->load()), cg = click->load() > .5f ? .35f : 0.f; float* L = b.getWritePointer(0); float* R = b.getNumChannels() > 1 ? b.getWritePointer(1) : nullptr; const auto& bt = live.beats; size_t bi = (size_t)(std::upper_bound(bt.begin(), bt.end(), live.from + pos - 1e-6) - bt.begin());
        for (int i = 0; i < n; ++i) {
            gain += ((on ? 1.f : 0.f) - gain) * .004f; const double t = live.from + pos, p = t * live.fs; const size_t k = (size_t)p; float l = 0, r = 0; if (k + 1 < live.a[0].size()) { const float f = (float)(p - (double)k); l = live.a[0][k] + f * (live.a[0][k + 1] - live.a[0][k]); r = live.a[1][k] + f * (live.a[1][k + 1] - live.a[1][k]); }
            if (bi < bt.size() && t >= bt[bi]) { tick = 1; accent = ((int)bi - live.one) % 4 == 0; tph = 0; ++bi; } float c = 0; if (tick > .001f) { tph += 2 * MathConstants<double>::pi * (accent ? 1900 : 1250) / fs; c = cg * tick * (float)std::sin(tph); tick *= (float)std::exp(-1 / (.012 * fs)); }
            l = gain * (g * l + c); r = gain * (g * r + c); auto lim = [](float x) { const float a = std::abs(x); return a < .85f ? x : std::copysign(.85f + .14f * std::tanh((a - .85f) / .14f), x); }; if (R) { L[i] = lim(l); R[i] = lim(r); } else L[i] = lim(.5f * (l + r)); pos += 1 / fs; if (pos >= len) { pos -= len; bi = (size_t)(std::lower_bound(bt.begin(), bt.end(), live.from + pos - 1e-3) - bt.begin()); }
        }
        cursor = live.straight ? pos / len : live.from + pos;
    }
    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Mugre Tempo"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& m) override { auto s = st.copyState(); s.setProperty("archivo", path, nullptr); s.setProperty("s0", song && s0 >= 0 ? song->t.beats[(size_t)s0] : -1., nullptr); s.setProperty("s1", song && s0 >= 0 ? song->t.beats[(size_t)s1] : -1., nullptr); s.setProperty("uno", one, nullptr); s.setProperty("bpm", song ? song->t.all.bpm : 0., nullptr); s.setProperty("modo", mode, nullptr); if (auto x = s.createXml()) copyXmlToBinary(*x, m); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) if (x->hasTagName(st.state.getType())) { auto t = ValueTree::fromXml(*x); st.replaceState(t); mode = t.getProperty("modo", 0); const String p = t.getProperty("archivo", ""); if (p.isNotEmpty() && File(p).existsAsFile()) { load(File(p)); one = t.getProperty("uno", 0); keep0 = t.getProperty("s0", -1.); keep1 = t.getProperty("s1", -1.); wantBpm = t.getProperty("bpm", 0.); } } }
private:
    struct Job { int kind = 0; String path; Song::Ptr song; double bpm = 0, a = 0, b = 0; bool exact = true; std::vector<double> beats; int ticket = 0; };
    struct Live { ReferenceCountedObjectPtr<ReferenceCountedObject> hold; const std::vector<float>* a = nullptr; double fs = 44100, from = 0, to = 0; std::vector<double> beats; int one = 0; bool straight = false, sync = false; };
    void push(Job j) { { const ScopedLock l(jobs); if (j.kind == 1) { queue.clear(); loading = true; failed = false; ++generation; } else queue.erase(std::remove_if(queue.begin(), queue.end(), [&](const Job& q) { return q.kind == j.kind; }), queue.end()); j.ticket = ++tickets[j.kind]; queue.push_back(std::move(j)); } notify(); }
    void askKey() { Job j; j.kind = 3; j.song = song; j.a = from(); j.b = to(); busyKey = true; push(j); }
    void publish() { // entrega al audio lo que tiene que sonar
        Live v; if (song) { if (straightOn && straight) { v.hold = straight.get(); v.a = straight->ch.data(); v.fs = straight->fs; v.from = 0; v.to = straight->ch[0].size() / straight->fs; const double q = 60 / askedTarget; for (double t = 0; t < v.to - q * .3; t += q) v.beats.push_back(t); v.one = s0 >= 0 ? ((one - s0) % 4 + 4) % 4 : one; v.straight = true; v.sync = mode == 2; } else { v.hold = song.get(); v.a = song->a.ch.data(); v.fs = song->a.fs; v.from = from(); v.to = to(); v.beats = song->t.beats; v.one = one; } }
        const SpinLock::ScopedLockType l(swap); std::swap(next, v); hasNext = true;
    }
    void timerCallback() override {
        std::vector<Result> r; { const ScopedLock l(jobs); std::swap(r, results); }
        for (auto& q : r) {
            if (q.gen != generation) continue;
            if (q.kind == 1 || q.kind == 2) { song = q.song; s0 = s1 = -1; if (keep0 >= 0 && song && song->t.beats.size() > 3) { auto near = [&](double t) { const auto& b = song->t.beats; return (int)(std::min_element(b.begin(), b.end(), [t](double x, double y) { return std::abs(x - t) < std::abs(y - t); }) - b.begin()); }; s0 = near(keep0); s1 = jmax(s0 + 1, near(keep1)); if (s1 >= (int)song->t.beats.size()) s0 = s1 = -1; } keep0 = keep1 = -1; const double w = wantBpm; wantBpm = 0; changed(true); if (w > 0 && song && std::abs(song->t.all.bpm / w - 1) > .2) { if (s0 >= 0) { keep0 = from(); keep1 = to(); } retrack(w / song->t.all.bpm); } }
            else if (q.kind == 3 && q.last) { key = q.key; busyKey = false; ++view; }
            else if (q.kind == 4 && q.last) { straight = q.clip; busyStraight = false; ++view; publish(); }
        }
        if (straightOn && song && mode == 2 && !busyStraight && std::abs(target() - askedTarget) > .005) changed(false);
    }
    struct Result { int kind = 0, gen = 0; Song::Ptr song; KeyInfo key; Clip::Ptr clip; bool last = true; };
    void run() override {
        while (!threadShouldExit()) {
            Job j; int gen; { const ScopedLock l(jobs); if (!queue.empty()) { j = std::move(queue.front()); queue.erase(queue.begin()); } gen = generation; } if (j.kind == 0) { wait(-1); continue; } Result r; r.kind = j.kind; r.gen = gen;
            if (j.kind == 1) { Song::Ptr s = new Song(); s->path = j.path; s->a = loadAudio(File(j.path), 900); if (s->a.ok()) { const auto m = mono(s->a); double hint = 0; int k; readName(File(j.path).getFileNameWithoutExtension(), hint, k); if (s->tracker.prepare(m, s->a.fs, &quit)) s->t = s->tracker.follow(s->tracker.guess(hint)); s->peaks.assign(m.size() / 256 + 1, 0.f); for (size_t i = 0; i < m.size(); ++i) s->peaks[i / 256] = jmax(s->peaks[i / 256], std::abs(m[i])); r.song = s; } else failed = true; }
            else if (j.kind == 2) { Song::Ptr s = new Song(); s->path = j.song->path; s->a = j.song->a; s->peaks = j.song->peaks; s->tracker = j.song->tracker; s->t = s->tracker.follow(j.exact ? j.bpm : s->tracker.guess(j.bpm)); r.song = s; }
            else if (j.kind == 3) r.key = keyOf(j.song->a, j.a, j.b, &quit);
            else { r.clip = new Clip(); r.clip->fs = j.song->a.fs; r.clip->beats = (double)j.beats.size() - 1; r.clip->ch = loop::straighten(j.song->a.ch, j.song->a.fs, j.beats, j.song->a.fs * 60 / j.bpm, &quit); }
            const ScopedLock l(jobs); if (j.kind == 1 && gen == generation) loading = false; r.last = j.ticket == tickets[j.kind]; results.push_back(std::move(r));
        }
    }
    std::atomic<float>*vol, *click; CriticalSection jobs; SpinLock swap; std::vector<Job> queue; std::vector<Result> results; int tickets[5] = {}; std::atomic<int> generation{0}; std::atomic<bool> quit{false}, restart{false}; std::atomic<double> jump{-1}; Live live, next; bool hasNext = false; double pos = 0, tph = 0, keep0 = -1, keep1 = -1, wantBpm = 0; float gain = 0, tick = 0; bool accent = false;
};

struct Roll : Component, private ScrollBar::Listener { // onda con los pulsos; se acerca con la rueda
    Proc& p; ScrollBar bar{false}; double a = 0, b = 1; int bars = 4, down = -1; bool moved = false; Song* last = nullptr;
    Roll(Proc& q) : p(q) { bar.setAutoHide(false); bar.setColour(ScrollBar::thumbColourId, cDim.withAlpha(.6f)); bar.addListener(this); addAndMakeVisible(bar); }
    static constexpr int kTempo = 46;
    void resized() override { bar.setBounds(0, getHeight() - 12, getWidth(), 12); }
    void sync() { if (p.song.get() != last) { const bool same = last && p.song && p.song->path == lastPath; last = p.song.get(); if (last) { lastPath = last->path; if (!same) { a = 0; b = last->secs(); } } } if (last) { bar.setRangeLimits(0, last->secs(), dontSendNotification); bar.setCurrentRange(a, b - a, dontSendNotification); } }
    double x2t(double x) const { return a + x / getWidth() * (b - a); } float t2x(double t) const { return (float)((t - a) / (b - a) * getWidth()); }
    void zoom(double at, double k) { if (!last) return; const double D = last->secs(), w = jlimit(jmin(2., D), D, (b - a) * k), f = (at - a) / (b - a); a = jlimit(0., D - w, at - f * w); b = a + w; sync(); repaint(); }
    void frameSel() { if (!last || p.s0 < 0) return; const double l = p.to() - p.from(), D = last->secs(); a = jmax(0., p.from() - l * .15); b = jmin(D, p.to() + l * .15); sync(); }
    void scrollBarMoved(ScrollBar*, double s) override { const double w = b - a; a = s; b = s + w; repaint(); }
    void mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w) override { if (!last) return; if (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY)) { const double d = -(w.deltaX + w.deltaY) * (b - a) * .4, W = b - a; a = jlimit(0., last->secs() - W, a + d); b = a + W; sync(); repaint(); } else zoom(x2t(e.x), std::pow(.5, w.deltaY * 1.6)); }
    int near(double t) const { const auto& v = last->t.beats; return (int)(std::min_element(v.begin(), v.end(), [t](double x, double y) { return std::abs(x - t) < std::abs(y - t); }) - v.begin()); }
    void mouseDown(const MouseEvent& e) override { moved = false; down = last && last->t.beats.size() > 3 ? near(x2t(e.x)) : -1; }
    void mouseDrag(const MouseEvent& e) override { if (down < 0 || (!moved && e.getDistanceFromDragStart() < 5)) return; moved = true; const int k = near(x2t(jlimit(0, getWidth(), e.x))); if (k != down) { lo = jmin(k, down); hi = jmax(k, down); repaint(); } }
    void mouseUp(const MouseEvent& e) override { if (down < 0) return; if (moved) { if (hi > lo) p.select(lo, hi); lo = hi = -1; } else { const auto& v = last->t.beats; const double t = x2t(e.x); int k = (int)(std::upper_bound(v.begin(), v.end(), t) - v.begin()) - 1; k -= (((k - p.one) % 4) + 4) % 4; if (k < 0) k += 4; if (bars > 0) p.select(k, k + bars * 4); else p.playFrom(t); } }
    void paint(Graphics& g) override {
        const int W = getWidth(), H = getHeight() - 14, wh = H - kTempo; g.setColour(cLcd); g.fillRoundedRectangle(0, 0, (float)W, (float)H, 5); if (!last) { g.setColour(cAmber.withAlpha(.75f)); g.setFont(FontOptions(18.f, Font::bold)); g.drawText(p.loading ? u8("Escuchando el sample...") : p.failed ? u8("No pude abrir ese archivo") : u8("Arrastrá tu sample acá"), 0, 0, W, H, Justification::centred); return; }
        const auto& v = last->t.beats; const bool dragSel = lo >= 0; const double q0 = dragSel ? v[(size_t)lo] : p.s0 >= 0 ? p.from() : -1, q1 = dragSel ? v[(size_t)hi] : p.s0 >= 0 ? p.to() : -1; if (q0 >= 0) { g.setColour(cAmber.withAlpha(.16f)); g.fillRect(t2x(q0), 0.f, t2x(q1) - t2x(q0), (float)H); }
        const double spb = 256 / last->a.fs; float mx = .02f; for (float z : last->peaks) mx = jmax(mx, z); for (int x = 0; x < W; ++x) { const size_t i0 = (size_t)jmax(0., x2t(x) / spb), i1 = jmin(last->peaks.size(), (size_t)(x2t(x + 1) / spb) + 1); float m = 0; for (size_t i = i0; i < i1; ++i) m = jmax(m, last->peaks[i]); const double t = x2t(x); g.setColour(cAmber.withAlpha(q0 < 0 || (t >= q0 && t <= q1) ? .85f : .38f)); const float h = jmax(1.f, m / mx * (wh - 16)); g.fillRect((float)x, (wh - h) / 2 + 4, 1.f, h); }
        const double ppb = v.size() > 1 ? (v.back() - v.front()) / (v.size() - 1) / (b - a) * W : 0; for (size_t i = 0; i < v.size(); ++i) { const float x = t2x(v[i]); if (x < -2 || x > W + 2) continue; const int k = (int)i - p.one; const bool bar = ((k % 4) + 4) % 4 == 0; if (!bar && ppb < 5) continue; if (bar && ppb * 4 < 5 && ((k / 4) & 3)) continue; g.setColour(Colours::white.withAlpha(bar ? .75f : .28f)); g.fillRect(x, bar ? 0.f : 14.f, bar ? 1.5f : 1.f, (float)wh - (bar ? 0 : 14)); if (bar && ppb > 9) { g.setFont(FontOptions(10.f)); g.drawText(String(k / 4 + 1), (int)x + 3, 0, 30, 12, Justification::left); } }
        g.setColour(cDark.withAlpha(.7f)); g.fillRect(0, wh, W, kTempo); if (v.size() > 3) { const float mid = (float)last->t.all.bpm, span = jmax(1.f, (float)jmax(last->t.hi - mid, mid - last->t.lo) * 1.15f); auto y = [&](float z) { return wh + kTempo / 2.f - (z - mid) / span * (kTempo / 2.f - 5); }; g.setColour(cDim.withAlpha(.4f)); g.fillRect(0.f, y(mid), (float)W, 1.f); Path c; bool st = false; for (size_t i = 0; i < v.size(); ++i) { const float x = t2x(v[i]), yy = y(last->t.curve[i]); if (!st) { c.startNewSubPath(x, yy); st = true; } else c.lineTo(x, yy); } g.setColour(Colour(0xff8fd070)); g.strokePath(c, PathStrokeType(2)); g.setColour(cDim); g.setFont(FontOptions(11.f)); g.drawText(u8("tempo: arriba apura, abajo se atrasa"), 6, wh + 1, 260, 13, Justification::left); g.drawText(String(mid + span, 1), W - 60, wh + 1, 55, 13, Justification::right); g.drawText(String(mid - span, 1), W - 60, H - 14, 55, 13, Justification::right); }
        const double c = p.cursor; if (c >= 0) { const double t = p.straightOn && p.straight ? p.from() + c * (p.to() - p.from()) : c; g.setColour(Colours::white); g.fillRect(t2x(t) - 1, 0.f, 2.f, (float)H); }
    }
    int lo = -1, hi = -1; String lastPath;
};

struct Panel : Component, FileDragAndDropTarget { // 960 x 560
    Panel(Proc& pr) : p(pr), roll(pr) {
        roll.setBounds(24, 226, 912, 196); addAndMakeVisible(roll); btn("Elegir sample", 24, 436, 122, 32, [this] { browse(); }); play = btn("Escuchar", 152, 436, 100, 32, [this] { p.start(); }); tog(ck, "Clic", 258, 440, 64); ca = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(p.st, "clic", ck);
        btn("÷2", 338, 436, 46, 32, [this] { p.retrack(.5); }); btn("×2", 388, 436, 46, 32, [this] { p.retrack(2); }); btn("Mover el 1", 440, 436, 100, 32, [this] { p.one = (p.one + 1) % 4; p.changed(false); });
        const char* c[] = {"1 compás", "2 compases", "4 compases", "8 compases", "El clic reproduce"}; for (int i = 0; i < 5; ++i) len.addItem(u8(c[i]), i + 1); len.setSelectedId(3, dontSendNotification); len.onChange = [this] { static const int n[] = {1, 2, 4, 8, 0}; roll.bars = n[len.getSelectedId() - 1]; }; len.setBounds(646, 437, 150, 30); addAndMakeVisible(len); btn("Todo", 804, 436, 62, 32, [this] { p.all(); }); btn("Ver", 872, 436, 64, 32, [this] { roll.frameSel(); });
        tog(sx, "Enderezar", 24, 492, 108); sx.setClickingTogglesState(true); sx.setToggleState(p.straightOn, dontSendNotification); sx.onClick = [this] { p.setStraight(sx.getToggleState()); }; const char* m[] = {"a su promedio", "al número redondo", "al tempo de FL"}; for (int i = 0; i < 3; ++i) md.addItem(u8(m[i]), i + 1); md.setSelectedId(p.mode + 1, dontSendNotification); md.onChange = [this] { p.mode = md.getSelectedId() - 1; p.changed(false); }; md.setBounds(140, 491, 176, 28); addAndMakeVisible(md);
        drag.file = [this] { return p.exportFile(); }; drag.setBounds(560, 484, 296, 44); addAndMakeVisible(drag); copy = btn("Copiar", 392, 178, 72, 26, [this] { if (p.bpmNow() > 0) SystemClipboard::copyTextToClipboard(String(p.bpmNow(), 3)); });
        big.setBounds(40, 98, 260, 68); big.setFont(FontOptions(60.f, Font::bold)); big.setColour(Label::textColourId, cAmber); big.setEditable(false, true); big.setTooltip(u8("Doble clic para decirle el tempo aproximado")); big.onTextChange = [this] { const double b = big.getText().replaceCharacter(',', '.').getDoubleValue(); if (b >= 30 && b <= 260) p.retrack(1, b); seen = -1; }; addAndMakeVisible(big);
        vs.setSliderStyle(Slider::RotaryHorizontalVerticalDrag); vs.setTextBoxStyle(Slider::TextBoxBelow, false, 66, 16); vs.setBounds(872, 472, 62, 74); addAndMakeVisible(vs); va = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(p.st, "volumen", vs); vs.setDoubleClickReturnValue(true, 0); setSize(960, 560);
    }
    TextButton* btn(const char* n, int x, int y, int w, int h, std::function<void()> f) { auto* b = bs.add(new TextButton(u8(n))); b->setBounds(x, y, w, h); b->onClick = std::move(f); b->setColour(TextButton::buttonColourId, cDark); b->setColour(TextButton::textColourOffId, cCream); addAndMakeVisible(b); return b; }
    void tog(ToggleButton& b, const char* n, int x, int y, int w) { b.setButtonText(u8(n)); b.setBounds(x, y, w, 26); addAndMakeVisible(b); }
    void browse() { chooser = std::make_unique<FileChooser>(u8("Elegí el sample"), File(), "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff"); chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this](const FileChooser& c) { if (c.getResult() != File()) p.load(c.getResult()); }); }
    bool isInterestedInFileDrag(const StringArray&) override { return true; }
    void filesDropped(const StringArray& f, int, int) override { for (auto& s : f) if (File(s).existsAsFile()) { p.load(File(s)); break; } }
    void refresh() {
        roll.sync(); const bool pl = p.playing; play->setButtonText(pl ? "Parar" : "Escuchar"); play->setColour(TextButton::buttonColourId, pl ? cAmber : cDark); play->setColour(TextButton::textColourOffId, pl ? cDark : cCream); const double b = p.bpmNow(); if (!big.isBeingEdited()) big.setText(b > 0 ? String(b, 2) : String("--"), dontSendNotification);
        const bool rdy = p.song && (!p.straightOn || (p.straight && !p.busyStraight)); const String t = !p.song ? u8("Cargá un sample") : !rdy ? u8("Enderezando...") : p.straightOn ? u8("Arrastrá enderezado a ") + String(p.askedTarget, 2) : p.s0 >= 0 ? u8("Arrastrá el recorte a FL") : u8("Arrastrá el sample a FL"); if (rdy != drag.ready || t != drag.text) { drag.ready = rdy; drag.text = t; drag.repaint(); }
        if (seen != p.view || p.loading != wasLoading) { seen = p.view; wasLoading = p.loading; repaint(); } else roll.repaint();
    }
    void paint(Graphics& g) override {
        g.fillAll(cBody); drawLogo(g, logo); g.setColour(cCream); g.setFont(FontOptions(34.f, Font::bold)); g.drawText("MUGRE", 38, 18, 130, 40, Justification::left); g.setColour(cAmber); g.drawText("TEMPO", 172, 18, 140, 40, Justification::left); g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText("0.1", 304, 32, 40, 20, Justification::left);
        if (p.path.isNotEmpty()) g.drawText(File::createFileWithoutCheckingPath(p.path).getFileNameWithoutExtension(), 360, 32, 460, 20, Justification::left); g.setColour(cLcd); g.fillRoundedRectangle(24, 92, 452, 122, 6); g.fillRoundedRectangle(484, 92, 452, 122, 6); const bool ok = p.song && p.song->t.beats.size() > 3; g.setColour(cAmber.withAlpha(.7f)); g.setFont(FontOptions(15.f, Font::bold)); g.drawText("BPM", 304, 138, 40, 20, Justification::left);
        if (ok) { const auto& t = p.song->t; const auto f = p.fitNow(); g.setFont(FontOptions(13.f)); g.drawText(u8("± ") + String(jmax(.01, f.plusMinus), 2), 344, 138, 70, 20, Justification::left); g.setColour(cCream); g.setFont(FontOptions(15.f)); g.drawText(p.s0 >= 0 ? u8("del recorte · ") + len16(p.s1 - p.s0) : t.steady ? u8("Tempo parejo, no se mueve") : u8("Se mueve: entre ") + String(t.lo, 1) + " y " + String(t.hi, 1), 44, 166, 345, 20, Justification::left); g.setColour(t.conf < .3f ? Colour(0xffe0704a) : cDim); g.setFont(FontOptions(13.f)); g.drawText(t.conf < .3f ? u8("Pulso dudoso: comprobalo con el clic") : p.s0 >= 0 ? "tema entero: " + String(t.all.bpm, 2) : String((int)t.beats.size()) + u8(" pulsos encontrados"), 44, 186, 345, 20, Justification::left); }
        else if (p.song) { g.setColour(cCream); g.setFont(FontOptions(15.f)); g.drawText(u8("Muy corto o sin pulso para medir"), 44, 170, 345, 20, Justification::left); }
        const auto& k = p.key; g.setColour(cAmber); g.setFont(FontOptions(44.f, Font::bold)); g.drawText(k.key >= 0 ? keyName(k.key) : p.song && p.busyKey ? "..." : "--", 504, 102, 330, 58, Justification::left); if (k.key >= 0) { g.setColour(cCream); g.setFont(FontOptions(15.f)); g.drawText(sureness(k.conf) + u8("  ·  o quizás ") + keyName(k.alt), 504, 166, 420, 20, Justification::left); const int c = -roundToInt(k.cents); g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText((std::abs(c) < 4 ? String("afinado con La 440") : "para afinarlo: " + String(c > 0 ? "+" : "") + String(c) + " cents") + (p.s0 >= 0 ? u8("  ·  nota del recorte") : String()), 504, 186, 420, 20, Justification::left); }
        g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText("Recorte:", 580, 442, 62, 20, Justification::right); g.drawText(p.straightOn ? u8("Cada pulso dura lo mismo") : u8("Así como lo tocaron"), 326, 495, 230, 20, Justification::left); g.setFont(FontOptions(12.f)); g.drawText(u8("Clic en la onda: elige un recorte.  Arrastrar: largo libre.  Rueda: acercar."), 24, 530, 530, 18, Justification::left);
    }
    static String len16(int b) { return b % 4 == 0 ? String(b / 4) + (b == 4 ? u8(" compás") : String(" compases")) : String(b) + (b == 1 ? " pulso" : " pulsos"); }
    Proc& p; Roll roll; Label big; ToggleButton ck, sx; ComboBox len, md; Slider vs; Tile drag; TextButton *play = nullptr, *copy = nullptr; OwnedArray<TextButton> bs; std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> ca; std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> va; std::unique_ptr<FileChooser> chooser; int seen = -1; bool wasLoading = false; const Image logo = loadLogo();
};
struct Ed : AudioProcessorEditor, Timer {
    Ed(Proc& pr) : AudioProcessorEditor(pr), proc(pr), panel(pr) { panel.setLookAndFeel(&look); addAndMakeVisible(panel); setResizable(true, true); getConstrainer()->setFixedAspectRatio(960.0 / 560); setResizeLimits(768, 448, 1920, 1120); setSize(960, 560); startTimerHz(24); }
    ~Ed() override { proc.playing = false; panel.setLookAndFeel(nullptr); }
    void resized() override { panel.setTransform(AffineTransform::scale((float)getWidth() / 960.f)); }
    void timerCallback() override { panel.refresh(); }
    Proc& proc; Look look; Panel panel;
};
AudioProcessorEditor* Proc::createEditor() { return new Ed(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
