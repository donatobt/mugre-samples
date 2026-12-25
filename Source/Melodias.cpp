#include <juce_audio_utils/juce_audio_utils.h>
#include <MelodyData.h>
#include <BinaryData.h>
#include "MelodyEngine.h"
using namespace juce;
static const Colour cBody(0xff2c2340), cPanel(0xff3a2f54), cDim(0xff9d92b8), cDark(0xff150f22);
#include "Look.h"

static const char* const kIds[] = {"nota","clima","compases","disonancia","movimiento","acordesOn","melodiaOn","bajoOn","instA","instM","frenado","cuerpo","vinilo","espacio","spOn","mugre","oscuro","nivelMel","volumen","seguir","acordesCada","nivelAc","modo","tipo","estiloBajo"};
enum { kNota, kClima, kCompases, kDiso, kMov, kAcOn, kMeOn, kBaOn, kInstA, kInstM, kFrenado, kCuerpo, kVinilo, kEspacio, kSp, kMugre, kOscuro, kNivelMel, kVolumen, kSeguir, kCada, kNivelAc, kModo, kTipo, kEstiloBajo, kNum };
static StringArray instruments() { StringArray a; for (auto* s : {"Piano","Celesta","Vibráfono","Rhodes","Cuerdas","Cuerdas trémolo","Órgano","Coro","Guitarra","Flauta","Violín solo","Chelo solo"}) a.add(u8(s)); return a; }
static int bankIndex(int i) { return i < 10 ? i : i + 1; } // el lugar 10 del banco es el contrabajo
static StringArray moods() { return {"Suspenso", "Siniestro", u8("Melancólico"), "Pesadilla"}; }

struct SoundPreset { const char* name; std::vector<std::pair<int, float>> v; };
static const std::vector<SoundPreset>& presets() {
    static const std::vector<SoundPreset> p {
        {"Piano de sótano",    {}},
        {"Piano hundido",      {{kInstM,0},{kFrenado,10},{kOscuro,2600},{kCuerpo,.7f}}},
        {"Celesta de terror",  {{kInstA,0},{kInstM,1},{kFrenado,7},{kEspacio,.4f}}},
        {"Cuerdas paranoicas", {{kInstA,5},{kInstM,0},{kFrenado,5},{kOscuro,4200},{kCuerpo,.6f}}},
        {"Órgano de velorio",  {{kInstA,6},{kInstM,6},{kFrenado,7},{kOscuro,3200},{kEspacio,.4f}}},
        {"Coro fantasma",      {{kInstA,7},{kInstM,1},{kFrenado,8},{kEspacio,.5f},{kOscuro,3800}}},
        {"Guitarra húmeda",    {{kInstA,8},{kInstM,8},{kFrenado,5}}},
        {"Rhodes con humo",    {{kInstA,3},{kInstM,9},{kFrenado,4},{kCuerpo,.65f},{kOscuro,5000}}},
        {"Violín de tensión",  {{kInstA,10},{kInstM,0},{kFrenado,5},{kOscuro,4200},{kEspacio,.4f},{kCuerpo,.6f}}},
        {"Chelo apagado",      {{kInstA,11},{kInstM,0},{kFrenado,7},{kOscuro,2200},{kCuerpo,.75f}}},
        {"Piano de sampler roto", {{kInstM,0},{kFrenado,9},{kOscuro,900},{kCuerpo,.75f},{kEspacio,.35f}}},
        {"Cuerda fija, piano hundido", {{kInstA,4},{kInstM,0},{kFrenado,9},{kOscuro,2800},{kCuerpo,.7f},{kEspacio,.35f}}},
        {"Órgano lejano",      {{kInstA,6},{kInstM,1},{kFrenado,9},{kOscuro,1800},{kEspacio,.5f}}},
    };
    return p;
}

// Los instrumentos se decodifican una sola vez, aunque haya varios plugins abiertos
struct BankHolder : Thread {
    BankHolder() : Thread("Mugre banco") { startThread(); }
    ~BankHolder() override { stopThread(10000); }
    void run() override {
        const std::pair<const char*, int> f[] = {{MelodyData::piano_ogg, MelodyData::piano_oggSize},{MelodyData::celesta_ogg, MelodyData::celesta_oggSize},{MelodyData::vibra_ogg, MelodyData::vibra_oggSize},{MelodyData::rhodes_ogg, MelodyData::rhodes_oggSize},
            {MelodyData::cuerdas_ogg, MelodyData::cuerdas_oggSize},{MelodyData::tremolo_ogg, MelodyData::tremolo_oggSize},{MelodyData::organo_ogg, MelodyData::organo_oggSize},{MelodyData::coro_ogg, MelodyData::coro_oggSize},{MelodyData::guitarra_ogg, MelodyData::guitarra_oggSize},{MelodyData::flauta_ogg, MelodyData::flauta_oggSize},{MelodyData::bajo_ogg, MelodyData::bajo_oggSize},{MelodyData::violin_ogg, MelodyData::violin_oggSize},{MelodyData::chelo_ogg, MelodyData::chelo_oggSize}};
        const auto full = (size_t)(mel::kSlot * mel::kBankRate * mel::kBankNotes) + 16; OggVorbisAudioFormat fmt;
        for (int i = 0; i < mel::kInstr && !threadShouldExit(); ++i) {
            std::vector<float> d(full, 0.f);
            if (std::unique_ptr<AudioFormatReader> r{fmt.createReaderFor(new MemoryInputStream(f[i].first, (size_t)f[i].second, false), true)}) {
                const int n = (int)jmin((int64)full, r->lengthInSamples); AudioBuffer<float> b((int)r->numChannels, n); r->read(&b, 0, n, 0, true, true); std::copy_n(b.getReadPointer(0), n, d.begin());
            }
            bank.d[(size_t)i] = std::move(d);
        }
        bank.ready = true;
    }
    void wait() { while (!bank.ready && isThreadRunning()) Thread::sleep(5); }
    mel::Bank bank;
};

class Proc : public AudioProcessor, private Timer, private Thread {
public:
    Proc() : AudioProcessor(BusesProperties().withOutput("Salida", AudioChannelSet::stereo())), Thread("Mugre exportar"), st(*this, nullptr, "MUGREMELODIAS", layout()), eng(holder->bank) {
        for (int i = 0; i < kNum; ++i) raw[i] = st.getRawParameterValue(kIds[i]);
        chordSeed = (uint32_t)Random::getSystemRandom().nextInt({1, 1 << 30}); melodySeed = (uint32_t)Random::getSystemRandom().nextInt({1, 1 << 30}); bassSeed = (uint32_t)Random::getSystemRandom().nextInt({1, 1 << 30}); rebuild(); startTimerHz(20);
    }
    ~Proc() override { stopTimer(); stopThread(20000); }
    static AudioProcessorValueTreeState::ParameterLayout layout() {
        AudioProcessorValueTreeState::ParameterLayout l; using C = AudioParameterChoice; using I = AudioParameterInt;
        auto ch = [&](int id, const char* n, StringArray a, int d) { l.add(std::make_unique<C>(ParameterID(kIds[id], 1), u8(n), a, d)); };
        auto b = [&](int id, const char* n, bool d) { l.add(std::make_unique<AudioParameterBool>(ParameterID(kIds[id], 1), u8(n), d)); };
        auto pct = [&](int id, const char* n, float d) { l.add(std::make_unique<AudioParameterFloat>(ParameterID(kIds[id], 1), u8(n), NormalisableRange<float>(0, 1, .01f), d, AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(roundToInt(v * 100)) + " %"; }).withValueFromStringFunction([](const String& s) { return s.getFloatValue() / 100; }))); };
        StringArray notes; for (auto* n : kNotes) notes.add(n);
        ch(kNota, "Nota", notes, 2); ch(kClima, "Clima", moods(), 0); ch(kCompases, "Compases", {"2 compases", "4 compases", "8 compases"}, 2); pct(kDiso, "Disonancia", .5f); pct(kMov, "Movimiento", .35f);
        b(kAcOn, "Acordes", true); b(kMeOn, "Melodía", true); b(kBaOn, "Bajo", false); ch(kInstA, "Instrumento acordes", instruments(), 0); ch(kInstM, "Instrumento melodía", instruments(), 0);
        l.add(std::make_unique<I>(ParameterID(kIds[kFrenado], 1), "Frenado", 0, 12, 5, AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) { return String(v) + " st"; }).withValueFromStringFunction([](const String& s) { return s.getIntValue(); })));
        pct(kCuerpo, "Cuerpo", .5f); pct(kVinilo, "Vinilo", .2f); pct(kEspacio, "Espacio", .25f); b(kSp, "SP", true); l.add(std::make_unique<I>(ParameterID(kIds[kMugre], 1), "Mugre", 0, 12, 2));
        NormalisableRange<float> hz(400, 14000, 1); hz.setSkewForCentre(3000); l.add(std::make_unique<AudioParameterFloat>(ParameterID(kIds[kOscuro], 1), "Tono", hz, 7000.f, AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(roundToInt(v)) + " Hz"; }).withValueFromStringFunction([](const String& s) { return s.getFloatValue(); })));
        pct(kNivelMel, "Nivel melodía", .85f);
        l.add(std::make_unique<AudioParameterFloat>(ParameterID(kIds[kVolumen], 1), "Volumen", NormalisableRange<float>(-24, 12, .1f), 0.f, AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB"; }).withValueFromStringFunction([](const String& s) { return s.getFloatValue(); })));
        b(kSeguir, "Tocar con FL", false);
        ch(kCada, "Acordes cada", {"Un acorde cada 4 compases", "Un acorde cada 2 compases", u8("Un acorde por compás"), "Acordes sin parar"}, 0); pct(kNivelAc, "Nivel acordes", .4f);
        ch(kModo, "Sección", {u8("Melodía"), u8("Tensión"), "Grimy"}, 0); ch(kTipo, "Tipo de tensión", {"Sorpresa", "Una sola nota", "Dos notas que chocan", "Un acorde estirado", "Un pulso repetido", u8("Nota fija y golpe de acorde")}, 0);
        ch(kEstiloBajo, "Estilo de bajo", {"Notas largas", "Grimy", "Caminando", "Rebotado", u8("Melódico")}, 1); return l;
    }
    float v(int i) const { return raw[i]->load(); }
    mel::Settings settings() const { mel::Settings s; s.root = roundToInt(v(kNota)); s.mood = roundToInt(v(kClima)); s.bars = 2 << roundToInt(v(kCompases)); s.dissonance = v(kDiso); s.motion = v(kMov); { static const int e[4] = {4, 2, 1, 0}; s.every = e[roundToInt(v(kCada))]; } s.mode = roundToInt(v(kModo)); s.type = roundToInt(v(kTipo)); s.sustains = mel::sustains(bankIndex(roundToInt(v(kInstA)))); s.bassStyle = roundToInt(v(kEstiloBajo)); s.chordSeed = chordSeed; s.melodySeed = melodySeed; s.bassSeed = bassSeed; return s; }
    mel::Sound sound() const {
        mel::Sound s; s.chordInstr = bankIndex(roundToInt(v(kInstA))); s.melodyInstr = bankIndex(roundToInt(v(kInstM))); s.tension = roundToInt(v(kModo)) == 1; s.grimy = roundToInt(v(kModo)) == 2; s.chords = v(kAcOn) > .5f; s.melody = v(kMeOn) > .5f; s.bass = v(kBaOn) > .5f; s.slow = roundToInt(v(kFrenado));
        s.body = v(kCuerpo); s.vinyl = v(kVinilo); s.space = v(kEspacio); s.sp = v(kSp) > .5f; s.mugre = v(kMugre); s.dark = v(kOscuro); s.melodyVol = v(kNivelMel); s.chordVol = v(kNivelAc); s.volumeDb = v(kVolumen); return s;
    }
    String title() const { return String(kNotes[roundToInt(v(kNota))]) + " menor"; }

    // --- hilo de la ventana
    void rebuild() {
        built = settings(); shown = mel::Generator::make(built); auto copy = shown;
        { const SpinLock::ScopedLockType sl(lock); std::swap(pending, copy); hasPending = true; }
        ++version; audioState = 0;
    }
    void generate(bool c, bool m, bool b) {
        past.push_back({chordSeed, melodySeed, bassSeed}); if (past.size() > 100) past.erase(past.begin()); auto& r = Random::getSystemRandom();
        if (c) chordSeed = (uint32_t)r.nextInt({1, 1 << 30}); if (m) melodySeed = (uint32_t)r.nextInt({1, 1 << 30}); if (b) bassSeed = (uint32_t)r.nextInt({1, 1 << 30}); rebuild(); updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    }
    void back() { if (past.empty()) return; chordSeed = past.back()[0]; melodySeed = past.back()[1]; bassSeed = past.back()[2]; past.pop_back(); rebuild(); }
    void loadPreset(int i) {
        if (!isPositiveAndBelow(i, (int)presets().size())) return;
        for (int id : {kInstA, kInstM, kFrenado, kCuerpo, kEspacio, kOscuro, kNivelMel}) { // la suciedad la elige la persona, no el preset
            auto* p = st.getParameter(kIds[id]); float x = p->getDefaultValue(); for (auto& kv : presets()[(size_t)i].v) if (kv.first == id) x = p->convertTo0to1(kv.second); p->beginChangeGesture(); p->setValueNotifyingHost(x); p->endChangeGesture(); }
        preset = i;
    }
    // Limpio, Sucio y Roto mueven las perillas a la vista: despues se puede retocar
    struct Dirt { float sp, mugre, vinyl; };
    static Dirt dirt(int m) { static const Dirt d[3] = {{0, 0, .05f}, {1, 2, .2f}, {1, 8, .5f}}; return d[m]; }
    void setDirt(int m) { const auto d = dirt(m); for (auto [id, x] : {std::pair<int, float>{kSp, d.sp}, {kMugre, d.mugre}, {kVinilo, d.vinyl}}) { auto* p = st.getParameter(kIds[id]); p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(x)); p->endChangeGesture(); } }
    int dirtNow() const { for (int m = 0; m < 3; ++m) { const auto d = dirt(m); if ((v(kSp) > .5f) == (d.sp > .5f) && roundToInt(v(kMugre)) == (int)d.mugre && std::abs(v(kVinilo) - d.vinyl) < .006f) return m; } return -1; }
    void stopLoop() { preview = false; auto* q = st.getParameter(kIds[kSeguir]); if (q->getValue() > .5f) q->setValueNotifyingHost(0.f); } // ya esta en FL: que no suene doble
    File folder() const { auto f = File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Mugre Melodias"); f.createDirectory(); return f; }
    String fileName() const { return "Mugre - " + title() + " - " + String(roundToInt(bpm.load())) + " bpm - " + String((int)((chordSeed ^ melodySeed ^ (v(kBaOn) > .5f && v(kEstiloBajo) > .5f ? bassSeed.load() : 0u)) % 100000)); }
    File writeMidi() const {
        struct N { double a, b; int p, v; }; std::vector<N> n; const auto s = sound();
        for (auto& e : shown.notes) if (e.layer == 0 ? s.chords : e.layer == 1 ? s.melody : s.bass) n.push_back({e.start, e.start + e.len, e.pitch, e.vel});
        for (auto& x : n) for (auto& y : n) if (&x != &y && x.p == y.p && y.a >= x.a && y.a < x.b && (y.a > x.a || &y > &x)) x.b = y.a; // sin notas pisadas
        MidiMessageSequence q; for (auto& x : n) if (x.b - x.a > 0.02) { q.addEvent(MidiMessage::noteOn(1, x.p, (uint8)x.v), std::floor(x.a * 960)); q.addEvent(MidiMessage::noteOff(1, x.p), std::floor(x.b * 960) - 1); }
        q.sort(); q.updateMatchedPairs(); MidiFile m; m.setTicksPerQuarterNote(960); m.addTrack(q);
        auto f = folder().getChildFile(fileName() + ".mid"); f.deleteFile(); FileOutputStream o(f); if (o.openedOk()) m.writeTo(o); return f;
    }
    void renderAudio() { if (isThreadRunning()) return; jobPattern = shown; jobSound = sound(); jobBpm = bpm; jobFile = folder().getChildFile(fileName() + " - " + String(Time::getCurrentTime().toMilliseconds() % 100000) + ".wav"); jobVersion = version; jobHash = soundHash(); audioState = 1; startThread(); }
    void run() override { // segunda vuelta del loop: incluye las colas de la primera, asi empalma
        holder->wait(); const double fs = 44100; auto e = std::make_unique<mel::Engine>(holder->bank); e->set(jobSound); e->prepare(fs);
        const int len = roundToInt(jobPattern.beats * 60 / jobBpm * fs), total = 2 * len + e->latency(); AudioBuffer<float> b(2, total + 512);
        for (int i = 0; i < total; i += 512) { if (threadShouldExit()) return; e->sequence(jobPattern, i / fs * jobBpm / 60, jobBpm, 512); e->render(b.getWritePointer(0, i), b.getWritePointer(1, i), 512); }
        jobFile.deleteFile(); bool ok = false;
        if (auto out = jobFile.createOutputStream()) { WavAudioFormat w; if (std::unique_ptr<AudioFormatWriter> wr{w.createWriterFor(out.get(), fs, 2, 24, {}, 0)}) { out.release(); ok = wr->writeFromAudioSampleBuffer(b, len + e->latency(), len); } }
        audioState = ok ? 2 : 0;
    }
    int soundHash() const { double h = bpm.load(); for (int i = kAcOn; i < kNum; ++i) h = std::fmod(h * 1.37 + v(i) * (i + 1), 1e6); return (int)std::fmod(h * 100, 1e9); }
    bool audioFresh() { if (audioState == 2 && (jobVersion != version || jobHash != soundHash())) audioState = 0; return audioState == 2; }

    // --- audio
    void prepareToPlay(double fs, int bs) override { holder->wait(); eng.set(sound()); eng.prepare(fs); setLatencySamples(eng.latency()); right.assign((size_t)jmax(bs, 512), 0.f); own = 0; wasOn = false; }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { auto o = l.getMainOutputChannelSet(); return o == AudioChannelSet::stereo() || o == AudioChannelSet::mono(); }
    void processBlock(AudioBuffer<float>& b, MidiBuffer& midi) override {
        ScopedNoDenormals nd; const int total = b.getNumSamples(); b.clear(); eng.set(sound());
        { const SpinLock::ScopedTryLockType tl(lock); if (tl.isLocked() && hasPending) { std::swap(live, pending); hasPending = false; eng.release(); } }
        double ppq = 0; bool playing = false;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) { if (auto t = pos->getBpm()) if (*t > 20) bpm = *t; if (auto q = pos->getPpqPosition()) { ppq = *q; playing = pos->getIsPlaying(); } }
        const bool host = playing && (v(kSeguir) > .5f || preview), // con FL andando, Escuchar suena a tempo con el beat
                   on = host || (preview && !playing); if (!on && wasOn) eng.release(); if (on && !host && !wasOn) own = 0; wasOn = on;
        for (auto m : midi) { const auto msg = m.getMessage(); if (msg.isNoteOn()) eng.noteOn(msg.getNoteNumber(), msg.getVelocity(), 0, -1, jlimit(0, total - 1, m.samplePosition)); else if (msg.isNoteOff()) eng.noteOff(msg.getNoteNumber()); else if (msg.isAllNotesOff() || msg.isAllSoundOff()) eng.release(); }
        midi.clear(); const double per = bpm / 60 / getSampleRate(); double at = host ? ppq : own;
        for (int i = 0; i < total;) { const int n = jmin(total - i, (int)right.size()); if (on) eng.sequence(live, at, bpm, n); float* L = b.getWritePointer(0, i); float* R = b.getNumChannels() > 1 ? b.getWritePointer(1, i) : right.data(); eng.render(L, R, n); if (b.getNumChannels() == 1) for (int k = 0; k < n; ++k) L[k] = .5f * (L[k] + R[k]); at += n * per; i += n; }
        if (on && !host) own = at; cursor = on ? (float)(at - live.beats * std::floor(at / live.beats)) : -1.f; const float m = b.getMagnitude(0, total); if (m > peak.load()) peak = m;
    }
    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Mugre Melodias"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 3; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& m) override { auto s = st.copyState(); s.setProperty("cs", (int)chordSeed, nullptr); s.setProperty("ms", (int)melodySeed, nullptr); s.setProperty("bs", (int)bassSeed, nullptr); if (auto x = s.createXml()) copyXmlToBinary(*x, m); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) if (x->hasTagName(st.state.getType())) { auto t = ValueTree::fromXml(*x); chordSeed = (uint32_t)(int)t.getProperty("cs", 1); melodySeed = (uint32_t)(int)t.getProperty("ms", 1); bassSeed = (uint32_t)(int)t.getProperty("bs", 1);
            const bool oldBass = !t.getChildWithProperty("id", "estiloBajo").isValid(); const bool old = !t.getChildWithProperty("id", "acordesCada").isValid(); st.replaceState(t);
            if (old) for (auto [id, x] : {std::pair<int, float>{kCada, 3.f}, {kNivelAc, .5f}}) { auto* q = st.getParameter(kIds[id]); q->setValueNotifyingHost(q->convertTo0to1(x)); } // un beat hecho con la 0.2 suena igual
            if (oldBass) st.getParameter("estiloBajo")->setValueNotifyingHost(0.f); // los proyectos de antes conservan su bajo
            rebuild(); } }

    SharedResourcePointer<BankHolder> holder; AudioProcessorValueTreeState st; mel::Pattern shown; std::atomic<bool> preview{false}; std::atomic<float> cursor{-1}, peak{0}; std::atomic<int> audioState{0}; std::atomic<double> bpm{85}; File jobFile; int version = 0, preset = 0; std::vector<std::array<uint32_t, 3>> past;
private:
    void timerCallback() override { const auto s = settings(); if (s.root != built.root || s.mood != built.mood || s.bars != built.bars || s.dissonance != built.dissonance || s.motion != built.motion || s.every != built.every || s.bassStyle != built.bassStyle || s.mode != built.mode || (s.mode == 1 && (s.type != built.type || s.sustains != built.sustains))) rebuild(); }
    std::atomic<float>* raw[kNum] {}; std::atomic<uint32_t> chordSeed{1}, melodySeed{1}, bassSeed{1}; mel::Settings built; mel::Pattern live, pending; bool hasPending = false; SpinLock lock; mel::Engine eng; std::vector<float> right; double own = 0; bool wasOn = false;
    mel::Pattern jobPattern; mel::Sound jobSound; double jobBpm = 85; int jobVersion = -1, jobHash = 0;
};

struct Tile : Component { // boton que ademas se puede arrastrar a FL
    std::function<File()> file; std::function<void()> click, dropped; String text; bool ready = true; bool dragging = false;
    Tile() { setMouseCursor(MouseCursor::DraggingHandCursor); }
    void paint(Graphics& g) override { auto r = getLocalBounds().toFloat().reduced(1); g.setColour(ready ? cCream : cDark); g.fillRoundedRectangle(r, 4); g.setColour(ready ? cDark : cAmber); if (!ready) g.drawRoundedRectangle(r, 4, 1.5f);
        if (ready) for (int i = 0; i < 6; ++i) g.fillEllipse(10.f + (i % 2) * 6, 11.f + (i / 2) * 6, 3, 3); g.setFont(FontOptions(14.f, Font::bold)); g.drawText(text, getLocalBounds().withTrimmedLeft(ready ? 24 : 0), Justification::centred); }
    void mouseDown(const MouseEvent&) override { dragging = false; }
    void mouseUp(const MouseEvent&) override { if (!ready && click) click(); }
    void mouseDrag(const MouseEvent& e) override { if (ready && !dragging && e.getDistanceFromDragStart() > 5) { dragging = true; auto f = file(); if (f.existsAsFile()) DragAndDropContainer::performExternalDragDropOfFiles({f.getFullPathName()}, false, this); if (dropped) dropped(); } }
};

struct Panel : Component { // 960 x 560
    Panel(Proc& pr) : p(pr) {
        big("GENERAR", 716, 94, 206, 52, [this] { p.generate(true, true, true); }); big("Otros acordes", 716, 152, 100, 28, [this] { p.generate(true, false, false); }); big("Otra melodía", 822, 152, 100, 28, [this] { p.generate(false, true, false); });
        big("Anterior", 716, 186, 100, 28, [this] { p.back(); }); play = big("Escuchar", 822, 186, 100, 28, [this] { p.preview = !p.preview; });
        midi.text = u8("Arrastrá el MIDI a FL"); midi.file = [this] { return p.writeMidi(); }; midi.dropped = wav.dropped = [this] { p.stopLoop(); }; midi.setBounds(40, 214, 200, 36); addAndMakeVisible(midi);
        wav.file = [this] { return p.jobFile; }; wav.click = [this] { p.renderAudio(); }; wav.setBounds(250, 214, 220, 36); addAndMakeVisible(wav);
        tog(kSeguir, "Tocar con FL", 480, 220, 104); combo(kCompases, nullptr, 592, 219, 108);
        combo(kNota, "Nota", 40, 288, 82); combo(kClima, "Clima", 130, 288, 122); knob(kDiso, "Disonancia", 44, 346, 110); knob(kMov, "Movimiento", 176, 366, 88); cada = combo(kCada, nullptr, 40, 506, 238); tipo = combo(kTipo, nullptr, 40, 506, 238);
        const char* mn[] = {"MELODÍA", "TENSIÓN", "GRIMY"}; for (int i = 0; i < 3; ++i) modeB[i] = big(mn[i], 424 + i * 93, 26, 90, 32, [this, i] { auto* q = p.st.getParameter(kIds[kModo]); q->beginChangeGesture(); q->setValueNotifyingHost(q->convertTo0to1((float)i)); q->endChangeGesture(); });
        other[0] = btn[1]; other[1] = btn[2];
        label("Sonido", 320, 280, 90); tog(kAcOn, "Acordes", 320, 314, 90); tog(kMeOn, "Melodía", 320, 346, 90); tog(kBaOn, "Bajo", 320, 378, 90); combo(kInstA, nullptr, 418, 313, 210); combo(kInstM, nullptr, 418, 345, 210); combo(kEstiloBajo, nullptr, 418, 377, 112);
        big("Otro", 534, 377, 44, 26, [this] { set(kBaOn, true); p.generate(false, false, true); }); solo = big("Solo", 582, 377, 46, 26, [this] { const bool s = isSolo(); set(kAcOn, s); set(kMeOn, s); set(kBaOn, true); });
        for (int i = 0; i < (int)presets().size(); ++i) pre.addItem(u8(presets()[(size_t)i].name), i + 1); pre.setSelectedId(p.preset + 1, dontSendNotification); pre.onChange = [this] { p.loadPreset(pre.getSelectedId() - 1); }; pre.setBounds(418, 276, 210, 26); addAndMakeVisible(pre);
        const std::pair<int, const char*> k[] = {{kFrenado,"Frenado"},{kCuerpo,"Cuerpo"},{kVinilo,"Vinilo"},{kEspacio,"Espacio"}}; for (int i = 0; i < 4; ++i) knob(k[i].first, k[i].second, 318 + i * 82, 420, 66);
        const char* dn[] = {"Limpio", "Sucio", "Roto"}; for (int i = 0; i < 3; ++i) dirtB[i] = big(dn[i], 676 + i * 84, 275, 76, 28, [this, i] { p.setDirt(i); });
        tog(kSp, "SP", 812, 480, 44); knob(kMugre, "Mugre", 684, 308, 100); knob(kOscuro, "Tono", 814, 308, 100); knob(kNivelAc, "Acordes", 676, 450, 52); knob(kNivelMel, "Melodía", 748, 450, 52); knob(kVolumen, "Volumen", 866, 450, 52); setSize(960, 560);
    }
    void set(int id, bool on) { auto* q = p.st.getParameter(kIds[id]); q->beginChangeGesture(); q->setValueNotifyingHost(on ? 1.f : 0.f); q->endChangeGesture(); }
    bool isSolo() const { return p.v(kBaOn) > .5f && p.v(kAcOn) < .5f && p.v(kMeOn) < .5f; }
    TextButton* big(const char* n, int x, int y, int w, int h, std::function<void()> f) { auto* b = btn.add(new TextButton(u8(n))); b->setBounds(x, y, w, h); b->onClick = std::move(f); b->setColour(TextButton::buttonColourId, h > 40 ? cAmber : cDark); b->setColour(TextButton::textColourOffId, h > 40 ? cDark : cCream); addAndMakeVisible(b); return b; }
    void tog(int id, const char* n, int x, int y, int w) { auto* b = togs.add(new ToggleButton(u8(n))); b->setBounds(x, y, w, 24); addAndMakeVisible(b); ba.add(new AudioProcessorValueTreeState::ButtonAttachment(p.st, kIds[id], *b)); }
    void label(const char* n, int x, int y, int w) { auto* l = labels.add(new Label({}, u8(n))); l->setJustificationType(Justification::centred); l->setFont(FontOptions(14.f, Font::bold)); l->setBounds(x, y, w, 18); addAndMakeVisible(l); }
    ComboBox* combo(int id, const char* n, int x, int y, int w) { auto* c = cb.add(new ComboBox()); c->addItemList(dynamic_cast<AudioParameterChoice*>(p.st.getParameter(kIds[id]))->choices, 1); c->setBounds(x, y + (n ? 18 : 0), w, 26); if (n) label(n, x, y - 2, w); addAndMakeVisible(c); ca.add(new AudioProcessorValueTreeState::ComboBoxAttachment(p.st, kIds[id], *c)); return c; }
    void knob(int id, const char* n, int x, int y, int sz) { auto* s = sl.add(new Slider(Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow)); s->setTextBoxStyle(Slider::TextBoxBelow, false, 80, 18); label(n, x - 12, y, sz + 24); s->setBounds(x, y + 16, sz, sz + 18); addAndMakeVisible(s); sa.add(new AudioProcessorValueTreeState::SliderAttachment(p.st, kIds[id], *s)); auto* q = p.st.getParameter(kIds[id]); s->setDoubleClickReturnValue(true, q->convertFrom0to1(q->getDefaultValue())); }
    void refresh() {
        const bool fresh = p.audioFresh(); const String t = fresh ? u8("Arrastrá el audio a FL") : p.audioState == 1 ? u8("Preparando audio...") : u8("Preparar audio"); if (t != wav.text || wav.ready != fresh) { wav.text = t; wav.ready = fresh; wav.repaint(); }
        const bool pl = p.preview; play->setButtonText(pl ? "Parar" : "Escuchar"); play->setColour(TextButton::buttonColourId, pl ? cAmber : cDark); play->setColour(TextButton::textColourOffId, pl ? cDark : cCream);
        const int md = roundToInt(p.v(kModo)); const bool ten = md == 1; for (int i = 0; i < 3; ++i) { modeB[i]->setColour(TextButton::buttonColourId, i == md ? cAmber : cDark); modeB[i]->setColour(TextButton::textColourOffId, i == md ? cDark : cDim); }
        if (md != seen) { seen = md; repaint(); }
        { const bool so = isSolo(); solo->setColour(TextButton::buttonColourId, so ? cAmber : cDark); solo->setColour(TextButton::textColourOffId, so ? cDark : cCream); }
        cada->setVisible(md == 0); tipo->setVisible(ten); other[0]->setButtonText(ten ? "Otra nota" : md == 2 ? "Otras notas" : "Otros acordes"); other[1]->setButtonText(ten ? String("Otro detalle") : md == 2 ? String("Otra frase") : u8("Otra melodía"));
        const int d = p.dirtNow(); for (int i = 0; i < 3; ++i) { dirtB[i]->setColour(TextButton::buttonColourId, i == d ? cAmber : cDark); dirtB[i]->setColour(TextButton::textColourOffId, i == d ? cDark : cCream); }
        lev = jmax(p.peak.exchange(0), lev * .8f); repaint(40, 70, 660, 138); repaint(716, 228, 214, 12);
    }
    void paint(Graphics& g) override {
        g.fillAll(cBody); drawLogo(g, logo); g.setColour(cPanel); for (auto r : {Rectangle<int>(24,264,270,280), Rectangle<int>(304,264,346,280), Rectangle<int>(660,264,276,280)}) g.fillRoundedRectangle(r.toFloat(), 6);
        g.setColour(cCream); g.setFont(FontOptions(34.f, Font::bold)); g.drawText("MUGRE", 38, 20, 130, 40, Justification::left); g.setColour(cAmber); g.drawText(u8("MELODÍAS"), 172, 20, 190, 40, Justification::left); g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText("0.8", 366, 34, 40, 20, Justification::left);
        g.setColour(cLcd); g.fillRoundedRectangle(40, 70, 660, 138, 5); const auto& n = p.shown; const float X = 50, W = 640, Y = 96, H = 104; const bool on[3] = {p.v(kAcOn) > .5f, p.v(kMeOn) > .5f, p.v(kBaOn) > .5f};
        g.setColour(cAmber); g.setFont(FontOptions(14.f, Font::bold)); g.drawText(p.title() + u8("  ·  ") + moods()[roundToInt(p.v(kClima))] + u8("  ·  ") + String(roundToInt(p.bpm.load())) + " BPM", 50, 73, 400, 20, Justification::left);
        g.setFont(FontOptions(12.f)); g.setColour(cAmber.withAlpha(.6f)); const int md = roundToInt(p.v(kModo)); const bool ten = md == 1; g.drawText(ten ? u8("tensión") : String(md == 2 ? "graves" : "acordes"), 520, 73, 60, 20, Justification::right); g.setColour(cCream); g.drawText(ten ? String("detalle") : md == 2 ? String("frase") : u8("melodía"), 584, 73, 54, 20, Justification::right); g.setColour(Colour(0xffd0603a)); g.drawText("bajo", 640, 73, 50, 20, Justification::right);
        if (md == 2) { g.setColour(cDim); g.setFont(FontOptions(14.f)); g.drawText(u8("Pocas notas y mucho silencio"), 40, 508, 238, 22, Justification::centred); }
        const int bars = (int)(n.beats / 4); for (int i = 0; i <= bars; ++i) { g.setColour(cAmber.withAlpha(.14f)); g.fillRect(X + W * i / (float)bars, Y, 1.f, H); }
        for (int layer : {2, 0, 1}) if (on[layer]) { g.setColour(layer == 1 ? cCream : (layer == 0 ? cAmber.withAlpha(.62f) : Colour(0xffd0603a))); for (auto& e : n.notes) if (e.layer == layer) g.fillRoundedRectangle(X + (float)(e.start / n.beats) * W, Y + H - (float)(e.pitch - 26) / 70 * H - 2, jmax(3.f, (float)(e.len / n.beats) * W - 2), 3.2f, 1); }
        if (const float c = p.cursor; c >= 0) { g.setColour(Colours::white.withAlpha(.8f)); g.fillRect(X + c / (float)n.beats * W, Y, 1.5f, H); }
        for (int i = 0; i < 20; ++i) { g.setColour(lev > Decibels::decibelsToGain(-57.f + 3 * i) ? (i > 17 ? Colour(0xffff5a4a) : cAmber) : cDark); g.fillRect(716 + i * 10.4f, 230.f, 8.f, 9.f); }
    }
    const Image logo = loadLogo();
    Proc& p; OwnedArray<TextButton> btn; OwnedArray<Slider> sl; OwnedArray<Label> labels; OwnedArray<ToggleButton> togs; OwnedArray<ComboBox> cb; ComboBox pre; Tile midi, wav; TextButton* play = nullptr; TextButton* dirtB[3] {}; TextButton* modeB[3] {}; TextButton* solo = nullptr; int seen = 0; TextButton* other[2] {}; ComboBox *cada = nullptr, *tipo = nullptr; float lev = 0;
    OwnedArray<AudioProcessorValueTreeState::SliderAttachment> sa; OwnedArray<AudioProcessorValueTreeState::ButtonAttachment> ba; OwnedArray<AudioProcessorValueTreeState::ComboBoxAttachment> ca;
};
struct Ed : AudioProcessorEditor, Timer {
    Ed(Proc& pr) : AudioProcessorEditor(pr), proc(pr), panel(pr) { panel.setLookAndFeel(&look); addAndMakeVisible(panel); setResizable(true, true); getConstrainer()->setFixedAspectRatio(960.0 / 560); setResizeLimits(672, 392, 1920, 1120); setSize(960, 560); startTimerHz(24); }
    ~Ed() override { proc.preview = false; panel.setLookAndFeel(nullptr); }
    void resized() override { panel.setTransform(AffineTransform::scale((float)getWidth() / 960.f)); }
    void timerCallback() override { panel.refresh(); }
    Proc& proc; Look look; Panel panel;
};
AudioProcessorEditor* Proc::createEditor() { return new Ed(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
