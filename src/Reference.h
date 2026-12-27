#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include "ClipDetector.h"
#include "LoudnessMeter.h"
#include "SpectrumAnalyser.h"
#include "StereoMeter.h"

/** Le misure che si confrontano, uguali per il brano in ascolto e per i riferimenti. */
struct Measurement
{
    static constexpr double none = clipmeter::LoudnessResults::none;
    static bool isValid (double value)    { return clipmeter::LoudnessResults::isValid (value); }

    double lufs = none, truePeak = none, crest = none;
    double clipPercent = none;       // none = nessun clipping rilevato
    double correlation = none;       // none = mono o un canale muto
    double seconds = 0.0, sampleRate = 0.0;
    clipmeter::SpectrumProfile spectrum;

    bool operator== (const Measurement&) const;

    /** Per L e R si usa la media: serve un solo numero da confrontare. */
    static Measurement from (const clipmeter::ClipResults* clips, int numChannels,
                             const clipmeter::LoudnessResults&, const clipmeter::StereoResults&,
                             const clipmeter::SpectrumProfile&);
};

/** Un brano di riferimento, salvabile nel progetto o in un file. */
struct Reference
{
    juce::String id, name;
    juce::String lossyFormat;        // vuoto se il formato è senza perdita
    Measurement measurement;

    juce::ValueTree toValueTree() const;
    static bool fromValueTree (const juce::ValueTree&, Reference&);   // false se i dati non sono validi

    bool saveTo (const juce::File&) const;
    static bool loadFrom (const juce::File&, Reference&);

    static constexpr const char* fileExtension = ".clipref";
    static const juce::Identifier type;
};
