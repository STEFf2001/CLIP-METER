// Test di correlazione, compatibilità mono e bande su segnali con risultato noto.

#include "StereoMeter.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

using namespace clipmeter;

namespace
{
constexpr double pi = 3.14159265358979323846;
int failures = 0;

void expectNear (double value, double expected, double tolerance, const std::string& what)
{
    if (! (std::abs (value - expected) <= tolerance))
    {
        ++failures;
        std::cout << "ERRORE: " << what << ": " << value << ", atteso " << expected << "\n";
    }
}

void expect (bool ok, const std::string& what)    { expectNear (ok ? 1 : 0, 1, 0, what); }

using Source = std::function<double (double)>;   // tempo -> valore

StereoResults measure (double rate, const Source& left, const Source& right, int blockSize = 512, double seconds = 10.0)
{
    std::vector<float> l ((std::size_t) (rate * seconds)), r (l.size());

    for (std::size_t i = 0; i < l.size(); ++i)
    {
        l[i] = (float) left ((double) i / rate);
        r[i] = (float) right ((double) i / rate);
    }

    StereoMeter meter;
    meter.prepare (rate);

    for (std::size_t i = 0; i < l.size(); i += (std::size_t) blockSize)
        meter.process (l.data() + i, r.data() + i, (int) std::min (l.size() - i, (std::size_t) blockSize));

    return meter.results();
}

Source sine (double frequency, double gain, double phase = 0.0)
{
    return [=] (double t) { return gain * std::sin (2.0 * pi * frequency * t + phase); };
}

Source noise (std::uint32_t seed)
{
    return [state = seed] (double) mutable
    {
        state = state * 1664525u + 1013904223u;
        return 0.5 * ((double) state / 2147483648.0 - 1.0);
    };
}
}

int main()
{
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const auto at = " a " + std::to_string ((int) rate);
        const auto tone = sine (440.0, 0.5);

        auto r = measure (rate, tone, tone, 512, 2.0);
        expectNear (r.total.correlation, 1.0, 1.0e-6, "identici" + at);
        expectNear (r.total.monoChange, 0.0, 1.0e-6, "nessuna perdita" + at);
        expectNear (r.total.difference, 0.0, 1.0e-6, "nessuna differenza" + at);
        expectNear (r.liveCorrelation, 1.0, 1.0e-6, "istantanea" + at);

        r = measure (rate, tone, sine (440.0, 0.5, pi), 512, 2.0);
        expectNear (r.total.correlation, -1.0, 1.0e-6, "opposti" + at);
        expect (r.total.monoChange < -60.0, "in mono sparisce" + at);

        // Per una sinusoide la correlazione è il coseno dello sfasamento.
        r = measure (rate, tone, sine (440.0, 0.25, pi / 3.0), 512, 2.0);
        expectNear (r.total.correlation, 0.5, 0.001, "60 gradi" + at);
        expectNear (r.total.difference, -6.02, 0.01, "R a metà" + at);

        r = measure (rate, noise (1), noise (99991));
        expectNear (r.total.correlation, 0.0, 0.02, "rumori indipendenti" + at);
        expectNear (r.total.monoChange, -3.01, 0.1, "perdita dei rumori" + at);

        // Ogni banda misura il proprio tono, con sfasamento diverso.
        const double tones[] { 28.0, 49.0, 85.0, 173.0, 2000.0 };
        const double phases[] { 0.0, pi, pi / 2.0, pi / 3.0, 0.0 };
        const auto mix = [&] (bool shifted) -> Source
        {
            return [&, shifted] (double t)
            {
                double sum = 0;
                for (int i = 0; i < 5; ++i)
                    sum += 0.15 * std::sin (2.0 * pi * tones[i] * t + (shifted ? phases[i] : 0.0));
                return sum;
            };
        };
        r = measure (rate, mix (false), mix (true));

        for (int i = 0; i < 5; ++i)
            expectNear (r.bands[(std::size_t) i].correlation, std::cos (phases[i]), 0.12,
                        "banda " + std::to_string (i) + at);

        // Un tono acuto forte non deve ripiegarsi nelle bande basse.
        const auto high = sine (2417.0, 0.9);
        r = measure (rate, high, high, 512, 3.0);
        for (std::size_t i = 0; i < 4; ++i)
            expect (! r.bands[i].isValid, "banda vuota " + std::to_string (i) + at);
    }

    const auto reference = measure (48000.0, noise (1), noise (2));
    for (int block : { 1, 32, 4096 })
    {
        const auto r = measure (48000.0, noise (1), noise (2), block);
        expectNear (r.total.correlation, reference.total.correlation, 1.0e-9, "blocchi");
        expectNear (r.bands[2].correlation, reference.bands[2].correlation, 1.0e-9, "blocchi, banda");
    }

    // Un solo canale: nessuna correlazione da mostrare. Poi reset e NaN.
    const auto silence = [] (double) { return 0.0; };
    const auto oneSide = measure (48000.0, sine (100.0, 0.5), silence, 512, 2.0);
    expect (oneSide.total.isValid && ! oneSide.total.hasCorrelation, "un canale muto");
    expectNear (oneSide.total.monoChange, -3.01, 0.01, "un canale muto in mono");
    expect (! measure (48000.0, silence, silence, 512, 1.0).total.isValid, "silenzio");

    StereoMeter meter;
    std::vector<float> bad (4800, 0.3f);
    bad[7] = std::nanf ("");
    bad[9] = HUGE_VALF;
    meter.process (bad.data(), bad.data(), 4800);
    expect (meter.results().total.isValid && std::isfinite (meter.results().total.correlation), "valori non numerici");
    meter.requestReset();
    expect (! meter.results().total.isValid, "reset ad audio fermo");

    std::cout << (failures == 0 ? "Stereo: tutti i test superati" : "Stereo: test falliti") << "\n";
    return failures == 0 ? 0 : 1;
}
