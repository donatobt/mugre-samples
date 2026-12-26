// Lectura de archivos y piezas de ventana que comparten Buscador y Tempo
#pragma once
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
struct Clip : ReferenceCountedObject { using Ptr = ReferenceCountedObjectPtr<Clip>; std::vector<std::vector<float>> ch; double fs = 44100, beats = 0; std::vector<float> wave; void draw() { wave.assign(300, 0.f); const size_t n = ch[0].size(); for (size_t i = 0; i < n; ++i) { auto& w = wave[i * 300 / n]; w = jmax(w, std::abs(ch[0][i])); } } };
struct Tile : Component {
    std::function<File()> file; String text; bool ready = false, dragging = false; Tile() { setMouseCursor(MouseCursor::DraggingHandCursor); }
    void paint(Graphics& g) override { auto r = getLocalBounds().toFloat().reduced(1); g.setColour(ready ? cCream : cDark); g.fillRoundedRectangle(r, 4); g.setColour(ready ? cDark : cDim); if (ready) for (int i = 0; i < 6; ++i) g.fillEllipse(10.f + (i % 2) * 6, 11.f + (i / 2) * 6, 3, 3); g.setFont(FontOptions(14.f, Font::bold)); g.drawText(text, getLocalBounds().withTrimmedLeft(ready ? 20 : 0), Justification::centred); }
    void mouseDown(const MouseEvent&) override { dragging = false; }
    void mouseDrag(const MouseEvent& e) override { if (ready && !dragging && e.getDistanceFromDragStart() > 5) { dragging = true; const auto f = file(); if (f.existsAsFile()) DragAndDropContainer::performExternalDragDropOfFiles({f.getFullPathName()}, false, this); } }
};
