#pragma once

#include "PluginProcessor.h"
#include "ScopeViews.h"

/** Scheda di stereofonia e compatibilità mono. */
class StereoPage final : public juce::Component
{
public:
    explicit StereoPage (ClipMeterProcessor&);

    static constexpr int preferredHeight = 440;

    void update (bool includingNumbers);
    void clearViews();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int numBands = clipmeter::StereoResults::numBands;

    struct Row
    {
        juce::String correlation, difference, mono;
        float bar = 0.0f;           // da -1 a +1
        bool hasBar = false, warning = false;
        bool operator== (const Row&) const;
    };

    void updateNumbers();
    static Row describe (const clipmeter::StereoResults::Measure&);
    void drawCorrelationBar (juce::Graphics&, juce::Rectangle<float>, float value, bool visible, juce::Colour) const;

    ClipMeterProcessor& owner;
    GoniometerView goniometer;
    std::array<ScopeFeed::Point, 4096> points;

    juce::Slider warningSlider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::ComboBox warningBand;

    bool isStereo = true;
    juce::String verdict;
    juce::Colour verdictColour;
    Row total;
    std::array<Row, numBands> rows;
    float live = 0.0f;
    bool hasLive = false;

    juce::Rectangle<int> liveArea, summaryArea, tableArea, warningArea;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StereoPage)
};
