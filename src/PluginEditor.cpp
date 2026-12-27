#include "PluginEditor.h"

namespace
{
constexpr int editorWidth = 560, marginX = 20, marginY = 16, headerHeight = 38, tabsHeight = 30, tabsGap = 14;
constexpr int framesPerSecond = 30, framesPerNumbers = 3;
const juce::Identifier tabProperty { "tab" };
}

ClipMeterEditor::ClipMeterEditor (ClipMeterProcessor& p)
    : AudioProcessorEditor (p), owner (p), clipPage (p), loudnessPage (p), stereoPage (p), spectrumPage (p)
{
    setOpaque (true);

    const auto addButton = [this] (juce::TextButton& button)
    {
        button.setColour (juce::TextButton::buttonColourId, theme::panel);
        button.setColour (juce::TextButton::buttonOnColourId, theme::accent);
        button.setColour (juce::TextButton::textColourOffId, theme::text);
        button.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (button);
    };

    const char* names[numTabs] { "Clipping", "Loudness", "Stereo", "Spettro" };

    for (int tab = 0; tab < numTabs; ++tab)
    {
        auto& button = tabButtons[(size_t) tab];
        button.setButtonText (names[tab]);
        button.setConnectedEdges ((tab > 0 ? juce::Button::ConnectedOnLeft : 0)
                                  | (tab < numTabs - 1 ? juce::Button::ConnectedOnRight : 0));
        button.onClick = [this, tab] { showTab (tab); };
        addButton (button);
    }

    addButton (resetButton);
    resetButton.onClick = [this]
    {
        owner.resetMeasurement();
        clipPage.clearViews();
        stereoPage.clearViews();
        update (true);
    };

    duration.setColour (juce::Label::textColourId, theme::dimText);
    duration.setFont (juce::FontOptions (13.0f));
    duration.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (duration);

    addChildComponent (clipPage);
    addChildComponent (loudnessPage);
    addChildComponent (stereoPage);
    addChildComponent (spectrumPage);
    clipPage.onHeightChange = [this] { updateSize(); };
    showTab (juce::jlimit (0, numTabs - 1, (int) owner.parameters.state.getProperty (tabProperty, 0)));

    // Il timer esiste solo a finestra aperta, come tutta la preparazione grafica.
    startTimerHz (framesPerSecond);
}

void ClipMeterEditor::timerCallback()
{
    ticks = (ticks + 1) % framesPerNumbers;
    update (ticks == 0);   // onda a 30 fps, numeri a 10: di più non si leggono
}

void ClipMeterEditor::update (bool includingNumbers)
{
    clipPage.update (includingNumbers);

    if (currentTab == stereoTab)
        stereoPage.update (includingNumbers);

    if (includingNumbers)
    {
        updateDuration();

        if (currentTab == loudnessTab)
            loudnessPage.update();
        else if (currentTab == spectrumTab)
            spectrumPage.update();
    }
}

void ClipMeterEditor::updateDuration()
{
    double seconds = 0.0;

    for (int ch = 0; ch < ClipMeterProcessor::maxChannels; ++ch)
        seconds = juce::jmax (seconds, owner.getResults (ch).analysedSeconds);

    const auto total = (int) seconds;
    duration.setText (seconds > 0.0 ? "Totale su " + juce::String (total / 60) + ":"
                                          + juce::String (total % 60).paddedLeft ('0', 2)
                                    : juce::String(),
                      juce::dontSendNotification);
}

void ClipMeterEditor::showTab (int tab)
{
    currentTab = tab;
    owner.parameters.state.setProperty (tabProperty, tab, nullptr);

    for (int i = 0; i < numTabs; ++i)
        tabButtons[(size_t) i].setToggleState (i == tab, juce::dontSendNotification);

    clipPage.setVisible (tab == clippingTab);
    loudnessPage.setVisible (tab == loudnessTab);
    stereoPage.setVisible (tab == stereoTab);
    spectrumPage.setVisible (tab == spectrumTab);
    owner.scope.setGoniometerEnabled (tab == stereoTab);
    updateSize();
    update (true);
}

void ClipMeterEditor::updateSize()
{
    const auto pageHeight = currentTab == clippingTab ? clipPage.getPreferredHeight()
                          : currentTab == loudnessTab ? LoudnessPage::preferredHeight
                          : currentTab == stereoTab   ? StereoPage::preferredHeight
                                                      : SpectrumPage::preferredHeight;
    setSize (editorWidth, 2 * marginY + headerHeight + tabsHeight + tabsGap + pageHeight);
    resized();
}

void ClipMeterEditor::resized()
{
    auto area = getLocalBounds().reduced (marginX, marginY);
    area.removeFromTop (headerHeight);

    auto row = area.removeFromTop (tabsHeight);

    for (auto& button : tabButtons)
        button.setBounds (row.removeFromLeft (72));

    resetButton.setBounds (row.removeFromRight (80));
    row.removeFromRight (6);
    duration.setBounds (row);

    area.removeFromTop (tabsGap);
    clipPage.setBounds (area);
    loudnessPage.setBounds (area);
    stereoPage.setBounds (area);
    spectrumPage.setBounds (area);
}

bool ClipMeterEditor::isInterestedInFileDrag (const juce::StringArray& paths)
{
    for (const auto& path : paths)
        if (FileAnalyser::canRead (juce::File (path)))
            return true;

    return false;
}

void ClipMeterEditor::filesDropped (const juce::StringArray& paths, int, int)
{
    juce::Array<juce::File> files;

    for (const auto& path : paths)
        if (const juce::File file (path); FileAnalyser::canRead (file))
            files.add (file);

    owner.addReferenceFiles (files);
    showTab (spectrumTab);
}

void ClipMeterEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);

    const auto header = getLocalBounds().reduced (marginX, marginY).removeFromTop (28);
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText (JucePlugin_Name, header, juce::Justification::centredLeft);
    g.setColour (theme::dimText);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Versione " JucePlugin_VersionString, header, juce::Justification::centredRight);
}
