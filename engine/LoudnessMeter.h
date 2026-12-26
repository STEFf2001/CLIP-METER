#pragma once

#include "ResetRequest.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace clipmeter
{

/** Livelli in dB; "none" finché non c'è abbastanza segnale. */
struct LoudnessResults
{
    static constexpr int maxChannels = 2;
    static constexpr double none = -1000.0;
    static bool isValid (double db) noexcept    { return db > none / 2; }

    double momentary = none, shortTerm = none, integrated = none;   // LUFS
    double loudnessRange = none;                                    // LU
    double truePeak = none;                                         // dBTP, il più alto tra i canali
    double peakToLoudness = none;                                   // true peak - integrated

    struct Channel
    {
        double truePeak = none, samplePeak = none, rms = none;
        double crest = none;       // sample peak - RMS
        double dcOffset = 0.0;     // lineare, 1 = fondo scala
        bool hasSignal = false;
    };

    std::array<Channel, maxChannels> channels;
};

/** Loudness ITU-R BS.1770 / EBU R128, true peak, RMS e offset continuo.

    Stesse regole di ClipDetector: process() e discontinuity() dal thread
    audio, senza allocazioni né attese; results() e requestReset() da chiunque.
*/
class LoudnessMeter
{
public:
    static constexpr int maxChannels = LoudnessResults::maxChannels;

    LoudnessMeter();

    /** Azzera tutto. Da chiamare quando l'audio non è in esecuzione. */
    void prepare (double sampleRate, int numChannels);

    void process (const float* const* channels, int numSamples) noexcept;
    void discontinuity() noexcept;
    void requestReset() noexcept    { resetRequest.request(); }

    LoudnessResults results() const noexcept;

private:
    using Counter = std::atomic<std::uint64_t>;

    // Distribuzione delle loudness per i gate e per LRA: memoria fissa per
    // qualsiasi durata, con passo di 0,01 LU.
    static constexpr double minLoudness = -70.0;       // anche gate assoluto
    static constexpr int binsPerLu = 100;
    static constexpr int numBins = 90 * binsPerLu;     // da -70 a +20 LUFS
    using Histogram = std::array<Counter, numBins>;

    static constexpr int shortTermSteps = 30, momentarySteps = 4;   // da 100 ms
    static constexpr int maxChunk = 256;

    // Sovracampionamento per il true peak, come BS.1770: 4x fino a 48 kHz e in
    // proporzione meno sopra (2x a 96, nessuno a 192), cioè sempre circa 192 kHz.
    // La fase 0 sono i campioni stessi, le altre usano un sinc finestrato.
    static constexpr int tapsPerPhase = 32, numPhases = 3;

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };

    struct BiquadState
    {
        double z1 = 0, z2 = 0;
        double process (const Biquad& c, double x) noexcept
        {
            const auto y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            return y;
        }
    };

    struct Channel
    {
        BiquadState shelf, highPass;
        std::array<float, tapsPerPhase - 1 + maxChunk> recent {};   // campioni precedenti + tratto corrente

        // Come per il clip%: si parte dal primo campione sopra 0,01 e il
        // silenzio conta solo se il segnale riprende.
        bool started = false;
        double pendingSum = 0, pendingSquares = 0;
        std::uint64_t pendingSamples = 0;
        double sum = 0, squares = 0;
        std::uint64_t samples = 0;
        float samplePeak = 0, truePeak = 0;

        // Copie per l'interfaccia.
        std::atomic<double> publishedMean { 0 }, publishedMeanSquare { 0 };
        std::atomic<float> publishedSamplePeak { 0 }, publishedTruePeak { 0 };
    };

    void calculateFilters() noexcept;
    void clearAll() noexcept;
    void processChunk (const float* const* channels, int offset, int numSamples) noexcept;
    void measureLevels (Channel&, const float* samples, int numSamples) noexcept;
    void measureTruePeak (Channel&, int numSamples) noexcept;
    void finishStep() noexcept;
    double meanOfLastSteps (int count) const noexcept;
    static void addTo (Histogram&, double loudness) noexcept;

    double sampleRate = 48000.0;
    int numChannels = 2;
    int firstPhase = 0, phaseStep = 1;   // quali fasi servono a questo sample rate
    Biquad shelf, highPass;
    std::array<std::array<float, tapsPerPhase>, numPhases> interpolation {};
    std::array<Channel, maxChannels> channels;

    int stepLength = 4800, stepFill = 0;
    double stepEnergy = 0;
    std::array<double, shortTermSteps> steps {};
    int nextStep = 0, stepsAvailable = 0;

    std::unique_ptr<Histogram> momentaryHistogram, shortTermHistogram;
    std::atomic<double> momentary { LoudnessResults::none }, shortTerm { LoudnessResults::none };
    ResetRequest resetRequest;
};

}
