#include "StereoMeter.h"

#include <algorithm>
#include <cmath>

namespace clipmeter
{
namespace
{
constexpr auto relaxed = std::memory_order_relaxed;
constexpr double pi = 3.14159265358979323846;
constexpr double minEnergy = 1.0e-7;                       // -70 dBFS: sotto non c'è nulla da giudicare
constexpr double butterworth4[] { 0.541196100146197, 1.306562964876377 };
constexpr double relativeMinimum = 1.0e-5;                  // -50 dB dal totale: solo residui dei filtri
constexpr double butterworth8[] { 0.509795579104159, 0.601344886935045, 0.899976223136416, 2.562915447741505 };
constexpr double butterworth6[] { 0.517638090205042, 0.707106781186548, 1.931851652578137 };

float sanitise (float x) noexcept    { return std::abs (x) <= 1.0e6f ? x : 0.0f; }   // esclude anche NaN
}

void StereoMeter::State::process (const Section& c, double& l, double& r) noexcept
{
    const auto left = c.b0 * l + l1, right = c.b0 * r + r1;
    l1 = c.b1 * l - c.a1 * left + l2;
    r1 = c.b1 * r - c.a1 * right + r2;
    l2 = c.b2 * l - c.a2 * left;
    r2 = c.b2 * r - c.a2 * right;
    l = left;
    r = right;
}

void StereoMeter::State::removeDenormals() noexcept
{
    for (auto* z : { &l1, &l2, &r1, &r2 })
        if (std::abs (*z) < 1.0e-30)
            *z = 0;
}

void StereoMeter::PublishedEnergy::store (const Energy& e, double scale) noexcept
{
    left.store (e.left * scale, relaxed);
    right.store (e.right * scale, relaxed);
    cross.store (e.cross * scale, relaxed);
}

StereoMeter::Energy StereoMeter::PublishedEnergy::load() const noexcept
{
    return { left.load (relaxed), right.load (relaxed), cross.load (relaxed) };
}

StereoMeter::Section StereoMeter::makeFilter (double rate, double frequency, double q, bool highPass) noexcept
{
    const auto k = std::tan (pi * frequency / rate);
    const auto a0 = 1.0 + k / q + k * k;
    const auto a1 = 2.0 * (k * k - 1.0) / a0, a2 = (1.0 - k / q + k * k) / a0;

    if (highPass)
        return { 1.0 / a0, -2.0 / a0, 1.0 / a0, a1, a2 };

    return { k * k / a0, 2.0 * k * k / a0, k * k / a0, a1, a2 };
}

//==============================================================================
StereoMeter::StereoMeter()
{
    prepare (48000.0);
}

void StereoMeter::prepare (double sampleRate)
{
    decimation = std::max (1, (int) (sampleRate / 2400.0));
    const auto lowRate = sampleRate / decimation;
    liveDecay = std::exp (-1.0 / (0.3 * lowRate));   // circa 0,3 secondi

    for (std::size_t i = 0; i < antiAlias.size(); ++i)
        antiAlias[i] = makeFilter (sampleRate, 500.0, butterworth6[i], false);

    for (std::size_t i = 0; i < topFilters.size(); ++i)
        topFilters[i] = makeFilter (sampleRate, StereoResults::bandEdges[lowBands], butterworth4[i], true);

    for (std::size_t band = 0; band < (std::size_t) lowBands; ++band)
        for (std::size_t i = 0; i < 4; ++i)
        {
            bandFilters[band][i]     = makeFilter (lowRate, StereoResults::bandEdges[band], butterworth8[i], true);
            bandFilters[band][i + 4] = makeFilter (lowRate, StereoResults::bandEdges[band + 1], butterworth8[i], false);
        }

    clearAll();
    resetRequest.perform ([] {});
}

void StereoMeter::clearAll() noexcept
{
    total = {};
    bands = {};
    samples = lowSamples = 0;
    publishedTotal.store ({}, 1.0);

    for (auto& band : publishedBands)
        band.store ({}, 1.0);

    discontinuity();
}

void StereoMeter::discontinuity() noexcept
{
    antiAliasState = {};
    bandStates = {};
    topStates = {};
    decimationCount = 0;
    step = live = {};
    publishedLive.store ({}, 1.0);
}

void StereoMeter::process (const float* left, const float* right, int numSamples) noexcept
{
    resetRequest.perform ([this] { clearAll(); });

    for (int i = 0; i < numSamples; ++i)
    {
        const double l = sanitise (left[i]), r = sanitise (right[i]);
        total.add (l, r);
        step.add (l, r);

        auto topL = l, topR = r;
        for (std::size_t f = 0; f < topFilters.size(); ++f)
            topStates[f].process (topFilters[f], topL, topR);
        bands[lowBands].add (topL, topR);

        auto lowL = l, lowR = r;
        for (std::size_t f = 0; f < antiAlias.size(); ++f)
            antiAliasState[f].process (antiAlias[f], lowL, lowR);

        if (++decimationCount < decimation)
            continue;

        decimationCount = 0;
        ++lowSamples;

        for (std::size_t band = 0; band < (std::size_t) lowBands; ++band)
        {
            auto bandL = lowL, bandR = lowR;
            for (std::size_t f = 0; f < (std::size_t) sectionsPerBand; ++f)
                bandStates[band][f].process (bandFilters[band][f], bandL, bandR);
            bands[band].add (bandL, bandR);
        }

        const auto smooth = [this] (double& value, double added)
        {
            value = liveDecay * value + (1.0 - liveDecay) * added / decimation;
        };
        smooth (live.left, step.left);
        smooth (live.right, step.right);
        smooth (live.cross, step.cross);
        step = {};
    }

    samples += numSamples;

    for (auto& s : antiAliasState)   s.removeDenormals();
    for (auto& s : topStates)        s.removeDenormals();
    for (auto& band : bandStates)
        for (auto& s : band)
            s.removeDenormals();

    if (samples > 0)
    {
        publishedTotal.store (total, 1.0 / samples);
        publishedBands[lowBands].store (bands[lowBands], 1.0 / samples);
    }

    if (lowSamples > 0)
        for (std::size_t band = 0; band < (std::size_t) lowBands; ++band)
            publishedBands[band].store (bands[band], 1.0 / lowSamples);

    publishedLive.store (live, 1.0);
}

//==============================================================================
StereoResults::Measure StereoMeter::measure (const Energy& e, double minLevel) noexcept
{
    StereoResults::Measure m;
    m.level = 0.5 * (e.left + e.right);

    if (m.level < minLevel)
        return m;

    m.isValid = true;

    // Un canale 60 dB sotto l'altro è muto: la correlazione non dice nulla.
    if (std::min (e.left, e.right) > 1.0e-6 * std::max (e.left, e.right))
    {
        m.hasCorrelation = true;
        m.correlation = std::clamp (e.cross / std::sqrt (e.left * e.right), -1.0, 1.0);
    }

    constexpr double tiny = 1.0e-30;
    m.difference = std::clamp (10.0 * std::log10 ((e.right + tiny) / (e.left + tiny)), -99.0, 99.0);
    const auto mono = 0.25 * (e.left + e.right + 2.0 * e.cross);
    m.monoChange = std::clamp (10.0 * std::log10 (std::max (mono, tiny) / m.level), -99.0, 0.0);
    return m;
}

StereoResults StereoMeter::results() const noexcept
{
    StereoResults r;

    if (resetRequest.isPending())
        return r;

    r.total = measure (publishedTotal.load(), minEnergy);

    for (std::size_t band = 0; band < r.bands.size(); ++band)
        r.bands[band] = measure (publishedBands[band].load(), std::max (minEnergy, r.total.level * relativeMinimum));

    const auto now = measure (publishedLive.load(), minEnergy);
    r.hasLive = now.hasCorrelation;
    r.liveCorrelation = now.correlation;
    return r;
}

}
