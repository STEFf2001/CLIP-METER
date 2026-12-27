#include "SpectrumPage.h"

#include <cmath>

using theme::utf8;
using theme::number;
using Profile = clipmeter::SpectrumProfile;

namespace
{
const juce::Identifier edgesProperty { "bandEdges" };
const char* const defaultEdges = "20, 40, 60, 120, 250, 500, 1k, 2k, 4k, 8k, 16k, 20k";
constexpr double lowestShown = 20.0, highestShown = 20000.0;
constexpr float plotRangeDb = 60.0f;
const juce::Colour referenceColour = theme::warning;

juce::String withSign (double value, int decimals)
{
    const auto text = number (value, decimals);
    if (text.removeCharacters ("-0,").isEmpty())
        return number (0.0, decimals);
    return value > 0.0 ? "+" + text : text;
}

float xFor (double frequency, juce::Rectangle<float> area)
{
    return area.getX() + area.getWidth() * (float) (std::log (frequency / lowestShown) / std::log (highestShown / lowestShown));
}

double pointFrequency (int index)
{
    return Profile::minFrequency * std::exp2 ((index + 0.5) / Profile::pointsPerOctave);
}
}

SpectrumPage::SpectrumPage (ClipMeterProcessor& p) : owner (p)
{
    for (auto* button : { &fileButton, &captureButton, &menuButton })
    {
        button->setColour (juce::TextButton::buttonColourId, theme::panel);
        button->setColour (juce::TextButton::textColourOffId, theme::text);
        addAndMakeVisible (button);
    }

    fileButton.onClick = [this] { chooseFiles(); };
    menuButton.onClick = [this] { showMenu(); };
    captureButton.onClick = [this]
    {
        message = owner.captureReference() ? "Riferimento catturato: puoi rinominarlo da Altro."
                                           : "Serve almeno un secondo di musica dall'ultimo RESET.";
        update();
    };

    referenceBox.setColour (juce::ComboBox::backgroundColourId, theme::panel);
    referenceBox.setColour (juce::ComboBox::textColourId, theme::text);
    referenceBox.setTextWhenNothingSelected ("Nessun riferimento");
    referenceBox.onChange = [this]
    {
        const auto index = referenceBox.getSelectedId() - 2;    // 1 = nessuno
        message.clear();
        owner.selectReference (juce::isPositiveAndBelow (index, (int) references.size())
                                   ? references[(size_t) index].id : juce::String());
        update();
    };
    addAndMakeVisible (referenceBox);

    for (auto* label : { &status, &edgesCaption, &edgesEditor })
    {
        label->setFont (juce::FontOptions (13.0f));
        label->setColour (juce::Label::textColourId, theme::dimText);
        addAndMakeVisible (label);
    }

    // Compare sopra l'elenco solo mentre si rinomina.
    nameEditor.setFont (juce::FontOptions (15.0f));
    nameEditor.setColour (juce::Label::backgroundColourId, theme::panel);
    nameEditor.setColour (juce::Label::textColourId, theme::text);
    nameEditor.onTextChange = [this] { owner.renameReference (selectedId, nameEditor.getText()); };
    nameEditor.onEditorHide = [this] { nameEditor.setVisible (false); };
    addChildComponent (nameEditor);

    status.setBorderSize ({});
    status.setMinimumHorizontalScale (0.8f);
    edgesCaption.setBorderSize ({});
    edgesCaption.setText ("Confini (Hz)", juce::dontSendNotification);
    edgesEditor.setEditable (true);
    edgesEditor.setColour (juce::Label::backgroundColourId, theme::panel);
    edgesEditor.setColour (juce::Label::textColourId, theme::text);
    edgesEditor.setMinimumHorizontalScale (0.7f);
    edgesEditor.onTextChange = [this] { edgesEdited(); };

    update();
}

//==============================================================================
std::vector<double> SpectrumPage::parseEdges (const juce::String& text)
{
    std::vector<double> result;

    for (auto token : juce::StringArray::fromTokens (text.toLowerCase(), " ,;-", {}))
    {
        token = token.trim();

        if (token.isEmpty())
            continue;

        const auto digits = token.trimCharactersAtEnd ("k");

        if (digits.isEmpty() || ! digits.containsOnly ("0123456789."))
            return {};

        const auto value = digits.getDoubleValue() * (digits.length() < token.length() ? 1000.0 : 1.0);

        if (value < Profile::minFrequency || value > 24000.0 || (! result.empty() && value <= result.back()))
            return {};

        result.push_back (value);
    }

    if (result.size() < 2 || result.size() > 13)
        return {};

    return result;
}

juce::String SpectrumPage::edgeText (double f)
{
    return f >= 1000.0 ? juce::String (f / 1000.0) + "k" : juce::String (f);
}

void SpectrumPage::loadEdges()
{
    const auto saved = owner.parameters.state.getProperty (edgesProperty, defaultEdges).toString();
    auto parsed = parseEdges (saved);

    if (parsed.empty())
        parsed = parseEdges (defaultEdges);

    if (parsed != edges)
    {
        edges = parsed;
        juce::StringArray texts;

        for (const auto edge : edges)
            texts.add (edgeText (edge));

        edgesEditor.setText (texts.joinIntoString (", "), juce::dontSendNotification);
    }
}

void SpectrumPage::edgesEdited()
{
    const auto text = edgesEditor.getText().trim();

    if (text.isEmpty())    // campo svuotato = valori iniziali
        owner.parameters.state.setProperty (edgesProperty, defaultEdges, nullptr);
    else if (! parseEdges (text).empty())
        owner.parameters.state.setProperty (edgesProperty, text, nullptr);
    else
        message = utf8 ("Confini non validi: da 2 a 13 valori crescenti, tra 10 e 24k.");

    edges.clear();
    update();
}

//==============================================================================
const Reference* SpectrumPage::selected() const
{
    for (const auto& r : references)
        if (r.id == selectedId)
            return &r;

    return nullptr;
}

void SpectrumPage::loadReferences()
{
    if (referencesVersion == owner.getReferencesVersion())
        return;

    referencesVersion = owner.getReferencesVersion();
    references = owner.getReferences();
    selectedId = owner.getSelectedReference();

    referenceBox.clear (juce::dontSendNotification);
    referenceBox.addItem ("Nessun riferimento", 1);
    int index = 2, selectedIndex = 1;

    for (const auto& r : references)
    {
        if (r.id == selectedId)
            selectedIndex = index;

        referenceBox.addItem (r.name, index++);
    }

    referenceBox.setSelectedId (selectedIndex, juce::dontSendNotification);
    const auto* reference = selected();
    referenceCurve = reference != nullptr ? makeCurve (reference->measurement.spectrum) : Curve();
}

void SpectrumPage::showMenu()
{
    const bool hasSelection = selected() != nullptr;
    juce::PopupMenu menu;
    menu.addItem (1, "Rinomina", hasSelection);
    menu.addItem (2, "Esporta...", hasSelection);
    menu.addItem (3, "Elimina", hasSelection);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (menuButton),
                        [safe = juce::Component::SafePointer<SpectrumPage> (this)] (int choice)
    {
        if (safe == nullptr)
            return;

        safe->message.clear();

        if (choice == 1)
        {
            safe->startRenaming();
        }
        else if (choice == 2)
        {
            safe->exportSelected();
        }
        else if (choice == 3)
        {
            safe->owner.removeReference (safe->selectedId);
            safe->update();
        }
    });
}

void SpectrumPage::startRenaming()
{
    nameEditor.setText (referenceBox.getText(), juce::dontSendNotification);
    nameEditor.setVisible (true);
    nameEditor.toFront (false);
    nameEditor.showEditor();
}

void SpectrumPage::chooseFiles()
{
    chooser = std::make_unique<juce::FileChooser> (utf8 ("Scegli uno o più brani di riferimento"), juce::File(), FileAnalyser::wildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& c)
    {
        if (! c.getResults().isEmpty())
        {
            message.clear();
            owner.addReferenceFiles (c.getResults());
        }
    });
}

void SpectrumPage::exportSelected()
{
    const auto* reference = selected();

    if (reference == nullptr)
        return;

    const auto suggested = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                               .getChildFile (juce::File::createLegalFileName (reference->name) + Reference::fileExtension);
    chooser = std::make_unique<juce::FileChooser> ("Esporta il riferimento", suggested, "*" + juce::String (Reference::fileExtension));
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, copy = *reference] (const juce::FileChooser& c)
    {
        if (c.getResult() != juce::File())
        {
            message = copy.saveTo (c.getResult().withFileExtension (Reference::fileExtension))
                          ? "Riferimento esportato." : "Non riesco a scrivere il file.";
            updateStatus();
        }
    });
}

//==============================================================================
void SpectrumPage::update()
{
    const auto previousVersion = referencesVersion;
    const auto previousEdges = edges;
    loadReferences();
    loadEdges();
    bool changed = previousVersion != referencesVersion || previousEdges != edges;

    // Lo spettro è una media lunga: 5 aggiornamenti al secondo bastano.
    if (ticks++ % 2 == 0)
    {
        auto latest = owner.getMeasurement();

        // Ad audio fermo le misure restano identiche: niente ridisegno.
        if (! (latest == current))
        {
            current = latest;
            currentCurve = makeCurve (current.spectrum);
            changed = true;
        }
    }

    updateStatus();

    if (changed)
        repaint();
}

void SpectrumPage::updateStatus()
{
    if (const auto error = owner.takeReferenceError(); error.isNotEmpty())
        message = error;

    juce::String name, text;
    float progress = 0.0f;
    auto colour = theme::dimText;
    const auto* reference = selected();

    if (owner.getAnalysisProgress (name, progress))
    {
        text = "Analizzo " + name + ": " + juce::String (juce::roundToInt (progress * 100.0f)) + "%";
    }
    else if (message.isNotEmpty())
    {
        text = message;
        colour = theme::text;
    }
    else if (reference == nullptr)
    {
        text = utf8 ("Trascina qui un brano, scegli un file oppure cattura ciò che suona.");
    }
    else if (reference->lossyFormat.isNotEmpty())
    {
        text = reference->lossyFormat + ": formato con perdita, cime e acuti possono essere alterati.";
        colour = theme::warning;
    }

    status.setColour (juce::Label::textColourId, colour);
    status.setText (text, juce::dontSendNotification);
    captureButton.setEnabled (current.spectrum.isValid);
}

SpectrumPage::Curve SpectrumPage::makeCurve (const Profile& profile)
{
    Curve curve;
    const auto total = profile.energyBetween (lowestShown, highestShown);

    if (! profile.isValid || total <= 0.0)
        return curve;

    // Finestra di 1/6 di ottava, somma scorrevole.
    constexpr int halfWidth = Profile::pointsPerOctave / 12;
    curve.reserve ((size_t) Profile::numPoints);

    for (int i = 0; i < Profile::numPoints; ++i)
    {
        double sum = 0.0;

        for (int k = juce::jmax (0, i - halfWidth); k <= juce::jmin (Profile::numPoints - 1, i + halfWidth); ++k)
            sum += profile.energy[(size_t) k];

        curve.push_back ((float) (10.0 * std::log10 (sum / total + 1.0e-12)));
    }

    return curve;
}

//==============================================================================
void SpectrumPage::resized()
{
    auto area = getLocalBounds();
    auto row = area.removeFromTop (28);
    menuButton.setBounds (row.removeFromRight (60));
    row.removeFromRight (6);
    captureButton.setBounds (row.removeFromRight (76));
    row.removeFromRight (6);
    fileButton.setBounds (row.removeFromRight (66));
    row.removeFromRight (10);
    referenceBox.setBounds (row);
    nameEditor.setBounds (row);

    area.removeFromTop (5);
    status.setBounds (area.removeFromTop (18));
    area.removeFromTop (5);
    plotArea = area.removeFromTop (196);
    area.removeFromTop (8);
    bandsArea = area.removeFromTop (116);
    area.removeFromTop (6);

    auto edgesRow = area.removeFromTop (24);
    edgesCaption.setBounds (edgesRow.removeFromLeft (80));
    edgesEditor.setBounds (edgesRow);
    area.removeFromTop (8);
    tableArea = area;
}

void SpectrumPage::paint (juce::Graphics& g)
{
    drawSpectrum (g);
    drawBands (g);
    drawTable (g);
}

void SpectrumPage::drawSpectrum (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (plotArea.toFloat(), 6.0f);
    auto plot = plotArea.reduced (10, 8).toFloat();
    const auto labels = plot.removeFromBottom (14.0f);

    g.setFont (juce::FontOptions (11.0f));

    for (const auto f : { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 })
    {
        const auto x = xFor (f, plot);
        g.setColour (theme::dimText.withAlpha (0.18f));
        g.fillRect (x, plot.getY(), 0.7f, plot.getHeight());
        g.setColour (theme::dimText);
        g.drawText (edgeText (f), juce::Rectangle<float> (juce::jlimit (labels.getX(), labels.getRight() - 30.0f, x - 15.0f),
                                                          labels.getY(), 30.0f, labels.getHeight()),
                    f == 20 ? juce::Justification::centredLeft : f == 20000 ? juce::Justification::centredRight : juce::Justification::centred);
    }

    // Stessa scala per le due curve, fissata dal punto più alto.
    float top = -200.0f;

    for (const auto* curve : { &currentCurve, &referenceCurve })
        for (const auto value : *curve)
            top = juce::jmax (top, value);

    const auto draw = [&] (const Curve& curve, juce::Colour colour, bool filled)
    {
        if (curve.empty())
            return;

        juce::Path path;
        bool started = false;    // Path::isEmpty() resta vero dopo il primo punto

        for (int i = 0; i < Profile::numPoints; ++i)
        {
            const auto f = pointFrequency (i);

            if (f < lowestShown || f > highestShown)
                continue;

            const juce::Point<float> point (xFor (f, plot),
                                            plot.getY() + plot.getHeight() * juce::jlimit (0.0f, 1.0f, (top + 2.0f - curve[(size_t) i]) / plotRangeDb));
            started ? path.lineTo (point) : path.startNewSubPath (point);
            started = true;
        }

        if (filled)
        {
            auto shape = path;
            shape.lineTo (plot.getBottomRight());
            shape.lineTo (plot.getBottomLeft());
            shape.closeSubPath();
            g.setColour (colour.withAlpha (0.22f));
            g.fillPath (shape);
        }

        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (1.6f));
    };

    draw (currentCurve, theme::wave, true);
    draw (referenceCurve, referenceColour, false);

    if (currentCurve.empty() && referenceCurve.empty())
    {
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("Lo spettro medio appare durante l'ascolto", plot, juce::Justification::centred);
    }

    // Legenda.
    auto legend = plot.toNearestInt().removeFromTop (16);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));

    if (selected() != nullptr)
    {
        g.setColour (referenceColour);
        g.drawText ("riferimento", legend.removeFromRight (72), juce::Justification::centredRight);
    }

    g.setColour (theme::wave);
    g.drawText ("il tuo brano", legend.removeFromRight (80), juce::Justification::centredRight);
}

void SpectrumPage::drawBands (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (bandsArea.toFloat(), 6.0f);
    auto area = bandsArea.reduced (8, 6);

    const auto* reference = selected();
    const auto mine = current.spectrum.shares (edges);
    const auto theirs = reference != nullptr ? reference->measurement.spectrum.shares (edges) : std::vector<double>();
    const bool comparing = reference != nullptr && current.spectrum.isValid;

    g.setColour (theme::dimText);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (comparing ? "Bande: il tuo brano rispetto al riferimento, in dB (non dipende dal volume)"
                          : utf8 ("Bande: quota dell'energia totale"),
                area.removeFromTop (16), juce::Justification::centredLeft);

    const auto numBands = (int) edges.size() - 1;
    const auto width = (float) area.getWidth() / (float) numBands;

    for (int i = 0; i < numBands; ++i)
    {
        auto column = area.toFloat().withWidth (width).translated (width * (float) i, 0.0f);
        const auto name = column.removeFromBottom (14.0f);
        g.setColour (theme::dimText);
        g.setFont (juce::FontOptions (10.5f));
        g.drawFittedText (edgeText (edges[(size_t) i]) + "-" + edgeText (edges[(size_t) i + 1]),
                          name.toNearestInt(), juce::Justification::centred, 1, 0.7f);

        const auto valueArea = column.removeFromBottom (15.0f);
        const auto bar = column.reduced (width * 0.24f, 3.0f);
        const auto share = mine[(size_t) i];
        juce::String text = utf8 ("–");

        if (comparing)
        {
            constexpr float range = 9.0f;
            const auto other = theirs[(size_t) i];
            g.setColour (theme::dimText.withAlpha (0.4f));
            g.fillRect (column.getX(), bar.getCentreY(), column.getWidth(), 0.7f);

            if (share > 1.0e-7 && other > 1.0e-7)
            {
                const auto difference = (float) (10.0 * std::log10 (share / other));
                const auto height = juce::jlimit (-1.0f, 1.0f, difference / range) * bar.getHeight() * 0.5f;
                g.setColour (theme::wave);
                g.fillRect (bar.withHeight (std::abs (height)).withY (height > 0.0f ? bar.getCentreY() - height : bar.getCentreY()));
                text = withSign (difference, 1);
            }
        }
        else if (current.spectrum.isValid)
        {
            const auto height = (float) std::sqrt (share) * bar.getHeight();   // radice: si vedono anche le quote piccole
            g.setColour (theme::wave);
            g.fillRect (bar.withTop (bar.getBottom() - height));
            text = (share < 0.0995 ? number (share * 100.0, 1) : juce::String (juce::roundToInt (share * 100.0))) + "%";
        }

        g.setColour (theme::text);
        g.setFont (juce::FontOptions (12.0f));
        g.drawFittedText (text, valueArea.toNearestInt(), juce::Justification::centred, 1, 0.8f);
    }
}

void SpectrumPage::drawTable (juce::Graphics& g)
{
    g.setColour (theme::panel);
    g.fillRoundedRectangle (tableArea.toFloat(), 6.0f);
    auto area = tableArea.reduced (14, 5);

    const auto* reference = selected();
    const Measurement empty;
    const auto& other = reference != nullptr ? reference->measurement : empty;

    struct Line { const char* name; double mine, theirs; const char* unit; int decimals; };
    const Line lines[] {
        { "Integrated", current.lufs, other.lufs, "LUFS", 1 },
        { "True peak", current.truePeak, other.truePeak, "dBTP", 1 },
        { "Crest", current.crest, other.crest, "dB", 1 },
        { "Clip", current.clipPercent, other.clipPercent, "%", 2 },
        { "Correlazione", current.correlation, other.correlation, "", 2 }
    };

    const auto rowHeight = area.getHeight() / (int) (std::size (lines) + 1);
    const auto cellWidth = (area.getWidth() - 100) / 3;

    const auto drawRow = [&] (const std::array<juce::String, 4>& cells, bool isHeader)
    {
        auto row = area.removeFromTop (rowHeight);

        for (size_t i = 0; i < cells.size(); ++i)
        {
            g.setColour (i == 0 || isHeader ? theme::dimText : theme::text);
            g.setFont (juce::FontOptions (isHeader ? 12.0f : 13.5f));
            g.drawFittedText (cells[i], row.removeFromLeft (i == 0 ? 100 : cellWidth),
                              i == 0 ? juce::Justification::centredLeft : juce::Justification::centredRight, 1, 0.8f);
        }
    };

    drawRow ({ "", "Il tuo brano", "Riferimento", "Differenza" }, true);

    for (const auto& line : lines)
    {
        const bool isClip = juce::String (line.name) == "Clip";
        const juce::String suffix = line.unit[0] != 0 ? " " + juce::String (line.unit) : juce::String();

        const auto text = [&] (double value, bool hasMeasurement)
        {
            if (Measurement::isValid (value))
                return number (value, line.decimals) + suffix;

            return isClip && hasMeasurement ? juce::String ("nessuno") : utf8 ("–");
        };

        // Nessun clipping equivale a 0% per la differenza.
        const auto comparable = [&] (double value) { return isClip && ! Measurement::isValid (value) ? 0.0 : value; };
        const auto mine = comparable (line.mine), theirs = comparable (line.theirs);
        const bool canCompare = reference != nullptr && current.spectrum.isValid
                             && Measurement::isValid (mine) && Measurement::isValid (theirs);

        drawRow ({ line.name, text (line.mine, current.spectrum.isValid), text (line.theirs, reference != nullptr),
                   canCompare ? withSign (mine - theirs, line.decimals) : utf8 ("–") }, false);
    }
}
