#include <juce_audio_utils/juce_audio_utils.h>
#include "BassEngine.h"
#include "KeyDetector.h"
#include <BinaryData.h>
using namespace juce;
static const Colour cBody(0xff17404a), cPanel(0xff1f5461), cDim(0xff7fa0a4), cDark(0xff0b2329);
#include "Look.h"
static const char* const kIds[] = {"entrada","spOn","mugre","analogo","filtroOn","corte","mueve","calor","subOn","subHz","pegada","celular","kickOn","espacio","vel","volumen"};
enum { kEntrada, kSp, kMugre, kAnalogo, kFiltro, kCorte, kMueve, kCalor, kSubOn, kSubHz, kPegada, kCelular, kKickOn, kEspacio, kVel, kVolumen, kNum };

struct Preset { const char* name; std::vector<std::pair<const char*, float>> v; };
static const std::vector<Preset>& presets() {
    static const std::vector<Preset> p {
        {"Punto de partida", {}},
        {"Bajo de sample filtrado", {{"mugre",5},{"corte",450},{"mueve",1},{"calor",0.6f},{"pegada",0.5f},{"celular",0.5f}}},
        {"Sub que se oye en el celu", {{"mugre",2},{"corte",2500},{"subHz",80},{"pegada",0.4f},{"celular",0.9f}}},
        {"Contrabajo sucio", {{"entrada",3},{"mugre",6},{"corte",2800},{"calor",0.5f},{"pegada",0.55f}}},
        {"Golpe en el pecho", {{"entrada",4},{"mugre",3},{"corte",900},{"mueve",1},{"calor",0.7f},{"pegada",0.95f},{"celular",0.6f}}},
        {"Todo mugre, sin sub limpio", {{"entrada",6},{"mugre",8},{"corte",3500},{"subOn",0},{"pegada",0.6f},{"celular",0.3f}}},
    };
    return p;
}

class Proc : public AudioProcessor {
public:
    Proc() : AudioProcessor(BusesProperties().withInput("Entrada", AudioChannelSet::stereo()).withOutput("Salida", AudioChannelSet::stereo())
                                .withInput("Kick (sidechain)", AudioChannelSet::stereo(), true)),
             st(*this, nullptr, "MUGREBAJO", layout()) { for (int i = 0; i < kNum; ++i) raw[i] = st.getRawParameterValue(kIds[i]); }
    static AudioProcessorValueTreeState::ParameterLayout layout() {
        AudioProcessorValueTreeState::ParameterLayout l;
        auto f = [&](int id, const char* n, float a, float b, float step, float def, const char* unit, float mid = 0) {
            NormalisableRange<float> r(a, b, step); if (mid > 0) r.setSkewForCentre(mid);
            const int dp = step < 1 ? 1 : 0; const String un(unit);
            l.add(std::make_unique<AudioParameterFloat>(ParameterID(kIds[id], 1), u8(n), r, def,
                AudioParameterFloatAttributes().withStringFromValueFunction([dp, un](float v, int) { return (dp ? String(v, dp) : String(roundToInt(v))) + un; })
                    .withValueFromStringFunction([](const String& s) { return s.getFloatValue(); })));
        };
        auto pct = [&](int id, const char* n, float max, float def) {
            l.add(std::make_unique<AudioParameterFloat>(ParameterID(kIds[id], 1), u8(n), NormalisableRange<float>(0, max, 0.01f), def,
                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(roundToInt(v * 100)) + " %"; })
                    .withValueFromStringFunction([](const String& s) { return s.getFloatValue() / 100; })));
        };
        auto b = [&](int id, const char* n, bool d) { l.add(std::make_unique<AudioParameterBool>(ParameterID(kIds[id], 1), u8(n), d)); };
        f(kEntrada, "Entrada", -12, 24, 0.1f, 0, " dB"); b(kSp, "SP", true);
        l.add(std::make_unique<AudioParameterInt>(ParameterID(kIds[kMugre], 1), "Mugre", 0, 12, 3));
        pct(kAnalogo, "Análogo", 1.5f, 1.0f); b(kFiltro, "Filtro", true);
        f(kCorte, "Tono", 150, 12000, 1, 1200, " Hz", 1200); b(kMueve, "Que se mueva", false); pct(kCalor, "Calor", 1, 0.4f);
        b(kSubOn, "Sub limpio", true); f(kSubHz, "Sub hasta", 50, 160, 1, 90, " Hz");
        pct(kPegada, "Pegada", 1, 0.4f); pct(kCelular, "Celular", 1, 0.4f); b(kKickOn, "Espacio kick", true); pct(kEspacio, "Espacio", 1, 0.6f);
        f(kVel, "Vuelta", 40, 500, 1, 120, " ms", 150); f(kVolumen, "Volumen", -24, 12, 0.1f, 0, " dB");
        return l;
    }
    sp::BassParams read() const {
        sp::BassParams p; auto& b = p.base; auto v = [&](int i) { return raw[i]->load(); }; auto on = [&](int i) { return v(i) > .5f; };
        b.inputDb = v(kEntrada); b.spOn = on(kSp); b.mugre = roundToInt(v(kMugre)); b.channel = 0; b.analog = v(kAnalogo);
        b.filterOn = on(kFiltro); b.cutoff = v(kCorte); b.reso = 0.12f; b.move = on(kMueve) ? 1.8f : 0.f; b.decayMs = 150; b.drive = v(kCalor);
        b.airOn = false;
        p.subOn = on(kSubOn); p.subHz = v(kSubHz); p.punch = v(kPegada); p.phone = v(kCelular); p.kickOn = on(kKickOn); p.duck = v(kEspacio); p.duckMs = v(kVel); p.outputDb = v(kVolumen);
        return p;
    }
    void loadPreset(int i) {
        if (!isPositiveAndBelow(i, (int)presets().size())) return;
        for (auto* x : getParameters()) if (auto* r = dynamic_cast<RangedAudioParameter*>(x)) {
            float v = r->getDefaultValue();
            for (auto& kv : presets()[(size_t)i].v) if (r->paramID == kv.first) v = r->convertTo0to1(kv.second);
            r->beginChangeGesture(); r->setValueNotifyingHost(v); r->endChangeGesture();
        }
        current = i;
    }
    void prepareToPlay(double fs, int bs) override {
        eng.set(read()); eng.prepare(fs, 2); note.prepare(fs); key.prepare(fs); setLatencySamples(eng.latency()); kick.assign((size_t)jmax(bs, 8192), 0.f);
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        auto o = l.getMainOutputChannelSet(); if (o != l.getMainInputChannelSet() || (o != AudioChannelSet::stereo() && o != AudioChannelSet::mono())) return false;
        auto s = l.getChannelSet(true, 1); return s.isDisabled() || s == AudioChannelSet::mono() || s == AudioChannelSet::stereo();
    }
    void processBlock(AudioBuffer<float>& b, MidiBuffer&) override {
        ScopedNoDenormals nd; eng.set(read());
        auto mainBus = getBusBuffer(b, true, 0); const int total = b.getNumSamples(), nc = jmin(2, mainBus.getNumChannels()); if (nc == 0) return;
        auto* sb = getBus(true, 1); const bool hasSc = sb != nullptr && sb->isEnabled() && sb->getNumberOfChannels() > 0;
        AudioBuffer<float> sc; if (hasSc) sc = getBusBuffer(b, true, 1);
        float sk = 0;
        for (int pos = 0; pos < total; pos += (int)kick.size()) {
            const int n = jmin(total - pos, (int)kick.size()); float* io[2] = {mainBus.getWritePointer(0, pos), nc > 1 ? mainBus.getWritePointer(1, pos) : nullptr};
            for (int i = 0; i < n; ++i) { const float m = nc > 1 ? .5f * (io[0][i] + io[1][i]) : io[0][i]; note.push(m); key.push(m); }
            if (hasSc) { const int m = sc.getNumChannels(); for (int i = 0; i < n; ++i) { float s = 0; for (int c = 0; c < m; ++c) s += sc.getSample(c, pos + i); kick[(size_t)i] = s / (float)m; sk = jmax(sk, std::abs(kick[(size_t)i])); } }
            eng.process(io, nc, hasSc ? kick.data() : nullptr, n);
        }
        if (sk > kickPeak.load()) kickPeak = sk;
        float m = mainBus.getMagnitude(0, total); if (m > peak.load()) peak = m;
    }
    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Mugre Bajo"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& m) override { if (auto x = st.copyState().createXml()) copyXmlToBinary(*x, m); }
    void setStateInformation(const void* d, int n) override { if (auto x = getXmlFromBinary(d, n)) if (x->hasTagName(st.state.getType())) st.replaceState(ValueTree::fromXml(*x)); }
    AudioProcessorValueTreeState st; sp::BassEngine eng; sp::NoteDetector note; sp::KeyDetector key;
    std::atomic<float> peak {0}, kickPeak {0}; int current = 0;
private:
    std::atomic<float>* raw[kNum] {}; std::vector<float> kick;
};


struct Panel : Component { // 960 x 560, la ventana lo escala
    Panel(Proc& pr) : p(pr) {
        tog(kSp, "SP 12 bits", 40, 236, 100);
        spK.add(knob(kMugre, "Mugre", 36, 272, 96)); knob(kAnalogo, "Análogo", 156, 272, 96); knob(kEntrada, "Entrada", 106, 408, 76);
        tog(kFiltro, "Filtro", 292, 236, 80); fK.add(knob(kCorte, "Tono", 310, 278, 180)); fK.add(knob(kCalor, "Calor", 534, 286, 110));
        tog(kMueve, "Que se mueva", 520, 448, 138);
        knob(kPegada, "Pegada", 392, 34, 150); knob(kCelular, "Celular", 566, 60, 112);
        mon.setButtonText("Escuchar en celu"); mon.setClickingTogglesState(true); mon.setBounds(554, 24, 136, 24); mon.setToggleState(p.eng.phoneMonitor.load(), dontSendNotification); mon.onClick = [this] { p.eng.phoneMonitor = mon.getToggleState(); }; addAndMakeVisible(mon);
        tog(kSubOn, "Sub limpio", 714, 24, 100); sK.add(knob(kSubHz, "Hasta", 728, 90, 72)); knob(kVolumen, "Volumen", 848, 90, 72);
        tog(kKickOn, "Espacio kick", 714, 236, 110); kK.add(knob(kEspacio, "Cantidad", 716, 272, 96)); kK.add(knob(kVel, "Vuelta", 832, 272, 96));
        for (int i = 0; i < (int)presets().size(); ++i) pre.addItem(presets()[(size_t)i].name, i + 1);
        pre.setSelectedId(p.current + 1, dontSendNotification); pre.onChange = [this] { p.loadPreset(pre.getSelectedId() - 1); }; pre.setBounds(40, 72, 230, 28); addAndMakeVisible(pre);
        clr.setButtonText("Reiniciar"); clr.setBounds(282, 74, 78, 24); clr.onClick = [this] { clr.setToggleState(false, dontSendNotification); p.key.clear(); }; addAndMakeVisible(clr); setSize(960, 560);
    }
    ToggleButton* tog(int id, const char* n, int x, int y, int w) { auto* b = togs.add(new ToggleButton(u8(n))); b->setBounds(x, y, w, 24); addAndMakeVisible(b); ba.add(new AudioProcessorValueTreeState::ButtonAttachment(p.st, kIds[id], *b)); by[id] = b; return b; }
    void label(const char* n, int x, int y, int w) { auto* l = labels.add(new Label({}, u8(n))); l->setJustificationType(Justification::centred); l->setFont(FontOptions(14.f, Font::bold)); l->setBounds(x, y, w, 18); addAndMakeVisible(l); }
    Slider* add(int id, Slider* s) { addAndMakeVisible(s); sa.add(new AudioProcessorValueTreeState::SliderAttachment(p.st, kIds[id], *s)); auto* q = p.st.getParameter(kIds[id]); s->setDoubleClickReturnValue(true, q->convertFrom0to1(q->getDefaultValue())); return s; }
    Slider* knob(int id, const char* n, int x, int y, int sz) { auto* s = sl.add(new Slider(Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow)); s->setTextBoxStyle(Slider::TextBoxBelow, false, 80, 18); label(n, x - 12, y, sz + 24); s->setBounds(x, y + 16, sz, sz + 18); return add(id, s); }
    void refresh() {
        auto en = [&](Array<Slider*>& a, int id) { for (auto* s : a) s->setEnabled(by[id]->getToggleState()); };
        en(spK, kSp); en(fK, kFiltro); by[kMueve]->setEnabled(by[kFiltro]->getToggleState()); en(sK, kSubOn); en(kK, kKickOn);
        auto r = p.note.analyse(); if (r.ok) { shown = r; hold = 24; } else if (hold > 0) --hold;
        kr = p.key.analyse(); lev = jmax(p.peak.exchange(0), lev * .8f); klev = jmax(p.kickPeak.exchange(0), klev * .8f);
        for (int b = 0; b < sp::BassEngine::kBands; ++b) red[b] = p.eng.reduction(b);
        repaint(40, 110, 320, 90); repaint(714, 400, 214, 90); repaint(714, 200, 214, 12); 
    }
    void paint(Graphics& g) override {
        g.fillAll(cBody); drawLogo(g, logo); g.setColour(cPanel);
        for (auto r : {Rectangle<int>(24,220,242,316), Rectangle<int>(276,220,412,316), Rectangle<int>(698,220,240,316)}) g.fillRoundedRectangle(r.toFloat(), 6);
        g.setColour(cCream); g.setFont(FontOptions(34.f, Font::bold)); g.drawText("MUGRE", 38, 22, 130, 40, Justification::left); g.setColour(cAmber); g.drawText("BAJO", 172, 22, 120, 40, Justification::left);
        g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText("prueba 0.3", 280, 36, 90, 20, Justification::left);
        // pantalla: nota, afinacion y tonalidad probable
        g.setColour(cLcd); g.fillRoundedRectangle(40, 110, 320, 90, 5); const bool on = hold > 0; g.setColour(on ? cAmber : cAmber.withAlpha(.35f));
        g.setFont(FontOptions(44.f, Font::bold)); g.drawText(shown.ok ? String(kNotes[shown.midi % 12]) + String(shown.midi / 12 - 1) : String("--"), 52, 114, 116, 50, Justification::left);
        g.setFont(FontOptions(14.f)); g.drawText(shown.ok ? (shown.cents >= 0 ? "+" : "") + String(roundToInt(shown.cents)) + " cents" : u8("esperando señal"), 54, 168, 110, 20, Justification::left);
        g.setColour(cAmber.withAlpha(.25f)); g.fillRect(180, 124, 160, 4); g.fillRect(259, 119, 2, 14); g.setColour(on ? cAmber : cAmber.withAlpha(.35f)); if (shown.ok) g.fillRect(260 + (float)jlimit(-50., 50., shown.cents) * 1.6f - 3, 117.f, 6.f, 18.f);
        g.setColour(cAmber); g.setFont(FontOptions(16.f, Font::bold)); g.drawText(kr.ok ? keyName(kr.key[0]) : u8("Tonalidad: escuchando"), 180, 142, 172, 20, Justification::left);
        g.setFont(FontOptions(13.f)); if (kr.ok) g.drawText(sureness(kr.confidence) + u8("  ·  o quizás ") + keyName(kr.key[1]), 180, 164, 172, 20, Justification::left);
        g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText("oscuro", 300, 490, 70, 18, Justification::centred); g.drawText("abierto", 430, 490, 70, 18, Justification::centred);
        // bandas que le cede al kick
        g.setColour(cLcd); g.fillRoundedRectangle(714, 408, 208, 78, 4); const char* nm[] = {"42","65","100","160","280","600","2k"};
        for (int b = 0; b < 7; ++b) { const float x = 722.f + b * 28.f; g.setColour(cAmber.withAlpha(.18f)); g.fillRect(x, 414.f, 22.f, 50.f); g.setColour(cAmber); g.fillRect(x, 414.f, 22.f, jlimit(0.f, 50.f, red[b] * 4.2f)); g.setFont(FontOptions(11.f)); g.drawText(nm[b], (int)x - 3, 467, 28, 14, Justification::centred); }
        g.setColour(klev > .003f ? cAmber : cDim); g.setFont(FontOptions(13.f)); g.drawText(klev > .003f ? "Kick recibido" : "Sin kick en el sidechain", 714, 496, 208, 20, Justification::centred);
        for (int i = 0; i < 20; ++i) { g.setColour(lev > Decibels::decibelsToGain(-57.f + 3 * i) ? (i > 17 ? Colour(0xffff5a4a) : cAmber) : cDark); g.fillRect(714 + i * 10.7f, 200.f, 8.f, 10.f); }
    }
    const Image logo = loadLogo();
    Proc& p; OwnedArray<Slider> sl; OwnedArray<Label> labels; OwnedArray<ToggleButton> togs; ToggleButton mon, clr; ComboBox pre; std::map<int, ToggleButton*> by;
    OwnedArray<AudioProcessorValueTreeState::SliderAttachment> sa; OwnedArray<AudioProcessorValueTreeState::ButtonAttachment> ba;
    Array<Slider*> spK, fK, sK, kK; sp::KeyResult kr; sp::NoteDetector::Result shown; int hold = 0; float lev = 0, klev = 0, red[7] {};
};
struct Ed : AudioProcessorEditor, Timer {
    Ed(Proc& pr) : AudioProcessorEditor(pr), proc(pr), panel(pr) { panel.setLookAndFeel(&look); addAndMakeVisible(panel); setResizable(true, true); getConstrainer()->setFixedAspectRatio(960.0 / 560); setResizeLimits(672, 392, 1920, 1120); setSize(960, 560); startTimerHz(20); }
    ~Ed() override { proc.eng.phoneMonitor = false; panel.setLookAndFeel(nullptr); } // al cerrar vuelve al sonido real
    void resized() override { panel.setTransform(AffineTransform::scale((float)getWidth() / 960.f)); }
    void timerCallback() override { panel.refresh(); }
    Proc& proc; Look look; Panel panel;
};
AudioProcessorEditor* Proc::createEditor() { return new Ed(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
