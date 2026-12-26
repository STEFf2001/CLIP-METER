// Test del plugin completo: uscita identica bit per bit all'ingresso, latenza 0,
// misure collegate al motore, impostazioni salvate nel progetto.
// Con un argomento, salva anche immagini PNG dell'interfaccia in quella cartella.

#include "PluginProcessor.h"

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

    p.prepareToPlay (48000.0, 512);
    check (p.getResults (0).hasSignal, "la misura resta se l'host riprepara il plugin senza cambiamenti");

    p.resetMeasurement();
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

void saveEditorImage (ClipMeterProcessor& p, const juce::File& file)
{
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditorAndMakeActive());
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

    {
        ClipMeterProcessor p;

        for (const auto& set : { juce::AudioChannelSet::mono(), juce::AudioChannelSet::stereo() })
            for (double sampleRate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
                for (int blockSize : { 1, 32, 512, 4096 })
                    testPassthrough (p, set, sampleRate, blockSize);
    }

    ClipMeterProcessor measured, settings;
    testMeasurement (measured);
    playSine (measured, 0.9f, 0.6f);
    testSettings (settings);

    if (argc > 1)
    {
        const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
        saveEditorImage (measured, folder.getChildFile ("auto.png"));
        saveEditorImage (settings, folder.getChildFile ("manual.png"));
    }

    std::cout << (failures == 0 ? "Tutti i test superati" : "Test falliti") << std::endl;
    return failures == 0 ? 0 : 1;
}
