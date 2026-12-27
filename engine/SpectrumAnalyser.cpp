#include "SpectrumAnalyser.h"

#include <algorithm>
#include <cmath>

namespace clipmeter
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double minFrameEnergy = 1.0e-7;    // -70 dBFS: il silenzio non entra nella media
}

double SpectrumProfile::energyBetween (double low, double high) const noexcept
{
    const auto position = [] (double f)
    {
        return std::clamp (pointsPerOctave * std::log2 (std::max (f, minFrequency) / minFrequency), 0.0, (double) numPoints);
    };

    const auto from = position (low), to = position (high);
    double sum = 0;

    for (int i = (int) from; i < numPoints && i < to; ++i)
        sum += energy[(std::size_t) i] * (std::min (to, i + 1.0) - std::max (from, (double) i));

    return sum;
}

std::vector<double> SpectrumProfile::shares (const std::vector<double>& edges) const
{
    std::vector<double> result;

    if (edges.size() < 2)
        return result;

    const auto total = energyBetween (edges.front(), edges.back());

    for (std::size_t i = 0; i + 1 < edges.size(); ++i)
        result.push_back (total > 0 ? energyBetween (edges[i], edges[i + 1]) / total : 0.0);

    return result;
}

//==============================================================================
void SpectrumAnalyser::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    size = 16384;

    for (auto rate = sampleRate; rate > 50000.0; rate /= 2.0)
        size *= 2;

    const auto n = (std::size_t) size;
    window.resize (n);
    left.assign (n, 0.0f);
    right.assign (n, 0.0f);
    real.assign (n, 0.0f);
    imag.assign (n, 0.0f);
    cosines.assign (n, 1.0f);
    sines.assign (n, 0.0f);
    bitReversed.assign (n, 0);

    for (std::size_t i = 0; i < n; ++i)
        window[i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * (double) i / size));

    // Lo stadio che unisce gruppi da "half" usa gli indici da half a 2 half - 1.
    for (std::size_t half = 1; half < n; half *= 2)
        for (std::size_t k = 0; k < half; ++k)
        {
            cosines[half + k] = (float) std::cos (pi * (double) k / (double) half);
            sines[half + k] = (float) -std::sin (pi * (double) k / (double) half);
        }

    for (std::size_t i = 1; i < n; ++i)
        bitReversed[i] = (bitReversed[i / 2] / 2) | ((i & 1) != 0 ? size / 2 : 0);

    reset();
}

void SpectrumAnalyser::reset()
{
    power.assign ((std::size_t) size / 2 + 1, 0.0);
    fill = 0;
    hasFrames = false;
}

void SpectrumAnalyser::process (const float* newLeft, const float* newRight, int numSamples)
{
    const auto clean = [] (float x)    { return std::abs (x) <= 1.0e6f ? x : 0.0f; };   // esclude anche NaN

    for (int i = 0; i < numSamples; ++i)
    {
        left[(std::size_t) fill] = clean (newLeft[i]);
        right[(std::size_t) fill] = newRight != nullptr ? clean (newRight[i]) : 0.0f;

        if (++fill == size)
        {
            addFrame();
            std::copy (left.begin() + size / 2, left.end(), left.begin());
            std::copy (right.begin() + size / 2, right.end(), right.begin());
            fill = size / 2;
        }
    }
}

void SpectrumAnalyser::addFrame()
{
    double energy = 0;

    for (std::size_t i = 0; i < left.size(); ++i)
        energy += (double) left[i] * left[i] + (double) right[i] * right[i];

    if (energy / size < minFrameEnergy)
        return;

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        const auto target = (std::size_t) bitReversed[i];
        real[target] = left[i] * window[i];
        imag[target] = right[i] * window[i];
    }

    transform();

    // Con L e R nella stessa FFT, |L|² + |R|² = (|Z[k]|² + |Z[N-k]|²) / 2.
    const auto squared = [this] (int k)
    {
        const auto re = real[(std::size_t) k], im = imag[(std::size_t) k];
        return (double) (re * re + im * im);
    };

    for (int k = 1; k < size / 2; ++k)
        power[(std::size_t) k] += 0.5 * (squared (k) + squared (size - k));

    hasFrames = true;
}

void SpectrumAnalyser::transform()
{
    auto* re = real.data();
    auto* im = imag.data();

    // I primi due stadi, senza moltiplicazioni, in un solo passaggio.
    for (int i = 0; i < size; i += 4)
    {
        const auto ar = re[i] + re[i + 1],     ai = im[i] + im[i + 1];
        const auto br = re[i] - re[i + 1],     bi = im[i] - im[i + 1];
        const auto cr = re[i + 2] + re[i + 3], ci = im[i + 2] + im[i + 3];
        const auto dr = re[i + 2] - re[i + 3], di = im[i + 2] - im[i + 3];
        re[i] = ar + cr;        im[i] = ai + ci;
        re[i + 1] = br + di;    im[i + 1] = bi - dr;
        re[i + 2] = ar - cr;    im[i + 2] = ai - ci;
        re[i + 3] = br - di;    im[i + 3] = bi + dr;
    }

    for (int half = 4; half < size; half *= 2)
    {
        const auto* c = cosines.data() + half;
        const auto* s = sines.data() + half;

        for (int start = 0; start < size; start += 2 * half)
        {
            auto* ar = re + start;
            auto* ai = im + start;
            auto* br = ar + half;
            auto* bi = ai + half;

            for (int k = 0; k < half; ++k)
            {
                const auto tr = br[k] * c[k] - bi[k] * s[k];
                const auto ti = br[k] * s[k] + bi[k] * c[k];
                br[k] = ar[k] - tr;
                bi[k] = ai[k] - ti;
                ar[k] += tr;
                ai[k] += ti;
            }
        }
    }
}

SpectrumProfile SpectrumAnalyser::profile() const
{
    SpectrumProfile p;
    p.isValid = hasFrames;

    if (! hasFrames)
        return p;

    // Ogni bin copre mezzo passo per lato: si ripartisce la sua energia sui
    // punti della griglia, che in basso sono più stretti dei bin.
    const auto binWidth = sampleRate / size;
    std::vector<double> cumulative (power.size() + 1, 0.0);

    for (std::size_t k = 0; k < power.size(); ++k)
        cumulative[k + 1] = cumulative[k] + power[k];

    const auto energyUpTo = [&] (double f)
    {
        const auto position = std::clamp (f / binWidth + 0.5, 0.0, (double) power.size());
        const auto whole = std::min ((std::size_t) position, power.size() - 1);
        return cumulative[whole] + power[whole] * (position - (double) whole);
    };

    auto previous = energyUpTo (SpectrumProfile::minFrequency);

    for (int i = 0; i < SpectrumProfile::numPoints; ++i)
    {
        const auto next = energyUpTo (SpectrumProfile::minFrequency
                                      * std::exp2 ((i + 1.0) / SpectrumProfile::pointsPerOctave));
        p.energy[(std::size_t) i] = next - previous;
        previous = next;
    }

    return p;
}

}
