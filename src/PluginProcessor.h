#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "ClipDetector.h"
#include "FileAnalyser.h"
#include "LoudnessMeter.h"
#include "Reference.h"
#include "ScopeFeed.h"
#include "SpectrumRunner.h"
#include "StereoMeter.h"

#include <array>
#include <atomic>

class ClipMeterProcessor final : public juce::AudioProcessor,
                                 private juce::AsyncUpdater
{
public:
    ClipMeterProcessor();
    ~ClipMeterProcessor() override;

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                             { return true; }

    const juce::String getName() const override                 { return JucePlugin_Name; }
    bool acceptsMidi() const override                           { return false; }
    bool producesMidi() const override                          { return false; }
    double getTailLengthSeconds() const override                { return 0.0; }

    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const juce::String&) override  {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Per l'interfaccia: si possono chiamare in qualsiasi momento.
    clipmeter::ClipResults getResults (int channel) const;
    clipmeter::LoudnessResults getLoudness() const    { return loudness.results(); }
    clipmeter::StereoResults getStereo() const        { return stereo.results(); }
    Measurement getMeasurement();
    bool isManual() const;
    void resetMeasurement();

    /** Imposta il ceiling MANUAL al livello proposto. False se non c'è una proposta. */
    bool applySuggestedCeiling();

    // Riferimenti: vivono in parameters.state, quindi si salvano nel progetto.
    // Solo dal message thread.
    std::vector<Reference> getReferences() const;
    int getReferencesVersion() const                  { return referencesVersion.load(); }   // cresce a ogni modifica
    juce::String getSelectedReference() const;
    void selectReference (const juce::String& id);
    void renameReference (const juce::String& id, const juce::String& name);
    void removeReference (const juce::String& id);
    bool captureReference();                          // false se non c'è abbastanza segnale
    void addReferenceFiles (const juce::Array<juce::File>&);
    bool getAnalysisProgress (juce::String& name, float& progress) const    { return fileAnalyser.getProgress (name, progress); }
    juce::String takeReferenceError()                 { return std::exchange (referenceError, {}); }

    /** Aggiunge i riferimenti pronti. Succede da solo; i test lo chiamano a mano. */
    void collectFinishedReferences();

    static constexpr int maxChannels = 2;
    static constexpr const char* modeId = "mode";
    static constexpr const char* ceilingId = "manualCeiling";
    static constexpr const char* warningLevelId = "warningCorrelation";
    static constexpr const char* warningBandId = "warningBelow";

    juce::AudioProcessorValueTreeState parameters;
    ScopeFeed scope;   // onda e zoom, attivo solo a finestra aperta

private:
    std::array<clipmeter::ClipDetector, maxChannels> detectors;
    clipmeter::LoudnessMeter loudness;
    clipmeter::StereoMeter stereo;
    void handleAsyncUpdate() override                 { collectFinishedReferences(); }
    juce::ValueTree referencesTree() const;
    void addReference (const Reference&);

    SpectrumRunner spectrum;
    std::atomic<int> referencesVersion { 0 };
    juce::String referenceError;
    FileAnalyser fileAnalyser { [this] { triggerAsyncUpdate(); } };

    std::atomic<bool> streamInterrupted { false };
    double preparedSampleRate = 0.0;
    int preparedChannels = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClipMeterProcessor)
};
