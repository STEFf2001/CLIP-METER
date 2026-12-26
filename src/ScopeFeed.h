#pragma once

#include <juce_core/juce_core.h>

#include "ClipDetector.h"

#include <array>
#include <atomic>
#include <limits>
#include <vector>

/** Porta i dati grafici dal thread audio all'interfaccia senza lock né allocazioni. */
class ScopeFeed
{
public:
    static constexpr int maxChannels = 2;
    static constexpr int maxChunk = 64;
    static constexpr int columnsPerSecond = 100;

    /** Minimo e massimo di 1/100 di secondo, per canale. */
    struct Column
    {
        std::array<float, maxChannels> low {}, high {};
    };

    /** Una coppia di campioni per il goniometro. */
    struct Point { float left = 0, right = 0; };

    /** Un plateau con i campioni intorno, per lo zoom. */
    struct Plateau
    {
        static constexpr int maxSamples = 512;

        int channel = 0, numSamples = 0;
        int first = 0, last = 0;       // estremi del plateau dentro samples
        std::uint64_t length = 0;      // lunghezza vera, anche se non sta tutto in samples
        double levelDb = 0.0, sampleRate = 48000.0;
        std::array<float, maxSamples> samples {};
    };

    /** Quali plateau interessano allo zoom: li decide l'interfaccia. */
    struct Selection
    {
        bool enabled = false, needsEdge = true;
        std::array<float, maxChannels> ceilingDb { none, none };
        static constexpr float none = -1000.0f;
    };

    void prepare (double sampleRate, int numChannels);

    // Dal thread audio.
    bool beginBlock() noexcept;        // false se l'interfaccia è chiusa
    void discontinuity() noexcept;
    void addSamples (int channel, const float* samples, int numSamples) noexcept;
    void checkPlateau (int channel, const clipmeter::ClipDetector&) noexcept;
    void finishChunk (int numSamples) noexcept;
    void addStereo (const float* left, const float* right, int numSamples) noexcept;

    // Dall'interfaccia.
    void setActive (bool shouldBeActive);
    void setSelection (const Selection&) noexcept;
    void setGoniometerEnabled (bool shouldBeEnabled);
    int readPoints (Point* destination, int maxPoints);
    int readColumns (Column* destination, int maxColumns);
    bool readLatestPlateau (Plateau& destination);

private:
    static constexpr int ringSize = 1024;
    static constexpr int maxMargin = 96;

    struct Channel
    {
        std::array<float, ringSize> ring {};
        std::uint64_t written = 0, streamStart = 0;
        std::uint64_t lastSerial = 0;

        // Plateau scelto, in attesa dei campioni che lo seguono.
        bool capturing = false;
        std::uint64_t captureEnd = 0, captureLength = 0;
        double captureLevelDb = 0.0;
    };

    static int marginFor (std::uint64_t length) noexcept;
    void sendPlateau (int channel) noexcept;
    void clearColumn() noexcept;

    double sampleRate = 48000.0;
    int numChannels = 2;
    int columnLength = 480, columnFill = 0, silentColumns = 0, cooldown = 0;
    bool wasActive = false;
    Column current;
    std::array<Channel, maxChannels> channels;

    std::atomic<bool> active { false }, zoomEnabled { false }, goniometerEnabled { false }, zoomNeedsEdge { true };
    std::array<std::atomic<float>, maxChannels> zoomCeilingDb {};

    static constexpr int pointsPerSecond = 12000, pointCapacity = 4096;
    int pointCount = 0;
    juce::AbstractFifo pointFifo { pointCapacity };
    std::array<Point, pointCapacity> pointBuffer {};

    static constexpr int columnCapacity = 512, plateauCapacity = 4;
    juce::AbstractFifo columnFifo { columnCapacity }, plateauFifo { plateauCapacity };
    std::array<Column, columnCapacity> columnBuffer {};
    std::array<Plateau, plateauCapacity> plateauBuffer {};
};
