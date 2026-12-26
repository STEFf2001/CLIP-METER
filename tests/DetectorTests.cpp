// Test del motore di rilevamento su segnali sintetici. Non dipende da JUCE.

#include "ClipDetector.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace clipmeter;

namespace
{
int failures = 0, checks = 0;

void check (bool ok, const std::string& what)
{
    ++checks;

    if (! ok)
    {
        ++failures;
        std::cout << "ERRORE: " << what << "\n";
    }
}

constexpr double pi = 3.14159265358979323846;
const double sampleRates[] { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 };
const double frequencies[] { 20.0, 30.0, 50.0, 100.0, 200.0, 1000.0, 3000.0 };

double toDb (double gain) { return 20.0 * std::log10 (gain); }

// Generatore riproducibile: std::uniform_real_distribution varia tra librerie.
struct Noise
{
    std::uint32_t state = 12345;
    double next()
    {
        state = state * 1664525u + 1013904223u;
        return (double) state / 2147483648.0 - 1.0;
    }
};

struct Signal
{
    double sampleRate = 48000.0, frequency = 1000.0, amplitude = 0.9;
    double top = 10.0, bottom = -10.0;     // limiti del clipping
    double noiseBefore = 0.0, noiseAfter = 0.0;
    double seconds = 2.0;

    std::vector<float> render() const
    {
        std::vector<float> out ((std::size_t) (seconds * sampleRate));
        Noise noise;

        for (std::size_t i = 0; i < out.size(); ++i)
        {
            auto x = amplitude * std::sin (2.0 * pi * frequency * (double) i / sampleRate);
            x += noiseBefore * noise.next();
            x = std::clamp (x, bottom, top);
            out[i] = (float) (x + noiseAfter * noise.next());
        }

        return out;
    }

    std::string name() const
    {
        std::ostringstream s;
        s << frequency << " Hz a " << sampleRate << ", ampiezza " << amplitude
          << ", clip " << bottom << "/" << top << ", rumore " << noiseBefore << "/" << noiseAfter;
        return s.str();
    }
};

void feed (ClipDetector& d, const std::vector<float>& audio, int blockSize)
{
    for (std::size_t i = 0; i < audio.size(); i += (std::size_t) blockSize)
        d.process (audio.data() + i, (int) std::min (audio.size() - i, (std::size_t) blockSize));
}

ClipResults analyse (const Signal& s, int blockSize = 512)
{
    ClipDetector d;
    d.prepare (s.sampleRate);
    feed (d, s.render(), blockSize);
    return d.results (CeilingMode::automatic, 0.0);
}

void expectClean (const Signal& s)
{
    const auto r = analyse (s);
    check (r.hasSignal && ! r.clippingDetected && ! r.hasCeiling, "falso positivo: " + s.name());
}

void expectClipped (const Signal& s, double expectedCeilingDb)
{
    const auto r = analyse (s);
    check (r.clippingDetected, "clipping non rilevato: " + s.name());
    check (std::abs (r.ceilingDb - expectedCeilingDb) <= 0.05,
           "ceiling " + std::to_string (r.ceilingDb) + ": " + s.name());
}

bool same (const ClipResults& a, const ClipResults& b)
{
    return a.clippingDetected == b.clippingDetected && a.ceilingDb == b.ceilingDb
        && a.clipPercent == b.clipPercent && a.plateausPerSecond == b.plateausPerSecond
        && a.longestPlateauSamples == b.longestPlateauSamples && a.samplePeak == b.samplePeak
        && a.analysedSeconds == b.analysedSeconds;
}

void testSines()
{
    for (double sampleRate : sampleRates)
        for (double frequency : frequencies)
        {
            Signal s;
            s.sampleRate = sampleRate;
            s.frequency = frequency;
            expectClean (s);

            s.top = 0.6;
            s.bottom = -0.6;
            expectClipped (s, -4.44);

            const auto reference = analyse (s, 512);
            check (same (reference, analyse (s, 32)) && same (reference, analyse (s, 4096)),
                   "il risultato dipende dal blocco: " + s.name());
        }
}

void testCleanSweep()
{
    // A 44,1 e 48 kHz questa zona è critica: la cima tonda è larga
    // pochi campioni, quasi quanto il plateau minimo.
    for (double sampleRate : sampleRates)
        for (double frequency = 90.0; frequency < 180.0; frequency += 3.1)
        {
            Signal s;
            s.sampleRate = sampleRate;
            s.frequency = frequency;
            expectClean (s);
        }
}

void testVariants()
{
    for (double sampleRate : sampleRates)
    {
        for (double frequency : { 50.0, 1000.0 })
        {
            Signal s;
            s.sampleRate = sampleRate;
            s.frequency = frequency;

            // Il risultato non deve dipendere dal livello, neanche sopra 0 dBFS.
            for (double amplitude : { 0.15, 0.5, 1.0, 1.9 })
            {
                s.amplitude = amplitude;
                s.top = 10.0;
                s.bottom = -10.0;
                expectClean (s);
                s.top = amplitude * 0.7;
                s.bottom = -s.top;
                expectClipped (s, toDb (s.top));
            }

            // Clipping asimmetrico: solo in alto, poi con due limiti diversi.
            // Con due limiti vince quello più basso, che dura di più.
            s.amplitude = 0.9;
            s.top = 0.6;
            s.bottom = -10.0;
            expectClipped (s, toDb (0.6));
            s.bottom = -0.5;
            expectClipped (s, toDb (0.5));

            // Rumore nel brano, prima del clipping.
            s.noiseBefore = 0.01;
            s.top = 10.0;
            s.bottom = -10.0;
            expectClean (s);
            s.top = 0.6;
            s.bottom = -0.6;
            expectClipped (s, toDb (0.6));

            // Rumore dopo il clipping, dell'ordine di un'uscita a 24 bit.
            s.noiseBefore = 0.0;
            s.noiseAfter = 1.0e-6;
            expectClipped (s, toDb (0.6));
        }

        Signal onlyNoise;
        onlyNoise.sampleRate = sampleRate;
        onlyNoise.amplitude = 0.0;
        onlyNoise.noiseBefore = 0.9;
        expectClean (onlyNoise);
    }
}

void testClipPercent()
{
    // Per una sinusoide la quota sopra la soglia si calcola esattamente.
    Signal s;
    s.frequency = 97.0;
    s.top = 0.6;
    s.bottom = -0.6;
    s.seconds = 10.0;
    const auto r = analyse (s);
    const auto threshold = std::pow (10.0, r.ceilingDb / 20.0) * 0.985;
    const auto expected = 100.0 * (1.0 - 2.0 / pi * std::asin (threshold / 0.9));
    check (std::abs (r.clipPercent - expected) < 0.05, "clip% " + std::to_string (r.clipPercent)
                                                         + ", atteso " + std::to_string (expected));
    check (std::abs (r.plateausPerSecond - 194.0) < 1.0, "plateau al secondo");

    // Tratto piatto: (180° - 2 asin(0,6/0,9)) del periodo.
    const auto flatSamples = (pi - 2.0 * std::asin (0.6 / 0.9)) / (2.0 * pi) * 48000.0 / 97.0;
    check (std::abs ((double) r.longestPlateauSamples - flatSamples) <= 2.0, "plateau più lungo");
    check (std::abs (r.longestPlateauMs - (double) r.longestPlateauSamples / 48.0) < 1.0e-9, "durata in ms");
}

void testSilence()
{
    Signal s;
    s.top = 0.6;
    s.bottom = -0.6;
    s.seconds = 1.0;
    const auto audio = s.render();
    const std::vector<float> silence (48000, 0.0f);

    ClipDetector d;
    d.prepare (48000.0);
    check (! d.results (CeilingMode::automatic, 0.0).hasSignal, "vuoto all'inizio");

    feed (d, silence, 512);
    check (! d.results (CeilingMode::automatic, 0.0).hasSignal, "il silenzio iniziale non conta");

    feed (d, audio, 512);
    const auto once = d.results (CeilingMode::automatic, 0.0);
    check (std::abs (once.analysedSeconds - 1.0) < 0.001, "durata del segnale");

    feed (d, silence, 512);
    check (same (once, d.results (CeilingMode::automatic, 0.0)), "il silenzio finale non conta");

    feed (d, audio, 512);
    check (std::abs (d.results (CeilingMode::automatic, 0.0).analysedSeconds - 3.0) < 0.001,
           "il silenzio conta se il segnale riprende");

    // Reset: vale subito per chi legge, anche se l'audio è fermo.
    d.requestReset();
    double suggested = 0.0;
    check (! d.results (CeilingMode::automatic, 0.0).hasSignal && ! ClipDetector::suggestCeiling (&d, 1, suggested), "reset ad audio fermo");
    feed (d, audio, 512);
    check (same (once, d.results (CeilingMode::automatic, 0.0)), "reset completo");
}

void testMinimumRate()
{
    // Un solo plateau in 4 secondi è sotto la soglia di 1 al secondo.
    Signal s;
    s.seconds = 4.0;
    auto audio = s.render();
    std::fill (audio.begin() + 96000, audio.begin() + 96010, 0.95f);
    ClipDetector d;
    d.prepare (48000.0);
    feed (d, audio, 512);
    check (! d.results (CeilingMode::automatic, 0.0).clippingDetected, "plateau isolato");
}

void testCeilingChange()
{
    // Il ceiling cambia durante l'ascolto: il clip% va ricalcolato su tutto.
    Signal first, second;
    first.top = 0.5;    first.bottom = -0.5;    first.seconds = 1.0;
    second.top = 0.7;   second.bottom = -0.7;   second.seconds = 4.0;

    ClipDetector d;
    d.prepare (48000.0);
    feed (d, first.render(), 512);
    check (std::abs (d.results (CeilingMode::automatic, 0.0).ceilingDb - toDb (0.5)) <= 0.05, "primo ceiling");
    feed (d, second.render(), 512);
    const auto r = d.results (CeilingMode::automatic, 0.0);
    check (std::abs (r.ceilingDb - toDb (0.7)) <= 0.05, "secondo ceiling");
    check (std::abs (r.plateausPerSecond - 1600.0) < 5.0, "contano solo i plateau vicini al ceiling");
    check (std::abs (r.clipPercent - 0.8 * analyse (second).clipPercent) < 0.05, "clip% ricalcolato");
}

void testManualAndSuggest()
{
    // Cime piatte ma senza spigolo: AUTO tace, Suggerisci trova il livello.
    Signal sub;
    sub.frequency = 30.0;
    ClipDetector d;
    d.prepare (48000.0);
    feed (d, sub.render(), 512);
    double suggested = 0.0;
    check (! d.results (CeilingMode::automatic, 0.0).clippingDetected, "AUTO su sub pulito");
    check (ClipDetector::suggestCeiling (&d, 1, suggested) && std::abs (suggested - toDb (0.9)) <= 0.05, "Suggerisci");

    const auto manual = d.results (CeilingMode::manual, suggested);
    const auto threshold = std::pow (10.0, suggested / 20.0) * 0.985;
    const auto expected = 100.0 * (1.0 - 2.0 / pi * std::asin (threshold / 0.9));
    check (manual.hasCeiling && manual.ceilingDb == suggested, "ceiling MANUAL");
    check (std::abs (manual.clipPercent - expected) < 0.1, "clip% MANUAL");
    check (std::abs (manual.plateausPerSecond - 60.0) < 1.0, "plateau in MANUAL");
}

void testExtremeInput()
{
    // Continua lunghissima, NaN e infiniti: nessun crash e nessun valore assurdo.
    std::vector<float> audio (200000, 0.5f);
    audio[1000] = std::nanf ("");
    audio[2000] = HUGE_VALF;
    ClipDetector d;
    d.prepare (48000.0);
    feed (d, audio, 512);
    d.discontinuity();
    feed (d, audio, 512);
    const auto r = d.results (CeilingMode::automatic, 0.0);
    check (std::isfinite (r.samplePeak) && std::isfinite (r.clipPercent) && r.clipPercent <= 100.0, "valori estremi");
}
}

int main()
{
    testSines();
    testCleanSweep();
    testVariants();
    testClipPercent();
    testSilence();
    testMinimumRate();
    testCeilingChange();
    testManualAndSuggest();
    testExtremeInput();

    std::cout << checks << " controlli, " << failures << " errori\n";
    return failures == 0 ? 0 : 1;
}
