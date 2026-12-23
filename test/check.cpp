// Carga el VST3 como lo haria un DAW, procesa audio, prueba guardar/cargar y saca una foto de la ventana
#include <juce_audio_utils/juce_audio_utils.h>
using namespace juce;
int main(int, char** v) {
    ScopedJuceInitialiser_GUI gui; VST3PluginFormat f; OwnedArray<PluginDescription> d; f.findAllTypesForFile(d, v[1]);
    if (d.isEmpty()) { puts("NO CARGA"); return 1; }
    String err; auto p = f.createInstanceFromDescription(*d[0], 44100, 512, err); if (!p) { puts(err.toRawUTF8()); return 1; }
    printf("%s | params %d | canales %d/%d\n", p->getName().toRawUTF8(), p->getParameters().size(), p->getTotalNumInputChannels(), p->getTotalNumOutputChannels());
    Random r(1); MidiBuffer m; bool ok = true; float pk = 0;
    for (double fs : {44100., 48000., 96000., 192000.}) for (int bs : {1, 37, 512, 2048}) {
        p->releaseResources(); p->setRateAndBufferSizeDetails(fs, bs); p->prepareToPlay(fs, bs); AudioBuffer<float> b(jmax(p->getTotalNumInputChannels(), 2), bs);
        for (int k = 0; k < 20 + 4000 / bs; ++k) { for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < bs; ++i) b.setSample(c, i, r.nextFloat() - .5f);
            if (k % 5 == 0) for (auto* q : p->getParameters()) if (!q->getName(40).containsIgnoreCase("bypass")) q->setValue(r.nextFloat());
            p->processBlock(b, m); for (int c = 0; c < 2; ++c) for (int i = 0; i < bs; ++i) { float x = b.getSample(c, i); ok = ok && std::isfinite(x); pk = jmax(pk, std::abs(x)); } }
        if (bs == 512) printf("fs %.0f latencia %d\n", fs, p->getLatencySamples());
    }
    printf("finito %d pico %.2f\n", ok, pk);
    MemoryBlock s; p->getStateInformation(s); printf("estado %d bytes\n", (int)s.getSize()); p->setStateInformation(s.getData(), (int)s.getSize());
    for (auto* q : p->getParameters()) q->setValueNotifyingHost(q->getDefaultValue());
    std::unique_ptr<AudioProcessorEditor> e(p->createEditor()); DocumentWindow w("x", Colours::black, 0); w.setUsingNativeTitleBar(true); w.setContentNonOwned(e.get(), true); w.setTopLeftPosition(0, 0); w.setVisible(true);
    MessageManager::getInstance()->runDispatchLoopUntil(2500); system((String("import -window root ") + v[2]).toRawUTF8());
    w.clearContentComponent(); e.reset(); p.reset(); return ok ? 0 : 1;
}
