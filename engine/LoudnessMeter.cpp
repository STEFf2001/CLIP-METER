#include "LoudnessMeter.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace clipmeter
{
namespace
{
constexpr auto relaxed = std::memory_order_relaxed;
constexpr double pi = 3.14159265358979323846;
constexpr double none = LoudnessResults::none;
constexpr float silenceThreshold = 0.01f;

double toDb (double gain) noexcept               { return gain > 0 ? 20.0 * std::log10 (gain) : none; }
double energyToLoudness (double e) noexcept      { return e > 0 ? -0.691 + 10.0 * std::log10 (e) : none; }
double loudnessToEnergy (double l) noexcept      { return std::pow (10.0, (l + 0.691) / 10.0); }

double besselI0 (double x) noexcept
{
    double sum = 1, term = 1;

    for (int k = 1; k < 40; ++k)
    {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }

    return sum;
}
}

LoudnessMeter::LoudnessMeter()
    : momentaryHistogram (std::make_unique<Histogram>()),
      shortTermHistogram (std::make_unique<Histogram>())
{
    // Interpolatore: sinc con finestra di Kaiser, normalizzato in continua.
    for (int phase = 0; phase < numPhases; ++phase)
    {
        const auto fraction = (phase + 1) / 4.0;
        std::array<double, tapsPerPhase> taps {};
        double sum = 0;

        for (int i = 0; i < tapsPerPhase; ++i)
        {
            const auto t = i - (tapsPerPhase / 2 - 1) - fraction;
            const auto w = t / (tapsPerPhase / 2.0);
            taps[(std::size_t) i] = std::sin (pi * t) / (pi * t)
                                  * besselI0 (6.0 * std::sqrt (std::max (0.0, 1.0 - w * w))) / besselI0 (6.0);
            sum += taps[(std::size_t) i];
        }

        for (int i = 0; i < tapsPerPhase; ++i)
            interpolation[(std::size_t) phase][(std::size_t) i] = (float) (taps[(std::size_t) i] / sum);
    }

    prepare (48000.0, 2);
}

void LoudnessMeter::prepare (double newSampleRate, int newNumChannels)
{
    sampleRate = newSampleRate;
    numChannels = std::clamp (newNumChannels, 1, maxChannels);
    stepLength = std::max (1, (int) std::lround (sampleRate / 10.0));

    if (sampleRate < 80000.0)          { firstPhase = 0;         phaseStep = 1; }   // 1/4, 1/2, 3/4
    else if (sampleRate < 160000.0)    { firstPhase = 1;         phaseStep = 2; }   // solo 1/2
    else                               { firstPhase = numPhases; phaseStep = 1; }   // nessuna

    calculateFilters();
    clearAll();
    resetRequest.perform ([] {});
}

void LoudnessMeter::calculateFilters() noexcept
{
    // BS.1770 dà i coefficienti solo a 48 kHz: questi sono i parametri
    // analogici equivalenti, da cui si ricavano i filtri per ogni sample rate.
    {
        const double f = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
        const auto k = std::tan (pi * f / sampleRate);
        const auto vh = std::pow (10.0, gain / 20.0), vb = std::pow (vh, 0.4996667741545416);
        const auto a0 = 1.0 + k / q + k * k;
        shelf = { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                  2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }
    {
        const double f = 38.13547087602444, q = 0.5003270373238773;
        const auto k = std::tan (pi * f / sampleRate);
        const auto a0 = 1.0 + k / q + k * k;
        highPass = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }
}

void LoudnessMeter::clearAll() noexcept
{
    for (auto& c : channels)
    {
        c.started = false;
        c.sum = c.squares = 0;
        c.samples = 0;
        c.pendingSum = c.pendingSquares = 0;
        c.pendingSamples = 0;
        c.samplePeak = c.truePeak = 0;
        c.publishedMean.store (0, relaxed);
        c.publishedMeanSquare.store (0, relaxed);
        c.publishedSamplePeak.store (0, relaxed);
        c.publishedTruePeak.store (0, relaxed);
    }

    for (auto* histogram : { momentaryHistogram.get(), shortTermHistogram.get() })
        for (auto& bin : *histogram)
            bin.store (0, relaxed);

    discontinuity();
}

void LoudnessMeter::discontinuity() noexcept
{
    for (auto& c : channels)
    {
        c.shelf = c.highPass = {};
        c.recent.fill (0.0f);
    }

    stepFill = nextStep = stepsAvailable = 0;
    stepEnergy = 0;
    momentary.store (none, relaxed);
    shortTerm.store (none, relaxed);
}

//==============================================================================
void LoudnessMeter::process (const float* const* input, int numSamples) noexcept
{
    resetRequest.perform ([this] { clearAll(); });

    for (int offset = 0; offset < numSamples;)
    {
        // I tratti finiscono sul confine dei 100 ms: così i risultati non
        // dipendono dalla dimensione dei blocchi dell'host.
        const auto length = std::min ({ numSamples - offset, stepLength - stepFill, maxChunk });
        processChunk (input, offset, length);
        offset += length;
        stepFill += length;

        if (stepFill == stepLength)
            finishStep();
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& c = channels[(std::size_t) ch];

        if (c.samples > 0)
        {
            c.publishedMean.store (c.sum / (double) c.samples, relaxed);
            c.publishedMeanSquare.store (c.squares / (double) c.samples, relaxed);
        }

        c.publishedSamplePeak.store (c.samplePeak, relaxed);
        c.publishedTruePeak.store (std::max (c.truePeak, c.samplePeak), relaxed);
    }
}

void LoudnessMeter::processChunk (const float* const* input, int offset, int numSamples) noexcept
{
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& c = channels[(std::size_t) ch];
        auto* current = c.recent.data() + tapsPerPhase - 1;

        for (int i = 0; i < numSamples; ++i)
        {
            const auto x = input[ch][offset + i];
            current[i] = std::abs (x) <= 1.0e6f ? x : 0.0f;   // esclude anche NaN e infiniti
        }

        measureLevels (c, current, numSamples);
        measureTruePeak (c, numSamples);

        double energy = 0;

        for (int i = 0; i < numSamples; ++i)
        {
            const auto y = c.highPass.process (highPass, c.shelf.process (shelf, current[i]));
            energy += y * y;
        }

        stepEnergy += energy;

        // Senza ingresso lo stato decade fino ai numeri denormali, lentissimi.
        for (auto* z : { &c.shelf.z1, &c.shelf.z2, &c.highPass.z1, &c.highPass.z2 })
            if (std::abs (*z) < 1.0e-30)
                *z = 0;

        std::copy (current + numSamples - (tapsPerPhase - 1), current + numSamples, c.recent.begin());
    }
}

void LoudnessMeter::measureLevels (Channel& c, const float* samples, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
    {
        const double x = samples[i];
        const auto magnitude = std::abs (samples[i]);
        const bool audible = magnitude > silenceThreshold;

        if (! audible && ! c.started)
            continue;

        c.pendingSum += x;
        c.pendingSquares += x * x;
        ++c.pendingSamples;

        if (audible)
        {
            c.started = true;
            c.samplePeak = std::max (c.samplePeak, magnitude);
            c.sum += c.pendingSum;
            c.squares += c.pendingSquares;
            c.samples += c.pendingSamples;
            c.pendingSum = c.pendingSquares = 0;
            c.pendingSamples = 0;
        }
    }
}

void LoudnessMeter::measureTruePeak (Channel& c, int numSamples) noexcept
{
    auto peak = c.truePeak;

    for (int phase = firstPhase; phase < numPhases; phase += phaseStep)
    {
        const auto& taps = interpolation[(std::size_t) phase];

        // Cicli scambiati (prima i coefficienti, poi i campioni): il
        // compilatore può elaborare più campioni insieme.
        std::array<float, maxChunk> output {};

        for (int k = 0; k < tapsPerPhase; ++k)
        {
            const auto h = taps[(std::size_t) k];
            const auto* x = c.recent.data() + k;

            for (int i = 0; i < numSamples; ++i)
                output[(std::size_t) i] += h * x[i];
        }

        for (int i = 0; i < numSamples; ++i)
            peak = std::max (peak, std::abs (output[(std::size_t) i]));
    }

    c.truePeak = peak;
}

void LoudnessMeter::finishStep() noexcept
{
    steps[(std::size_t) nextStep] = stepEnergy / stepLength;
    nextStep = (nextStep + 1) % shortTermSteps;
    stepsAvailable = std::min (stepsAvailable + 1, shortTermSteps);
    stepFill = 0;
    stepEnergy = 0;

    if (stepsAvailable >= momentarySteps)
    {
        const auto loudness = energyToLoudness (meanOfLastSteps (momentarySteps));
        momentary.store (loudness, relaxed);
        addTo (*momentaryHistogram, loudness);
    }

    if (stepsAvailable >= shortTermSteps)
    {
        const auto loudness = energyToLoudness (meanOfLastSteps (shortTermSteps));
        shortTerm.store (loudness, relaxed);
        addTo (*shortTermHistogram, loudness);
    }
}

double LoudnessMeter::meanOfLastSteps (int count) const noexcept
{
    double sum = 0;

    for (int i = 1; i <= count; ++i)
        sum += steps[(std::size_t) ((nextStep - i + shortTermSteps) % shortTermSteps)];

    return sum / count;
}

void LoudnessMeter::addTo (Histogram& histogram, double loudness) noexcept
{
    if (loudness < minLoudness)
        return;

    const auto bin = std::min (numBins - 1, (int) ((loudness - minLoudness) * binsPerLu));
    auto& counter = histogram[(std::size_t) bin];
    counter.store (counter.load (relaxed) + 1, relaxed);
}

//==============================================================================
LoudnessResults LoudnessMeter::results() const noexcept
{
    LoudnessResults r;

    if (resetRequest.isPending())
        return r;

    const auto binLoudness = [] (int bin) { return minLoudness + (bin + 0.5) / binsPerLu; };

    // Loudness media dei blocchi da un certo bin in su.
    const auto gatedLoudness = [&] (const Histogram& h, int firstBin)
    {
        double energy = 0;
        std::uint64_t count = 0;

        for (int i = firstBin; i < numBins; ++i)
        {
            if (const auto n = h[(std::size_t) i].load (relaxed); n > 0)
            {
                energy += (double) n * loudnessToEnergy (binLoudness (i));
                count += n;
            }
        }

        return count > 0 ? energyToLoudness (energy / (double) count) : none;
    };

    // Il gate relativo parte dalla media di ciò che supera quello assoluto.
    const auto relativeGateBin = [&] (const Histogram& h, double offset)
    {
        const auto mean = gatedLoudness (h, 0);
        return LoudnessResults::isValid (mean)
                 ? std::clamp ((int) std::lround ((mean + offset - minLoudness) * binsPerLu), 0, numBins)
                 : numBins;
    };

    r.momentary = momentary.load (relaxed);
    r.shortTerm = shortTerm.load (relaxed);
    r.integrated = gatedLoudness (*momentaryHistogram, relativeGateBin (*momentaryHistogram, -10.0));

    // LRA (EBU Tech 3342): distanza tra 10° e 95° percentile delle short-term.
    {
        const auto& h = *shortTermHistogram;
        const auto first = relativeGateBin (h, -20.0);
        std::uint64_t total = 0;

        for (int i = first; i < numBins; ++i)
            total += h[(std::size_t) i].load (relaxed);

        if (total > 0)
        {
            const auto percentile = [&] (double p)
            {
                const auto target = (std::uint64_t) std::lround (p * (double) (total - 1));
                std::uint64_t seen = 0;

                for (int i = first; i < numBins; ++i)
                    if ((seen += h[(std::size_t) i].load (relaxed)) > target)
                        return binLoudness (i);

                return binLoudness (numBins - 1);
            };

            r.loudnessRange = percentile (0.95) - percentile (0.10);
        }
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto& c = channels[(std::size_t) ch];
        auto& out = r.channels[(std::size_t) ch];
        out.truePeak = toDb (c.publishedTruePeak.load (relaxed));
        out.samplePeak = toDb (c.publishedSamplePeak.load (relaxed));
        out.rms = toDb (std::sqrt (c.publishedMeanSquare.load (relaxed)));
        out.dcOffset = c.publishedMean.load (relaxed);
        out.hasSignal = LoudnessResults::isValid (out.samplePeak);

        if (out.hasSignal)
            out.crest = out.samplePeak - out.rms;

        r.truePeak = std::max (r.truePeak, out.truePeak);
    }

    if (LoudnessResults::isValid (r.integrated) && LoudnessResults::isValid (r.truePeak))
        r.peakToLoudness = r.truePeak - r.integrated;

    return r;
}

}
