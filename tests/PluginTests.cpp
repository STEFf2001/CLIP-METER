// Test del plugin completo: uscita identica bit per bit all'ingresso, latenza 0,
// misure collegate al motore, impostazioni salvate nel progetto.
// Con un argomento, salva anche immagini PNG dell'interfaccia in quella cartella.

#include "PluginEditor.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    if (! ok)
    {
        ++failures;
        std::cout << "ERRORE: " << what << std::endl;
    }
}

void fillWithDifficultValues (juce::AudioBuffer<float>& buffer, juce::Random& random)
{
    using Limits = std::numeric_limits<float>;
    // Valori che un'elaborazione anche minima altererebbe.
    const float special[] { 0.0f, -0.0f, 1.0f, -1.0f, 4.0f, Limits::denorm_min(),
                            -Limits::denorm_min(), Limits::min(), Limits::max(),
                            Limits::infinity(), Limits::quiet_NaN() };

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.setSample (ch, i, i % 3 == 0 ? special[random.nextInt ((int) std::size (special))]
                                                : random.nextFloat() * 4.0f - 2.0f);
}

void testPassthrough (juce::AudioProcessor& p, const juce::AudioChannelSet& set,
                      double sampleRate, int blockSize)
{
    const auto name = set.getDescription() + ", " + juce::String (sampleRate)
                    + " Hz, blocco " + juce::String (blockSize);

    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (set);
    layout.outputBuses.add (set);
    check (p.setBusesLayout (layout), "configurazione rifiutata: " + name);

    p.setRateAndBufferSizeDetails (sampleRate, blockSize);
    p.prepareToPlay (sampleRate, blockSize);
    check (p.getLatencySamples() == 0, "latenza diversa da 0: " + name);

    juce::Random random (1234);
    juce::MidiBuffer midi;

    for (int block = 0; block < 8; ++block)
    {
        juce::AudioBuffer<float> audio (set.size(), blockSize);
        fillWithDifficultValues (audio, random);
        juce::AudioBuffer<float> original;
        original.makeCopyOf (audio);

        p.processBlock (audio, midi);

        for (int ch = 0; ch < set.size(); ++ch)
            check (std::memcmp (audio.getReadPointer (ch), original.getReadPointer (ch),
                                sizeof (float) * (size_t) blockSize) == 0,
                   "uscita diversa dall'ingresso: " + name);
    }

    p.releaseResources();
}

void playSine (ClipMeterProcessor& p, float amplitude, float limit)
{
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    juce::MidiBuffer midi;

    for (int block = 0, n = 0; block < 200; ++block)
    {
        juce::AudioBuffer<float> audio (2, 512);

        for (int i = 0; i < 512; ++i, ++n)
        {
            const auto x = amplitude * std::sin (juce::MathConstants<double>::twoPi * 60.0 * n / 48000.0);
            audio.setSample (0, i, juce::jlimit (-limit, limit, (float) x));
            audio.setSample (1, i, (float) (0.9 * x));   // canale destro pulito
        }

        p.processBlock (audio, midi);
    }
}

void testMeasurement (ClipMeterProcessor& p)
{
    playSine (p, 0.9f, 0.6f);
    const auto left = p.getResults (0), right = p.getResults (1);
    check (left.clippingDetected && std::abs (left.ceilingDb + 4.437) < 0.05, "clipping a sinistra");
    check (right.hasSignal && ! right.clippingDetected, "destro pulito");

    const auto loudness = p.getLoudness();
    check (std::abs (loudness.channels[0].samplePeak + 4.437) < 0.01
               && std::abs (loudness.channels[1].samplePeak + 1.83) < 0.01, "picchi");
    check (loudness.integrated > -10.0 && loudness.integrated < 0.0, "loudness collegata");

    p.prepareToPlay (48000.0, 512);
    check (p.getResults (0).hasSignal, "la misura resta se l'host riprepara il plugin senza cambiamenti");

    // Destro non clippato ma sincrono: correlazione alta e R più forte.
    const auto stereo = p.getStereo();
    check (stereo.total.correlation > 0.95 && stereo.total.difference > 0.0, "misura stereo collegata");
    check (stereo.bands[1].hasCorrelation || stereo.bands[2].hasCorrelation, "bande stereo");

    p.resetMeasurement();
    check (! p.getStereo().total.isValid, "reset della misura stereo");
    check (! clipmeter::LoudnessResults::isValid (p.getLoudness().integrated), "reset della loudness");
    check (! p.getResults (0).hasSignal && ! p.applySuggestedCeiling(), "reset");
}

void testSettings (ClipMeterProcessor& p)
{
    playSine (p, 0.9f, 0.6f);
    p.parameters.getParameter (ClipMeterProcessor::modeId)->setValueNotifyingHost (1.0f);
    check (p.isManual() && p.applySuggestedCeiling(), "Suggerisci");
    const auto ceiling = p.getResults (0).ceilingDb;
    check (std::abs (ceiling + 4.425) < 0.001, "ceiling proposto " + juce::String (ceiling, 4));

    juce::MemoryBlock state;
    p.getStateInformation (state);
    ClipMeterProcessor other;
    other.setStateInformation (state.getData(), (int) state.getSize());
    other.setPlayConfigDetails (2, 2, 48000.0, 512);
    playSine (other, 0.5f, 1.0f);
    check (other.isManual() && std::abs (other.getResults (0).ceilingDb - ceiling) < 0.001, "impostazioni salvate");
}

void testScope (ClipMeterProcessor& p)
{
    ScopeFeed::Plateau plateau;
    std::array<ScopeFeed::Column, 512> columns;

    playSine (p, 0.9f, 0.6f);
    check (p.scope.readColumns (columns.data(), 512) == 0 && ! p.scope.readLatestPlateau (plateau),
           "a finestra chiusa non si preparano dati");

    p.scope.setActive (true);
    ScopeFeed::Selection selection;
    selection.enabled = true;
    selection.ceilingDb[0] = -4.425f;
    p.scope.setSelection (selection);
    playSine (p, 0.9f, 0.6f);

    // 200 blocchi da 512 campioni a 48 kHz = 213 colonne da 480.
    const auto count = p.scope.readColumns (columns.data(), 512);
    check (std::abs (count - 213) <= 1, "numero di colonne: " + juce::String (count));

    float low = 0.0f, high = 0.0f, right = 0.0f;
    for (int i = 0; i < count; ++i)
    {
        low = juce::jmin (low, columns[(size_t) i].low[0]);
        high = juce::jmax (high, columns[(size_t) i].high[0]);
        right = juce::jmax (right, columns[(size_t) i].high[1]);
    }
    check (std::abs (low + 0.6f) < 1.0e-6f && std::abs (high - 0.6f) < 1.0e-6f && std::abs (right - 0.81f) < 1.0e-3f,
           "minimi e massimi");

    check (p.scope.readLatestPlateau (plateau), "plateau per lo zoom");
    check (plateau.channel == 0 && plateau.length > 200 && plateau.last - plateau.first + 1 == (int) plateau.length,
           "estremi dello zoom");
    bool aligned = plateau.first > 0 && plateau.last < plateau.numSamples - 1;
    for (int i = plateau.first + 1; i < plateau.last; ++i)
        aligned = aligned && std::abs (std::abs (plateau.samples[(size_t) i]) - 0.6f) < 1.0e-3f;
    check (aligned && std::abs (plateau.samples[0]) < 0.55f
               && std::abs (plateau.samples[(size_t) plateau.numSamples - 1]) < 0.55f, "campioni dello zoom");

    // Goniometro: dati solo se la sua scheda è aperta.
    std::array<ScopeFeed::Point, 4096> points;
    check (p.scope.readPoints (points.data(), 4096) == 0, "goniometro spento");
    p.scope.setGoniometerEnabled (true);
    playSine (p, 0.9f, 0.6f);
    const auto numPoints = p.scope.readPoints (points.data(), 4096);
    check (numPoints > 4000 && std::abs (points[10].left) <= 0.6f && ! juce::exactlyEqual (points[10].right, 0.0f),
           "punti del goniometro: " + juce::String (numPoints));

    p.scope.setActive (false);
}

bool waitForReferences (ClipMeterProcessor& p, size_t count)
{
    for (int i = 0; i < 1000 && p.getReferences().size() < count; ++i)
    {
        juce::Thread::sleep (10);
        p.collectFinishedReferences();
    }

    return p.getReferences().size() == count;
}

// Segnale con bassi, medi e rumore, clippato a 0,7.
juce::AudioBuffer<float> makeSong (double sampleRate, double seconds, float brightness)
{
    juce::AudioBuffer<float> audio (2, (int) (sampleRate * seconds));
    juce::Random random (11);

    for (int i = 0; i < audio.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto tone = [&] (double f) { return (float) std::sin (juce::MathConstants<double>::twoPi * f * i / sampleRate); };
            const auto x = 0.6f * tone (50.0) + 0.3f * tone (330.0 + 5.0 * ch) + brightness * (random.nextFloat() - 0.5f);
            audio.setSample (ch, i, juce::jlimit (-0.7f, 0.7f, x));
        }

    return audio;
}

void play (ClipMeterProcessor& p, const juce::AudioBuffer<float>& song, double sampleRate)
{
    p.setPlayConfigDetails (2, 2, sampleRate, 512);
    p.setNonRealtime (true);    // qui l'audio corre più del tempo reale, come in un bounce
    p.prepareToPlay (sampleRate, 512);
    juce::MidiBuffer midi;

    for (int start = 0; start + 512 <= song.getNumSamples(); start += 512)
    {
        juce::AudioBuffer<float> block (2, 512);
        for (int ch = 0; ch < 2; ++ch)
            block.copyFrom (ch, 0, song, ch, start, 512);
        p.processBlock (block, midi);
    }
}

void writeAudio (const juce::File& file, juce::AudioFormat& format, const juce::AudioBuffer<float>& audio, double sampleRate, int bits)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (sampleRate)
                                                            .withNumChannels (2).withBitsPerSample (bits));
    check (writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()), "scrittura di " + file.getFileName());
}

void testReferences()
{
    const juce::TemporaryFile wav (".wav"), flac (".flac"), exported (Reference::fileExtension), broken (Reference::fileExtension);
    const auto song = makeSong (48000.0, 6.0, 0.1f);
    juce::WavAudioFormat wavFormat;
    juce::FlacAudioFormat flacFormat;
    writeAudio (wav.getFile(), wavFormat, song, 48000.0, 24);
    writeAudio (flac.getFile(), flacFormat, song, 48000.0, 24);

    ClipMeterProcessor p;
    check (! p.captureReference(), "cattura senza segnale");
    play (p, song, 48000.0);
    const auto live = p.getMeasurement();
    check (live.spectrum.isValid && Measurement::isValid (live.clipPercent), "misura completa");

    // Lo stesso brano da file, a qualsiasi formato, dà le stesse misure.
    p.addReferenceFiles ({ wav.getFile(), flac.getFile() });
    check (waitForReferences (p, 2), "analisi dei file");
    const std::vector<double> edges { 20, 40, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000, 20000 };

    for (const auto& r : p.getReferences())
    {
        const auto& m = r.measurement;
        check (std::abs (m.lufs - live.lufs) < 0.02 && std::abs (m.truePeak - live.truePeak) < 0.02
                   && std::abs (m.crest - live.crest) < 0.02 && std::abs (m.clipPercent - live.clipPercent) < 0.05
                   && std::abs (m.correlation - live.correlation) < 0.01, "misure del riferimento " + r.name);
        const auto a = m.spectrum.shares (edges), b = live.spectrum.shares (edges);

        for (size_t i = 0; i < a.size(); ++i)
            check (std::abs (10.0 * std::log10 (a[i] / b[i])) < 0.1, "banda " + juce::String ((int) i));

        check (r.lossyFormat.isEmpty(), "formato senza perdita");
    }

    // Nome, cattura, selezione, esportazione.
    check (p.captureReference() && p.getReferences().size() == 3, "cattura");
    const auto id = p.getSelectedReference();
    p.renameReference (id, "Il mio riferimento");
    const auto captured = p.getReferences().back();
    check (captured.id == id && captured.name == "Il mio riferimento", "rinomina");
    check (captured.saveTo (exported.getFile()), "esportazione");
    broken.getFile().replaceWithText ("<Reference version=\"1\" id=\"x\" spectrum=\"4.AAAA\"/>");

    // Il progetto salvato contiene tutto; il file esportato si ricarica altrove.
    juce::MemoryBlock state;
    p.getStateInformation (state);
    ClipMeterProcessor other;
    other.setStateInformation (state.getData(), (int) state.getSize());
    check (other.getReferences().size() == 3 && other.getSelectedReference() == id, "riferimenti nel progetto");
    other.addReferenceFiles ({ broken.getFile(), exported.getFile() });
    check (waitForReferences (other, 4), "riferimento importato");
    check (other.takeReferenceError().isNotEmpty(), "file non valido segnalato");
    const auto imported = other.getReferences().back();
    check (imported.name == "Il mio riferimento" && imported.id != id
               && std::abs (imported.measurement.lufs - live.lufs) < 1.0e-6, "contenuto importato");

    other.removeReference (id);
    check (other.getReferences().size() == 3 && other.getSelectedReference().isEmpty(), "eliminazione");

   #if JUCE_MAC
    // Gli MP3 li legge Core Audio, che c'è solo su macOS.
    ClipMeterProcessor mp3;
    mp3.addReferenceFiles ({ juce::File (TEST_DATA_DIR).getChildFile ("tono_700hz.mp3") });
    check (waitForReferences (mp3, 1), "lettura MP3: " + mp3.takeReferenceError());

    if (const auto all = mp3.getReferences(); all.size() == 1)
        check (all[0].lossyFormat == "MP3" && all[0].measurement.spectrum.shares ({ 20, 500, 1000, 20000 })[1] > 0.99, "contenuto MP3");
   #endif

    // Chiudere durante un'analisi non deve bloccare né far cadere il plugin.
    ClipMeterProcessor closing;
    closing.addReferenceFiles ({ wav.getFile(), flac.getFile(), wav.getFile() });
}

void testRealtimeSpectrum()
{
    // In tempo reale lo spettro si calcola nel thread condiviso.
    ClipMeterProcessor p;
    playSine (p, 0.5f, 1.0f);
    const auto spectrum = p.getMeasurement().spectrum;
    check (spectrum.isValid && spectrum.shares ({ 20, 40, 80, 20000 })[1] > 0.99, "spettro in tempo reale");
    p.resetMeasurement();
    check (! p.getMeasurement().spectrum.isValid, "reset dello spettro");
}

void testEdges()
{
    const auto parse = [] (const char* text) { return SpectrumPage::parseEdges (text); };
    check (parse ("20, 60, 250, 2k, 20k") == std::vector<double> ({ 20, 60, 250, 2000, 20000 }), "confini");
    check (parse ("20-1.5k-8000").size() == 3, "confini con trattini");
    for (const auto* wrong : { "", "20", "100, 50", "20, abc", "5, 100", "20, 30k", "20, k" })
        check (parse (wrong).empty(), juce::String ("confini non validi: ") + wrong);
}

void saveSpectrumImages (const juce::File& folder)
{
    ClipMeterProcessor p;
    play (p, makeSong (44100.0, 5.0, 0.4f), 44100.0);
    p.captureReference();
    p.renameReference (p.getSelectedReference(), "Brano di riferimento");
    p.resetMeasurement();
    play (p, makeSong (48000.0, 5.0, 0.1f), 48000.0);
    p.parameters.state.setProperty ("tab", 3, nullptr);
    const auto selected = p.getSelectedReference();

    for (const bool compare : { false, true })
    {
        p.selectReference (compare ? selected : juce::String());
        const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditorAndMakeActive());
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        const auto file = folder.getChildFile (compare ? "spectrum_compare.png" : "spectrum.png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        check (juce::PNGImageFormat().writeImageToStream (image, stream), "immagine non salvata");
        p.editorBeingDeleted (editor.get());
    }
}

// Costo indicativo, solo stampato: dipende dalla macchina.
void printCosts()
{
    ClipMeterProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    juce::Random random (1);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio (2, 512);
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditorAndMakeActive());
    juce::Image screen (juce::Image::RGB, editor->getWidth() * 2, editor->getHeight() * 2, true);
    using Clock = std::chrono::steady_clock;
    std::chrono::duration<double, std::milli> process {}, paint {};
    constexpr int blocks = 940;   // circa 10 secondi

    for (int b = 0, frames = 0; b < blocks; ++b)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                audio.setSample (ch, i, juce::jlimit (-0.8f, 0.8f, random.nextFloat() * 2.0f - 1.0f));

        auto start = Clock::now();
        p.processBlock (audio, midi);
        process += Clock::now() - start;

        if (b % 3 == 0)
        {
            start = Clock::now();
            dynamic_cast<ClipMeterEditor&> (*editor).update (++frames % 3 == 0);
            juce::Graphics g (screen);
            g.addTransform (juce::AffineTransform::scale (2.0f));
            editor->paintEntireComponent (g, true);
            paint += Clock::now() - start;
        }
    }

    std::cout << "Per 10 s di audio stereo: motore " << process.count() << " ms, grafica (tutta la finestra) "
              << paint.count() << " ms" << std::endl;
    p.editorBeingDeleted (editor.get());
}

// Bassi in controfase, medi larghi: deve comparire l'avviso.
void saveStereoImage (const juce::File& file)
{
    ClipMeterProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    p.parameters.state.setProperty ("tab", 2, nullptr);
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditorAndMakeActive());
    juce::Random random (3);
    juce::MidiBuffer midi;
    int n = 0;

    for (int block = 0; block < 400; ++block)
    {
        juce::AudioBuffer<float> audio (2, 512);

        for (int i = 0; i < 512; ++i, ++n)
        {
            const auto tone = [&] (double f, double phase) { return (float) std::sin (juce::MathConstants<double>::twoPi * f * n / 48000.0 + phase); };
            const auto common = 0.25f * tone (90.0, 0.0) + 0.1f * tone (700.0, 0.0);
            audio.setSample (0, i, common + 0.12f * tone (50.0, 0.0) + 0.1f * (random.nextFloat() - 0.5f));
            audio.setSample (1, i, common + 0.12f * tone (50.0, 2.6) + 0.1f * (random.nextFloat() - 0.5f));
        }

        p.processBlock (audio, midi);

        if (block % 3 == 0)
            dynamic_cast<ClipMeterEditor&> (*editor).update (true);
    }

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    check (juce::PNGImageFormat().writeImageToStream (image, stream), "immagine non salvata");
    p.editorBeingDeleted (editor.get());
}

void saveEditorImage (ClipMeterProcessor& p, const juce::File& file, float limit)
{
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditorAndMakeActive());
    auto& view = dynamic_cast<ClipMeterEditor&> (*editor);

    // Suona a finestra aperta, come in Logic, con volume che cresce.
    for (int i = 0; i < 6; ++i)
    {
        playSine (p, 0.35f + 0.1f * (float) i, limit);
        view.update (true);
    }

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    check (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream),
           "immagine non salvata");

    // Un host lo fa sempre prima di distruggere l'editor.
    p.editorBeingDeleted (editor.get());
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    for (bool windowOpen : { false, true })
    {
        ClipMeterProcessor p;
        p.scope.setActive (windowOpen);

        for (const auto& set : { juce::AudioChannelSet::mono(), juce::AudioChannelSet::stereo() })
            for (double sampleRate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
                for (int blockSize : { 1, 32, 512, 4096 })
                    testPassthrough (p, set, sampleRate, blockSize);
    }

    ClipMeterProcessor measured, settings, scoped;
    testScope (scoped);
    testReferences();
    testRealtimeSpectrum();
    testEdges();
    testMeasurement (measured);
    testSettings (settings);

    if (argc > 1)
    {
        const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
        saveEditorImage (measured, folder.getChildFile ("auto.png"), 0.7f);
        settings.parameters.state.setProperty ("showDetails", true, nullptr);
        saveEditorImage (settings, folder.getChildFile ("manual.png"), 0.6f);
        measured.parameters.state.setProperty ("tab", 1, nullptr);
        saveEditorImage (measured, folder.getChildFile ("loudness.png"), 0.7f);
        saveSpectrumImages (folder);
        saveStereoImage (folder.getChildFile ("stereo.png"));
        printCosts();
    }

    std::cout << (failures == 0 ? "Tutti i test superati" : "Test falliti") << std::endl;
    return failures == 0 ? 0 : 1;
}
