#include "StereoPage.h"

using theme::utf8;
using theme::number;

namespace
{
const char* const bandNames[] { "20-40 Hz", "40-60 Hz", "60-120 Hz", "120-250 Hz", "oltre 250 Hz" };

juce::String withSign (double value, int decimals)
{
    const auto text = number (value, decimals);
    // Niente "-0,0" né "+0,0".
    if (text.removeCharacters ("-0,").isEmpty())
        return number (0.0, decimals);
    return value > 0.0 ? "+" + text : text;
}
}

StereoPage::StereoPage (ClipMeterProcessor& p) : owner (p)
{
    addAndMakeVisible (goniometer);

    warningSlider.setColour (juce::Slider::trackColourId, theme::accent.withAlpha (0.5f));
    warningSlider.setColour (juce::Slider::backgroundColourId, theme::panel);
    warningSlider.setColour (juce::Slider::textBoxTextColourId, theme::text);
    sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        p.parameters, ClipMeterProcessor::warningLevelId, warningSlider);
    warningSlider.textFromValueFunction = [] (double value) { return withSign (value, 2); };
    warningSlider.valueFromTextFunction = [] (const juce::String& text)
    {
        return text.replaceCharacter (',', '.').trim().getDoubleValue();
    };
    warningSlider.updateText();
    warningSlider.onValueChange = [this] { updateNumbers(); };
    addAndMakeVisible (warningSlider);

    warningBand.addItemList (p.parameters.getParameter (ClipMeterProcessor::warningBandId)->getAllValueStrings(), 1);
    warningBand.setColour (juce::ComboBox::backgroundColourId, theme::panel);
    warningBand.setColour (juce::ComboBox::textColourId, theme::text);
    comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        p.parameters, ClipMeterProcessor::warningBandId, warningBand);
    warningBand.onChange = [this] { updateNumbers(); };
    addAndMakeVisible (warningBand);

    updateNumbers();
}

void StereoPage::update (bool includingNumbers)
{
    goniometer.addPoints (points.data(), owner.scope.readPoints (points.data(), (int) points.size()));

    if (includingNumbers)
        updateNumbers();
}

void StereoPage::clearViews()
{
    goniometer.clear();
}

bool StereoPage::Row::operator== (const Row& o) const
{
    return correlation == o.correlation && difference == o.difference && mono == o.mono
        && hasBar == o.hasBar && warning == o.warning;
}

StereoPage::Row StereoPage::describe (const clipmeter::StereoResults::Measure& m)
{
    Row row;
    row.correlation = row.difference = row.mono = utf8 ("–");

    if (! m.isValid)
        return row;

    if (m.hasCorrelation)
    {
        row.correlation = withSign (m.correlation, 2);
        row.bar = (float) m.correlation;
        row.hasBar = true;
    }

    row.difference = withSign (m.difference, 1) + " dB";
    row.mono = m.monoChange < -40.0 ? juce::String ("sparisce") : withSign (m.monoChange, 1) + " dB";
    return row;
}

void StereoPage::updateNumbers()
{
    const auto r = owner.getStereo();
    const bool stereo = owner.getTotalNumInputChannels() == 2;
    const auto limit = (double) owner.parameters.getRawParameterValue (ClipMeterProcessor::warningLevelId)->load();
    const auto warningBands = 1 + juce::roundToInt (owner.parameters.getRawParameterValue (ClipMeterProcessor::warningBandId)->load());

    const auto newTotal = describe (r.total);
    std::array<Row, numBands> newRows;
    juce::StringArray weakBands;
    bool anyBass = false;

    for (int i = 0; i < numBands; ++i)
    {
        const auto& band = r.bands[(size_t) i];
        auto& row = newRows[(size_t) i];
        row = describe (band);

        if (i < warningBands && band.hasCorrelation)
        {
            anyBass = true;

            if (band.correlation < limit)
            {
                row.warning = true;
                weakBands.add (bandNames[i]);
            }
        }
    }

    juce::String newVerdict = "In attesa di segnale";
    auto newColour = theme::dimText;

    if (! weakBands.isEmpty())
    {
        newVerdict = "Bassi poco in fase";
        newColour = theme::warning;
    }
    else if (anyBass)
    {
        newVerdict = "Bassi in fase";
        newColour = theme::good;
    }
    else if (r.total.isValid)
    {
        newVerdict = "Nessun basso da valutare";
    }

    const auto newLive = (float) r.liveCorrelation;

    if (stereo != isStereo || newVerdict != verdict || newColour != verdictColour
        || ! (newTotal == total) || newRows != rows || r.hasLive != hasLive || std::abs (newLive - live) > 0.005f)
    {
        isStereo = stereo;
        verdict = newVerdict;
        verdictColour = newColour;
        total = newTotal;
        rows = newRows;
        live = newLive;
        hasLive = r.hasLive;

        goniometer.setVisible (stereo);
        warningSlider.setVisible (stereo);
        warningBand.setVisible (stereo);
        repaint();
    }
}

//==============================================================================
void StereoPage::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (226);
    auto left = top.removeFromLeft (196);
    goniometer.setBounds (left.removeFromTop (196));
    left.removeFromTop (6);
    liveArea = left;
    top.removeFromLeft (16);
    summaryArea = top;

    area.removeFromTop (10);
    warningArea = area.removeFromBottom (28);
    area.removeFromBottom (10);
    tableArea = area;

    auto line = warningArea;
    line.removeFromLeft (190);
    warningSlider.setBounds (line.removeFromLeft (110));
    line.removeFromLeft (52);
    warningBand.setBounds (line.removeFromLeft (100));
}

void StereoPage::drawCorrelationBar (juce::Graphics& g, juce::Rectangle<float> area, float value, bool visible, juce::Colour colour) const
{
    g.setColour (theme::dimText.withAlpha (0.2f));
    g.fillRoundedRectangle (area, 2.0f);

    if (visible)
    {
        const auto centre = area.getCentreX(), end = centre + value * area.getWidth() * 0.5f;
        g.setColour (colour);
        g.fillRect (area.withX (juce::jmin (centre, end)).withWidth (juce::jmax (1.0f, std::abs (end - centre))));
    }

    g.setColour (theme::dimText);
    g.fillRect (area.getCentreX() - 0.5f, area.getY() - 1.0f, 1.0f, area.getHeight() + 2.0f);
}

void StereoPage::paint (juce::Graphics& g)
{
    if (! isStereo)
    {
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText ("Traccia mono: qui servono due canali.", getLocalBounds(), juce::Justification::centred);
        return;
    }

    // Correlazione istantanea, sotto il goniometro.
    {
        auto area = liveArea;
        drawCorrelationBar (g, area.removeFromTop (8).toFloat(), live, hasLive, live < 0.0f ? theme::warning : theme::good);
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText ("-1", area, juce::Justification::centredLeft);
        g.drawText ("in questo momento", area, juce::Justification::centred);
        g.drawText ("+1", area, juce::Justification::centredRight);
    }

    auto summary = summaryArea;
    g.setColour (verdictColour);
    g.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    g.drawText (verdict, summary.removeFromTop (32), juce::Justification::centredLeft);
    summary.removeFromTop (6);

    const std::array<juce::String, 3> items[] {
        { "Correlazione", total.correlation, utf8 ("+1 in fase, 0 stereo ampio, sotto 0 controfase") },
        { "Effetto del mono", total.mono, utf8 ("volume che cambia sommando L e R") },
        { "Differenza R-L", total.difference, utf8 ("sopra 0 è più forte R, sotto 0 L") }
    };

    const auto itemHeight = summary.getHeight() / 3;

    for (const auto& item : items)
    {
        auto area = summary.removeFromTop (itemHeight).withTrimmedBottom (6);
        g.setColour (theme::panel);
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        area = area.reduced (12, 6);
        auto line = area.removeFromTop (area.getHeight() * 3 / 5);
        g.setColour (theme::text);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (item[0], line, juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
        g.drawText (item[1], line, juce::Justification::centredRight);
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (item[2], area, juce::Justification::centredLeft);
    }

    // Tabella delle bande.
    g.setColour (theme::panel);
    g.fillRoundedRectangle (tableArea.toFloat(), 6.0f);
    auto table = tableArea.reduced (14, 6);
    const auto rowHeight = table.getHeight() / (numBands + 1);
    const int widths[] { 96, 112, 60, 110, 100 };

    const auto split = [&] (juce::Rectangle<int> line)
    {
        std::array<juce::Rectangle<int>, 5> cells;
        for (size_t i = 0; i < cells.size(); ++i)
            cells[i] = line.removeFromLeft (widths[i]);
        return cells;
    };

    {
        const auto cells = split (table.removeFromTop (rowHeight));
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText ("Banda", cells[0], juce::Justification::centredLeft);
        g.drawText ("Correlazione", cells[1], juce::Justification::centredLeft);
        g.drawText ("Effetto del mono", cells[3], juce::Justification::centredRight);
        g.drawText ("Differenza R-L", cells[4], juce::Justification::centredRight);
    }

    g.setFont (juce::FontOptions (14.0f));

    for (int i = 0; i < numBands; ++i)
    {
        const auto& row = rows[(size_t) i];
        const auto cells = split (table.removeFromTop (rowHeight));
        const auto colour = row.warning ? theme::warning : theme::text;
        g.setColour (row.warning ? theme::warning : theme::dimText);
        g.drawText (bandNames[i], cells[0], juce::Justification::centredLeft);
        drawCorrelationBar (g, cells[1].toFloat().withSizeKeepingCentre ((float) widths[1], 8.0f), row.bar, row.hasBar,
                            row.warning ? theme::warning : theme::wave);
        g.setColour (colour);
        g.drawText (row.correlation, cells[2], juce::Justification::centredRight);
        g.setColour (theme::text);
        g.drawText (row.mono, cells[3], juce::Justification::centredRight);
        g.drawText (row.difference, cells[4], juce::Justification::centredRight);
    }

    g.setColour (theme::dimText);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (utf8 ("Avvisa se la correlazione è sotto"), warningArea.withWidth (188), juce::Justification::centredLeft);
    g.drawText ("sotto i", juce::Rectangle<int> (warningSlider.getRight(), warningArea.getY(), 52, warningArea.getHeight()),
                juce::Justification::centred);
}
