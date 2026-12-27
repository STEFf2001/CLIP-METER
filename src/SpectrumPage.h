#pragma once

#include "PluginProcessor.h"
#include "ScopeViews.h"

/** Scheda dello spettro e del confronto con i brani di riferimento. */
class SpectrumPage final : public juce::Component
{
public:
    explicit SpectrumPage (ClipMeterProcessor&);

    static constexpr int preferredHeight = 548;

    void update();
    void paint (juce::Graphics&) override;
    void resized() override;

    /** Legge confini come "20, 40, 1k": vuoto se non sono validi. */
    static std::vector<double> parseEdges (const juce::String&);

private:
    using Curve = std::vector<float>;    // dB rispetto al totale, un punto per punto della griglia

    void loadReferences();
    void loadEdges();
    void edgesEdited();
    void showMenu();
    void chooseFiles();
    void exportSelected();
    const Reference* selected() const;
    void updateStatus();
    void startRenaming();
    static Curve makeCurve (const clipmeter::SpectrumProfile&);
    static juce::String edgeText (double);

    void drawSpectrum (juce::Graphics&);
    void drawBands (juce::Graphics&);
    void drawTable (juce::Graphics&);

    ClipMeterProcessor& owner;
    juce::ComboBox referenceBox;
    juce::TextButton fileButton { "File..." }, captureButton { "Cattura" }, menuButton { "Altro" };
    juce::Label status, edgesCaption, edgesEditor, nameEditor;
    std::unique_ptr<juce::FileChooser> chooser;

    std::vector<Reference> references;
    int referencesVersion = -1;
    juce::String selectedId, message;
    std::vector<double> edges;

    Measurement current;
    Curve currentCurve, referenceCurve;
    juce::Rectangle<int> plotArea, bandsArea, tableArea;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumPage)
};
