// Test dello spettro e delle quote per banda su segnali con risultato noto.

#include "SpectrumAnalyser.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace clipmeter;

namespace
{
constexpr double pi = 3.14159265358979323846;
int failures = 0;
const std::vector<double> edges { 20, 40, 60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000, 20000 };

void expectNear (double value, double expected, double tolerance, const std::string& what)
{
    if (! (std::abs (value - expected) <= tolerance))
    {
        ++failures;
        std::cout << "ERRORE: " << what << ": " << value << ", atteso " << expected << "\n";
    }
}

std::vector<float> noise (std::size_t n, float gain)
{
    std::vector<float> v (n);
    std::uint32_t state = 5;
    for (auto& x : v)
    {
        state = state * 1664525u + 1013904223u;
        x = gain * (float) ((double) state / 2147483648.0 - 1.0);
    }
    return v;
}

std::vector<double> analyse (double rate, const std::vector<float>& l, const std::vector<float>* r, int block = 512)
{
    SpectrumAnalyser a;
    a.prepare (rate);
    for (std::size_t i = 0; i < l.size(); i += (std::size_t) block)
        a.process (l.data() + i, r != nullptr ? r->data() + i : nullptr, (int) std::min (l.size() - i, (std::size_t) block));
    return a.profile().shares (edges);
}
}

int main()
{
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const auto at = " a " + std::to_string ((int) rate);

        // Un tono al centro di ogni banda deve finire tutto lì.
        for (std::size_t band = 0; band + 1 < edges.size(); ++band)
        {
            const auto f = std::sqrt (edges[band] * edges[band + 1]);
            std::vector<float> tone ((std::size_t) (rate * 1.5));
            for (std::size_t i = 0; i < tone.size(); ++i)
                tone[i] = (float) (0.5 * std::sin (2.0 * pi * f * (double) i / rate));
            expectNear (analyse (rate, tone, &tone)[band], 1.0, 0.01, "tono a " + std::to_string ((int) f) + at);
        }

        // Rumore bianco: quota proporzionale alla larghezza della banda.
        const auto white = noise ((std::size_t) (rate * 12.0), 0.5f);
        const auto shares = analyse (rate, white, nullptr);
        double sum = 0;
        for (std::size_t band = 0; band < shares.size(); ++band)
        {
            const auto expected = (edges[band + 1] - edges[band]) / (edges.back() - edges.front());
            expectNear (10.0 * std::log10 (shares[band] / expected), 0.0, band < 4 ? 1.2 : 0.4, "rumore, banda " + std::to_string (band) + at);
            sum += shares[band];
        }
        expectNear (sum, 1.0, 1.0e-9, "somma delle quote" + at);
    }

    // Volume, blocchi, canali: le quote non cambiano.
    const auto loud = noise (240000, 0.8f), quiet = noise (240000, 0.008f);
    const auto reference = analyse (48000.0, loud, nullptr);
    const std::vector<float> silence (240000, 0.0f);
    for (std::size_t band = 0; band < reference.size(); ++band)
    {
        expectNear (analyse (48000.0, quiet, nullptr)[band], reference[band], 1.0e-5, "volume");
        expectNear (analyse (48000.0, loud, nullptr, 7777)[band], reference[band], 1.0e-12, "blocchi");
        expectNear (analyse (48000.0, silence, &loud)[band], reference[band], 1.0e-5, "solo canale destro");
    }

    SpectrumAnalyser a;
    a.prepare (48000.0);
    a.process (silence.data(), nullptr, 240000);
    expectNear (a.profile().isValid ? 1 : 0, 0, 0, "silenzio");
    auto bad = loud;
    bad[100] = std::nanf ("");
    bad[200] = HUGE_VALF;
    a.process (bad.data(), nullptr, 240000);
    expectNear (std::isfinite (a.profile().energyBetween (20, 20000)) ? 1 : 0, 1, 0, "valori non numerici");
    a.reset();
    expectNear (a.profile().isValid ? 1 : 0, 0, 0, "reset");

    std::cout << (failures == 0 ? "Spettro: tutti i test superati" : "Spettro: test falliti") << "\n";
    return failures == 0 ? 0 : 1;
}
