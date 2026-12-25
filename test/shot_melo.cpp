#include "../Source/Melodias.cpp"
struct Head : AudioPlayHead { double q = 0; Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm(82.0); i.setPpqPosition(q); i.setIsPlaying(true); return i; } };
int main(int, char** v) {
    ScopedJuceInitialiser_GUI g; const auto t0 = Time::getMillisecondCounterHiRes(); Proc p; p.setRateAndBufferSizeDetails(44100, 512); p.prepareToPlay(44100, 512); printf("carga %.0f ms, latencia %d\n", Time::getMillisecondCounterHiRes() - t0, p.getLatencySamples());
    Head h; p.setPlayHead(&h); std::unique_ptr<AudioProcessorEditor> e(p.createEditor()); AudioBuffer<float> b(2, 512); MidiBuffer m; float pk = 0; double t = Time::getMillisecondCounterHiRes();
    for (int mode = 0; mode < 4; ++mode) { // con FL en play: nada, Escuchar, Tocar con FL, y despues de arrastrar
        if (mode == 1) p.preview = true; if (mode == 2) { p.preview = false; p.st.getParameter("seguir")->setValueNotifyingHost(1.f); } if (mode == 3) p.stopLoop();
        for (int k = 0; k < 400; ++k) { p.processBlock(b, m); h.q += 512 * 82.0 / 60 / 44100; } float x = 0; for (int k = 0; k < 300; ++k) { p.processBlock(b, m); h.q += 512 * 82.0 / 60 / 44100; x = jmax(x, b.getMagnitude(0, 512)); } printf("play de FL, modo %d: pico %.4f\n", mode, x); }
    p.preview = true; t = Time::getMillisecondCounterHiRes();
    for (int k = 0; k < 700; ++k) { p.processBlock(b, m); h.q += 512 * 82.0 / 60 / 44100; pk = jmax(pk, b.getMagnitude(0, 512)); if (k == 500) p.renderAudio(); if (k % 4 == 0) dynamic_cast<Timer*>(e.get())->timerCallback(); }
    printf("pico %.2f, tiempo real x%.0f\n", pk, 700 * 512 / 44.1 / (Time::getMillisecondCounterHiRes() - t));
    MemoryBlock s; p.getStateInformation(s); Proc r; r.setStateInformation(s.getData(), (int)s.getSize()); bool same = r.shown.notes.size() == p.shown.notes.size(); for (size_t i = 0; same && i < p.shown.notes.size(); ++i) same = p.shown.notes[i].pitch == r.shown.notes[i].pitch && p.shown.notes[i].start == r.shown.notes[i].start; printf("guardar y abrir igual: %d\n", same);
    { Proc a; auto t = a.st.copyState(); for (auto* id : {"acordesCada", "nivelAc", "modo", "tipo", "estiloBajo"}) t.removeChild(t.getChildWithProperty("id", id), nullptr); t.setProperty("cs", 9, nullptr); t.setProperty("ms", 4, nullptr); MemoryBlock o; AudioProcessor::copyXmlToBinary(*t.createXml(), o);
      Proc c; c.setStateInformation(o.getData(), (int)o.getSize()); printf("estado viejo: acordes cada %d, modo %d, bajo %d, nivel %.2f\n", c.settings().every, c.settings().mode, c.settings().bassStyle, c.sound().chordVol); }
    auto mf = p.writeMidi(); MidiFile q; FileInputStream in(mf); q.readFrom(in); printf("%s: %d eventos\n", mf.getFileName().toRawUTF8(), q.getTrack(0)->getNumEvents());
    while (p.audioState == 1) Thread::sleep(20); dynamic_cast<Timer*>(e.get())->timerCallback(); printf("audio %d %s %lld bytes\n", p.audioState.load(), p.jobFile.getFullPathName().toRawUTF8(), (long long)p.jobFile.getSize());
    auto im = e->createComponentSnapshot(e->getLocalBounds(), true, 2.f); File f(v[1]); f.deleteFile(); FileOutputStream o(f); PNGImageFormat().writeImageToStream(im, o);
    // seccion Tension con violin, entrando por la mitad del loop
    p.loadPreset(10); p.st.getParameter("modo")->setValueNotifyingHost(p.st.getParameter("modo")->convertTo0to1((float)String(v[3]).getIntValue())); p.setDirt(2); p.st.getParameter("bajoOn")->setValueNotifyingHost(1.f); p.st.getParameter("tipo")->setValueNotifyingHost(p.st.getParameter("tipo")->convertTo0to1(5.f)); p.rebuild(); h.q = 13; float lo = 9, hi = 0;
    for (int k = 0; k < 900; ++k) { p.processBlock(b, m); h.q += 512 * 82.0 / 60 / 44100; if (k > 120) { float x = b.getRMSLevel(0, 0, 512); lo = jmin(lo, x); hi = jmax(hi, x); } if (k % 4 == 0) dynamic_cast<Timer*>(e.get())->timerCallback(); }
    printf("tension: %d notas, rms %.3f a %.3f\n", (int)p.shown.notes.size(), lo, hi); p.writeMidi(); { auto im2 = e->createComponentSnapshot(e->getLocalBounds(), true, 2.f); File f2(v[2]); f2.deleteFile(); FileOutputStream o2(f2); PNGImageFormat().writeImageToStream(im2, o2); }
}
