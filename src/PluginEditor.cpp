#include "PluginEditor.h"

using theme::utf8;
using theme::number;
using theme::dbfs;

namespace
{
constexpr int editorWidth = 560, compactHeight = 446, detailsHeight = 282;
constexpr int framesPerSecond = 30, framesPerNumbers = 3;
const juce::Identifier detailsProperty { "showDetails" };
}

ClipMeterEditor::ClipMeterEditor (ClipMeterProcessor& p)
    : AudioProcessorEditor (p),
      owner (p),
      modeAttachment (*p.parameters.getParameter (ClipMeterProcessor::modeId),
                      [this] (float value) { modeChanged (value > 0.5f); }),
      ceilingAttachment (p.parameters, ClipMeterProcessor::ceilingId, ceilingSlider)
{
    setOpaque (true);

    for (auto* button : { &autoButton, &manualButton, &suggestButton, &resetButton, &detailsButton })
    {
        button->setColour (juce::TextButton::buttonColourId, theme::panel);
        button->setColour (juce::TextButton::buttonOnColourId, theme::accent);
        button->setColour (juce::TextButton::textColourOffId, theme::text);
        button->setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        addAndMakeVisible (button);
    }

    autoButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    manualButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    autoButton.onClick    = [this] { modeAttachment.setValueAsCompleteGesture (0.0f); };
    manualButton.onClick  = [this] { modeAttachment.setValueAsCompleteGesture (1.0f); };
    suggestButton.onClick = [this] { suggest(); };
    resetButton.onClick   = [this] { reset(); };
    detailsButton.onClick = [this] { showDetails (! detailsVisible); };

    ceilingSlider.setColour (juce::Slider::trackColourId, theme::accent.withAlpha (0.5f));
    ceilingSlider.setColour (juce::Slider::backgroundColourId, theme::panel);
    ceilingSlider.setColour (juce::Slider::textBoxTextColourId, theme::text);

    // Dopo l'attachment, che imposta le proprie conversioni.
    ceilingSlider.textFromValueFunction = [] (double value) { return dbfs (value, 3); };
    ceilingSlider.valueFromTextFunction = [] (const juce::String& text)
    {
        return text.replaceCharacter (',', '.').trim().getDoubleValue();
    };
    ceilingSlider.updateText();
    addChildComponent (ceilingSlider);

    message.setFont (juce::FontOptions (13.0f));
    message.setBorderSize ({});
    addAndMakeVisible (message);
    addAndMakeVisible (waveform);
    addChildComponent (plateauView);

    owner.scope.setActive (true);
    modeAttachment.sendInitialUpdate();
    showDetails (owner.parameters.state.getProperty (detailsProperty, false));

    // Il timer esiste solo a finestra aperta, come tutta la preparazione grafica.
    startTimerHz (framesPerSecond);
}

ClipMeterEditor::~ClipMeterEditor()
{
    owner.scope.setActive (false);
}

//==============================================================================
void ClipMeterEditor::timerCallback()
{
    ticks = (ticks + 1) % framesPerNumbers;
    update (ticks == 0);   // onda a 30 fps, numeri a 10: di più non si leggono
}

void ClipMeterEditor::update (bool includingNumbers)
{
    if (includingNumbers)
        updateNumbers();

    waveform.addColumns (newColumns.data(), owner.scope.readColumns (newColumns.data(), (int) newColumns.size()));

    if (owner.scope.readLatestPlateau (newPlateau) && detailsVisible)
        plateauView.show (newPlateau, numChannels > 1);
}

void ClipMeterEditor::updateNumbers()
{
    const auto channels = juce::jlimit (1, ClipMeterProcessor::maxChannels, owner.getTotalNumInputChannels());
    const bool channelsChanged = channels != numChannels;
    numChannels = channels;
    waveform.setNumChannels (channels);

    const bool manual = owner.isManual();
    Results results;
    std::array<std::optional<double>, ScopeFeed::maxChannels> ceilings;
    ScopeFeed::Selection selection;
    selection.enabled = detailsVisible;
    selection.needsEdge = ! manual;
    double peak = 0.0;

    for (size_t ch = 0; ch < (size_t) numChannels; ++ch)
    {
        const auto& r = results[ch] = owner.getResults ((int) ch);
        peak = juce::jmax (peak, r.samplePeak);

        if (r.hasCeiling)
        {
            ceilings[ch] = r.ceilingDb;
            selection.ceilingDb[ch] = (float) r.ceilingDb;
        }
    }

    waveform.setLevels (ceilings, peak);
    owner.scope.setSelection (selection);

    auto newTexts = describe (results, manual);

    if (channelsChanged || ! (newTexts == texts))
    {
        texts = std::move (newTexts);
        repaint (verdictArea);
        repaint (cardsArea);
        repaint (tableArea);
    }
}

bool ClipMeterEditor::Texts::operator== (const Texts& o) const
{
    return verdict == o.verdict && duration == o.duration && verdictColour == o.verdictColour
        && clip == o.clip && ceiling == o.ceiling && rate == o.rate && longest == o.longest && peak == o.peak;
}

ClipMeterEditor::Texts ClipMeterEditor::describe (const Results& results, bool manual) const
{
    Texts t;
    const auto none = utf8 ("–");
    bool signal = false, clipping = false;
    double seconds = 0.0;

    for (size_t ch = 0; ch < (size_t) numChannels; ++ch)
    {
        const auto& r = results[ch];
        signal = signal || r.hasSignal;
        clipping = clipping || r.clippingDetected;
        seconds = juce::jmax (seconds, r.analysedSeconds);

        t.clip[ch]    = r.hasCeiling ? number (r.clipPercent, 2) + " %" : none;
        t.ceiling[ch] = r.hasCeiling ? "ceiling " + dbfs (r.ceilingDb, 2)
                                     : juce::String (r.hasSignal ? "nessun clipping rilevato" : "nessun segnale");
        t.rate[ch]    = r.hasCeiling ? number (r.plateausPerSecond, 1) : none;
        t.longest[ch] = r.hasCeiling && r.longestPlateauSamples > 0
                            ? juce::String (r.longestPlateauSamples) + " campioni (" + number (r.longestPlateauMs, 2) + " ms)"
                            : none;
        t.peak[ch]    = r.hasSignal ? dbfs (juce::Decibels::gainToDecibels (r.samplePeak, -200.0), 2) : none;
    }

    if (! signal)
    {
        t.verdict = "In attesa di segnale";
        t.verdictColour = theme::dimText;
        return t;
    }

    if (manual)
    {
        t.verdict = "Ceiling scelto a mano";
        t.verdictColour = theme::text;
    }
    else
    {
        t.verdict = clipping ? "Clipping rilevato" : "Nessun clipping rilevato";
        t.verdictColour = clipping ? theme::clip : theme::good;
    }

    const auto total = (int) seconds;
    t.duration = "Totale su " + juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2)
               + " dall'ultimo RESET";
    return t;
}

//==============================================================================
void ClipMeterEditor::modeChanged (bool manual)
{
    autoButton.setToggleState (! manual, juce::dontSendNotification);
    manualButton.setToggleState (manual, juce::dontSendNotification);
    ceilingSlider.setVisible (manual);
    suggestButton.setVisible (manual);
    message.setColour (juce::Label::textColourId, theme::dimText);
    message.setText (manual ? utf8 ("Trascina la barra o fai doppio clic per scrivere il ceiling.") : juce::String(),
                     juce::dontSendNotification);
    plateauView.clear();
    updateNumbers();
}

void ClipMeterEditor::suggest()
{
    message.setColour (juce::Label::textColourId, theme::warning);
    message.setText (owner.applySuggestedCeiling()
                         ? utf8 ("Proposta senza controllo dello spigolo: sui sub puri può essere un falso positivo.")
                         : utf8 ("Nessuna cima piatta trovata finora: fai suonare il brano e riprova."),
                     juce::dontSendNotification);
    updateNumbers();
}

void ClipMeterEditor::reset()
{
    owner.resetMeasurement();
    waveform.clear();
    plateauView.clear();
    updateNumbers();
}

void ClipMeterEditor::showDetails (bool shouldShow)
{
    detailsVisible = shouldShow;
    owner.parameters.state.setProperty (detailsProperty, shouldShow, nullptr);
    detailsButton.setButtonText (shouldShow ? "Nascondi dettagli" : "Dettagli");
    plateauView.setVisible (shouldShow);
    setSize (editorWidth, compactHeight + (shouldShow ? detailsHeight : 0));
    updateNumbers();
}

juce::String ClipMeterEditor::channelName (int channel) const
{
    return numChannels == 1 ? "Mono" : (channel == 0 ? "L" : "R");
}

//==============================================================================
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

    area.removeFromTop (4);
    message.setBounds (area.removeFromTop (18));
    area.removeFromTop (4);
    verdictArea = area.removeFromTop (32);
    area.removeFromTop (6);
    cardsArea = area.removeFromTop (74);
    area.removeFromTop (10);
    waveform.setBounds (area.removeFromTop (160));
    area.removeFromTop (10);
    detailsButton.setBounds (area.removeFromTop (26).withSizeKeepingCentre (150, 26));
    area.removeFromTop (10);

    tableArea = area.removeFromTop (96);
    area.removeFromTop (10);
    plateauView.setBounds (area.removeFromTop (120));
    area.removeFromTop (8);
    noteArea = area;
}

void ClipMeterEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);

    const auto header = getLocalBounds().reduced (20, 16).removeFromTop (28);
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText (JucePlugin_Name, header, juce::Justification::centredLeft);
    g.setColour (theme::dimText);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Versione " JucePlugin_VersionString, header, juce::Justification::centredRight);

    g.setColour (texts.verdictColour);
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText (texts.verdict, verdictArea, juce::Justification::centredLeft);
    g.setColour (theme::dimText);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (texts.duration, verdictArea, juce::Justification::centredRight);

    // Una scheda per canale: clip% in grande, ceiling sotto.
    constexpr int gap = 10;
    const auto cardWidth = (cardsArea.getWidth() - gap * (numChannels - 1)) / numChannels;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto card = cardsArea.withWidth (cardWidth).translated (ch * (cardWidth + gap), 0);
        g.setColour (theme::panel);
        g.fillRoundedRectangle (card.toFloat(), 6.0f);
        card = card.reduced (14, 8);

        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText (channelName (ch), card, juce::Justification::topRight);

        g.setColour (theme::text);
        g.setFont (juce::FontOptions (28.0f, juce::Font::bold));
        g.drawText (texts.clip[(size_t) ch], card.removeFromTop (36), juce::Justification::centredLeft);
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText (texts.ceiling[(size_t) ch], card, juce::Justification::centredLeft);
    }

    if (! detailsVisible)
        return;

    g.setColour (theme::panel);
    g.fillRoundedRectangle (tableArea.toFloat(), 6.0f);

    auto table = tableArea.reduced (14, 6);
    const auto rowHeight = table.getHeight() / 4, nameWidth = 150;
    const auto columnWidth = (table.getWidth() - nameWidth) / numChannels;

    const auto drawRow = [&] (const juce::String& name, auto&& valueFor)
    {
        auto line = table.removeFromTop (rowHeight);
        g.setColour (theme::dimText);
        g.drawText (name, line.removeFromLeft (nameWidth), juce::Justification::centredLeft);
        g.setColour (theme::text);

        for (int ch = 0; ch < numChannels; ++ch)
            g.drawText (valueFor (ch), line.removeFromLeft (columnWidth), juce::Justification::centredLeft);
    };

    g.setFont (juce::FontOptions (14.0f));
    drawRow ({}, [&] (int ch) { return channelName (ch); });
    drawRow ("Cime piatte al secondo", [&] (int ch) { return texts.rate[(size_t) ch]; });
    drawRow (utf8 ("Cima piatta più lunga"), [&] (int ch) { return texts.longest[(size_t) ch]; });
    drawRow ("Sample peak", [&] (int ch) { return texts.peak[(size_t) ch]; });

    g.setColour (theme::dimText);
    g.setFont (juce::FontOptions (12.0f));
    g.drawFittedText (utf8 ("Limiti: onde quadre e suoni sintetici a cime piatte sono indistinguibili dal clipping. "
                            "Un basso pulito con un suono debole sopra può dare falsi positivi, "
                            "soprattutto a 44,1 e 48 kHz."),
                      noteArea, juce::Justification::topLeft, 3);
}
