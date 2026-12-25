// Hace lo mismo que FL al guardar y cerrar: abre dos copias con su ventana, toca audio,
// guarda el estado, cierra todo y descarga la DLL. Si se cuelga, el script lo corta por tiempo.
#include <juce_audio_utils/juce_audio_utils.h>
#include <thread>
using namespace juce;
static void say(const char* s) { static const auto t0 = Time::getMillisecondCounter(); printf("%6u ms  %s\n", Time::getMillisecondCounter() - t0, s); fflush(stdout); }
int main(int c, char** v) {
    bool ok = true;
    // Modo "fin": como FL, la DLL sigue cargada hasta que termina el proceso
    if (c > 2) { File b{String(v[1])}; auto* keep = new DynamicLibrary(); if (!keep->open(b.getChildFile("Contents/x86_64-win").getChildFile(b.getFileName()).getFullPathName())) { say("no pude retener la DLL"); return 1; } }
    {
        ScopedJuceInitialiser_GUI gui; { VST3PluginFormat f; OwnedArray<PluginDescription> d; f.findAllTypesForFile(d, String(v[1])); if (d.isEmpty()) { say("NO CARGA"); return 1; } say("cargado");
        std::unique_ptr<AudioPluginInstance> p[2]; std::unique_ptr<AudioProcessorEditor> e[2]; std::unique_ptr<DocumentWindow> w[2]; String err;
        for (int i = 0; i < 2; ++i) { p[i] = f.createInstanceFromDescription(*d[0], 44100, 512, err); if (!p[i]) { say(err.toRawUTF8()); return 1; } p[i]->prepareToPlay(44100, 512); }
        std::atomic<bool> run{true}; std::thread audio([&] { AudioBuffer<float> b(8, 512); MidiBuffer m; while (run) { for (auto& x : p) { b.clear(); x->processBlock(b, m); } Thread::sleep(5); } });
        for (int i = 0; i < 2; ++i) { e[i].reset(p[i]->createEditor()); w[i] = std::make_unique<DocumentWindow>("x", Colours::black, 0); w[i]->setUsingNativeTitleBar(true); w[i]->setContentNonOwned(e[i].get(), true); w[i]->setTopLeftPosition(20 + 60 * i, 20); w[i]->setVisible(true); }
        MessageManager::getInstance()->runDispatchLoopUntil(3000); say("ventanas abiertas");
        for (auto& x : p) { MemoryBlock s; x->getStateInformation(s); ok = ok && s.getSize() > 100; } say("guardado");
        for (int i = 0; i < 2; ++i) { w[i]->clearContentComponent(); e[i].reset(); w[i].reset(); } say("ventanas cerradas"); MessageManager::getInstance()->runDispatchLoopUntil(300);
        run = false; audio.join(); for (auto& x : p) { x->releaseResources(); x.reset(); } say("plugins cerrados"); }
        MessageManager::getInstance()->runDispatchLoopUntil(300); say("descargando la DLL");
    }
    say("DLL descargada"); return ok ? 0 : 1;
}
