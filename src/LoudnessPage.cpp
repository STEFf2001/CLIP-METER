#include "LoudnessPage.h"

#include "ScopeViews.h"

using theme::utf8;
using theme::number;

LoudnessPage::LoudnessPage (ClipMeterProcessor& p) : owner (p)
{
    update();
}

void LoudnessPage::update()
{
    const auto r = owner.getLoudness();
    const auto channels = juce::jlimit (1, ClipMeterProcessor::maxChannels, owner.getTotalNumInputChannels());

    const auto format = [] (double value, const char* unit, bool withSign = false)
    {
        return clipmeter::LoudnessResults::isValid (value)
                 ? (withSign && value > 0.0 ? "+" : "") + number (value, 1) + " " + unit
                 : utf8 ("–");
    };

    // Valori diversi per canale: "L 12,3 / R 12,1".
    const auto perChannel = [&] (auto&& valueOf)
    {
        if (channels == 1)
            return valueOf (r.channels[0]);

        return "L " + valueOf (r.channels[0]) + "   R " + valueOf (r.channels[1]);
    };

    std::array<juce::String, numValues> t;
    t[integrated]     = format (r.integrated, "LUFS");
    t[truePeak]       = format (r.truePeak, "dBTP", true);
    t[shortTerm]      = format (r.shortTerm, "LUFS");
    t[momentary]      = format (r.momentary, "LUFS");
    t[range]          = format (r.loudnessRange, "LU");
    t[peakToLoudness] = format (r.peakToLoudness, "dB");
    t[crest]          = perChannel ([&] (const auto& c) { return format (c.crest, "dB"); });
    t[dcOffset]       = perChannel ([&] (const auto& c) -> juce::String
    {
        // Il segno di uno zero arrotondato ("-0,00") confonderebbe.
        const auto percent = std::abs (c.dcOffset) < 0.00005 ? 0.0 : c.dcOffset * 100.0;
        return c.hasSignal ? number (percent, 2) + " %" : utf8 ("–");
    });

    if (t != texts)
    {
        texts = std::move (t);
        repaint();
    }
}

void LoudnessPage::paint (juce::Graphics& g)
{
    auto area = getLocalBounds();
    constexpr int gap = 10;

    const auto drawCards = [&] (int height, float valueSize, std::initializer_list<std::array<const char*, 2>> labels, int firstValue)
    {
        auto line = area.removeFromTop (height);
        area.removeFromTop (gap);
        const auto width = (line.getWidth() - gap) / 2;
        int index = firstValue;

        for (const auto& label : labels)
        {
            auto card = line.removeFromLeft (width);
            line.removeFromLeft (gap);
            g.setColour (theme::panel);
            g.fillRoundedRectangle (card.toFloat(), 6.0f);
            card = card.reduced (14, 8);

            g.setColour (theme::text);
            g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
            g.drawText (utf8 (label[0]), card.removeFromTop (18), juce::Justification::centredLeft);
            g.setColour (theme::dimText);
            g.setFont (juce::FontOptions (12.5f));
            g.drawText (utf8 (label[1]), card.removeFromBottom (16), juce::Justification::centredLeft);
            g.setColour (theme::text);
            g.setFont (juce::FontOptions (valueSize, juce::Font::bold));
            g.drawText (texts[(size_t) index++], card, juce::Justification::centredLeft);
        }
    };

    drawCards (96, 28.0f, { { "Integrated", "volume medio, dall'ultimo RESET" },
                            { "True peak", "picco più alto, anche tra i campioni" } }, integrated);
    drawCards (82, 20.0f, { { "Short-term", "volume degli ultimi 3 secondi" },
                            { "Momentary", "volume degli ultimi 0,4 secondi" } }, shortTerm);

    g.setColour (theme::panel);
    g.fillRoundedRectangle (area.toFloat(), 6.0f);
    area = area.reduced (14, 8);

    constexpr std::array<const char*, 2> rows[] {
        { "LRA", "differenza tra parti piano e forti" },
        { "PLR", "true peak meno volume medio" },
        { "Crest", "sample peak meno volume RMS" },
        { "DC offset", "spostamento dell'onda dallo zero" }
    };

    const auto rowHeight = area.getHeight() / (int) std::size (rows);
    int index = range;

    for (const auto& row : rows)
    {
        auto line = area.removeFromTop (rowHeight);
        g.setColour (theme::text);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (row[0], line.removeFromLeft (84), juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (texts[(size_t) index++], line.removeFromLeft (184), juce::Justification::centredLeft);
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (12.5f));
        g.drawText (utf8 (row[1]), line, juce::Justification::centredLeft);
    }
}
