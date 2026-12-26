#include "ScopeViews.h"

#include <cmath>

namespace theme
{
juce::String utf8 (const char* s)    { return juce::String::fromUTF8 (s); }

juce::String number (double value, int decimals)
{
    return juce::String (value, decimals).replaceCharacter ('.', ',');
}

juce::String dbfs (double db, int decimals)
{
    return (db > 0.0 ? "+" : "") + number (db, decimals) + " dBFS";
}
}

static constexpr float initialFullScale = 0.05f;

//==============================================================================
WaveformView::WaveformView() : fullScale (initialFullScale)
{
    setOpaque (true);
}

void WaveformView::setNumChannels (int newNumChannels)
{
    if (newNumChannels != numChannels)
    {
        numChannels = newNumChannels;
        clear();
    }
}

void WaveformView::setLevels (std::array<std::optional<double>, ScopeFeed::maxChannels> ceilingsDb, double peak)
{
    auto newCeiling = ceiling;

    for (size_t ch = 0; ch < newCeiling.size(); ++ch)
        newCeiling[ch] = ceilingsDb[ch] ? juce::Decibels::decibelsToGain ((float) *ceilingsDb[ch], -200.0f) : 0.0f;

    // La scala segue il livello del brano e cresce soltanto, fino al RESET:
    // l'onda si legge a qualsiasi volume senza "respirare".
    auto newScale = fullScale;

    if ((float) peak * 1.02f > fullScale)
        newScale = (float) peak * 1.1f;

    if (newCeiling == ceiling && juce::exactlyEqual (newScale, fullScale))
        return;

    ceiling = newCeiling;
    fullScale = newScale;

    for (size_t ch = 0; ch < ceiling.size(); ++ch)
        threshold[ch] = ceiling[ch] * (float) clipmeter::ClipDetector::clipThresholdRatio;

    redrawImage();
}

void WaveformView::addColumns (const ScopeFeed::Column* added, int count)
{
    if (count == 0 || columns.empty())
        return;

    juce::Graphics g (image);

    for (int i = 0; i < count; ++i)
    {
        columns[(size_t) next] = added[i];
        filled = juce::jmin (filled + 1, (int) columns.size());
        drawColumn (g, next);
        next = (next + 1) % (int) columns.size();
    }

    repaint();
}

void WaveformView::clear()
{
    next = filled = 0;
    fullScale = initialFullScale;
    redrawImage();
}

void WaveformView::resized()
{
    columns.assign ((size_t) juce::jmax (1, getWidth() * pixelsPerPoint), {});
    image = juce::Image (juce::Image::RGB, (int) columns.size(),
                         juce::jmax (1, getHeight() * pixelsPerPoint), true);
    next = filled = 0;
    redrawImage();
}

void WaveformView::drawColumn (juce::Graphics& g, int x) const
{
    g.setColour (theme::panel);
    g.fillRect (x, 0, 1, image.getHeight());

    const auto laneHeight = (float) image.getHeight() / (float) numChannels;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto low = columns[(size_t) x].low[(size_t) ch], high = columns[(size_t) x].high[(size_t) ch];
        const auto limit = threshold[(size_t) ch];
        const bool clipped = limit > 0.0f && (high > limit || -low > limit);

        const auto centre = laneHeight * ((float) ch + 0.5f);
        const auto scale = laneHeight * 0.48f / fullScale;
        const auto top = centre - high * scale, bottom = centre - low * scale;

        g.setColour (clipped ? theme::clip : theme::wave);
        g.fillRect ((float) x, top, 1.0f, juce::jmax (1.0f, bottom - top));
    }
}

void WaveformView::redrawImage()
{
    if (image.isNull())
        return;

    juce::Graphics g (image);
    g.fillAll (theme::panel);

    for (int i = 0; i < filled; ++i)
        drawColumn (g, (next - 1 - i + 2 * (int) columns.size()) % (int) columns.size());

    repaint();
}

void WaveformView::paint (juce::Graphics& g)
{
    const auto width = image.getWidth(), height = image.getHeight();

    {
        const juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::scale (1.0f / (float) pixelsPerPoint));
        g.drawImage (image, 0, 0, width - next, height, next, 0, width - next, height);

        if (next > 0)
            g.drawImage (image, width - next, 0, next, height, 0, 0, next, height);
    }

    const auto laneHeight = (float) getHeight() / (float) numChannels;
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto centre = laneHeight * ((float) ch + 0.5f);

        if (const auto level = ceiling[(size_t) ch]; level > 0.0f && level <= fullScale)
        {
            const auto offset = level * laneHeight * 0.48f / fullScale;
            g.setColour (theme::clip.withAlpha (0.45f));
            g.fillRect (0.0f, centre - offset, (float) getWidth(), 0.5f);
            g.fillRect (0.0f, centre + offset, (float) getWidth(), 0.5f);
        }

        if (numChannels > 1)
        {
            g.setColour (theme::text);
            g.drawText (ch == 0 ? "L" : "R", 6, (int) (laneHeight * (float) ch) + 3, 20, 14,
                        juce::Justification::centredLeft);
        }
    }

    if (filled == 0)
    {
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("L'onda appare durante l'ascolto", getLocalBounds(), juce::Justification::centred);
    }
}

//==============================================================================
GoniometerView::GoniometerView()
{
    setOpaque (true);
}

void GoniometerView::resized()
{
    image = juce::Image (juce::Image::ARGB, juce::jmax (1, getWidth() * 2), juce::jmax (1, getHeight() * 2), true);
    clear();
}

void GoniometerView::clear()
{
    peak = 0.0f;
    image.clear (image.getBounds());
    repaint();
}

void GoniometerView::addPoints (const ScopeFeed::Point* points, int count)
{
    if (count == 0 || image.isNull())
        return;

    auto newPeak = 1.0e-4f;

    for (int i = 0; i < count; ++i)
        newPeak = juce::jmax (newPeak, std::abs (points[i].left), std::abs (points[i].right));

    peak = juce::jmax (newPeak, peak * 0.98f);   // scende piano, così la figura non pulsa

    image.multiplyAllAlphas (0.88f);
    juce::Graphics g (image);
    g.setColour (theme::wave.withAlpha (0.75f));

    const auto centreX = (float) image.getWidth() * 0.5f, centreY = (float) image.getHeight() * 0.5f;
    const auto scale = 0.46f * (float) juce::jmin (image.getWidth(), image.getHeight()) / (2.0f * peak);

    for (int i = 0; i < count; ++i)
    {
        const auto side = points[i].right - points[i].left, mid = points[i].right + points[i].left;
        g.fillRect (centreX + side * scale - 1.0f, centreY - mid * scale - 1.0f, 2.0f, 2.0f);
    }

    repaint();
}

void GoniometerView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.fillAll (theme::panel);
    g.drawImage (image, area);

    // Assi: verticale mono, orizzontale controfase, diagonali i singoli canali.
    const auto centre = area.getCentre();
    const auto radius = 0.46f * juce::jmin (area.getWidth(), area.getHeight());
    g.setColour (theme::dimText.withAlpha (0.35f));
    g.drawLine (centre.x, centre.y - radius, centre.x, centre.y + radius, 0.7f);
    g.drawLine (centre.x - radius, centre.y, centre.x + radius, centre.y, 0.7f);
    g.drawLine (centre.x - radius / 2, centre.y - radius / 2, centre.x + radius / 2, centre.y + radius / 2, 0.7f);
    g.drawLine (centre.x + radius / 2, centre.y - radius / 2, centre.x - radius / 2, centre.y + radius / 2, 0.7f);

    g.setColour (theme::dimText);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("L", juce::Rectangle<float> (14.0f, 14.0f).withCentre (centre.translated (-radius * 0.58f, -radius * 0.58f)), juce::Justification::centred);
    g.drawText ("R", juce::Rectangle<float> (14.0f, 14.0f).withCentre (centre.translated (radius * 0.58f, -radius * 0.58f)), juce::Justification::centred);
}

//==============================================================================
PlateauView::PlateauView()
{
    setOpaque (true);
}

void PlateauView::show (const ScopeFeed::Plateau& p, bool stereo)
{
    plateau = p;
    isStereo = stereo;
    hasPlateau = true;
    repaint();
}

void PlateauView::clear()
{
    hasPlateau = false;
    repaint();
}

void PlateauView::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    auto area = getLocalBounds().reduced (10, 6);
    const auto title = area.removeFromTop (18);
    g.setFont (juce::FontOptions (13.0f));
    g.setColour (theme::dimText);

    if (! hasPlateau)
    {
        g.drawText ("Ultima cima piatta: nessuna finora", title, juce::Justification::centredLeft);
        return;
    }

    juce::String description = "Ultima cima piatta";

    if (isStereo)
        description << (plateau.channel == 0 ? " (L)" : " (R)");

    description << ": " << juce::String (plateau.length) << " campioni, "
                << theme::number (1000.0 * (double) plateau.length / plateau.sampleRate, 2) << " ms, "
                << theme::dbfs (plateau.levelDb, 2);
    g.drawText (description, title, juce::Justification::centredLeft);

    const auto plot = area.reduced (0, 6).toFloat();
    const auto range = juce::FloatVectorOperations::findMinAndMax (plateau.samples.data(), plateau.numSamples);
    const auto span = juce::jmax (range.getLength(), 1.0e-6f);
    const auto step = plot.getWidth() / (float) juce::jmax (1, plateau.numSamples - 1);

    const auto position = [&] (int i)
    {
        return juce::Point<float> (plot.getX() + step * (float) i,
                                   plot.getBottom() - plot.getHeight() * (plateau.samples[(size_t) i] - range.getStart()) / span);
    };

    juce::Path outside, inside;

    for (int i = 0; i < plateau.numSamples; ++i)
    {
        const auto point = position (i);
        i == 0 ? outside.startNewSubPath (point) : outside.lineTo (point);

        if (i == plateau.first)
            inside.startNewSubPath (point);
        else if (i > plateau.first && i <= plateau.last)
            inside.lineTo (point);
    }

    g.setColour (theme::wave);
    g.strokePath (outside, juce::PathStrokeType (1.2f));
    g.setColour (theme::clip);
    g.strokePath (inside, juce::PathStrokeType (2.0f));

    // I singoli campioni, se c'è spazio per distinguerli.
    if (step >= 4.0f)
    {
        for (int i = 0; i < plateau.numSamples; ++i)
        {
            const bool flat = i >= plateau.first && i <= plateau.last;
            g.setColour (flat ? theme::clip : theme::wave);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (position (i)));
        }
    }
}
