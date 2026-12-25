#include <juce_audio_utils/juce_audio_utils.h>
#include "KeyDetector.h"
#include <BinaryData.h>
using namespace juce;
static const Colour cBody(0xff4a1620), cPanel(0xff5e202c), cDim(0xffb08a88), cDark(0xff240a10);
#include "Look.h"

struct Preset { const char* name; std::vector<std::pair<const char*, float>> v; };
static const std::vector<Preset>& presets() {
    static const std::vector<Preset> p {
        {"Punto de partida", {{"canal",2}}},
        {"Piano suspenso",   {{"mugre",10},{"canal",2},{"antes",1},{"corte",1500},{"mov",0},{"aireOn",0}}},
        {"SP real, salidas 1-2",{{"mugre",0},{"canal",0},{"corte",1150},{"reso",0},{"mov",3.62f},{"caida",85},{"calor",0.2f},{"aireOn",0}}},
        {"SP real, salidas 3-4",{{"mugre",0},{"canal",1},{"aireOn",0}}},
        {"SP real, salidas 5-6",{{"mugre",0},{"canal",2},{"aireOn",0}}},
        {"SP real, cruda 7-8", {{"mugre",0},{"canal",3},{"aireOn",0}}},
        {"Loop de jazz",     {{"mugre",5},{"entrada",4},{"antes",1},{"canal",2},{"corte",5000},{"mov",0.5f},{"aire",0.2f}}},
        {"Bajo filtrado",    {{"canal",0},{"mugre",3},{"corte",450},{"reso",0.25f},{"mov",1.2f},{"caida",180},{"calor",0.55f},{"aireOn",0}}},
        {"Bombo gordo",      {{"canal",0},{"entrada",6},{"mugre",2},{"corte",1800},{"reso",0.2f},{"mov",2.5f},{"caida",90},{"calor",0.6f},{"aireOn",0}}},
        {"Caja sucia",       {{"entrada",7},{"mugre",7},{"canal",2},{"aire",0.35f},{"desde",9000}}},
        {"Bateria con brillo",{{"entrada",5},{"mugre",4},{"canal",1},{"aire",1.0f},{"desde",7000}}},
    };
    return p;
}

class Proc : public AudioProcessor {
public:
    Proc() : AudioProcessor(BusesProperties().withInput("Entrada", AudioChannelSet::stereo()).withOutput("Salida", AudioChannelSet::stereo())),
             st(*this, nullptr, "MUGRE", layout()) {
        const char* ids[] = {"entrada","mugre","canal","spOn","filtroOn","antes","corte","reso","mov","caida","calor","aireOn","aire","desde","mezcla","volumen","mono","analogo"};
        for (int i = 0; i < 18; ++i) raw[i] = st.getRawParameterValue(ids[i]);
    }
    static AudioProcessorValueTreeState::ParameterLayout layout() {
        AudioProcessorValueTreeState::ParameterLayout l;
        auto f = [&](const char* id, const char* n, float a, float b, float step, float def, const char* unit, float mid = 0) {
            NormalisableRange<float> r(a, b, step); if (mid > 0) r.setSkewForCentre(mid);
            l.add(std::make_unique<AudioParameterFloat>(ParameterID(id, 1), u8(n), r, def, AudioParameterFloatAttributes().withStringFromValueFunction([dp = step < 1 ? 1 : 0, un = u8(unit)](float v, int) { return (dp ? String(v, dp) : String(roundToInt(v))) + un; }).withValueFromStringFunction([](const String& s) { return s.getFloatValue(); })));
        };
        auto pct = [&](const char* id, const char* n, float max, float def) {
            l.add(std::make_unique<AudioParameterFloat>(ParameterID(id, 1), u8(n), NormalisableRange<float>(0, max, 0.01f), def,
                AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(roundToInt(v * 100)) + " %"; })
                    .withValueFromStringFunction([](const String& s) { return s.getFloatValue() / 100; })));
        };
        auto b = [&](const char* id, const char* n, bool d) { l.add(std::make_unique<AudioParameterBool>(ParameterID(id, 1), u8(n), d)); };
        f("entrada", "Entrada", -12, 24, 0.1f, 0, " dB");
        l.add(std::make_unique<AudioParameterInt>(ParameterID("mugre", 1), "Mugre", 0, 12, 4));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID("canal", 1), "Salida SP", StringArray{u8("1-2 Dinámica"), "3-4 Oscura", "5-6 Media", "7-8 Cruda"}, 2));
        b("spOn", "SP", true); b("filtroOn", "Filtro", true); b("antes", "Filtro antes de la SP", false);
        f("corte", "Corte", 80, 16000, 1, 7000, " Hz", 1200); pct("reso", "Resonancia", 1, 0.1f);
        f("mov", "Movimiento", 0, 5, 0.01f, 1, " oct"); f("caida", "Caída", 20, 2000, 1, 250, " ms", 250);
        pct("calor", "Calor", 1, 0.3f); b("aireOn", "Aire", true); pct("aire", "Brillo", 1.5f, 0.6f);
        f("desde", "Desde", 2500, 14000, 10, 7000, " Hz", 7000); pct("mezcla", "Mezcla", 1, 1);
        f("volumen", "Volumen", -24, 12, 0.1f, 0, " dB"); b("mono", "Mono", false); pct("analogo", "Análogo", 1.5f, 1.0f);
        return l;
    }
    sp::Params read() const {
        sp::Params p; auto v = [&](int i) { return raw[i]->load(); };
        p.inputDb = v(0); p.mugre = roundToInt(v(1)); p.channel = roundToInt(v(2)); p.spOn = v(3) > .5f; p.filterOn = v(4) > .5f;
        p.filterPre = v(5) > .5f; p.cutoff = v(6); p.reso = v(7); p.move = v(8); p.decayMs = v(9); p.drive = v(10);
        p.airOn = v(11) > .5f; p.air = v(12); p.airFrom = v(13); p.mix = v(14); p.outputDb = v(15); p.mono = v(16) > .5f; p.analog = v(17);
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
    void prepareToPlay(double fs, int) override { eng.set(read()); eng.prepare(fs, 2); key.prepare(fs); setLatencySamples(eng.latency()); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        auto o = l.getMainOutputChannelSet();
        return o == l.getMainInputChannelSet() && (o == AudioChannelSet::stereo() || o == AudioChannelSet::mono());
    }
    void processBlock(AudioBuffer<float>& b, MidiBuffer&) override {
        ScopedNoDenormals nd; eng.set(read());
        const int nc = jmin(2, getTotalNumInputChannels()); // escucha la entrada, antes de ensuciarla
        for (int i = 0; i < b.getNumSamples(); ++i) key.push(nc > 1 ? .5f * (b.getSample(0, i) + b.getSample(1, i)) : nc > 0 ? b.getSample(0, i) : 0.f);
        eng.process(b.getArrayOfWritePointers(), jmin(2, getTotalNumInputChannels()), b.getNumSamples());
        float m = b.getMagnitude(0, b.getNumSamples()); if (m > peak.load()) peak = m;
    }
    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Mugre Samples"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return (int)presets().size(); }
    int getCurrentProgram() override { return current; }
    void setCurrentProgram(int) override {} // los presets se cargan desde la ventana
    const String getProgramName(int i) override { return isPositiveAndBelow(i, getNumPrograms()) ? presets()[(size_t)i].name : ""; }
    void changeProgramName(int, const String&) override {}
    void getStateInformation(MemoryBlock& m) override { if (auto x = st.copyState().createXml()) copyXmlToBinary(*x, m); }
    void setStateInformation(const void* d, int n) override {
        if (auto x = getXmlFromBinary(d, n)) if (x->hasTagName(st.state.getType())) st.replaceState(ValueTree::fromXml(*x));
    }
    AudioProcessorValueTreeState st;
    sp::KeyDetector key;
    std::atomic<float> peak { 0 };
    int current = 0;
private:
    std::atomic<float>* raw[18] {};
    sp::Engine eng;
};

struct Panel : Component { // 960 x 560, la ventana lo escala
    Panel(Proc& pr) : p(pr) {
        for (int i = 0; i < (int)presets().size(); ++i) pre.addItem(presets()[(size_t)i].name, i + 1);
        pre.setSelectedId(p.current + 1, dontSendNotification); pre.onChange = [this] { p.loadPreset(pre.getSelectedId() - 1); }; pre.setBounds(40, 72, 230, 28); addAndMakeVisible(pre);
        clr.setButtonText("Reiniciar"); clr.setBounds(282, 74, 78, 24); clr.onClick = [this] { clr.setToggleState(false, dontSendNotification); p.key.clear(); }; addAndMakeVisible(clr);
        spK.add(knob("mugre", "Mugre", 392, 34, 150)); knob("analogo", "Análogo", 566, 60, 112); knob("mezcla", "Mezcla", 728, 90, 72); knob("volumen", "Volumen", 848, 90, 72);
        tog("spOn", "SP 12 bits", 40, 236, 100); tog("mono", "Mono", 146, 236, 104); knob("entrada", "Entrada", 90, 272, 110);
        canal.addItemList(dynamic_cast<AudioParameterChoice*>(p.st.getParameter("canal"))->choices, 1); canal.setBounds(60, 456, 170, 28); addAndMakeVisible(canal);
        ca = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(p.st, "canal", canal); label("Salida SP", 60, 432, 170);
        tog("filtroOn", "Filtro", 292, 236, 80); tog("antes", "Antes de la SP", 380, 236, 128);
        const std::pair<const char*, const char*> fs[] = {{"corte","Corte"},{"reso","Reso"},{"mov","Mov"},{"caida","Caída"},{"calor","Calor"}};
        for (int i = 0; i < 5; ++i) fK.add(fader(fs[i].first, fs[i].second, 292 + i * 76, 272));
        tog("aireOn", "Aire", 714, 236, 80); aK.add(knob("aire", "Brillo", 712, 290, 100)); aK.add(knob("desde", "Desde", 828, 290, 100)); setSize(960, 560);
    }
    ToggleButton* tog(const char* id, const char* n, int x, int y, int w) { auto* b = togs.add(new ToggleButton(u8(n))); b->setBounds(x, y, w, 24); addAndMakeVisible(b); ba.add(new AudioProcessorValueTreeState::ButtonAttachment(p.st, id, *b)); by[id] = b; return b; }
    void label(const char* n, int x, int y, int w) { auto* l = labels.add(new Label({}, u8(n))); l->setJustificationType(Justification::centred); l->setFont(FontOptions(14.f, Font::bold)); l->setBounds(x, y, w, 18); addAndMakeVisible(l); }
    Slider* add(const char* id, Slider* s) { addAndMakeVisible(s); sa.add(new AudioProcessorValueTreeState::SliderAttachment(p.st, id, *s)); auto* q = p.st.getParameter(id); s->setDoubleClickReturnValue(true, q->convertFrom0to1(q->getDefaultValue())); return s; }
    Slider* knob(const char* id, const char* n, int x, int y, int sz) { auto* s = sl.add(new Slider(Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow)); s->setTextBoxStyle(Slider::TextBoxBelow, false, 84, 18); label(n, x - 12, y, sz + 24); s->setBounds(x, y + 16, sz, sz + 18); return add(id, s); }
    Slider* fader(const char* id, const char* n, int x, int y) { auto* s = sl.add(new Slider(Slider::LinearVertical, Slider::TextBoxBelow)); s->setTextBoxStyle(Slider::TextBoxBelow, false, 74, 18); label(n, x, y, 74); s->setBounds(x, y + 26, 74, 206); return add(id, s); }
    void refresh() {
        auto en = [&](Array<Slider*>& a, const char* id) { for (auto* s : a) s->setEnabled(by[id]->getToggleState()); };
        en(spK, "spOn"); const bool fOn = by["filtroOn"]->getToggleState(), live = fOn && (by["antes"]->getToggleState() || canal.getSelectedId() == 1);
        for (auto* s : fK) s->setEnabled(live); // con salidas fijas los faders no actuan, salvo filtrando antes
        if (hint != (fOn && !live)) { hint = !hint; repaint(276, 510, 412, 22); }
        en(aK, "aireOn"); canal.setEnabled(by["filtroOn"]->getToggleState());
        kr = p.key.analyse(); lev = jmax(p.peak.exchange(0), lev * .8f); repaint(40, 110, 320, 90); repaint(714, 200, 214, 12);
    }
    void paint(Graphics& g) override {
        g.fillAll(cBody); drawLogo(g, logo); g.setColour(cPanel);
        for (auto r : {Rectangle<int>(24,220,242,316), Rectangle<int>(276,220,412,316), Rectangle<int>(698,220,240,316)}) g.fillRoundedRectangle(r.toFloat(), 6);
        g.setColour(cCream); g.setFont(FontOptions(34.f, Font::bold)); g.drawText("MUGRE", 38, 22, 130, 40, Justification::left); g.setColour(cAmber); g.drawText("SAMPLES", 172, 22, 160, 40, Justification::left);
        g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawText("0.5", 340, 36, 40, 20, Justification::left);
        // pantalla: tonalidad del sample, afinacion y notas presentes
        g.setColour(cLcd); g.fillRoundedRectangle(40, 110, 320, 90, 5); g.setColour(cAmber);
        g.setFont(FontOptions(kr.ok ? 28.f : 18.f, Font::bold)); g.drawText(kr.ok ? keyName(kr.key[0]) : u8("Dale play al sample"), 52, 114, 176, 36, Justification::left);
        g.setFont(FontOptions(13.f));
        if (kr.ok) {
            g.drawText(sureness(kr.confidence) + u8("  ·  o quizás ") + keyName(kr.key[1]), 52, 150, 176, 18, Justification::left);
            const int c = -roundToInt(kr.cents); g.drawText(std::abs(c) < 4 ? String("afinado") : "para afinar: " + String(c > 0 ? "+" : "") + String(c) + " cents", 52, 172, 176, 18, Justification::left);
        } else g.drawText(u8("y te digo en qué nota está"), 52, 150, 176, 18, Justification::left);
        for (int i = 0; i < 12; ++i) {
            const bool sharp = String(kNotes[i]).containsChar('#'); const float x = 232.f + i * 10.f, v = kr.ok ? kr.chroma[i] : 0.f;
            g.setColour(cAmber.withAlpha(.15f)); g.fillRect(x, 120.f, 7.f, 54.f); g.setColour(cAmber.withAlpha(v > .5f ? 1.f : .55f)); g.fillRect(x, 174 - 54 * v, 7.f, 54 * v);
            if (!sharp) { g.setFont(FontOptions(9.f)); g.drawText(String(kNotes[i]), (int)x - 5, 178, 18, 12, Justification::centred); }
        }
        if (hint) { g.setColour(cAmber); g.setFont(FontOptions(13.f)); g.drawText(u8("Para usarlos: salida 1-2 o \"Antes de la SP\""), 276, 510, 412, 20, Justification::centred); }
        g.setColour(cDim); g.setFont(FontOptions(13.f)); g.drawFittedText(u8("Devuelve agudos limpios.\nIdeal para que el hi-hat brille."), 714, 446, 208, 44, Justification::centred, 2);
        for (int i = 0; i < 20; ++i) { g.setColour(lev > Decibels::decibelsToGain(-57.f + 3 * i) ? (i > 17 ? Colour(0xffff5a4a) : cAmber) : cDark); g.fillRect(714 + i * 10.7f, 200.f, 8.f, 10.f); }
    }
    const Image logo = loadLogo();
    Proc& p; OwnedArray<Slider> sl; OwnedArray<Label> labels; OwnedArray<ToggleButton> togs; ToggleButton clr; ComboBox canal, pre; std::map<String, ToggleButton*> by;
    OwnedArray<AudioProcessorValueTreeState::SliderAttachment> sa; OwnedArray<AudioProcessorValueTreeState::ButtonAttachment> ba; std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> ca;
    Array<Slider*> spK, fK, aK; sp::KeyResult kr; float lev = 0; bool hint = false;
};
struct Ed : AudioProcessorEditor, Timer {
    Ed(Proc& pr) : AudioProcessorEditor(pr), panel(pr) { panel.setLookAndFeel(&look); addAndMakeVisible(panel); setResizable(true, true); getConstrainer()->setFixedAspectRatio(960.0 / 560); setResizeLimits(672, 392, 1920, 1120); setSize(960, 560); startTimerHz(20); }
    ~Ed() override { panel.setLookAndFeel(nullptr); }
    void resized() override { panel.setTransform(AffineTransform::scale((float)getWidth() / 960.f)); }
    void timerCallback() override { panel.refresh(); }
    Look look; Panel panel;
};
AudioProcessorEditor* Proc::createEditor() { return new Ed(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
