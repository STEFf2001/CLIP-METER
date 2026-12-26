#include "PluginEditor.h"

namespace
{
const juce::Colour background { 0xff1b1d21 }, panel { 0xff25282e }, accent { 0xff3d7dca },
                   textColour { 0xfff2f4f7 }, dimText { 0xffa9b0ba };

juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

juce::String number (double value, int decimals)
{
    return juce::String (value, decimals).replaceCharacter ('.', ',');
}

juce::String dbfs (double db)
{
    return (db > 0.0 ? "+" : "") + number (db, 3) + " dBFS";
}
}

ClipMeterEditor::ClipMeterEditor (ClipMeterProcessor& p)
    : AudioProcessorEditor (p),
      owner (p),
      modeAttachment (*p.parameters.getParameter (ClipMeterProcessor::modeId),
                      [this] (float value) { modeChanged (value > 0.5f); }),
      ceilingAttachment (p.parameters, ClipMeterProcessor::ceilingId, ceilingSlider)
{
    setOpaque (true);

    for (auto* button : { &autoButton, &manualButton, &suggestButton, &resetButton })
    {
        button->setColour (juce::TextButton::buttonColourId, panel);
        button->setColour (juce::TextButton::buttonOnColourId, accent);
        button->setColour (juce::TextButton::textColourOffId, textColour);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (button);
    }

    autoButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    manualButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    autoButton.onClick    = [this] { modeAttachment.setValueAsCompleteGesture (0.0f); };
    manualButton.onClick  = [this] { modeAttachment.setValueAsCompleteGesture (1.0f); };
    suggestButton.onClick = [this] { suggest(); };
    resetButton.onClick   = [this]
    {
        owner.resetMeasurement();
        message.setText ({}, juce::dontSendNotification);
        refresh();
    };

    ceilingSlider.setColour (juce::Slider::trackColourId, accent.withAlpha (0.5f));
    ceilingSlider.setColour (juce::Slider::backgroundColourId, panel);
    ceilingSlider.setColour (juce::Slider::textBoxTextColourId, textColour);
    ceilingSlider.setTooltip (utf8 ("Ceiling in dBFS: trascina, oppure doppio clic per scrivere il valore"));

    // Dopo l'attachment, che imposta le proprie conversioni.
    ceilingSlider.textFromValueFunction = [] (double value) { return dbfs (value); };
    ceilingSlider.valueFromTextFunction = [] (const juce::String& text)
    {
        return text.replaceCharacter (',', '.').trim().getDoubleValue();
    };
    ceilingSlider.updateText();
    addAndMakeVisible (ceilingSlider);

    message.setColour (juce::Label::textColourId, juce::Colour (0xffe8b04a));
    message.setFont (juce::FontOptions (13.0f));
    message.setBorderSize ({});
    addAndMakeVisible (message);

    modeAttachment.sendInitialUpdate();
    setSize (560, 400);
    refresh();

    // Numeri da leggere: 10 aggiornamenti al secondo bastano. Il timer esiste
    // solo a finestra aperta, come tutta la preparazione dei testi.
    startTimerHz (10);
}

void ClipMeterEditor::modeChanged (bool manual)
{
    autoButton.setToggleState (! manual, juce::dontSendNotification);
    manualButton.setToggleState (manual, juce::dontSendNotification);
    ceilingSlider.setEnabled (manual);
    suggestButton.setEnabled (manual);
    ceilingSlider.setAlpha (manual ? 1.0f : 0.4f);
    message.setText ({}, juce::dontSendNotification);
    refresh();
}

void ClipMeterEditor::suggest()
{
    message.setText (owner.applySuggestedCeiling()
                         ? utf8 ("Proposta senza controllo dello spigolo: sui sub puri può essere un falso positivo.")
                         : utf8 ("Nessuna cima piatta trovata finora: fai suonare il brano e riprova."),
                     juce::dontSendNotification);
    refresh();
}

juce::StringArray ClipMeterEditor::describe (const clipmeter::ClipResults& r) const
{
    const auto none = utf8 ("–");

    if (! r.hasSignal)
        return { "in attesa di segnale", none, none, none, none };

    const auto peak = dbfs (juce::Decibels::gainToDecibels (r.samplePeak, -200.0));

    if (! r.hasCeiling)
        return { "nessun clipping rilevato", none, none, none, peak };

    return { number (r.clipPercent, 3) + " %",
             dbfs (r.ceilingDb),
             number (r.plateausPerSecond, 1),
             r.longestPlateauSamples == 0
                 ? none
                 : juce::String (r.longestPlateauSamples) + " campioni (" + number (r.longestPlateauMs, 2) + " ms)",
             peak };
}

void ClipMeterEditor::refresh()
{
    const auto channels = juce::jlimit (1, ClipMeterProcessor::maxChannels, owner.getTotalNumInputChannels());
    bool changed = channels != numChannels;
    numChannels = channels;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto text = describe (owner.getResults (ch));

        if (text != texts[(size_t) ch])
        {
            texts[(size_t) ch] = std::move (text);
            changed = true;
        }
    }

    if (changed)
        repaint (tableArea);
}

void ClipMeterEditor::resized()
{
    auto area = getLocalBounds().reduced (20, 16);
    area.removeFromTop (38);

    auto controls = area.removeFromTop (30);
    autoButton.setBounds (controls.removeFromLeft (70));
    manualButton.setBounds (controls.removeFromLeft (80));
    controls.removeFromLeft (12);
    resetButton.setBounds (controls.removeFromRight (80));
    controls.removeFromRight (12);
    suggestButton.setBounds (controls.removeFromRight (100));
    controls.removeFromRight (12);
    ceilingSlider.setBounds (controls);

    area.removeFromTop (6);
    message.setBounds (area.removeFromTop (20));
    area.removeFromTop (6);
    noteArea = area.removeFromBottom (52);
    tableArea = area.withTrimmedBottom (10);
}

void ClipMeterEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);

    auto header = getLocalBounds().reduced (20, 16).removeFromTop (28);
    g.setColour (textColour);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText (JucePlugin_Name, header, juce::Justification::centredLeft);
    g.setColour (dimText);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Versione " JucePlugin_VersionString, header, juce::Justification::centredRight);

    g.setColour (panel);
    g.fillRoundedRectangle (tableArea.toFloat(), 6.0f);

    const char* names[numRows] { "Clip", "Ceiling", "Plateau al secondo", "Plateau più lungo", "Sample peak" };
    auto table = tableArea.reduced (14, 8);
    const auto rowHeight = table.getHeight() / (numRows + 1);
    const auto nameWidth = 136;
    const auto columnWidth = (table.getWidth() - nameWidth) / numChannels;

    auto titles = table.removeFromTop (rowHeight).withTrimmedLeft (nameWidth);
    g.setColour (textColour);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));

    for (int ch = 0; ch < numChannels; ++ch)
        g.drawText (numChannels == 1 ? "Mono" : (ch == 0 ? "L" : "R"),
                    titles.removeFromLeft (columnWidth), juce::Justification::centredLeft);

    for (int row = 0; row < numRows; ++row)
    {
        auto line = table.removeFromTop (rowHeight);
        g.setColour (dimText);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (utf8 (names[row]), line.removeFromLeft (nameWidth), juce::Justification::centredLeft);

        g.setColour (textColour);
        g.setFont (juce::FontOptions (row == clipPercent ? 16.0f : 15.0f,
                                      row == clipPercent ? juce::Font::bold : juce::Font::plain));

        for (int ch = 0; ch < numChannels; ++ch)
            g.drawFittedText (texts[(size_t) ch][row], line.removeFromLeft (columnWidth).withTrimmedRight (6),
                              juce::Justification::centredLeft, 1);
    }

    g.setColour (dimText);
    g.setFont (juce::FontOptions (12.5f));
    g.drawFittedText (utf8 ("Limiti: onde quadre e suoni sintetici a cime piatte sono indistinguibili dal clipping. "
                            "Un basso pulito con un suono debole sopra può dare falsi positivi, "
                            "soprattutto a 44,1 e 48 kHz."),
                      noteArea, juce::Justification::topLeft, 3);
}
