#include <juce_audio_utils/juce_audio_utils.h>
#include "BassEngine.h"
using namespace juce;
static String u8(const char* s) { return String::fromUTF8(s); }
static const char* const kIds[] = {"entrada","spOn","mugre","canal","antes","analogo","filtroOn","corte","reso","mov","caida","calor","aireOn","aire","desde","subOn","subHz","pegada","celular","kickOn","espacio","vel","volumen"};
enum { kEntrada, kSp, kMugre, kCanal, kAntes, kAnalogo, kFiltro, kCorte, kReso, kMov, kCaida, kCalor, kAireOn, kAire, kDesde, kSubOn, kSubHz, kPegada, kCelular, kKickOn, kEspacio, kVel, kVolumen, kNum };
static const char* const kNotes[] = {"Do","Do#","Re","Re#","Mi","Fa","Fa#","Sol","Sol#","La","La#","Si"};

struct Preset { const char* name; std::vector<std::pair<const char*, float>> v; };
static const std::vector<Preset>& presets() {
    static const std::vector<Preset> p {
        {"Punto de partida", {}},
        {"Bajo de sample filtrado", {{"mugre",5},{"corte",450},{"reso",0.25f},{"mov",1.2f},{"caida",180},{"calor",0.6f},{"pegada",0.5f},{"celular",0.5f}}},
        {"Sub que se oye en el celu", {{"mugre",2},{"corte",2500},{"subHz",80},{"pegada",0.4f},{"celular",0.9f}}},
        {"Contrabajo sucio", {{"entrada",3},{"mugre",6},{"antes",1},{"canal",2},{"corte",2800},{"mov",0.8f},{"pegada",0.55f},{"aireOn",1},{"aire",0.3f}}},
        {"Golpe en el pecho", {{"entrada",4},{"mugre",3},{"corte",900},{"mov",2.2f},{"caida",110},{"calor",0.7f},{"pegada",0.95f},{"celular",0.6f}}},
        {"Todo mugre, sin sub limpio", {{"entrada",6},{"mugre",8},{"antes",1},{"canal",2},{"corte",1500},{"subOn",0},{"pegada",0.6f},{"celular",0.3f}}},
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
        l.add(std::make_unique<AudioParameterChoice>(ParameterID(kIds[kCanal], 1), "Salida SP", StringArray{u8("1-2 Dinámica"), "3-4 Oscura", "5-6 Media", "7-8 Cruda"}, 0));
        b(kAntes, "Filtro antes de la SP", false); pct(kAnalogo, "Análogo", 1.5f, 1.0f); b(kFiltro, "Filtro", true);
        f(kCorte, "Corte", 80, 16000, 1, 1200, " Hz", 1200); pct(kReso, "Resonancia", 1, 0.1f); f(kMov, "Movimiento", 0, 5, 0.1f, 1, " oct");
        f(kCaida, "Caída", 20, 2000, 1, 180, " ms", 250); pct(kCalor, "Calor", 1, 0.4f); b(kAireOn, "Aire", false); pct(kAire, "Brillo", 1.5f, 0.5f);
        f(kDesde, "Aire desde", 2500, 14000, 10, 7000, " Hz", 7000); b(kSubOn, "Sub limpio", true); f(kSubHz, "Sub hasta", 50, 160, 1, 90, " Hz");
        pct(kPegada, "Pegada", 1, 0.4f); pct(kCelular, "Celular", 1, 0.4f); b(kKickOn, "Espacio kick", true); pct(kEspacio, "Espacio", 1, 0.6f);
        f(kVel, "Vuelta", 40, 500, 1, 120, " ms", 150); f(kVolumen, "Volumen", -24, 12, 0.1f, 0, " dB");
        return l;
    }
    sp::BassParams read() const {
        sp::BassParams p; auto& b = p.base; auto v = [&](int i) { return raw[i]->load(); }; auto on = [&](int i) { return v(i) > .5f; };
        b.inputDb = v(kEntrada); b.spOn = on(kSp); b.mugre = roundToInt(v(kMugre)); b.channel = roundToInt(v(kCanal)); b.filterPre = on(kAntes); b.analog = v(kAnalogo);
        b.filterOn = on(kFiltro); b.cutoff = v(kCorte); b.reso = v(kReso); b.move = v(kMov); b.decayMs = v(kCaida); b.drive = v(kCalor);
        b.airOn = on(kAireOn); b.air = v(kAire); b.airFrom = v(kDesde);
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
        eng.set(read()); eng.prepare(fs, 2); note.prepare(fs); setLatencySamples(eng.latency()); kick.assign((size_t)jmax(bs, 8192), 0.f);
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
            for (int i = 0; i < n; ++i) note.push(nc > 1 ? .5f * (io[0][i] + io[1][i]) : io[0][i]);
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
    AudioProcessorValueTreeState st; sp::BassEngine eng; sp::NoteDetector note;
    std::atomic<float> peak {0}, kickPeak {0}; int current = 0;
private:
    std::atomic<float>* raw[kNum] {}; std::vector<float> kick;
};

static const Colour cBody(0xff17404a), cPanel(0xff1f5461), cCream(0xffefe6d2), cDim(0xff7fa0a4), cAmber(0xffffa63d), cDark(0xff0b2329), cLcd(0xff1d1408);

struct Look : LookAndFeel_V4 {
    Look() {
        setColour(Slider::textBoxTextColourId, cCream); setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack); setColour(Label::textColourId, cCream);
        setColour(ComboBox::backgroundColourId, cDark); setColour(ComboBox::textColourId, cCream); setColour(ComboBox::outlineColourId, cDim.withAlpha(.5f)); setColour(ComboBox::arrowColourId, cAmber);
        setColour(PopupMenu::backgroundColourId, cDark); setColour(PopupMenu::textColourId, cCream); setColour(PopupMenu::highlightedBackgroundColourId, cAmber); setColour(PopupMenu::highlightedTextColourId, cDark);
    }
    void drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override {
        const float d = (float)jmin(w, h) - 6, a = a0 + pos * (a1 - a0); auto r = Rectangle<int>(x, y, w, h).toFloat().withSizeKeepingCentre(d, d); auto c = r.getCentre();
        const bool on = s.isEnabled(); const int ticks = 21;
        for (int i = 0; i < ticks; ++i) { const float q = i / (ticks - 1.f), t = a0 + q * (a1 - a0); g.setColour(on && q <= pos + .001f ? cAmber : cDim.withAlpha(.35f));
            g.drawLine({c.getPointOnCircumference(d * .5f, t), c.getPointOnCircumference(d * .44f, t)}, d > 100 ? 3.f : 1.8f); }
        auto k = r.withSizeKeepingCentre(d * .78f, d * .78f); g.setColour(Colours::black.withAlpha(.35f)); g.fillEllipse(k.translated(0, d * .03f));
        g.setColour(on ? cCream : cDim); g.fillEllipse(k); g.setColour(cDark.withAlpha(.12f)); g.fillEllipse(k.reduced(d * .09f));
        g.setColour(cDark); g.drawLine({c.getPointOnCircumference(d * .37f, a), c.getPointOnCircumference(d * .20f, a)}, jmax(2.5f, d * .035f));
    }
    void drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s) override {
        const float cx = x + w / 2.f; g.setColour(cDark); g.fillRoundedRectangle(cx - 3, (float)y, 6, (float)h, 3);
        g.setColour(cDim.withAlpha(.4f)); for (int i = 0; i <= 8; ++i) { float yy = y + h * i / 8.f; g.fillRect(cx - 16, yy, 8.f, 1.f); g.fillRect(cx + 8, yy, 8.f, 1.f); }
        g.setColour(s.isEnabled() ? cAmber : cDim); g.fillRoundedRectangle(cx - 3, pos, 6, y + h - pos, 3);
        Rectangle<float> cap(cx - 15, pos - 9, 30, 18); g.setColour(Colours::black.withAlpha(.35f)); g.fillRoundedRectangle(cap.translated(0, 2), 3); g.setColour(s.isEnabled() ? cCream : cDim); g.fillRoundedRectangle(cap, 3); g.setColour(cDark); g.fillRect(cap.withSizeKeepingCentre(24, 2));
    }
    void drawToggleButton(Graphics& g, ToggleButton& b, bool, bool) override {
        auto r = b.getLocalBounds().toFloat().reduced(1); const bool on = b.getToggleState(); g.setColour(on ? cAmber : cDark); g.fillRoundedRectangle(r, 3);
        g.setColour(on ? cDark : cDim); g.setFont(FontOptions(14.f, Font::bold)); g.drawFittedText(b.getButtonText(), r.toNearestInt(), Justification::centred, 1);
    }
};

struct Panel : Component { // 960 x 560, la ventana lo escala
    Panel(Proc& pr) : p(pr) {
        tog(kSp, "SP 12 bits", 40, 236, 100); tog(kAntes, "Filtro antes", 146, 236, 104);
        spK.add(knob(kMugre, "Mugre", 36, 272, 96)); knob(kAnalogo, "Análogo", 156, 272, 96); knob(kEntrada, "Entrada", 48, 408, 72);
        canal.addItemList(dynamic_cast<AudioParameterChoice*>(p.st.getParameter("canal"))->choices, 1); canal.setBounds(140, 446, 118, 26); addAndMakeVisible(canal);
        ca = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(p.st, "canal", canal); label("Salida", 140, 422, 118);
        tog(kFiltro, "Filtro", 290, 236, 80); const std::pair<int, const char*> fs[] = {{kCorte,"Corte"},{kReso,"Reso"},{kMov,"Mov"},{kCaida,"Caída"},{kCalor,"Calor"}};
        for (int i = 0; i < 5; ++i) fK.add(fader(fs[i].first, fs[i].second, 284 + i * 56, 272));
        tog(kAireOn, "Aire", 590, 236, 80); aK.add(knob(kAire, "Brillo", 588, 272, 84)); aK.add(knob(kDesde, "Desde", 588, 402, 84));
        knob(kPegada, "Pegada", 392, 34, 150); knob(kCelular, "Celular", 566, 60, 112);
        mon.setButtonText("Escuchar en celu"); mon.setClickingTogglesState(true); mon.setBounds(554, 24, 136, 24); mon.setToggleState(p.eng.phoneMonitor.load(), dontSendNotification); mon.onClick = [this] { p.eng.phoneMonitor = mon.getToggleState(); }; addAndMakeVisible(mon);
        tog(kSubOn, "Sub limpio", 714, 24, 100); sK.add(knob(kSubHz, "Hasta", 722, 60, 84)); knob(kVolumen, "Volumen", 838, 60, 84);
        tog(kKickOn, "Espacio kick", 714, 236, 110); kK.add(knob(kEspacio, "Cantidad", 716, 272, 96)); kK.add(knob(kVel, "Vuelta", 832, 272, 96));
        for (int i = 0; i < (int)presets().size(); ++i) pre.addItem(presets()[(size_t)i].name, i + 1);
        pre.setSelectedId(p.current + 1, dontSendNotification); pre.onChange = [this] { p.loadPreset(pre.getSelectedId() - 1); }; pre.setBounds(40, 72, 230, 28); addAndMakeVisible(pre);
        clr.setButtonText("Borrar"); clr.setBounds(290, 170, 62, 22); clr.onClick = [this] { clr.setToggleState(false, dontSendNotification); p.note.clear(); }; addAndMakeVisible(clr); setSize(960, 560);
    }
    ToggleButton* tog(int id, const char* n, int x, int y, int w) { auto* b = togs.add(new ToggleButton(u8(n))); b->setBounds(x, y, w, 24); addAndMakeVisible(b); ba.add(new AudioProcessorValueTreeState::ButtonAttachment(p.st, kIds[id], *b)); by[id] = b; return b; }
    void label(const char* n, int x, int y, int w) { auto* l = labels.add(new Label({}, u8(n))); l->setJustificationType(Justification::centred); l->setFont(FontOptions(14.f, Font::bold)); l->setBounds(x, y, w, 18); addAndMakeVisible(l); }
    Slider* add(int id, Slider* s) { addAndMakeVisible(s); sa.add(new AudioProcessorValueTreeState::SliderAttachment(p.st, kIds[id], *s)); auto* q = p.st.getParameter(kIds[id]); s->setDoubleClickReturnValue(true, q->convertFrom0to1(q->getDefaultValue())); return s; }
    Slider* knob(int id, const char* n, int x, int y, int sz) { auto* s = sl.add(new Slider(Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow)); s->setTextBoxStyle(Slider::TextBoxBelow, false, 80, 18); label(n, x - 12, y, sz + 24); s->setBounds(x, y + 16, sz, sz + 18); return add(id, s); }
    Slider* fader(int id, const char* n, int x, int y) { auto* s = sl.add(new Slider(Slider::LinearVertical, Slider::TextBoxBelow)); s->setTextBoxStyle(Slider::TextBoxBelow, false, 58, 18); label(n, x, y, 58); s->setBounds(x, y + 26, 58, 206); return add(id, s); }
    void refresh() {
        auto en = [&](Array<Slider*>& a, int id) { for (auto* s : a) s->setEnabled(by[id]->getToggleState()); };
        en(spK, kSp); en(fK, kFiltro); en(aK, kAireOn); en(sK, kSubOn); en(kK, kKickOn); canal.setEnabled(by[kFiltro]->getToggleState());
        auto r = p.note.analyse(); if (r.ok) { shown = r; hold = 24; } else if (hold > 0) --hold;
        hasKey = p.note.keys(ks); lev = jmax(p.peak.exchange(0), lev * .8f); klev = jmax(p.kickPeak.exchange(0), klev * .8f);
        for (int b = 0; b < sp::BassEngine::kBands; ++b) red[b] = p.eng.reduction(b);
        repaint(40, 110, 320, 90); repaint(714, 400, 214, 90); repaint(714, 200, 214, 12); 
    }
    static String key(int k) { return String(kNotes[k % 12]) + (k < 12 ? " mayor" : " menor"); }
    void paint(Graphics& g) override {
        g.fillAll(cBody); g.setColour(cPanel);
        for (auto r : {Rectangle<int>(24,220,242,316), Rectangle<int>(276,220,290,316), Rectangle<int>(576,220,110,316), Rectangle<int>(698,220,240,316)}) g.fillRoundedRectangle(r.toFloat(), 6);
        g.setColour(cCream); g.setFont(FontOptions(34.f, Font::bold)); g.drawText("MUGRE", 38, 22, 130, 40, Justification::left); g.setColour(cAmber); g.drawText("BAJO", 172, 22, 120, 40, Justification::left);
        g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText("prueba 0.1", 280, 36, 90, 20, Justification::left);
        // pantalla: nota, afinacion y tonalidad probable
        g.setColour(cLcd); g.fillRoundedRectangle(40, 110, 320, 90, 5); const bool on = hold > 0; g.setColour(on ? cAmber : cAmber.withAlpha(.35f));
        g.setFont(FontOptions(44.f, Font::bold)); g.drawText(shown.ok ? String(kNotes[shown.midi % 12]) + String(shown.midi / 12 - 1) : String("--"), 52, 114, 116, 50, Justification::left);
        g.setFont(FontOptions(14.f)); g.drawText(shown.ok ? (shown.cents >= 0 ? "+" : "") + String(roundToInt(shown.cents)) + " cents" : u8("esperando señal"), 54, 168, 110, 20, Justification::left);
        g.setColour(cAmber.withAlpha(.25f)); g.fillRect(180, 124, 160, 4); g.fillRect(259, 119, 2, 14); g.setColour(on ? cAmber : cAmber.withAlpha(.35f)); if (shown.ok) g.fillRect(260 + (float)jlimit(-50., 50., shown.cents) * 1.6f - 3, 117.f, 6.f, 18.f);
        g.setColour(cAmber); g.setFont(FontOptions(16.f, Font::bold)); g.drawText(hasKey ? key(ks[0]) : u8("Tonalidad: escuchando"), 180, 142, 172, 20, Justification::left);
        g.setFont(FontOptions(13.f)); if (hasKey) g.drawText("o " + key(ks[1]), 180, 164, 106, 20, Justification::left);
        // bandas que le cede al kick
        g.setColour(cLcd); g.fillRoundedRectangle(714, 408, 208, 78, 4); const char* nm[] = {"42","65","100","160","280","600","2k"};
        for (int b = 0; b < 7; ++b) { const float x = 722.f + b * 28.f; g.setColour(cAmber.withAlpha(.18f)); g.fillRect(x, 414.f, 22.f, 50.f); g.setColour(cAmber); g.fillRect(x, 414.f, 22.f, jlimit(0.f, 50.f, red[b] * 4.2f)); g.setFont(FontOptions(11.f)); g.drawText(nm[b], (int)x - 3, 467, 28, 14, Justification::centred); }
        g.setColour(klev > .003f ? cAmber : cDim); g.setFont(FontOptions(13.f)); g.drawText(klev > .003f ? "Kick recibido" : "Sin kick en el sidechain", 714, 496, 208, 20, Justification::centred);
        for (int i = 0; i < 20; ++i) { g.setColour(lev > Decibels::decibelsToGain(-57.f + 3 * i) ? (i > 17 ? Colour(0xffff5a4a) : cAmber) : cDark); g.fillRect(714 + i * 10.7f, 200.f, 8.f, 10.f); }
    }
    Proc& p; OwnedArray<Slider> sl; OwnedArray<Label> labels; OwnedArray<ToggleButton> togs; ToggleButton mon, clr; ComboBox canal, pre; std::map<int, ToggleButton*> by;
    OwnedArray<AudioProcessorValueTreeState::SliderAttachment> sa; OwnedArray<AudioProcessorValueTreeState::ButtonAttachment> ba; std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> ca;
    Array<Slider*> spK, fK, aK, sK, kK; sp::NoteDetector::Result shown; int hold = 0, ks[2] {}; bool hasKey = false; float lev = 0, klev = 0, red[7] {};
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
