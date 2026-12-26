// Verifica che l'uscita sia identica bit per bit all'ingresso e la latenza sia 0.
// Con un argomento, salva anche un'immagine PNG dell'interfaccia.

#include "PluginProcessor.h"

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

void saveEditorImage (juce::AudioProcessor& p, const juce::String& path)
{
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditorAndMakeActive());
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (path);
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
    std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());

    for (const auto& set : { juce::AudioChannelSet::mono(), juce::AudioChannelSet::stereo() })
        for (double sampleRate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
            for (int blockSize : { 1, 32, 512, 4096 })
                testPassthrough (*p, set, sampleRate, blockSize);

    if (argc > 1)
        saveEditorImage (*p, argv[1]);

    std::cout << (failures == 0 ? "Tutti i test superati" : "Test falliti") << std::endl;
    return failures == 0 ? 0 : 1;
}
