#pragma once

#include "PluginProcessor.h"

class ClipMeterEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ClipMeterEditor (ClipMeterProcessor&);

    void paint (juce::Graphics&) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClipMeterEditor)
};
