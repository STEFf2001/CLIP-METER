#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "ScopeFeed.h"

#include <optional>

namespace theme
{
const juce::Colour background { 0xff1b1d21 }, panel { 0xff25282e }, accent { 0xff3d7dca },
                   text { 0xfff2f4f7 }, dimText { 0xffa9b0ba }, wave { 0xff7fa8d6 },
                   clip { 0xffff5a4f }, good { 0xff63c98a }, warning { 0xffe8b04a };

juce::String utf8 (const char*);
juce::String number (double value, int decimals);           // virgola decimale
juce::String dbfs (double db, int decimals);
}

/** Onda scorrevole: rosso dove ci sono campioni conteggiati nel clip%. */
class WaveformView final : public juce::Component
{
public:
    WaveformView();

    void setNumChannels (int);
    void setLevels (std::array<std::optional<double>, ScopeFeed::maxChannels> ceilingsDb, double peak);
    void addColumns (const ScopeFeed::Column*, int count);
    void clear();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int pixelsPerPoint = 2;   // una colonna = un pixel Retina

    void drawColumn (juce::Graphics&, int x) const;
    void redrawImage();

    int numChannels = 2, next = 0, filled = 0;
    float fullScale = 0.0f;
    std::array<float, ScopeFeed::maxChannels> threshold {}, ceiling {};   // 0 = nessuno
    std::vector<ScopeFeed::Column> columns;
    juce::Image image;   // circolare come columns: si disegnano solo le colonne nuove
};

/** Goniometro: verticale = mono, orizzontale = controfase. */
class GoniometerView final : public juce::Component
{
public:
    GoniometerView();

    void addPoints (const ScopeFeed::Point*, int count);
    void clear();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Image image;       // la traccia, che sfuma a ogni aggiornamento
    float peak = 0.0f;       // la figura riempie il riquadro a qualsiasi volume
};

/** Ultimo plateau, campione per campione. */
class PlateauView final : public juce::Component
{
public:
    PlateauView();

    void show (const ScopeFeed::Plateau&, bool stereo);
    void clear();
    void paint (juce::Graphics&) override;

private:
    ScopeFeed::Plateau plateau;
    bool hasPlateau = false, isStereo = true;
};
