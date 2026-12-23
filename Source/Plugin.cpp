#include <juce_audio_utils/juce_audio_utils.h>
#include "SPEngine.h"
using namespace juce;
static String u8(const char* s) { return String::fromUTF8(s); }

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
        {"Bajo filtrado",    {{"mugre",3},{"corte",450},{"reso",0.25f},{"mov",1.2f},{"caida",180},{"calor",0.55f},{"aireOn",0}}},
        {"Bombo gordo",      {{"entrada",6},{"mugre",2},{"corte",1800},{"reso",0.2f},{"mov",2.5f},{"caida",90},{"calor",0.6f},{"aireOn",0}}},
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
            l.add(std::make_unique<AudioParameterFloat>(ParameterID(id, 1), u8(n), r, def, AudioParameterFloatAttributes().withLabel(u8(unit))));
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
    void prepareToPlay(double fs, int) override { eng.set(read()); eng.prepare(fs, 2); setLatencySamples(eng.latency()); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        auto o = l.getMainOutputChannelSet();
        return o == l.getMainInputChannelSet() && (o == AudioChannelSet::stereo() || o == AudioChannelSet::mono());
    }
    void processBlock(AudioBuffer<float>& b, MidiBuffer&) override {
        ScopedNoDenormals nd; eng.set(read());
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
    std::atomic<float> peak { 0 };
    int current = 0;
private:
    std::atomic<float>* raw[18] {};
    sp::Engine eng;
};

static const Colour kBody(0xffc9c2b4), kInk(0xff2a2522), kRed(0xff7a1f2b), kOff(0xff8f887c), kLcd(0xff29321f), kLcdOn(0xffb9d46a);

struct Look : LookAndFeel_V4 {
    Look() {
        setColour(Slider::textBoxTextColourId, kInk); setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour(Label::textColourId, kInk); setColour(ComboBox::backgroundColourId, kLcd); setColour(ComboBox::textColourId, kLcdOn);
        setColour(ComboBox::outlineColourId, kInk); setColour(ComboBox::arrowColourId, kLcdOn);
        setColour(PopupMenu::backgroundColourId, kLcd); setColour(PopupMenu::textColourId, kLcdOn);
        setColour(PopupMenu::highlightedBackgroundColourId, kRed); setColour(PopupMenu::highlightedTextColourId, Colours::white);
    }
    void drawRotarySlider(Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override {
        auto r = Rectangle<int>(x, y, w, h).toFloat().reduced(4); float d = jmin(r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre(d, d); auto c = r.getCentre(); float ang = a0 + pos * (a1 - a0), R = d / 2, th = jmax(3.f, d * .05f);
        Path t, v; t.addCentredArc(c.x, c.y, R - th / 2, R - th / 2, 0, a0, a1, true); v.addCentredArc(c.x, c.y, R - th / 2, R - th / 2, 0, a0, ang, true);
        g.setColour(kOff.withAlpha(.6f)); g.strokePath(t, PathStrokeType(th)); g.setColour(s.isEnabled() ? kRed : kOff); g.strokePath(v, PathStrokeType(th));
        auto k = r.reduced(th * 2); g.setColour(kInk.withAlpha(.25f)); g.fillEllipse(k.translated(0, 2));
        g.setColour(s.isEnabled() ? kInk : kOff); g.fillEllipse(k);
        Path n; n.addRoundedRectangle(-th * .4f, -k.getHeight() / 2 + 3, th * .8f, k.getHeight() * .3f, 1);
        g.setColour(kBody); g.fillPath(n, AffineTransform::rotation(ang).translated(c));
    }
    void drawToggleButton(Graphics& g, ToggleButton& b, bool, bool) override {
        auto r = b.getLocalBounds().toFloat().reduced(1); bool on = b.getToggleState();
        g.setColour(on ? kRed : kOff); g.fillRoundedRectangle(r, 4); g.setColour(on ? Colour(0xffff5a4a) : kInk.withAlpha(.5f)); g.fillEllipse(r.removeFromLeft(22).withSizeKeepingCentre(8, 8));
        g.setColour(Colours::white); g.setFont(FontOptions(14.f, Font::bold)); g.drawText(b.getButtonText(), r, Justification::centredLeft);
    }
};

struct Panel : Component { // tamano fijo; la ventana lo escala
    Panel(Proc& pr) : p(pr) {
        auto knob = [&](const char* id, const char* n, int x, int y, int sz) {
            auto* s = knobs.add(new Slider(Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow)); s->setTextBoxStyle(Slider::TextBoxBelow, false, 84, 18);
            s->setBounds(x, y + 18, sz, sz + 18); addAndMakeVisible(s); sa.add(new AudioProcessorValueTreeState::SliderAttachment(p.st, id, *s));
            s->setDoubleClickReturnValue(true, p.st.getParameter(id)->convertFrom0to1(p.st.getParameter(id)->getDefaultValue()));
            auto* l = labels.add(new Label({}, u8(n))); l->setJustificationType(Justification::centred); l->setFont(FontOptions(14.f, Font::bold)); l->setBounds(x - 10, y, sz + 20, 18); addAndMakeVisible(l);
            return s;
        };
        auto tog = [&](const char* id, const char* n, int x, int y, int w) {
            auto* b = togs.add(new ToggleButton(u8(n))); b->setBounds(x, y, w, 24); addAndMakeVisible(b); ba.add(new AudioProcessorValueTreeState::ButtonAttachment(p.st, id, *b)); return b; };
        knob("entrada", "Entrada", 30, 140, 84); knob("volumen", "Volumen", 786, 140, 84); knob("mezcla", "Mezcla", 786, 280, 84);
        knob("analogo", "Análogo", 30, 280, 84); tog("mono", "Mono", 30, 96, 84);
        spB = tog("spOn", "SP 12 bits", 150, 96, 110); spK.add(knob("mugre", "Mugre", 160, 136, 170));
        canal.addItemList(dynamic_cast<AudioParameterChoice*>(p.st.getParameter("canal"))->choices, 1); canal.setBounds(165, 372, 160, 26); addAndMakeVisible(canal);
        ca = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(p.st, "canal", canal);
        fB = tog("filtroOn", "Filtro", 380, 96, 90); tog("antes", "Antes de la SP", 478, 96, 130);
        fK.add(knob("corte", "Corte", 375, 136, 110)); fK.add(knob("reso", "Resonancia", 505, 136, 110));
        fK.add(knob("mov", "Movimiento", 370, 290, 74)); fK.add(knob("caida", "Caída", 458, 290, 74)); fK.add(knob("calor", "Calor", 546, 290, 74));
        aB = tog("aireOn", "Aire", 655, 96, 90); aK.add(knob("aire", "Brillo", 655, 136, 90)); aK.add(knob("desde", "Desde", 655, 280, 90));
        for (int i = 0; i < (int)presets().size(); ++i) pre.addItem(presets()[(size_t)i].name, i + 1);
        pre.setSelectedId(p.current + 1, dontSendNotification); pre.onChange = [this] { p.loadPreset(pre.getSelectedId() - 1); };
        pre.setBounds(560, 28, 230, 30); addAndMakeVisible(pre); setSize(900, 440);
    }
    void refresh() {
        for (auto* s : spK) s->setEnabled(spB->getToggleState()); canal.setEnabled(fB->getToggleState());
        for (auto* s : fK) s->setEnabled(fB->getToggleState()); for (auto* s : aK) s->setEnabled(aB->getToggleState());
        lev = jmax(p.peak.exchange(0), lev * .82f); repaint(805, 28, 70, 30);
    }
    void paint(Graphics& g) override {
        g.fillAll(kBody); g.setColour(kRed); g.fillRect(0, 0, 900, 8);
        g.setColour(kInk); g.setFont(FontOptions(34.f, Font::bold)); g.drawText("MUGRE", 30, 22, 200, 40, Justification::left);
        g.setFont(FontOptions(14.f)); g.drawText(u8("samples · versión de prueba 0.3"), 172, 34, 300, 22, Justification::left);
        g.setColour(kInk.withAlpha(.25f)); for (int x : {132, 355, 635, 762}) g.fillRect(x, 96, 1, 312);
        for (int i = 0; i < 8; ++i) { bool on = lev > Decibels::decibelsToGain(-42.f + 6 * i); g.setColour(on ? (i == 7 ? Colour(0xffff5a4a) : kRed) : kOff.withAlpha(.5f)); g.fillRect(808 + i * 8, 32, 6, 22); }
    }
    Proc& p; OwnedArray<Slider> knobs; OwnedArray<Label> labels; OwnedArray<ToggleButton> togs; ComboBox canal, pre;
    OwnedArray<AudioProcessorValueTreeState::SliderAttachment> sa; OwnedArray<AudioProcessorValueTreeState::ButtonAttachment> ba;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> ca;
    Array<Slider*> spK, fK, aK; ToggleButton *spB, *fB, *aB; float lev = 0;
};
struct Ed : AudioProcessorEditor, Timer {
    Ed(Proc& p) : AudioProcessorEditor(p), panel(p) {
        panel.setLookAndFeel(&look); addAndMakeVisible(panel); setResizable(true, true); getConstrainer()->setFixedAspectRatio(900.0 / 440);
        setResizeLimits(630, 308, 1800, 880); setSize(900, 440); startTimerHz(24);
    }
    ~Ed() override { panel.setLookAndFeel(nullptr); }
    void resized() override { panel.setTransform(AffineTransform::scale((float)getWidth() / 900.f)); }
    void timerCallback() override { panel.refresh(); }
    Look look; Panel panel;
};
AudioProcessorEditor* Proc::createEditor() { return new Ed(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
