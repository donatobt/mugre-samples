#include "../Source/Bajo.cpp"
int main(int, char** v) {
    ScopedJuceInitialiser_GUI g; Proc p; p.enableAllBuses(); p.setRateAndBufferSizeDetails(44100, 512); p.prepareToPlay(44100, 512);
    std::unique_ptr<AudioProcessorEditor> e(p.createEditor()); AudioBuffer<float> b(4, 512); MidiBuffer m; double ph = 0; const int ns[] = {33, 36, 40, 38, 31};
    for (int k = 0; k < 600; ++k) { double hz = 440 * std::pow(2, (ns[(k / 60) % 5] - 69 + .18) / 12);
        for (int i = 0; i < 512; ++i) { ph += hz / 44100; float s = .3f * (float)std::sin(6.2831853 * ph); b.setSample(0, i, s); b.setSample(1, i, s); float q = k % 40 < 4 || k > 596 ? .7f * (float)std::sin(6.2831853 * 60 * (k * 512 + i) / 44100) : 0; b.setSample(2, i, q); b.setSample(3, i, q); }
        p.processBlock(b, m); if (k % 4 == 0 || k == 599) dynamic_cast<Timer*>(e.get())->timerCallback(); }
    auto im = e->createComponentSnapshot(e->getLocalBounds(), true, 2.f); File f(v[1]); f.deleteFile(); FileOutputStream o(f); PNGImageFormat().writeImageToStream(im, o);
}
