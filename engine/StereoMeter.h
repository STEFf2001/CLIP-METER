#pragma once

#include "ResetRequest.h"

#include <array>
#include <atomic>

namespace clipmeter
{

struct StereoResults
{
    static constexpr int numBands = 5;
    static constexpr std::array<double, numBands + 1> bandEdges { 20.0, 40.0, 60.0, 120.0, 250.0, 0.0 };   // 0 = nessun limite

    struct Measure
    {
        bool isValid = false;        // false se manca segnale
        bool hasCorrelation = false; // false anche se un canale è muto
        double correlation = 0.0;    // da -1 a +1
        double difference = 0.0;     // livello di R meno livello di L, in dB (limitato a ±99)
        double monoChange = 0.0;     // livello di (L+R)/2 rispetto allo stereo, in dB: 0 = nessuna perdita
        double level = 0.0;          // energia media dei due canali, lineare
    };

    Measure total;
    std::array<Measure, numBands> bands;
    double liveCorrelation = 0.0;    // ultimi istanti
    bool hasLive = false;
};

/** Correlazione e compatibilità mono, totali e per banda, dall'ultimo reset.
    Stesse regole di LoudnessMeter su thread e memoria. */
class StereoMeter
{
public:
    StereoMeter();

    /** Azzera tutto. Da chiamare quando l'audio non è in esecuzione. */
    void prepare (double sampleRate);

    void process (const float* left, const float* right, int numSamples) noexcept;
    void discontinuity() noexcept;
    void requestReset() noexcept    { resetRequest.request(); }

    StereoResults results() const noexcept;

private:
    static constexpr int numBands = StereoResults::numBands;

    struct Section { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

    // Una sezione del 2° ordine applicata ai due canali.
    struct State
    {
        double l1 = 0, l2 = 0, r1 = 0, r2 = 0;
        void process (const Section&, double& l, double& r) noexcept;
        void removeDenormals() noexcept;
    };

    struct Energy
    {
        double left = 0, right = 0, cross = 0;
        void add (double l, double r) noexcept    { left += l * l; right += r * r; cross += l * r; }
    };

    struct PublishedEnergy
    {
        std::atomic<double> left { 0 }, right { 0 }, cross { 0 };
        void store (const Energy&, double scale) noexcept;
        Energy load() const noexcept;
    };

    static Section makeFilter (double sampleRate, double frequency, double q, bool highPass) noexcept;
    static StereoResults::Measure measure (const Energy&, double minLevel) noexcept;
    void clearAll() noexcept;

    // Le bande fino a 250 Hz si calcolano a circa 2,4 kHz: un passa-basso, poi
    // un campione ogni "decimation". Costa una frazione del calcolo diretto.
    // Bande così strette e vicine richiedono pendenze ripide (48 dB/ottava).
    static constexpr int lowBands = numBands - 1;
    static constexpr int sectionsPerBand = 8;    // 4 passa-alto + 4 passa-basso
    int decimation = 20, decimationCount = 0;
    std::array<Section, 3> antiAlias;
    std::array<State, 3> antiAliasState;
    std::array<std::array<Section, sectionsPerBand>, lowBands> bandFilters;
    std::array<std::array<State, sectionsPerBand>, lowBands> bandStates;
    std::array<Section, 2> topFilters;
    std::array<State, 2> topStates;

    Energy total, step, live;
    std::array<Energy, numBands> bands;
    double samples = 0, lowSamples = 0, liveDecay = 0;

    PublishedEnergy publishedTotal, publishedLive;
    std::array<PublishedEnergy, numBands> publishedBands;
    ResetRequest resetRequest;
};

}
