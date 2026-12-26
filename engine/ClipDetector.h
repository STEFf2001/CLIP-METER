#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace clipmeter
{

enum class CeilingMode { automatic, manual };

struct ClipResults
{
    bool   hasSignal = false;          // almeno un campione sopra la soglia di silenzio
    bool   clippingDetected = false;   // solo AUTO: almeno 1 plateau al secondo
    bool   hasCeiling = false;         // in AUTO è uguale a clippingDetected, in MANUAL è sempre vero
    double ceilingDb = 0.0;
    double clipPercent = 0.0;
    double plateausPerSecond = 0.0;
    double longestPlateauMs = 0.0;
    std::uint64_t longestPlateauSamples = 0;
    double samplePeak = 0.0;           // lineare
    double analysedSeconds = 0.0;
};

/** Un plateau appena trovato, in posizioni contate dall'ultima discontinuità. */
struct FoundPlateau
{
    std::uint64_t serial = 0;          // 0 = nessuno; cresce a ogni plateau
    std::uint64_t endPosition = 0;     // ultimo campione
    std::uint64_t length = 0;
    double levelDb = 0.0;
    bool hasEdge = false;
};

/** Rileva le cime piatte in un canale.

    process() e discontinuity() vanno chiamati dal thread audio: non allocano,
    non bloccano. results(), suggestCeiling() e requestReset() si possono
    chiamare da un altro thread in qualsiasi momento, anche ad audio fermo:
    i contatori sono atomici con un solo thread che scrive.
*/
class ClipDetector
{
public:
    static constexpr double minCeilingDb = -24.0;
    static constexpr double maxCeilingDb = 12.0;
    static constexpr double clipThresholdRatio = 0.985;   // clip% = campioni oltre ceiling * questo
    static constexpr double ceilingWindowDb = 0.15;       // plateau attribuiti al ceiling

    ClipDetector();

    /** Azzera tutto. Da chiamare quando l'audio non è in esecuzione. */
    void prepare (double sampleRate);

    void process (const float* samples, int numSamples) noexcept;

    /** Il flusso audio si interrompe: abbandona il plateau in corso, tiene le statistiche. */
    void discontinuity() noexcept;

    void requestReset() noexcept;

    /** Solo dal thread audio. */
    const FoundPlateau& latestPlateau() const noexcept    { return latest; }
    std::uint64_t samplesReceived() const noexcept        { return position; }

    ClipResults results (CeilingMode mode, double manualCeilingDb) const noexcept;

    /** Livello di plateau più frequente (pesato per durata) su tutti i canali,
        senza il controllo dello spigolo. Restituisce false se non ci sono plateau. */
    static bool suggestCeiling (const ClipDetector* channels, int numChannels, double& ceilingDb) noexcept;

private:
    using Counter = std::atomic<std::uint64_t>;

    static constexpr int plateauBinsPerDb = 20;                      // 0,05 dB
    static constexpr int numPlateauBins   = 36 * plateauBinsPerDb;   // da -24 a +12 dBFS
    static constexpr int levelBinsPerDb   = 200;                     // 0,005 dB
    static constexpr double minLevelDb    = -30.0;
    static constexpr int numLevelBins     = 42 * levelBinsPerDb;     // da -30 a +12 dBFS

    struct PlateauHistogram
    {
        std::array<Counter, numPlateauBins> count, samples, longest;

        void clear() noexcept;
        void add (int bin, std::uint64_t length) noexcept;
        int heaviestBin() const noexcept;   // -1 se vuoto
    };

    struct Statistics
    {
        std::array<Counter, numLevelBins> levels;
        PlateauHistogram withEdge, all;
        Counter analysedSamples { 0 };
        std::atomic<float> peak { 0.0f };

        void clear() noexcept;
    };

    struct FinishedPlateau
    {
        int bin = 0;
        std::uint64_t length = 0;
        float lastSample = 0.0f;
        float edgeThreshold = 0.0f;
        bool hasEdge = false;
        int samplesToWait = 0;     // 0 = nessun plateau in attesa
    };

    static double binCentreDb (int bin) noexcept;
    bool resetPending() const noexcept;
    void clearAll() noexcept;
    void processSample (float x) noexcept;
    void startPlateau() noexcept;
    void addToPlateau (float magnitude) noexcept;
    void endPlateau() noexcept;
    float medianOfPlateau() noexcept;

    std::atomic<double> sampleRate { 48000.0 };
    int k = 3;
    float flatTolerance = 2.0e-4f;

    // Ultimi campioni ricevuti, per leggere x[s-K].
    static constexpr int historySize = 128;
    static constexpr int maxK = 64;
    std::array<float, historySize> history {};
    std::uint64_t position = 0;      // campioni ricevuti dall'ultima discontinuità
    std::uint64_t pendingSilence = 0;
    bool started = false;

    // Plateau in corso. Quando il buffer è pieno si tiene un campione su due:
    // la mediana resta fedele e la memoria è fissa anche con un segnale continuo.
    static constexpr int plateauCapacity = 8192;
    std::array<float, plateauCapacity> plateau {};
    int plateauStored = 0;
    std::uint64_t plateauStride = 1, plateauLength = 0;
    float sampleBeforePlateau = 0.0f, firstPlateauSample = 0.0f;
    bool hasSampleBefore = false;

    FinishedPlateau finished;
    FoundPlateau latest;

    std::unique_ptr<Statistics> stats;
    std::atomic<std::uint32_t> resetsRequested { 0 }, resetsDone { 0 };
};

}
