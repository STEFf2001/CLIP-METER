#include "ClipDetector.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace clipmeter
{
namespace
{
constexpr auto relaxed = std::memory_order_relaxed;

constexpr float  silenceThreshold    = 0.01f;
constexpr double edgeTolerance       = 2.0e-3;
constexpr double minPlateausPerSecond = 1.0;

double toDb (double gain) noexcept   { return 20.0 * std::log10 (gain); }
double toGain (double db) noexcept   { return std::pow (10.0, db / 20.0); }

const float minPlateauLevel = (float) toGain (ClipDetector::minCeilingDb);
const float minHistogramLevel = (float) toGain (-30.0);

// Un solo thread scrive: load + store basta e costa quanto un incremento normale.
template <typename T>
void increase (std::atomic<T>& a, T amount) noexcept
{
    a.store (a.load (relaxed) + amount, relaxed);
}
}

//==============================================================================
void ClipDetector::PlateauHistogram::clear() noexcept
{
    for (auto* bins : { &count, &samples, &longest })
        for (auto& bin : *bins)
            bin.store (0, relaxed);
}

void ClipDetector::PlateauHistogram::add (int bin, std::uint64_t length) noexcept
{
    const auto i = (std::size_t) bin;
    increase<std::uint64_t> (count[i], 1);
    increase (samples[i], length);

    if (length > longest[i].load (relaxed))
        longest[i].store (length, relaxed);
}

int ClipDetector::PlateauHistogram::heaviestBin() const noexcept
{
    int best = -1;
    std::uint64_t bestWeight = 0;

    for (int i = 0; i < numPlateauBins; ++i)
    {
        const auto weight = samples[(std::size_t) i].load (relaxed);

        if (weight > bestWeight)
        {
            bestWeight = weight;
            best = i;
        }
    }

    return best;
}

void ClipDetector::Statistics::clear() noexcept
{
    for (auto& bin : levels)
        bin.store (0, relaxed);

    withEdge.clear();
    all.clear();
    analysedSamples.store (0, relaxed);
    peak.store (0.0f, relaxed);
}

//==============================================================================
ClipDetector::ClipDetector() : stats (std::make_unique<Statistics>())
{
    clearAll();
}

void ClipDetector::prepare (double newSampleRate)
{
    sampleRate.store (newSampleRate, relaxed);
    const auto r = newSampleRate / 48000.0;
    k = std::min (maxK, std::max (3, (int) std::lround (3.0 * r)));
    flatTolerance = (float) (2.0e-4 / r);
    resetsDone.store (resetsRequested.load (std::memory_order_acquire), std::memory_order_release);
    clearAll();
}

void ClipDetector::clearAll() noexcept
{
    stats->clear();
    pendingSilence = 0;
    started = false;
    discontinuity();
}

void ClipDetector::discontinuity() noexcept
{
    position = 0;
    plateauLength = 0;
    finished.samplesToWait = 0;
}

bool ClipDetector::resetPending() const noexcept
{
    return resetsDone.load (std::memory_order_acquire) != resetsRequested.load (std::memory_order_acquire);
}

void ClipDetector::requestReset() noexcept
{
    resetsRequested.fetch_add (1, std::memory_order_release);
}

void ClipDetector::process (const float* samples, int numSamples) noexcept
{
    const auto requested = resetsRequested.load (std::memory_order_acquire);

    if (requested != resetsDone.load (relaxed))
    {
        clearAll();
        resetsDone.store (requested, std::memory_order_release);
    }

    for (int i = 0; i < numSamples; ++i)
        processSample (samples[i]);
}

void ClipDetector::processSample (float x) noexcept
{
    auto magnitude = std::abs (x);

    if (! (magnitude <= std::numeric_limits<float>::max()))   // NaN o infinito
        x = magnitude = 0.0f;

    if (magnitude > silenceThreshold)
    {
        increase (stats->analysedSamples, pendingSilence + 1);
        pendingSilence = 0;
        started = true;

        if (magnitude > stats->peak.load (relaxed))
            stats->peak.store (magnitude, relaxed);

        if (magnitude >= minHistogramLevel)
        {
            const auto bin = (int) ((20.0f * std::log10 (magnitude) - (float) minLevelDb)
                                    * (float) levelBinsPerDb);
            increase<std::uint64_t> (stats->levels[(std::size_t) std::clamp (bin, 0, numLevelBins - 1)], 1);
        }
    }
    else if (started)
    {
        ++pendingSilence;
    }

    // Il plateau precedente aspetta x[e+K]. Il successivo dura almeno K campioni,
    // quindi non può finire prima: basta un solo posto in attesa.
    if (finished.samplesToWait > 0 && --finished.samplesToWait == 0)
    {
        stats->all.add (finished.bin, finished.length);

        finished.hasEdge = finished.hasEdge
                        || std::abs (x - finished.lastSample) >= finished.edgeThreshold;

        if (finished.hasEdge)
            stats->withEdge.add (finished.bin, finished.length);

        latest = { latest.serial + 1, position - (std::uint64_t) k, finished.length,
                   binCentreDb (finished.bin), finished.hasEdge };
    }

    const auto previous = history[(std::size_t) ((position + historySize - 1) % historySize)];
    const bool flat = position > 0
                   && magnitude > minPlateauLevel
                   && std::abs (x - previous) < flatTolerance * magnitude;

    if (flat)
    {
        if (plateauLength == 0)
            startPlateau();

        addToPlateau (magnitude);
    }
    else if (plateauLength > 0)
    {
        endPlateau();
    }

    history[(std::size_t) (position % historySize)] = x;
    ++position;
}

void ClipDetector::startPlateau() noexcept
{
    // Il primo campione del plateau (s) è quello precedente a quello corrente.
    const auto s = position - 1;
    firstPlateauSample = history[(std::size_t) (s % historySize)];
    hasSampleBefore = s >= (std::uint64_t) k;

    if (hasSampleBefore)
        sampleBeforePlateau = history[(std::size_t) ((s - (std::uint64_t) k) % historySize)];

    plateauStored = 0;
    plateauStride = 1;
    addToPlateau (std::abs (firstPlateauSample));
}

void ClipDetector::addToPlateau (float magnitude) noexcept
{
    if (plateauLength % plateauStride == 0)
    {
        if (plateauStored == plateauCapacity)
        {
            for (int i = 0; i < plateauCapacity / 2; ++i)
                plateau[(std::size_t) i] = plateau[(std::size_t) (2 * i)];

            plateauStored = plateauCapacity / 2;
            plateauStride *= 2;
        }

        plateau[(std::size_t) plateauStored++] = magnitude;
    }

    ++plateauLength;
}

void ClipDetector::endPlateau() noexcept
{
    // Servono almeno K coppie piatte, quindi K+1 campioni. Con K campioni, a
    // 44,1 e 48 kHz basterebbero due coppie: capita per caso con un po' di
    // rumore, e sulle cime tonde delle sinusoidi pulite tra 106 e 152 Hz.
    if (plateauLength > (std::uint64_t) k)
    {
        const auto level = medianOfPlateau();
        const auto bin = (int) std::floor ((toDb (level) - minCeilingDb) * plateauBinsPerDb);

        finished.bin = std::clamp (bin, 0, numPlateauBins - 1);
        finished.length = plateauLength;
        finished.lastSample = history[(std::size_t) ((position - 1) % historySize)];
        finished.edgeThreshold = (float) (edgeTolerance * level);
        finished.hasEdge = hasSampleBefore
                        && std::abs (firstPlateauSample - sampleBeforePlateau) >= finished.edgeThreshold;
        finished.samplesToWait = k - 1;   // il campione corrente è già x[e+1]
    }

    plateauLength = 0;
}

float ClipDetector::medianOfPlateau() noexcept
{
    const auto begin = plateau.begin(), end = begin + plateauStored, middle = begin + plateauStored / 2;
    std::nth_element (begin, middle, end);

    if (plateauStored % 2 == 1)
        return *middle;

    return 0.5f * (*middle + *std::max_element (begin, middle));
}

//==============================================================================
double ClipDetector::binCentreDb (int bin) noexcept
{
    return minCeilingDb + (bin + 0.5) / plateauBinsPerDb;
}

ClipResults ClipDetector::results (CeilingMode mode, double manualCeilingDb) const noexcept
{
    ClipResults r;
    const auto rate = sampleRate.load (relaxed);

    // Reset richiesto ma non ancora eseguito (per esempio ad audio fermo).
    if (resetPending())
        return r;

    const auto analysed = stats->analysedSamples.load (relaxed);

    if (analysed == 0)
        return r;

    r.hasSignal = true;
    r.analysedSeconds = (double) analysed / rate;
    r.samplePeak = stats->peak.load (relaxed);

    const bool isAuto = mode == CeilingMode::automatic;

    // In MANUAL il livello lo sceglie l'utente, tipicamente per materiale
    // ricampionato: lì il controllo dello spigolo scarterebbe i plateau cercati.
    const auto& plateaus = isAuto ? stats->withEdge : stats->all;

    if (isAuto)
    {
        const auto bin = plateaus.heaviestBin();

        if (bin < 0)
            return r;

        r.ceilingDb = binCentreDb (bin);
    }
    else
    {
        r.ceilingDb = std::clamp (manualCeilingDb, minCeilingDb, maxCeilingDb);
    }

    std::uint64_t count = 0;

    for (int i = 0; i < numPlateauBins; ++i)
    {
        if (std::abs (binCentreDb (i) - r.ceilingDb) <= ceilingWindowDb + 1.0e-6)
        {
            count += plateaus.count[(std::size_t) i].load (relaxed);
            r.longestPlateauSamples = std::max (r.longestPlateauSamples,
                                                plateaus.longest[(std::size_t) i].load (relaxed));
        }
    }

    r.plateausPerSecond = (double) count / r.analysedSeconds;
    r.clippingDetected = isAuto && r.plateausPerSecond >= minPlateausPerSecond;
    r.hasCeiling = ! isAuto || r.clippingDetected;

    if (! r.hasCeiling)
    {
        r.ceilingDb = 0.0;
        r.longestPlateauSamples = 0;
        return r;
    }

    r.longestPlateauMs = 1000.0 * (double) r.longestPlateauSamples / rate;

    const auto thresholdDb = r.ceilingDb + toDb (clipThresholdRatio);
    const auto firstBin = std::max (0, (int) std::ceil ((thresholdDb - minLevelDb) * levelBinsPerDb));
    std::uint64_t clipped = 0;

    for (int i = firstBin; i < numLevelBins; ++i)
        clipped += stats->levels[(std::size_t) i].load (relaxed);

    r.clipPercent = 100.0 * (double) clipped / (double) analysed;
    return r;
}

bool ClipDetector::suggestCeiling (const ClipDetector* channels, int numChannels, double& ceilingDb) noexcept
{
    int best = -1;
    std::uint64_t bestWeight = 0;

    for (int bin = 0; bin < numPlateauBins; ++bin)
    {
        std::uint64_t weight = 0;

        for (int ch = 0; ch < numChannels; ++ch)
            if (! channels[ch].resetPending())
                weight += channels[ch].stats->all.samples[(std::size_t) bin].load (relaxed);

        if (weight > bestWeight)
        {
            bestWeight = weight;
            best = bin;
        }
    }

    if (best < 0)
        return false;

    ceilingDb = binCentreDb (best);
    return true;
}

}
