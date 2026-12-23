#include "../Source/Plugin.cpp"
int main(int c, char** v) { // shot salida.png audio.f32
    ScopedJuceInitialiser_GUI g; Proc p; p.setRateAndBufferSizeDetails(44100, 512); p.prepareToPlay(44100, 512); if (c > 3) p.loadPreset(atoi(v[3]));
    std::unique_ptr<AudioProcessorEditor> e(p.createEditor()); AudioBuffer<float> b(2, 512); MidiBuffer m; FileInputStream in{File(String(v[2]))};
    for (int k = 0; k < 900 && !in.isExhausted(); ++k) { for (int i = 0; i < 512; ++i) { b.setSample(0, i, in.readFloat()); b.setSample(1, i, in.readFloat()); } p.processBlock(b, m); if (k % 4 == 0) dynamic_cast<Timer*>(e.get())->timerCallback(); }
    auto im = e->createComponentSnapshot(e->getLocalBounds(), true, 2.f); File f { String(v[1]) }; f.deleteFile(); FileOutputStream o(f); PNGImageFormat().writeImageToStream(im, o);
}
