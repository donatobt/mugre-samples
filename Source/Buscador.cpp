#include <juce_audio_utils/juce_audio_utils.h>
#include <BinaryData.h>
#include "LoopTools.h"
using namespace juce;
static const Colour cBody(0xff1c3a2c), cPanel(0xff264b3a), cDim(0xff8fb0a0), cDark(0xff0c1f16);
#include "Look.h"

// ---------- lo que se sabe de cada archivo ----------
struct Entry {
    String path; int64 stamp = 0; int key = -1, alt = -1; float keyConf = 0, cents = 0, bpm = 0, bpmConf = 0; int beats = 0; float dur = 0; bool fav = false, named = false; int userKey = -1; float mul = 1;
    int k() const { return userKey >= 0 ? userKey : key; }
    float conf() const { return userKey >= 0 || named ? 1.f : keyConf; }
    String name() const { return File::createFileWithoutCheckingPath(path).getFileNameWithoutExtension(); }
};
static String shortKey(int k) { return k < 0 ? "?" : String(kNotes[k % 12]) + (k < 12 ? "" : "m"); }

// Nota y BPM escritos en el nombre, como los traen muchos packs ("Soul 07 90BPM F#min")
static void readName(const String& n, double& bpm, int& key) {
    bpm = 0; key = -1; const auto low = n.toLowerCase(); const int at = low.indexOf("bpm");
    if (at >= 0) { int e = at; while (e > 0 && !CharacterFunctions::isDigit(low[e - 1]) && at - e < 2) --e; int s = e; while (s > 0 && (CharacterFunctions::isDigit(low[s - 1]) || low[s - 1] == '.')) --s; double b = low.substring(s, e).getDoubleValue(); if (b < 50 || b > 200) b = low.substring(at + 3).trimCharactersAtStart(" _-").getDoubleValue(); if (b >= 50 && b <= 200) bpm = b; }
    StringArray t; t.addTokens(n, " _-.()[],", ""); t.removeEmptyStrings();
    for (int i = 0; i < t.size(); ++i) {
        const auto w = t[i]; const int c = String("C D EF G A B").indexOfChar(w[0]); if (c < 0 || w[0] == ' ') continue;
        int note = c; auto rest = w.substring(1); if (rest.startsWithChar('#')) { ++note; rest = rest.substring(1); } else if (rest.startsWithChar('b')) { note += 11; rest = rest.substring(1); } else if (rest.startsWith("sharp")) { ++note; rest = rest.substring(5); } else if (rest.startsWith("flat")) { note += 11; rest = rest.substring(4); }
        if (rest.isEmpty() && i + 1 < t.size()) { const auto nx = t[i + 1].toLowerCase(); if (nx == "min" || nx == "minor" || nx == "maj" || nx == "major") rest = nx; }
        const auto r = rest.toLowerCase(); if (rest == "m" || r == "min" || r == "minor") { key = note % 12 + 12; return; } if (rest == "M" || r == "maj" || r == "major") { key = note % 12; return; }
    }
}
struct Audio { std::vector<std::vector<float>> ch; double fs = 44100, total = 0; bool ok() const { return !ch.empty() && !ch[0].empty(); } };
static Audio loadAudio(const File& f, double maxSeconds) {
    Audio a; AudioFormatManager m; m.registerBasicFormats(); std::unique_ptr<AudioFormatReader> r(m.createReaderFor(f)); if (!r || r->lengthInSamples < 64 || r->sampleRate < 8000) return a;
    a.fs = r->sampleRate; a.total = r->lengthInSamples / r->sampleRate; const int n = (int)jmin<double>((double)r->lengthInSamples, maxSeconds * a.fs), c = jlimit(1, 2, (int)r->numChannels); AudioBuffer<float> b(c, n); b.clear(); if (!r->read(&b, 0, n, 0, true, c > 1)) return a;
    a.ch.resize(2); for (int i = 0; i < 2; ++i) a.ch[(size_t)i].assign(b.getReadPointer(jmin(i, c - 1)), b.getReadPointer(jmin(i, c - 1)) + n); return a;
}
static std::vector<float> mono(const Audio& a) { std::vector<float> m(a.ch[0].size()); for (size_t i = 0; i < m.size(); ++i) m[i] = .5f * (a.ch[0][i] + a.ch[1][i]); return m; }
static Entry study(const File& f, const std::atomic<bool>* quit) {
    Entry e; e.path = f.getFullPathName(); e.stamp = f.getLastModificationTime().toMilliseconds() ^ (f.getSize() << 20); double hint; int nk; readName(f.getFileNameWithoutExtension(), hint, nk);
    auto a = loadAudio(f, 45); if (!a.ok()) return e; e.dur = (float)a.total; if (a.total < 1.8) return e; // golpes sueltos: no tienen tonalidad que buscar
    const auto m = mono(a); const auto i = loop::analyse(m.data(), (long)m.size(), a.fs, a.total, hint, quit); e.key = i.key[0]; e.alt = i.key[1]; e.keyConf = i.keyConf; e.cents = i.cents; e.bpm = (float)i.tempo.bpm; e.bpmConf = i.tempo.conf; e.beats = i.tempo.beats;
    if (nk >= 0) { e.key = nk; e.named = true; if (std::abs(e.cents) > 35) e.cents = 0; } return e;
}

// ---------- biblioteca: una sola para todas las copias del plugin ----------
struct Library : private Thread {
    Library() : Thread("Mugre biblioteca") { load(); startThread(Priority::low); }
    ~Library() override { quit = true; notify(); stopThread(15000); pool.removeAllJobs(true, 15000); save(); }
    static File dir() { auto f = File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("BoomBapLab").getChildFile("Mugre Buscador"); f.createDirectory(); return f; }
    void addFolder(const File& f) { { const ScopedLock l(lock); if (folders.contains(f.getFullPathName())) return; folders.add(f.getFullPathName()); } ++version; rescan = true; notify(); }
    void removeFolder(int i) { { const ScopedLock l(lock); if (!isPositiveAndBelow(i, folders.size())) return; const auto d = folders[i]; folders.remove(i); for (auto it = items.begin(); it != items.end();) { bool keep = false; for (auto& q : folders) keep |= inside(it->first, q); if (!keep && inside(it->first, d)) it = items.erase(it); else ++it; } } dirty = true; ++version; rescan = true; notify(); }
    void refresh() { rescan = true; notify(); }
    static bool inside(const String& p, const String& d) { return p.startsWith(d + File::getSeparatorString()); }
    std::vector<Entry> snapshot() const { const ScopedLock l(lock); std::vector<Entry> v; v.reserve(items.size()); for (auto& e : items) v.push_back(e.second); return v; }
    StringArray getFolders() const { const ScopedLock l(lock); return folders; }
    void edit(const String& p, const std::function<void(Entry&)>& f) { { const ScopedLock l(lock); auto i = items.find(p); if (i == items.end()) return; f(i->second); } dirty = true; ++version; }
    std::atomic<int> version{0}, todo{0}, done{0}; std::atomic<bool> busy{false};
private:
    void run() override {
        while (!threadShouldExit()) {
            if (rescan.exchange(false)) scan();
            if (dirty.exchange(false)) save();
            wait(1500);
        }
    }
    void scan() {
        busy = true; todo = done = 0; std::vector<File> q; std::set<String> seen;
        for (auto& d : getFolders()) for (const auto& it : RangedDirectoryIterator(File(d), true, "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff", File::findFiles)) {
            if (threadShouldExit() || rescan) { busy = false; return; }
            const auto f = it.getFile(); const auto p = f.getFullPathName(); if (f.getFileName().startsWith("._") || it.getFileSize() > 400ll * 1024 * 1024 || !seen.insert(p).second) continue;
            const int64 st = it.getModificationTime().toMilliseconds() ^ (it.getFileSize() << 20); const ScopedLock l(lock); auto i = items.find(p); if (i == items.end() || i->second.stamp != st) q.push_back(f);
        }
        { const ScopedLock l(lock); for (auto it = items.begin(); it != items.end();) if (!seen.count(it->first)) it = items.erase(it); else ++it; } // borrados o en un disco desconectado
        todo = (int)q.size(); ++version;
        for (auto& f : q) pool.addJob([this, f] { if (quit) return; auto e = study(f, &quit); if (quit) return; { const ScopedLock l(lock); auto i = items.find(e.path); if (i != items.end()) { e.fav = i->second.fav; e.userKey = i->second.userKey; e.mul = i->second.mul; } items[e.path] = e; } ++done; if (done % 8 == 0 || done == todo) ++version; if (done % 200 == 0) dirty = true; });
        while (pool.getNumJobs() > 0 && !threadShouldExit()) { if (rescan) pool.removeAllJobs(false, 0); if (dirty.exchange(false)) save(); wait(200); }
        busy = false; dirty = true; ++version;
    }
    void load() {
        StringArray l; l.addLines(dir().getChildFile("biblioteca.txt").loadFileAsString());
        for (auto& s : l) { StringArray t; t.addTokens(s, "\t", ""); if (t[0] == "D" && t.size() > 1) folders.addIfNotAlreadyThere(t[1]); else if (t[0] == "F" && t.size() >= 15) { Entry e; e.path = t[1]; e.stamp = t[2].getLargeIntValue(); e.key = t[3].getIntValue(); e.alt = t[4].getIntValue(); e.keyConf = t[5].getFloatValue(); e.cents = t[6].getFloatValue(); e.bpm = t[7].getFloatValue(); e.bpmConf = t[8].getFloatValue(); e.beats = t[9].getIntValue(); e.dur = t[10].getFloatValue(); e.fav = t[11] == "1"; e.named = t[12] == "1"; e.userKey = t[13].getIntValue(); e.mul = t[14].getFloatValue(); items[e.path] = e; } }
        rescan = folders.size() > 0;
    }
    void save() {
        String s; for (auto& d : getFolders()) s << "D\t" << d << "\n";
        for (auto& e : snapshot()) s << "F\t" << e.path << "\t" << e.stamp << "\t" << e.key << "\t" << e.alt << "\t" << e.keyConf << "\t" << e.cents << "\t" << String(e.bpm, 4) << "\t" << e.bpmConf << "\t" << e.beats << "\t" << String(e.dur, 4) << "\t" << (e.fav ? "1" : "0") << "\t" << (e.named ? "1" : "0") << "\t" << e.userKey << "\t" << e.mul << "\n";
        dir().getChildFile("biblioteca.txt").replaceWithText(s);
    }
    CriticalSection lock; StringArray folders; std::map<String, Entry> items; std::atomic<bool> quit{false}, rescan{false}, dirty{false};
    ThreadPool pool{ThreadPoolOptions{}.withNumberOfThreads(2).withDesiredThreadPriority(Thread::Priority::low).withThreadName("Mugre analisis")};
};

struct Clip : ReferenceCountedObject { using Ptr = ReferenceCountedObjectPtr<Clip>; std::vector<std::vector<float>> ch; double fs = 44100, beats = 0; std::vector<float> wave; void draw() { wave.assign(300, 0.f); const size_t n = ch[0].size(); for (size_t i = 0; i < n; ++i) { auto& w = wave[i * 300 / n]; w = jmax(w, std::abs(ch[0][i])); } } };

class Proc : public AudioProcessor, private Timer, private Thread {
public:
    Proc() : AudioProcessor(BusesProperties().withOutput("Salida", AudioChannelSet::stereo())), Thread("Mugre afinador"), st(*this, nullptr, "MUGREBUSCADOR", layout()) { volS = st.getRawParameterValue("volSample"); volV = st.getRawParameterValue("volCapela"); withV = st.getRawParameterValue("conCapela"); startThread(); startTimerHz(15); }
    ~Proc() override { stopTimer(); signalThreadShouldExit(); notify(); stopThread(20000); }
    static AudioProcessorValueTreeState::ParameterLayout layout() {
        AudioProcessorValueTreeState::ParameterLayout l; auto db = [&](const char* id, const char* n) { l.add(std::make_unique<AudioParameterFloat>(ParameterID(id, 1), n, NormalisableRange<float>(-30, 6, .1f), 0.f, AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB"; }).withValueFromStringFunction([](const String& s) { return s.getFloatValue(); }))); };
        db("volSample", "Volumen sample"); db("volCapela", "Volumen capela"); l.add(std::make_unique<AudioParameterBool>(ParameterID("conCapela", 1), "Con capela", true)); return l;
    }
    // --- hilo de la ventana
    void setVoice(const File& f, bool keepEdits = false) {
        if (!keepEdits) { voiceKeyUser = -1; voiceBpmUser = 0; voiceStart = 0; } voicePath = f.getFullPathName(); voice = {}; voice.path = voicePath; voiceClip = nullptr; voiceBusy = voicePath.isNotEmpty(); ++voiceVersion;
        { const SpinLock::ScopedLockType l(swap); nextV = nullptr; hasV = true; } { const ScopedLock l(jobs); voiceJob = voicePath; } notify();
    }
    int voiceKey() const { return voiceKeyUser >= 0 ? voiceKeyUser : voice.key; }
    double voiceBpm() const { return voiceBpmUser > 0 ? voiceBpmUser : voice.bpm; }
    double target() const { return followVoice && voiceBpm() > 0 ? voiceBpm() : bpm.load(); }
    double autoShift(const Entry& e) const { return voiceKey() < 0 || e.k() < 0 ? 0 : loop::shiftTo(e.k(), e.cents, voiceKey(), voiceKeyUser >= 0 && voiceKeyUser != voice.key ? 0.f : voice.cents); }
    void choose(const Entry& e) { sel = e; semis = 0; fromPlay = true; playing = true; }
    double shiftNow() const { return autoShift(sel) + semis; }
    double stretchTempo(const Entry& e) const { return e.bpm > 0 ? e.bpm * e.mul * loop::bestMultiple(e.bpm * e.mul, target()) : 0; }
    File exportFile() {
        if (clip == nullptr) return {}; auto d = File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Mugre Buscador"); d.createDirectory();
        const int k = sel.k() < 0 ? -1 : (sel.k() % 12 + roundToInt(shiftNow()) + 24) % 12 + (sel.k() >= 12 ? 12 : 0); auto f = d.getChildFile(File::createLegalFileName(sel.name() + " - " + shortKey(k).replace("?", "") + " " + String(roundToInt(clip->beats > 0 ? clip->beats * 60 * clip->fs / (double)clip->ch[0].size() : target())) + "bpm") + " " + String(Time::getCurrentTime().toMilliseconds() % 100000) + ".wav");
        const float* p[2] = {clip->ch[0].data(), clip->ch[1].data()}; if (auto o = f.createOutputStream()) { WavAudioFormat w; if (std::unique_ptr<AudioFormatWriter> r{w.createWriterFor(o.get(), clip->fs, 2, 24, {}, 0)}) { o.release(); r->writeFromFloatArrays(p, 2, (int)clip->ch[0].size()); } } return f;
    }
    SharedResourcePointer<Library> lib; AudioProcessorValueTreeState st; Entry sel, voice; Clip::Ptr clip, voiceClip; String voicePath; int voiceKeyUser = -1; double voiceBpmUser = 0, voiceStart = 0; bool followVoice = false, voiceBusy = false, fromPlay = false; int semis = 0, voiceVersion = 0; std::atomic<bool> playing{false}, rendering{false}; std::atomic<double> bpm{90}; std::atomic<float> cursor{0}, voiceCursor{0};

    // --- audio
    void prepareToPlay(double, int) override { free = 0; }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { auto o = l.getMainOutputChannelSet(); return o == AudioChannelSet::stereo() || o == AudioChannelSet::mono(); }
    void processBlock(AudioBuffer<float>& b, MidiBuffer& m) override {
        ScopedNoDenormals nd; b.clear(); m.clear(); { const SpinLock::ScopedTryLockType l(swap); if (l.isLocked()) { if (hasS) { std::swap(liveS, nextS); hasS = false; } if (hasV) { std::swap(liveV, nextV); hasV = false; } } }
        double ppq = 0; bool host = false; if (auto* h = getPlayHead()) if (auto p = h->getPosition()) { if (auto t = p->getBpm()) if (*t > 20) bpm = *t; if (auto q = p->getPpqPosition()) { ppq = *q; host = p->getIsPlaying(); } }
        const double fs = getSampleRate(); const bool on = playing; if (!on) { gain += (0 - gain) * .5f; free = 0; if (gain < .001f) return; } if (on && restart.exchange(false)) free = 0;
        const int n = b.getNumSamples(); float* L = b.getWritePointer(0); float* R = b.getNumChannels() > 1 ? b.getWritePointer(1) : nullptr; const float gs = Decibels::decibelsToGain(volS->load()), gv = Decibels::decibelsToGain(volV->load()); const bool v = withV->load() > .5f && !host; const double start = vStart; // con FL andando la capela ya suena desde la playlist
        const double t0 = host && liveS && liveS->beats > 0 ? ppq * (double)liveS->ch[0].size() / liveS->beats / liveS->fs : host ? ppq * 60 / bpm : free; double vEnd = 0; if (liveV) vEnd = liveV->ch[0].size() / liveV->fs - start;
        auto rd = [](const std::vector<float>& d, double p, bool wrap) { const size_t N = d.size(); size_t i = (size_t)p; const float f = (float)(p - (double)i); if (i >= N) return 0.f; const float a = d[i], c = i + 1 < N ? d[i + 1] : wrap ? d[0] : 0.f; return a + f * (c - a); };
        for (int i = 0; i < n; ++i) {
            gain += ((on ? 1.f : 0.f) - gain) * .003f; const double t = t0 + i / fs; float l = 0, r = 0;
            if (liveS) { const double N = (double)liveS->ch[0].size(); double p = std::fmod(t * liveS->fs, N); if (p < 0) p += N; l = gs * rd(liveS->ch[0], p, true); r = gs * rd(liveS->ch[1], p, true); if (i == 0) cursor = (float)(p / N); }
            if (v && liveV && vEnd > .1) { const double q = start + std::fmod(t, vEnd); l += gv * rd(liveV->ch[0], q * liveV->fs, false); r += gv * rd(liveV->ch[1], q * liveV->fs, false); if (i == 0) voiceCursor = (float)(q * liveV->fs / (double)liveV->ch[0].size()); }
            l *= gain; r *= gain; auto lim = [](float x) { const float a = std::abs(x); return a < .85f ? x : std::copysign(.85f + .14f * std::tanh((a - .85f) / .14f), x); }; if (R) { L[i] = lim(l); R[i] = lim(r); } else L[i] = lim(.5f * (l + r));
        }
        if (on) free = host ? 0 : t0 + n / fs;
    }
    void startOver() { restart = true; }
    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Mugre Buscador"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& m) override { auto s = st.copyState(); s.setProperty("capela", voicePath, nullptr); s.setProperty("capelaNota", voiceKeyUser, nullptr); s.setProperty("capelaBpm", voiceBpmUser, nullptr); s.setProperty("capelaDesde", voiceStart, nullptr); s.setProperty("tempoCapela", followVoice, nullptr); if (auto x = s.createXml()) copyXmlToBinary(*x, m); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) if (x->hasTagName(st.state.getType())) { auto t = ValueTree::fromXml(*x); st.replaceState(t); voiceKeyUser = t.getProperty("capelaNota", -1); voiceBpmUser = t.getProperty("capelaBpm", 0.0); voiceStart = t.getProperty("capelaDesde", 0.0); followVoice = t.getProperty("tempoCapela", false); const String p = t.getProperty("capela", ""); if (p.isNotEmpty() && File(p).existsAsFile()) setVoice(File(p), true); } }
private:
    struct Job { String path; double semis = 0, tempo = 0, target = 0; int beats = 0; bool operator==(const Job& o) const { return path == o.path && std::abs(semis - o.semis) < .004 && std::abs(tempo - o.tempo) < .001 && std::abs(target - o.target) < .01; } };
    void timerCallback() override {
        vStart = voiceStart; if (sel.path.isNotEmpty()) { Job j; j.path = sel.path; j.semis = shiftNow(); j.tempo = stretchTempo(sel); j.target = target(); j.beats = sel.beats; if (!(j == asked)) { asked = j; rendering = true; { const ScopedLock l(jobs); sampleJob = j; hasJob = true; } notify(); } }
        Clip::Ptr c; std::unique_ptr<Entry> e; Clip::Ptr vc; { const ScopedLock l(jobs); c = doneS; doneS = nullptr; e = std::move(doneE); vc = doneV; doneV = nullptr; }
        if (c) { clip = c; { const SpinLock::ScopedLockType l(swap); nextS = c; hasS = true; } if (fromPlay) { fromPlay = false; startOver(); } }
        if (e && e->path == voicePath) { voice = *e; voiceClip = vc; voiceBusy = false; ++voiceVersion; const SpinLock::ScopedLockType l(swap); nextV = vc; hasV = true; }
    }
    void run() override { // carga, afina y estira fuera del audio
        while (!threadShouldExit()) {
            String v; Job j; bool has = false; { const ScopedLock l(jobs); v = voiceJob; voiceJob = {}; if (hasJob) { j = sampleJob; has = true; hasJob = false; } }
            if (has) {
                if (j.path != rawPath) { raw = loadAudio(File(j.path), 90); rawPath = j.path; } Clip::Ptr c;
                if (raw.ok()) { const double n = (double)raw.ch[0].size(), secs = n / raw.fs; double out = n, beats = 0; if (j.tempo > 0 && j.target > 0) { beats = secs * j.tempo / 60; if (raw.total <= 90 && j.beats > 0) beats = std::round(beats); out = beats * 60 / j.target * raw.fs; } c = new Clip(); c->fs = raw.fs; c->beats = beats; c->ch = loop::render(raw.ch, raw.fs, (long)std::llround(out), j.semis); c->draw(); }
                const ScopedLock l(jobs); if (c) doneS = c; rendering = hasJob;
            }
            if (v.isNotEmpty()) { auto e = std::make_unique<Entry>(study(File(v), nullptr)); auto a = loadAudio(File(v), 600); Clip::Ptr c; if (a.ok()) { c = new Clip(); c->ch = std::move(a.ch); c->fs = a.fs; c->draw(); } const ScopedLock l(jobs); doneE = std::move(e); doneV = c; }
            if (!has && v.isEmpty()) wait(-1);
        }
    }
    std::atomic<float>*volS, *volV, *withV; CriticalSection jobs; SpinLock swap; Job asked, sampleJob; bool hasJob = false; String voiceJob, rawPath; Audio raw; Clip::Ptr doneS, doneV, liveS, liveV, nextS, nextV; std::unique_ptr<Entry> doneE; bool hasS = false, hasV = false; std::atomic<bool> restart{false}; std::atomic<double> vStart{0}; double free = 0; float gain = 0;
};

struct Tile : Component {
    std::function<File()> file; String text; bool ready = false, dragging = false; Tile() { setMouseCursor(MouseCursor::DraggingHandCursor); }
    void paint(Graphics& g) override { auto r = getLocalBounds().toFloat().reduced(1); g.setColour(ready ? cCream : cDark); g.fillRoundedRectangle(r, 4); g.setColour(ready ? cDark : cDim); if (ready) for (int i = 0; i < 6; ++i) g.fillEllipse(10.f + (i % 2) * 6, 11.f + (i / 2) * 6, 3, 3); g.setFont(FontOptions(14.f, Font::bold)); g.drawText(text, getLocalBounds().withTrimmedLeft(ready ? 20 : 0), Justification::centred); }
    void mouseDown(const MouseEvent&) override { dragging = false; }
    void mouseDrag(const MouseEvent& e) override { if (ready && !dragging && e.getDistanceFromDragStart() > 5) { dragging = true; const auto f = file(); if (f.existsAsFile()) DragAndDropContainer::performExternalDragDropOfFiles({f.getFullPathName()}, false, this); } }
};
struct Wave : Component { // forma de onda; opcionalmente se hace clic para elegir desde donde
    std::function<void(double)> pick; const Clip* c = nullptr; float pos = -1, start = 0; String empty;
    void paint(Graphics& g) override { auto r = getLocalBounds().toFloat(); g.setColour(cLcd); g.fillRoundedRectangle(r, 4); if (!c) { g.setColour(cAmber.withAlpha(.6f)); g.setFont(FontOptions(13.f)); g.drawText(empty, r, Justification::centred); return; } const int n = (int)c->wave.size(); const float w = r.getWidth() - 8, h = r.getHeight() - 6; float mx = .01f; for (float v : c->wave) mx = jmax(mx, v);
        for (int i = 0; i < n; ++i) { const float q = i / (float)n, v = c->wave[(size_t)i] / mx * h; g.setColour(cAmber.withAlpha(q < start ? .22f : .8f)); g.fillRect(4 + q * w, 3 + (h - v) / 2, w / n * .8f, jmax(1.f, v)); } if (pos >= 0) { g.setColour(Colours::white); g.fillRect(4 + pos * w, 2.f, 1.5f, h + 2); } }
    void mouseDown(const MouseEvent& e) override { if (c && pick) pick(jlimit(0.0, .98, (e.x - 4) / (double)(getWidth() - 8))); }
};

struct Row { Entry e; double shift = 0, stretch = 1; float score = 0; };
struct Panel : Component, TableListBoxModel, FileDragAndDropTarget { // 960 x 560
    struct Folders : ListBoxModel { Panel& o; Folders(Panel& p) : o(p) {} int getNumRows() override { return o.folders.size(); } void paintListBoxItem(int r, Graphics& g, int w, int h, bool s) override { if (s) g.fillAll(cAmber.withAlpha(.25f)); g.setColour(cCream); g.setFont(FontOptions(13.f)); g.drawText(File::createFileWithoutCheckingPath(o.folders[r]).getFileName(), 6, 0, w - 8, h, Justification::centredLeft); } String getTooltipForRow(int r) override { return o.folders[r]; } };
    Panel(Proc& pr) : p(pr), fm(*this) {
        vw.empty = u8("Arrastrá tu capela acá, o hacé clic"); vw.setBounds(36, 116, 246, 56); vw.pick = [this](double q) { if (p.voiceClip) { p.voiceStart = q < .02 ? 0 : q * p.voiceClip->ch[0].size() / p.voiceClip->fs; p.startOver(); } }; addAndMakeVisible(vw);
        btn("Elegir capela", 36, 178, 120, 26, [this] { browse(false); }); btn("Quitar", 162, 178, 70, 26, [this] { p.setVoice({}); });
        vk.addItem(u8("Nota: automática"), 100); for (int m = 1; m >= 0; --m) for (int i = 0; i < 12; ++i) vk.addItem(keyName(i + 12 * m), 1 + i + 12 * m); vk.setBounds(36, 212, 150, 26); vk.setSelectedId(p.voiceKeyUser >= 0 ? p.voiceKeyUser + 1 : 100, dontSendNotification); vk.onChange = [this] { p.voiceKeyUser = vk.getSelectedId() == 100 ? -1 : vk.getSelectedId() - 1; again = true; }; addAndMakeVisible(vk);
        vb.setBounds(194, 212, 88, 26); vb.setEditable(true); vb.setJustificationType(Justification::centred); vb.setColour(Label::backgroundColourId, cDark); vb.onTextChange = [this] { p.voiceBpmUser = jlimit(0.0, 220.0, vb.getText().getDoubleValue()); if (p.voiceBpmUser < 40) p.voiceBpmUser = 0; again = true; }; addAndMakeVisible(vb);
        tm.addItem("Al tempo de FL", 1); tm.addItem("Al tempo de la capela", 2); tm.setSelectedId(p.followVoice ? 2 : 1, dontSendNotification); tm.setBounds(36, 268, 246, 26); tm.onChange = [this] { p.followVoice = tm.getSelectedId() == 2; again = true; }; addAndMakeVisible(tm);
        fl.setModel(&fm); fl.setRowHeight(22); fl.setColour(ListBox::backgroundColourId, cDark); fl.setBounds(36, 344, 246, 108); addAndMakeVisible(fl); btn("Agregar carpeta", 36, 460, 150, 28, [this] { browse(true); }); btn("Sacar", 194, 460, 88, 28, [this] { p.lib->removeFolder(fl.getSelectedRow()); });
        find.setBounds(306, 62, 190, 28); find.setTextToShowWhenEmpty("Buscar por nombre", cDim); find.setColour(TextEditor::backgroundColourId, cDark); find.setColour(TextEditor::textColourId, cCream); find.setColour(TextEditor::outlineColourId, cDim.withAlpha(.5f)); find.onTextChange = [this] { again = true; }; addAndMakeVisible(find);
        const char* a[] = {"Loops", "Loops y temas", "Favoritos"}; for (int i = 0; i < 3; ++i) what.addItem(a[i], i + 1); const char* b[] = {"Hasta 3 semitonos", "Hasta 6 semitonos", "Solo directos"}; for (int i = 0; i < 3; ++i) lim.addItem(b[i], i + 1); what.setSelectedId(1, dontSendNotification); lim.setSelectedId(1, dontSendNotification); what.onChange = lim.onChange = [this] { again = true; }; what.setBounds(504, 63, 130, 26); lim.setBounds(642, 63, 160, 26); addAndMakeVisible(what); addAndMakeVisible(lim);
        auto& h = tb.getHeader(); const int fl0 = TableHeaderComponent::visible | TableHeaderComponent::sortable; h.addColumn("", 1, 28, 28, 28, fl0); h.addColumn("Sample", 2, 276, 80, 500, fl0); h.addColumn("Nota", 3, 62, 40, 90, fl0); h.addColumn("BPM", 4, 52, 40, 90, fl0); h.addColumn(u8("Cómo pega"), 5, 196, 60, 300, fl0); h.setSortColumnId(5, false); h.setColour(TableHeaderComponent::backgroundColourId, cPanel); h.setColour(TableHeaderComponent::textColourId, cCream); h.setColour(TableHeaderComponent::outlineColourId, cDark); h.setStretchToFitActive(true);
        for (auto* s : {&tb.getVerticalScrollBar(), &tb.getHorizontalScrollBar(), &fl.getVerticalScrollBar()}) s->setColour(ScrollBar::thumbColourId, cDim.withAlpha(.6f)); tb.getViewport()->setScrollBarsShown(true, false); tb.setModel(this); tb.setRowHeight(23); tb.setColour(ListBox::backgroundColourId, cDark); tb.setBounds(306, 96, 630, 286); addAndMakeVisible(tb);
        sw.empty = u8("Elegí un sample de la lista"); sw.setBounds(318, 430, 330, 46); addAndMakeVisible(sw); play = btn("Escuchar", 318, 484, 96, 34, [this] { p.playing = !p.playing; p.startOver(); }); btn("Sorprendeme", 420, 484, 116, 34, [this] { surprise(); }); fav = btn("Favorito", 542, 484, 106, 34, [this] { if (p.sel.path.isNotEmpty()) { p.sel.fav = !p.sel.fav; const bool f = p.sel.fav; p.lib->edit(p.sel.path, [f](Entry& e) { e.fav = f; }); } });
        btn("-", 660, 430, 30, 26, [this] { --p.semis; }); btn("+", 754, 430, 30, 26, [this] { ++p.semis; }); btn(u8("÷2").toRawUTF8(), 660, 460, 58, 24, [this] { mul(.5f); }); btn(u8("×2").toRawUTF8(), 726, 460, 58, 24, [this] { mul(2.f); }); drag.file = [this] { return p.exportFile(); }; drag.setBounds(660, 488, 268, 34); addAndMakeVisible(drag);
        knob("volSample", "Sample", 800, 394); knob("volCapela", "Capela", 872, 394); wv.setButtonText("Con capela"); wv.setBounds(36, 300, 110, 22); wa = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(p.st, "conCapela", wv); addAndMakeVisible(wv); setSize(960, 560);
    }
    TextButton* btn(const char* n, int x, int y, int w, int h, std::function<void()> f) { auto* b = bs.add(new TextButton(u8(n))); b->setBounds(x, y, w, h); b->onClick = std::move(f); b->setColour(TextButton::buttonColourId, cDark); b->setColour(TextButton::textColourOffId, cCream); addAndMakeVisible(b); return b; }
    void knob(const char* id, const char* n, int x, int y) { auto* s = sl.add(new Slider(Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow)); s->setTextBoxStyle(Slider::TextBoxBelow, false, 66, 16); auto* l = lb.add(new Label({}, n)); l->setFont(FontOptions(13.f, Font::bold)); l->setJustificationType(Justification::centred); l->setBounds(x - 4, y, 68, 16); addAndMakeVisible(l); s->setBounds(x, y + 15, 60, 74); addAndMakeVisible(s); sa.add(new AudioProcessorValueTreeState::SliderAttachment(p.st, id, *s)); s->setDoubleClickReturnValue(true, 0); }
    void mul(float m) { if (p.sel.path.isEmpty() || p.sel.bpm <= 0) return; const float v = p.sel.mul * m; if (p.sel.bpm * v < 30 || p.sel.bpm * v > 260) return; p.sel.mul = v; p.lib->edit(p.sel.path, [v](Entry& e) { e.mul = v; }); }
    void browse(bool folder) { chooser = std::make_unique<FileChooser>(folder ? u8("Elegí la carpeta de tus samples") : u8("Elegí la capela"), File(), folder ? "*" : "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff"); chooser->launchAsync(folder ? FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories : FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, folder](const FileChooser& c) { const auto f = c.getResult(); if (f == File()) return; if (folder) p.lib->addFolder(f); else p.setVoice(f); }); }
    bool isInterestedInFileDrag(const StringArray&) override { return true; }
    void filesDropped(const StringArray& f, int, int) override { for (auto& s : f) { const File q(s); if (q.isDirectory()) p.lib->addFolder(q); else { p.setVoice(q); break; } } }
    void surprise() { std::vector<int> ok; for (int i = 0; i < (int)rows.size(); ++i) if (rows[(size_t)i].e.path != p.sel.path && (p.voiceKey() < 0 || std::abs(rows[(size_t)i].shift) < 3.5)) ok.push_back(i); if (ok.empty()) return; const int r = ok[(size_t)Random::getSystemRandom().nextInt((int)ok.size())]; tb.selectRow(r); }
    void rebuild() {
        const auto keep = p.sel.path; const auto q = find.getText().trim(); const int w = what.getSelectedId(), lm = lim.getSelectedId(); const bool v = p.voiceKey() >= 0; const double tg = p.target(); rows.clear();
        for (auto& e : p.lib->snapshot()) { if (e.dur < 1.8 || (w == 1 && e.dur > 75) || (w == 3 && !e.fav) || (q.isNotEmpty() && !e.name().containsIgnoreCase(q))) continue; Row r; r.e = e; r.shift = p.autoShift(e); const double t = p.stretchTempo(e); r.stretch = t > 0 ? tg / t : 1; const double a = std::abs(r.shift); if (v && (e.k() < 0 || (lm == 1 && a > 3.5) || (lm == 3 && a > .5))) continue;
            r.score = (float)(100 - 7 * a - 45 * std::abs(std::log2(r.stretch)) - 14 * (1 - e.conf())); rows.push_back(r); }
        const int c = tb.getHeader().getSortColumnId(); const bool f = tb.getHeader().isSortedForwards(); std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) { auto cmp = [&](auto x, auto y) { return f ? x < y : y < x; }; switch (c) { case 1: return cmp(a.e.fav, b.e.fav); case 2: { const int k = a.e.name().compareNatural(b.e.name()); return f ? k < 0 : k > 0; } case 3: return cmp(a.e.k(), b.e.k()); case 4: return cmp(a.e.bpm * a.e.mul, b.e.bpm * b.e.mul); default: return v ? cmp(a.score, b.score) : a.e.name().compareNatural(b.e.name()) < 0; } });
        tb.updateContent(); quiet = true; int at = -1; for (int i = 0; i < (int)rows.size(); ++i) if (rows[(size_t)i].e.path == keep) at = i; if (at >= 0) tb.selectRow(at, true); else tb.deselectAllRows(); quiet = false; tb.repaint();
    }
    int getNumRows() override { return (int)rows.size(); }
    void paintRowBackground(Graphics& g, int r, int, int, bool s) override { g.fillAll(s ? cAmber.withAlpha(.32f) : (r & 1) ? cDark.brighter(.05f) : cDark); }
    static String how(const Row& r) { const int k = roundToInt(r.shift), pc = roundToInt((r.stretch - 1) * 100); if (std::abs(pc) >= 3) return (k == 0 ? String("directo") : (k > 0 ? "subir " : "bajar ") + String(std::abs(k)) + " st") + u8("  ·  ") + String(std::abs(pc)) + u8(" % más ") + (pc > 0 ? u8("rápido") : "lento"); return k == 0 ? "pega directo" : (k > 0 ? "subir " : "bajar ") + String(std::abs(k)) + (std::abs(k) == 1 ? " semitono" : " semitonos"); }
    void paintCell(Graphics& g, int i, int c, int w, int h, bool) override {
        if (!isPositiveAndBelow(i, (int)rows.size())) return; const auto& r = rows[(size_t)i]; g.setFont(FontOptions(14.f)); g.setColour(cCream);
        if (c == 1) { Path s; s.addStar({w / 2.f, h / 2.f}, 5, 3.f, 7.f); g.setColour(r.e.fav ? cAmber : cDim.withAlpha(.35f)); g.fillPath(s); }
        else if (c == 2) g.drawText(r.e.name(), 4, 0, w - 6, h, Justification::centredLeft); else if (c == 3) { g.setColour(cCream.withAlpha(r.e.conf() > .22f ? 1.f : .55f)); g.drawText(shortKey(r.e.k()) + (r.e.conf() > .22f ? "" : " ?"), 4, 0, w - 6, h, Justification::centredLeft); }
        else if (c == 4) { g.setColour(cCream.withAlpha(r.e.bpmConf > .4f ? 1.f : .55f)); g.drawText(r.e.bpm > 0 ? String(roundToInt(r.e.bpm * r.e.mul)) : "?", 4, 0, w - 6, h, Justification::centredLeft); }
        else if (p.voiceKey() >= 0) { const float a = std::abs((float)r.shift); g.setColour(a < .6f ? Colour(0xff8fd070) : a < 3.6f ? cAmber : Colour(0xffd0603a)); g.fillEllipse(6, h / 2.f - 4, 8, 8); g.setColour(cCream); g.drawText(how(r), 20, 0, w - 22, h, Justification::centredLeft); }
        else { g.setColour(cDim); g.drawText(u8("cargá una capela"), 6, 0, w - 8, h, Justification::centredLeft); }
    }
    void sortOrderChanged(int, bool) override { again = true; }
    void selectedRowsChanged(int r) override { if (!quiet && isPositiveAndBelow(r, (int)rows.size()) && rows[(size_t)r].e.path != p.sel.path) p.choose(rows[(size_t)r].e); }
    void cellClicked(int r, int c, const MouseEvent&) override { if (!isPositiveAndBelow(r, (int)rows.size())) return; const auto e = rows[(size_t)r].e; if (c == 1) { p.lib->edit(e.path, [](Entry& x) { x.fav = !x.fav; }); if (p.sel.path == e.path) p.sel.fav = !e.fav; } else if (!p.playing) { p.playing = true; p.startOver(); } }
    void refresh() {
        const int v = p.lib->version, vv = p.voiceVersion; const double tg = p.target(); if (v != seenV) { folders = p.lib->getFolders(); fl.updateContent(); fl.repaint(); } if (again || v != seenV || vv != seenVoice || std::abs(tg - seenT) > .3) { again = false; seenV = v; seenVoice = vv; seenT = tg; rebuild(); }
        if (!vb.isBeingEdited()) vb.setText(p.voiceBpm() > 0 ? String(p.voiceBpm(), 1) + " BPM" : String("BPM ?"), dontSendNotification);
        const bool pl = p.playing; play->setButtonText(pl ? "Parar" : "Escuchar"); play->setColour(TextButton::buttonColourId, pl ? cAmber : cDark); play->setColour(TextButton::textColourOffId, pl ? cDark : cCream); fav->setColour(TextButton::buttonColourId, p.sel.fav ? cAmber : cDark); fav->setColour(TextButton::textColourOffId, p.sel.fav ? cDark : cCream);
        const bool rdy = p.clip != nullptr && !p.rendering; if (rdy != drag.ready || drag.text.isEmpty()) { drag.ready = rdy; drag.text = rdy ? u8("Arrastralo a FL, ya afinado") : p.rendering ? u8("Afinando...") : u8("Elegí un sample"); drag.repaint(); }
        sw.c = p.clip.get(); sw.pos = pl ? p.cursor.load() : -1; sw.repaint(); vw.c = p.voiceClip.get(); vw.pos = pl && p.voiceClip && wv.getToggleState() ? p.voiceCursor.load() : -1; vw.start = p.voiceClip ? (float)(p.voiceStart * p.voiceClip->fs / (double)p.voiceClip->ch[0].size()) : 0; vw.repaint(); repaint(24, 92, 270, 24); repaint(36, 240, 250, 26); repaint(36, 490, 250, 40); repaint(306, 392, 490, 66);
    }
    void paint(Graphics& g) override {
        g.fillAll(cBody); drawLogo(g, logo); g.setColour(cPanel); g.fillRoundedRectangle(24, 72, 270, 468, 6); g.fillRoundedRectangle(306, 390, 630, 150, 6); g.setColour(cCream); g.setFont(FontOptions(34.f, Font::bold)); g.drawText("MUGRE", 38, 18, 130, 40, Justification::left); g.setColour(cAmber); g.drawText("BUSCADOR", 172, 18, 220, 40, Justification::left); g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText("0.1", 384, 32, 40, 20, Justification::left);
        auto head = [&](const String& s, int y) { g.setColour(cAmber); g.setFont(FontOptions(15.f, Font::bold)); g.drawText(s, 36, y, 246, 20, Justification::left); }; head(u8("1. Tu capela"), 76); head("2. Mis carpetas", 322); g.setColour(cDim); g.setFont(FontOptions(12.f)); g.drawText(u8("cuando FL está parado"), 154, 300, 130, 22, Justification::left);
        g.setColour(cCream); g.setFont(FontOptions(13.f)); if (p.voicePath.isNotEmpty()) g.drawText(File::createFileWithoutCheckingPath(p.voicePath).getFileNameWithoutExtension(), 36, 96, 246, 18, Justification::left);
        g.setColour(cDim); String t = p.voicePath.isEmpty() ? u8("Sin capela, solo muestra nota y BPM") : p.voiceBusy ? u8("Escuchando la capela...") : p.voiceKeyUser >= 0 ? u8("Nota elegida por vos") : p.voice.key < 0 ? u8("No encontré la nota: elegila arriba") : keyName(p.voice.key) + ", " + sureness(p.voice.keyConf) + (p.voice.alt >= 0 && p.voice.keyConf < .55f ? u8(" · o ") + keyName(p.voice.alt) : String()); g.drawText(t, 36, 242, 250, 20, Justification::left);
        const int n = p.lib->todo, d = p.lib->done; g.setColour(cDim); g.drawText(folders.isEmpty() ? u8("Agregá la carpeta donde tenés los loops") : p.lib->busy ? (n > 0 ? "Analizando " + String(d) + " de " + String(n) : u8("Leyendo carpetas...")) : String((int)rows.size()) + " samples en la lista", 36, 492, 250, 18, Justification::left); if (p.lib->busy && n > 0) { g.setColour(cDark); g.fillRect(36, 514, 246, 6); g.setColour(cAmber); g.fillRect(36.f, 514.f, 246.f * d / n, 6.f); }
        if (p.sel.path.isNotEmpty()) { g.setColour(cCream); g.setFont(FontOptions(15.f, Font::bold)); g.drawText(p.sel.name(), 318, 394, 330, 18, Justification::left); g.setFont(FontOptions(13.f)); g.setColour(cDim); const double s = p.shiftNow(); g.drawText(shortKey(p.sel.k()) + (p.sel.k() >= 0 ? u8(" → ") + shortKey((p.sel.k() % 12 + roundToInt(s) + 24) % 12 + (p.sel.k() >= 12 ? 12 : 0)) : String()) + u8("   ·   ") + (p.sel.bpm > 0 ? String(p.sel.bpm * p.sel.mul, 1) + u8(" → ") + String(p.target(), 1) + " BPM" : u8("sin BPM claro, no lo estiro")), 318, 411, 330, 18, Justification::left); g.setColour(cCream); g.setFont(FontOptions(14.f, Font::bold)); const int k = roundToInt(s); g.drawText((k > 0 ? "+" : "") + String(k) + " st", 690, 430, 64, 26, Justification::centred); }
        g.setColour(cDim); g.setFont(FontOptions(12.f)); g.drawText("Ajustar tono y tempo", 654, 408, 140, 18, Justification::centred);
    }
    Proc& p; Folders fm; StringArray folders; std::vector<Row> rows; Wave vw, sw; ComboBox vk, tm, what, lim; Label vb; ListBox fl; TextEditor find; TableListBox tb; Tile drag; ToggleButton wv; std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> wa; TextButton *play = nullptr, *fav = nullptr; bool again = true, quiet = false; int seenV = -1, seenVoice = -1; double seenT = 0; const Image logo = loadLogo();
    OwnedArray<TextButton> bs; OwnedArray<Slider> sl; OwnedArray<Label> lb; OwnedArray<AudioProcessorValueTreeState::SliderAttachment> sa; std::unique_ptr<FileChooser> chooser;
};
struct Ed : AudioProcessorEditor, Timer {
    Ed(Proc& pr) : AudioProcessorEditor(pr), proc(pr), panel(pr) { panel.setLookAndFeel(&look); addAndMakeVisible(panel); setResizable(true, true); getConstrainer()->setFixedAspectRatio(960.0 / 560); setResizeLimits(768, 448, 1920, 1120); setSize(960, 560); startTimerHz(20); }
    ~Ed() override { proc.playing = false; panel.setLookAndFeel(nullptr); }
    void resized() override { panel.setTransform(AffineTransform::scale((float)getWidth() / 960.f)); }
    void timerCallback() override { panel.refresh(); }
    Proc& proc; Look look; Panel panel;
};
AudioProcessorEditor* Proc::createEditor() { return new Ed(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
