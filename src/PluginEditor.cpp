#include "PluginEditor.h"

ClipMeterEditor::ClipMeterEditor (ClipMeterProcessor& p)
    : AudioProcessorEditor (p)
{
    setOpaque (true);
    setSize (420, 180);
}

void ClipMeterEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1b1d21));

    auto area = getLocalBounds().reduced (24);

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    g.drawText (JucePlugin_Name, area.removeFromTop (44), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xffa9b0ba));
    g.setFont (juce::FontOptions (16.0f));
    g.drawText ("Versione " JucePlugin_VersionString,
                area.removeFromTop (28), juce::Justification::centredLeft);
    g.drawText ("Passante: l'audio non viene modificato",
                area.removeFromTop (28), juce::Justification::centredLeft);
}
