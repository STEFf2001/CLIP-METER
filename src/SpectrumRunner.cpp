#include "SpectrumRunner.h"

SpectrumRunner::SpectrumRunner() : left ((size_t) capacity), right ((size_t) capacity)
{
    analyser.prepare (48000.0);
    thread->addTimeSliceClient (this);
}

SpectrumRunner::~SpectrumRunner()
{
    thread->removeTimeSliceClient (this);
}

void SpectrumRunner::prepare (double sampleRate)
{
    const juce::ScopedLock sl (lock);
    fifo.read (fifo.getNumReady());
    analyser.prepare (sampleRate);
}

void SpectrumRunner::push (const float* newLeft, const float* newRight, int numSamples, bool isRealtime) noexcept
{
    int offset = 0;

    // Se il fifo è pieno i campioni in più si perdono: per una media lunga è
    // irrilevante, bloccare l'audio no.
    fifo.write (juce::jmin (numSamples, fifo.getFreeSpace())).forEach ([&] (int index)
    {
        left[(size_t) index] = newLeft[offset];
        right[(size_t) index] = newRight != nullptr ? newRight[offset] : 0.0f;
        ++offset;
    });

    if (! isRealtime)
        drain();
}

int SpectrumRunner::useTimeSlice()
{
    drain();
    return 50;   // millisecondi alla prossima chiamata
}

void SpectrumRunner::drain()
{
    const juce::ScopedLock sl (lock);
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    const auto ready = fifo.getNumReady();
    fifo.prepareToRead (ready, start1, size1, start2, size2);
    analyser.process (left.data() + start1, right.data() + start1, size1);
    analyser.process (left.data() + start2, right.data() + start2, size2);
    fifo.finishedRead (size1 + size2);
}

void SpectrumRunner::reset()
{
    const juce::ScopedLock sl (lock);
    fifo.read (fifo.getNumReady());
    analyser.reset();
}

clipmeter::SpectrumProfile SpectrumRunner::getProfile()
{
    drain();
    const juce::ScopedLock sl (lock);
    return analyser.profile();
}
