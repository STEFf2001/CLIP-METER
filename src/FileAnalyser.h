#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "Reference.h"

/** Analizza file audio in un thread a bassa priorità, con gli stessi motori del
    plugin. Riconosce anche i riferimenti esportati. */
class FileAnalyser final : private juce::Thread
{
public:
    /** onFinished viene chiamata dal thread di analisi. */
    explicit FileAnalyser (std::function<void()> onFinished);
    ~FileAnalyser() override;

    /** Interrompe tutto: dopo, onFinished non viene più chiamata. */
    void stop();

    static bool canRead (const juce::File&);
    static juce::String wildcard();

    void add (const juce::Array<juce::File>&);

    struct Finished
    {
        std::vector<Reference> references;
        juce::StringArray errors;
    };

    Finished takeFinished();

    /** Nome del file in corso e avanzamento da 0 a 1; false se è tutto fermo. */
    bool getProgress (juce::String& name, float& progress) const;

private:
    void run() override;
    bool analyse (const juce::File&, Reference&, juce::String& error);

    std::function<void()> finishedCallback;
    mutable juce::CriticalSection lock;    // protegge i campi seguenti
    juce::Array<juce::File> queue;
    juce::String currentName;
    Finished finished;
    std::atomic<float> currentProgress { 0.0f };
};
