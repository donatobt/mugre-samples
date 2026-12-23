#include "../Source/Plugin.cpp"
int main(int, char** v) {
    ScopedJuceInitialiser_GUI g; Proc p; int i = 1;
    for (int preset : {0, 1}) { p.loadPreset(preset); std::unique_ptr<AudioProcessorEditor> e(p.createEditor());
        for (int k = 0; k < 3; ++k) dynamic_cast<Timer*>(e.get())->timerCallback();
        auto im = e->createComponentSnapshot(e->getLocalBounds(), true, 2.f); File f(v[i++]); f.deleteFile(); FileOutputStream o(f); PNGImageFormat().writeImageToStream(im, o); }
}
