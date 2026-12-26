#pragma once

#include "PluginProcessor.h"

/** Scheda di loudness e dinamica. */
class LoudnessPage final : public juce::Component
{
public:
    explicit LoudnessPage (ClipMeterProcessor&);

    static constexpr int preferredHeight = 374;

    void update();
    void paint (juce::Graphics&) override;

private:
    enum Value { integrated, truePeak, shortTerm, momentary, range, peakToLoudness, crest, dcOffset, numValues };

    ClipMeterProcessor& owner;
    std::array<juce::String, numValues> texts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoudnessPage)
};
