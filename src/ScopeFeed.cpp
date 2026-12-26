#include "ScopeFeed.h"

#include <cmath>

void ScopeFeed::prepare (double newSampleRate, int newNumChannels)
{
    // I fifo non si toccano: l'interfaccia potrebbe leggerli proprio ora.
    sampleRate = newSampleRate;
    numChannels = juce::jlimit (1, maxChannels, newNumChannels);
    columnLength = juce::jmax (1, juce::roundToInt (sampleRate / columnsPerSecond));
    wasActive = false;
}

bool ScopeFeed::beginBlock() noexcept
{
    const bool isActive = active.load();

    if (isActive && ! wasActive)
    {
        clearColumn();
        silentColumns = 0;
        cooldown = 0;
        discontinuity();
    }

    return wasActive = isActive;
}

void ScopeFeed::discontinuity() noexcept
{
    for (auto& c : channels)
    {
        c.capturing = false;
        c.streamStart = c.written;
    }
}

void ScopeFeed::clearColumn() noexcept
{
    current.low.fill (std::numeric_limits<float>::max());
    current.high.fill (std::numeric_limits<float>::lowest());
    columnFill = 0;
}

void ScopeFeed::addSamples (int channel, const float* samples, int numSamples) noexcept
{
    auto& c = channels[(size_t) channel];

    // Una colonna può finire dentro il tratto: per la grafica un confine
    // approssimato a meno di 64 campioni non si vede.
    auto& low = current.low[(size_t) channel];
    auto& high = current.high[(size_t) channel];

    for (int i = 0; i < numSamples; ++i)
    {
        const auto x = std::isfinite (samples[i]) ? samples[i] : 0.0f;
        low = juce::jmin (low, x);
        high = juce::jmax (high, x);
        c.ring[(size_t) (c.written++ % ringSize)] = x;
    }
}

int ScopeFeed::marginFor (std::uint64_t length) noexcept
{
    return (int) juce::jlimit<std::uint64_t> (10, maxMargin, length);
}

void ScopeFeed::checkPlateau (int channel, const clipmeter::ClipDetector& detector) noexcept
{
    auto& c = channels[(size_t) channel];
    const auto& found = detector.latestPlateau();

    if (found.serial != c.lastSerial)
    {
        c.lastSerial = found.serial;
        const auto ceiling = zoomCeilingDb[(size_t) channel].load();

        if (zoomEnabled.load() && ! c.capturing && cooldown <= 0
            && (found.hasEdge || ! zoomNeedsEdge.load())
            && std::abs (found.levelDb - ceiling) <= clipmeter::ClipDetector::ceilingWindowDb + 1.0e-4)
        {
            const auto age = detector.samplesReceived() - 1 - found.endPosition;

            if (age < maxChunk + ringSize / 8 && c.written > c.streamStart + age)
            {
                c.capturing = true;
                c.captureEnd = c.written - 1 - age;
                c.captureLength = found.length;
                c.captureLevelDb = found.levelDb;
            }
        }
    }

    if (c.capturing && c.written > c.captureEnd + (std::uint64_t) marginFor (c.captureLength))
        sendPlateau (channel);
}

void ScopeFeed::sendPlateau (int channel) noexcept
{
    auto& c = channels[(size_t) channel];
    c.capturing = false;
    cooldown = juce::roundToInt (sampleRate * 0.5);   // più di 2 al secondo non si leggono

    const auto margin = marginFor (c.captureLength);
    const auto shown = (int) juce::jmin<std::uint64_t> (c.captureLength,
                                                        (std::uint64_t) (Plateau::maxSamples - 2 * margin));
    const auto available = c.captureEnd + 1 - c.streamStart;

    if (available < (std::uint64_t) shown)
        return;

    const auto before = (int) juce::jmin<std::uint64_t> ((std::uint64_t) margin, available - (std::uint64_t) shown);
    const auto start = c.captureEnd + 1 - (std::uint64_t) (shown + before);

    plateauFifo.write (1).forEach ([&] (int index)
    {
        auto& p = plateauBuffer[(size_t) index];
        p.channel = channel;
        p.numSamples = before + shown + margin;
        p.first = before;
        p.last = before + shown - 1;
        p.length = c.captureLength;
        p.levelDb = c.captureLevelDb;
        p.sampleRate = sampleRate;

        for (int i = 0; i < p.numSamples; ++i)
            p.samples[(size_t) i] = c.ring[(size_t) ((start + (std::uint64_t) i) % ringSize)];
    });
}

void ScopeFeed::finishChunk (int numSamples) noexcept
{
    cooldown = juce::jmax (0, cooldown - numSamples);
    columnFill += numSamples;

    if (columnFill < columnLength)
        return;

    bool silent = true;

    for (int ch = 0; ch < numChannels; ++ch)
        silent = silent && juce::exactlyEqual (current.low[(size_t) ch], 0.0f)
                        && juce::exactlyEqual (current.high[(size_t) ch], 0.0f);

    silentColumns = silent ? juce::jmin (silentColumns + 1, columnsPerSecond + 1) : 0;

    // Dopo un secondo di silenzio digitale l'onda si ferma: a brano finito
    // resta visibile e non si ridisegna nulla.
    if (silentColumns <= columnsPerSecond)
        columnFifo.write (1).forEach ([this] (int index) { columnBuffer[(size_t) index] = current; });

    const auto remainder = columnFill - columnLength;
    clearColumn();
    columnFill = remainder;   // così il ritmo medio resta esatto
}

void ScopeFeed::addStereo (const float* left, const float* right, int numSamples) noexcept
{
    if (! goniometerEnabled.load())
        return;

    // Bastano alcuni campioni sparsi: la figura è la stessa.
    const auto interval = juce::jmax (1, (int) (sampleRate / pointsPerSecond));

    for (int i = 0; i < numSamples; ++i)
    {
        if (++pointCount < interval)
            continue;

        pointCount = 0;
        const Point p { left[i], right[i] };

        // Il silenzio non aggiunge nulla: la figura resta ferma.
        if (std::isfinite (p.left) && std::isfinite (p.right)
            && juce::jmax (std::abs (p.left), std::abs (p.right)) > 1.0e-5f)
            pointFifo.write (1).forEach ([&] (int index) { pointBuffer[(size_t) index] = p; });
    }
}

//==============================================================================
void ScopeFeed::setGoniometerEnabled (bool shouldBeEnabled)
{
    goniometerEnabled = shouldBeEnabled;
    pointFifo.read (pointFifo.getNumReady());
}

int ScopeFeed::readPoints (Point* destination, int maxPoints)
{
    int count = 0;
    pointFifo.read (juce::jmin (maxPoints, pointFifo.getNumReady()))
        .forEach ([&] (int index) { destination[count++] = pointBuffer[(size_t) index]; });
    return count;
}

void ScopeFeed::setActive (bool shouldBeActive)
{
    active = shouldBeActive;

    if (shouldBeActive)   // via i dati rimasti dall'apertura precedente
    {
        columnFifo.read (columnFifo.getNumReady());
        plateauFifo.read (plateauFifo.getNumReady());
    }
}

void ScopeFeed::setSelection (const Selection& s) noexcept
{
    zoomEnabled = s.enabled;
    zoomNeedsEdge = s.needsEdge;

    for (size_t ch = 0; ch < maxChannels; ++ch)
        zoomCeilingDb[ch] = s.ceilingDb[ch];
}

int ScopeFeed::readColumns (Column* destination, int maxColumns)
{
    int count = 0;
    columnFifo.read (juce::jmin (maxColumns, columnFifo.getNumReady()))
        .forEach ([&] (int index) { destination[count++] = columnBuffer[(size_t) index]; });
    return count;
}

bool ScopeFeed::readLatestPlateau (Plateau& destination)
{
    bool any = false;
    plateauFifo.read (plateauFifo.getNumReady())
        .forEach ([&] (int index) { destination = plateauBuffer[(size_t) index]; any = true; });
    return any;
}
