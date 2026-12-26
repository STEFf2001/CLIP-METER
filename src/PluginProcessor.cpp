#include "PluginProcessor.h"
#include "PluginEditor.h"

ClipMeterProcessor::ClipMeterProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

void ClipMeterProcessor::prepareToPlay (double, int)
{
    setLatencySamples (0);
}

bool ClipMeterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Ingresso e uscita devono coincidere: una conversione mono/stereo
    // sarebbe già una modifica dell'audio.
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();

    return in == out && (out == juce::AudioChannelSet::mono()
                         || out == juce::AudioChannelSet::stereo());
}

void ClipMeterProcessor::processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    // JUCE lavora sul posto: il buffer contiene già l'ingresso e diventa
    // l'uscita. Non scriverci mai è ciò che rende il plugin passante bit per bit.
}

juce::AudioProcessorEditor* ClipMeterProcessor::createEditor()
{
    return new ClipMeterEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ClipMeterProcessor();
}
