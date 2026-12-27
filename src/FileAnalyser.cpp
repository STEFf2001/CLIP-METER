#include "FileAnalyser.h"

namespace
{
const char* const losslessExtensions = "wav;bwf;aif;aiff;aifc;flac";
const char* const lossyExtensions = "mp3;m4a;aac;ogg";
constexpr int chunkSize = 65536;

juce::String withoutDots (const juce::File& file)
{
    return file.getFileExtension().substring (1).toLowerCase();
}
}

FileAnalyser::FileAnalyser (std::function<void()> onFinished)
    : Thread ("Clip Meter: file"), finishedCallback (std::move (onFinished))
{
}

FileAnalyser::~FileAnalyser()
{
    stop();
}

void FileAnalyser::stop()
{
    // Il thread controlla la richiesta di uscita a ogni blocco letto.
    stopThread (10000);
}

bool FileAnalyser::canRead (const juce::File& file)
{
    return file.hasFileExtension (losslessExtensions) || file.hasFileExtension (lossyExtensions)
        || file.hasFileExtension (Reference::fileExtension);
}

juce::String FileAnalyser::wildcard()
{
    juce::StringArray patterns;
    patterns.addTokens (juce::String (losslessExtensions) + ";" + lossyExtensions, ";", {});

    for (auto& pattern : patterns)
        pattern = "*." + pattern;

    patterns.add ("*" + juce::String (Reference::fileExtension));
    return patterns.joinIntoString (";");
}

void FileAnalyser::add (const juce::Array<juce::File>& files)
{
    {
        const juce::ScopedLock sl (lock);
        queue.addArray (files);
    }

    if (! isThreadRunning())
        startThread (Priority::low);
    else
        notify();
}

FileAnalyser::Finished FileAnalyser::takeFinished()
{
    const juce::ScopedLock sl (lock);
    return std::exchange (finished, {});
}

bool FileAnalyser::getProgress (juce::String& name, float& progress) const
{
    const juce::ScopedLock sl (lock);

    if (currentName.isEmpty() && queue.isEmpty())
        return false;

    name = currentName;
    progress = currentProgress.load();
    return true;
}

void FileAnalyser::run()
{
    // Il thread resta vivo tra un file e l'altro: dorme finché non serve.
    while (! threadShouldExit())
    {
        juce::File file;

        {
            const juce::ScopedLock sl (lock);

            if (! queue.isEmpty())
            {
                file = queue.removeAndReturn (0);
                currentName = file.getFileName();
                currentProgress = 0.0f;
            }
        }

        if (file == juce::File())
        {
            wait (-1);
            continue;
        }

        Reference reference;
        juce::String error;
        const bool ok = file.hasFileExtension (Reference::fileExtension)
                          ? Reference::loadFrom (file, reference)
                          : analyse (file, reference, error);

        if (threadShouldExit())
            return;

        {
            const juce::ScopedLock sl (lock);
            currentName.clear();

            if (ok)
                finished.references.push_back (std::move (reference));
            else
                finished.errors.add (file.getFileName() + ": "
                                     + (error.isNotEmpty() ? error : juce::String ("riferimento non valido")));
        }

        finishedCallback();
    }
}

bool FileAnalyser::analyse (const juce::File& file, Reference& result, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();   // su macOS include Core Audio, che legge MP3 e M4A
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0 || reader->sampleRate < 8000.0)
    {
        error = "formato non leggibile";
        return false;
    }

    const auto channels = (int) juce::jmin (2u, reader->numChannels);
    std::array<clipmeter::ClipDetector, 2> detectors;
    clipmeter::LoudnessMeter loudness;
    clipmeter::StereoMeter stereo;
    clipmeter::SpectrumAnalyser spectrum;

    for (auto& detector : detectors)
        detector.prepare (reader->sampleRate);

    loudness.prepare (reader->sampleRate, channels);
    stereo.prepare (reader->sampleRate);
    spectrum.prepare (reader->sampleRate);

    juce::AudioBuffer<float> buffer (channels, chunkSize);

    for (juce::int64 position = 0; position < reader->lengthInSamples; position += chunkSize)
    {
        if (threadShouldExit())
            return false;

        const auto length = (int) juce::jmin<juce::int64> (chunkSize, reader->lengthInSamples - position);

        if (! reader->read (&buffer, 0, length, position, true, true))
        {
            error = "errore di lettura";
            return false;
        }

        const auto* left = buffer.getReadPointer (0);
        const auto* right = channels == 2 ? buffer.getReadPointer (1) : nullptr;

        for (int ch = 0; ch < channels; ++ch)
            detectors[(size_t) ch].process (buffer.getReadPointer (ch), length);

        loudness.process (buffer.getArrayOfReadPointers(), length);
        spectrum.process (left, right, length);

        if (right != nullptr)
            stereo.process (left, right, length);

        currentProgress = (float) ((double) (position + length) / (double) reader->lengthInSamples);
    }

    std::array<clipmeter::ClipResults, 2> clips;

    for (size_t ch = 0; ch < clips.size(); ++ch)
        clips[ch] = detectors[ch].results (clipmeter::CeilingMode::automatic, 0.0);

    result.id = juce::Uuid().toString();
    result.name = file.getFileNameWithoutExtension();
    result.lossyFormat = file.hasFileExtension (lossyExtensions) ? withoutDots (file).toUpperCase() : juce::String();
    result.measurement = Measurement::from (clips.data(), channels, loudness.results(), stereo.results(), spectrum.profile());
    result.measurement.sampleRate = reader->sampleRate;

    if (! result.measurement.spectrum.isValid)
    {
        error = juce::String::fromUTF8 ("il file è vuoto o troppo corto");
        return false;
    }

    return true;
}
