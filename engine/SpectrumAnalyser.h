#pragma once

#include <array>
#include <vector>

namespace clipmeter
{

/** Distribuzione dell'energia su una griglia logaritmica fissa, uguale per ogni
    sample rate: due profili si confrontano direttamente. */
struct SpectrumProfile
{
    static constexpr int pointsPerOctave = 48;
    static constexpr int numPoints = 540;              // da 10 Hz a circa 24,3 kHz
    static constexpr double minFrequency = 10.0;

    std::array<double, numPoints> energy {};
    bool isValid = false;

    /** Energia tra due frequenze, in unità arbitrarie. */
    double energyBetween (double lowHz, double highHz) const noexcept;

    /** Quota di ogni banda sul totale tra il primo e l'ultimo confine: la somma
        è 1, quindi non dipende dal volume. */
    std::vector<double> shares (const std::vector<double>& edgesHz) const;
};

/** Spettro medio con finestra di Hann, sovrapposta al 50%, dall'ultimo reset.

    Non è pensato per il thread audio: una FFT può durare più di un buffer.
    Va usato da un thread alla volta.
*/
class SpectrumAnalyser
{
public:
    /** La FFT cresce con il sample rate: risoluzione di circa 3 Hz ovunque. */
    void prepare (double sampleRate);
    void reset();

    /** newRight può essere nullptr per un segnale mono. */
    void process (const float* newLeft, const float* newRight, int numSamples);

    SpectrumProfile profile() const;

private:
    void addFrame();
    void transform();

    double sampleRate = 48000.0;
    int size = 0, fill = 0;
    std::vector<float> window, left, right;

    // Una sola FFT complessa per i due canali: L nella parte reale, R in quella
    // immaginaria. Parti separate e coefficienti contigui per ogni stadio
    // permettono al compilatore di elaborare più valori insieme.
    std::vector<float> real, imag, cosines, sines;
    std::vector<int> bitReversed;
    std::vector<double> power;    // L + R per bin, sommata su tutti i frame
    bool hasFrames = false;
};

}
