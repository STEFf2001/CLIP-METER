#pragma once

#include "ClipPage.h"
#include "LoudnessPage.h"

/** Finestra: intestazione, schede e RESET. Si aggiorna solo la scheda visibile. */
class ClipMeterEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit ClipMeterEditor (ClipMeterProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Legge i dati nuovi e aggiorna ciò che è cambiato. */
    void update (bool includingNumbers);

private:
    enum Tab { clippingTab, loudnessTab, numTabs };

    void timerCallback() override;
    void showTab (int);
    void updateSize();
    void updateDuration();

    ClipMeterProcessor& owner;
    ClipPage clipPage;
    LoudnessPage loudnessPage;
    std::array<juce::TextButton, numTabs> tabButtons;
    juce::TextButton resetButton { "RESET" };
    juce::Label duration;
    int currentTab = clippingTab, ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClipMeterEditor)
};
