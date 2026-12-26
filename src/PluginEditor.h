#pragma once

#include "PluginProcessor.h"
#include "ScopeViews.h"

class ClipMeterEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit ClipMeterEditor (ClipMeterProcessor&);
    ~ClipMeterEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Legge i dati nuovi e aggiorna ciò che è cambiato. */
    void update (bool includingNumbers);

private:
    using Results = std::array<clipmeter::ClipResults, ClipMeterProcessor::maxChannels>;

    // I testi mostrati: si ridisegna solo quando cambiano.
    struct Texts
    {
        juce::String verdict, duration;
        juce::Colour verdictColour;
        std::array<juce::String, ClipMeterProcessor::maxChannels> clip, ceiling, rate, longest, peak;

        bool operator== (const Texts&) const;
    };

    void timerCallback() override;
    void updateNumbers();
    Texts describe (const Results&, bool manual) const;
    void modeChanged (bool manual);
    void showDetails (bool);
    void suggest();
    void reset();
    juce::String channelName (int channel) const;

    ClipMeterProcessor& owner;

    juce::TextButton autoButton { "AUTO" }, manualButton { "MANUAL" }, suggestButton { "Suggerisci" },
                     resetButton { "RESET" }, detailsButton;
    juce::Slider ceilingSlider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label message;
    WaveformView waveform;
    PlateauView plateauView;

    int numChannels = 0, ticks = 0;
    bool detailsVisible = false;
    Texts texts;
    std::array<ScopeFeed::Column, 512> newColumns;
    ScopeFeed::Plateau newPlateau;
    juce::Rectangle<int> verdictArea, cardsArea, tableArea, noteArea;

    juce::ParameterAttachment modeAttachment;
    juce::AudioProcessorValueTreeState::SliderAttachment ceilingAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClipMeterEditor)
};
