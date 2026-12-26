#pragma once

#include "PluginProcessor.h"

class ClipMeterEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit ClipMeterEditor (ClipMeterProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum Row { clipPercent, ceiling, plateauRate, longestPlateau, samplePeak, numRows };

    void timerCallback() override      { refresh(); }
    void refresh();
    void modeChanged (bool manual);
    void suggest();
    juce::StringArray describe (const clipmeter::ClipResults&) const;

    ClipMeterProcessor& owner;

    juce::TextButton autoButton { "AUTO" }, manualButton { "MANUAL" },
                     suggestButton { "Suggerisci" }, resetButton { "RESET" };
    juce::Slider ceilingSlider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label message;

    int numChannels = 0;
    std::array<juce::StringArray, ClipMeterProcessor::maxChannels> texts;
    juce::Rectangle<int> tableArea, noteArea;

    juce::ParameterAttachment modeAttachment;
    juce::AudioProcessorValueTreeState::SliderAttachment ceilingAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClipMeterEditor)
};
