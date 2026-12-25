// Aspecto comun de la familia Mugre. Cada plugin define antes cBody, cPanel, cDim y cDark.
#pragma once
static String u8(const char* s) { return String::fromUTF8(s); }
static const Colour cCream(0xffefe6d2), cAmber(0xffffa63d), cLcd(0xff1d1408);
static const char* const kNotes[] = {"Do","Do#","Re","Re#","Mi","Fa","Fa#","Sol","Sol#","La","La#","Si"};
static String keyName(int k) { return String(kNotes[k % 12]) + (k < 12 ? " mayor" : " menor"); }
static String sureness(float c) { return c > .55f ? "seguro" : c > .22f ? "probable" : "dudoso"; }

// La imagen es de cada ventana. Nunca estatica: en Windows se liberaria al descargar la DLL y colgaria a FL al cerrar.
static Image loadLogo() { return ImageFileFormat::loadFrom(BinaryData::logo_png, (size_t)BinaryData::logo_pngSize); }
static void drawLogo(Graphics& g, const Image& im) {
    g.setImageResamplingQuality(Graphics::highResamplingQuality); g.drawImage(im, {840.f, 6.f, 88.f, 82.f}, RectanglePlacement::centred);
}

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

