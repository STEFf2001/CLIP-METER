#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include "SpectrumAnalyser.h"

/** Porta l'audio a SpectrumAnalyser fuori dal thread audio, che si limita a
    copiare i campioni in un fifo. Tutte le istanze condividono un solo thread. */
class SpectrumRunner final : private juce::TimeSliceClient
{
public:
    SpectrumRunner();
    ~SpectrumRunner() override;

    void prepare (double sampleRate);

    /** Dal thread audio. Nei render più veloci del tempo reale nessuno
        aspetta l'audio: si calcola subito, così non si perde nulla. */
    void push (const float* left, const float* right, int numSamples, bool isRealtime) noexcept;

    // Da qualsiasi altro thread.
    void reset();
    clipmeter::SpectrumProfile getProfile();

private:
    struct SharedThread final : juce::TimeSliceThread
    {
        SharedThread() : TimeSliceThread ("Clip Meter: spettro")    { startThread (Priority::low); }
    };

    int useTimeSlice() override;
    void drain();

    static constexpr int capacity = 1 << 17;    // 0,7 s a 192 kHz
    juce::AbstractFifo fifo { capacity };
    std::vector<float> left, right;

    juce::CriticalSection lock;    // chi legge il fifo e usa l'analizzatore; mai il thread audio in tempo reale
    clipmeter::SpectrumAnalyser analyser;
    juce::SharedResourcePointer<SharedThread> thread;
};
