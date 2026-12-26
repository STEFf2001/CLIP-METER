#pragma once

#include "PluginProcessor.h"
#include "ScopeViews.h"

/** Scheda del clipping: esito, clip%, onda e, a richiesta, i dettagli. */
class ClipPage final : public juce::Component
{
public:
    explicit ClipPage (ClipMeterProcessor&);
    ~ClipPage() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    int getPreferredHeight() const;
    std::function<void()> onHeightChange;

    /** Da chiamare dopo un reset della misura. */
    void clearViews();

    /** Legge i dati nuovi e aggiorna ciò che è cambiato. */
    void update (bool includingNumbers);

private:
    using Results = std::array<clipmeter::ClipResults, ClipMeterProcessor::maxChannels>;

    // I testi mostrati: si ridisegna solo quando cambiano.
    struct Texts
    {
        juce::String verdict;
        juce::Colour verdictColour;
        std::array<juce::String, ClipMeterProcessor::maxChannels> clip, ceiling, rate, longest, peak;

        bool operator== (const Texts&) const;
    };

    void updateNumbers();
    Texts describe (const Results&, bool manual) const;
    void modeChanged (bool manual);
    void showDetails (bool);
    void suggest();
    juce::String channelName (int channel) const;

    ClipMeterProcessor& owner;

    juce::TextButton autoButton { "AUTO" }, manualButton { "MANUAL" }, suggestButton { "Suggerisci" },
                     detailsButton;
    juce::Slider ceilingSlider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label message;
    WaveformView waveform;
    PlateauView plateauView;

    int numChannels = 0;
    bool detailsVisible = false;
    Texts texts;
    std::array<ScopeFeed::Column, 512> newColumns;
    ScopeFeed::Plateau newPlateau;
    juce::Rectangle<int> verdictArea, cardsArea, tableArea, noteArea;

    juce::ParameterAttachment modeAttachment;
    juce::AudioProcessorValueTreeState::SliderAttachment ceilingAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClipPage)
};
