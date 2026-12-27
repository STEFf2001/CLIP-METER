#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
{
    using Detector = clipmeter::ClipDetector;

    // Impostazioni di misura: si salvano nel progetto ma non si automatizzano.
    return {
        std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { ClipMeterProcessor::modeId, 1 }, "Mode",
            juce::StringArray { "AUTO", "MANUAL" }, 0,
            juce::AudioParameterChoiceAttributes().withAutomatable (false)),
        std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { ClipMeterProcessor::ceilingId, 1 }, "Manual ceiling",
            juce::NormalisableRange<float> ((float) Detector::minCeilingDb, (float) Detector::maxCeilingDb, 0.005f),
            0.0f, juce::AudioParameterFloatAttributes().withAutomatable (false).withLabel ("dBFS")),
        std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { ClipMeterProcessor::warningLevelId, 1 }, "Correlation warning",
            juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.5f,
            juce::AudioParameterFloatAttributes().withAutomatable (false)),
        std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { ClipMeterProcessor::warningBandId, 1 }, "Warn below",
            juce::StringArray { "40 Hz", "60 Hz", "120 Hz", "250 Hz" }, 2,
            juce::AudioParameterChoiceAttributes().withAutomatable (false))
    };
}

ClipMeterProcessor::ClipMeterProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "ClipMeter", createParameters())
{
}

ClipMeterProcessor::~ClipMeterProcessor()
{
    fileAnalyser.stop();
    cancelPendingUpdate();
}

void ClipMeterProcessor::prepareToPlay (double sampleRate, int)
{
    setLatencySamples (0);

    // L'host può richiamare questa funzione anche senza cambiare nulla:
    // in quel caso la misura in corso non va persa.
    const auto channels = getTotalNumInputChannels();

    if (! juce::exactlyEqual (sampleRate, preparedSampleRate) || channels != preparedChannels)
    {
        for (auto& detector : detectors)
            detector.prepare (sampleRate);

        stereo.prepare (sampleRate);
        spectrum.prepare (sampleRate);
        loudness.prepare (sampleRate, channels);
        scope.prepare (sampleRate, channels);
        preparedSampleRate = sampleRate;
        preparedChannels = channels;
    }

    streamInterrupted = true;
}

void ClipMeterProcessor::reset()
{
    // Può arrivare da un thread diverso da quello audio, che è l'unico a
    // toccare lo stato interno: qui si lascia solo la richiesta.
    streamInterrupted = true;
}

bool ClipMeterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Ingresso e uscita devono coincidere: una conversione mono/stereo
    // sarebbe già una modifica dell'audio.
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();

    return in == out && (out == juce::AudioChannelSet::mono()
                         || out == juce::AudioChannelSet::stereo());
}

void ClipMeterProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    // JUCE lavora sul posto: il buffer contiene già l'ingresso e diventa
    // l'uscita. Leggerlo soltanto rende il plugin passante bit per bit.
    const auto channels = juce::jmin (maxChannels, audio.getNumChannels());
    const bool interrupted = streamInterrupted.exchange (false);

    if (interrupted)
    {
        for (int ch = 0; ch < channels; ++ch)
            detectors[(size_t) ch].discontinuity();

        stereo.discontinuity();
        loudness.discontinuity();
        scope.discontinuity();
    }

    if (channels == preparedChannels)
        loudness.process (audio.getArrayOfReadPointers(), audio.getNumSamples());

    if (channels > 0)
        spectrum.push (audio.getReadPointer (0), channels == 2 ? audio.getReadPointer (1) : nullptr,
                       audio.getNumSamples(), ! isNonRealtime());

    if (channels == 2)
        stereo.process (audio.getReadPointer (0), audio.getReadPointer (1), audio.getNumSamples());

    if (! scope.beginBlock())
    {
        for (int ch = 0; ch < channels; ++ch)
            detectors[(size_t) ch].process (audio.getReadPointer (ch), audio.getNumSamples());

        return;
    }

    if (channels == 2)
        scope.addStereo (audio.getReadPointer (0), audio.getReadPointer (1), audio.getNumSamples());

    // A finestra aperta si procede a piccoli tratti, così lo zoom vede ogni
    // plateau quando i suoi campioni sono ancora in memoria.
    for (int start = 0; start < audio.getNumSamples(); start += ScopeFeed::maxChunk)
    {
        const auto length = juce::jmin (ScopeFeed::maxChunk, audio.getNumSamples() - start);

        for (int ch = 0; ch < channels; ++ch)
        {
            auto& detector = detectors[(size_t) ch];
            detector.process (audio.getReadPointer (ch, start), length);
            scope.addSamples (ch, audio.getReadPointer (ch, start), length);
            scope.checkPlateau (ch, detector);
        }

        scope.finishChunk (length);
    }
}

//==============================================================================
bool ClipMeterProcessor::isManual() const
{
    return parameters.getRawParameterValue (modeId)->load() > 0.5f;
}

clipmeter::ClipResults ClipMeterProcessor::getResults (int channel) const
{
    return detectors[(size_t) channel].results (
        isManual() ? clipmeter::CeilingMode::manual : clipmeter::CeilingMode::automatic,
        parameters.getRawParameterValue (ceilingId)->load());
}

void ClipMeterProcessor::resetMeasurement()
{
    for (auto& detector : detectors)
        detector.requestReset();

    loudness.requestReset();
    stereo.requestReset();
    spectrum.reset();
}

bool ClipMeterProcessor::applySuggestedCeiling()
{
    double ceiling = 0.0;

    if (! clipmeter::ClipDetector::suggestCeiling (detectors.data(), getTotalNumInputChannels(), ceiling))
        return false;

    auto* parameter = parameters.getParameter (ceilingId);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) ceiling));
    parameter->endChangeGesture();
    return true;
}

Measurement ClipMeterProcessor::getMeasurement()
{
    const auto channels = juce::jlimit (1, maxChannels, getTotalNumInputChannels());
    std::array<clipmeter::ClipResults, maxChannels> clips;

    for (int ch = 0; ch < channels; ++ch)
        clips[(size_t) ch] = getResults (ch);

    auto m = Measurement::from (clips.data(), channels, getLoudness(), getStereo(), spectrum.getProfile());
    m.sampleRate = preparedSampleRate;
    return m;
}

//==============================================================================
static const juce::Identifier referencesId { "References" }, selectedId { "selectedReference" }, referenceIdId { "id" };

juce::ValueTree ClipMeterProcessor::referencesTree() const
{
    return juce::ValueTree (parameters.state).getOrCreateChildWithName (referencesId, nullptr);
}

std::vector<Reference> ClipMeterProcessor::getReferences() const
{
    std::vector<Reference> result;

    for (const auto& child : referencesTree())
        if (Reference r; Reference::fromValueTree (child, r))
            result.push_back (std::move (r));

    return result;
}

juce::String ClipMeterProcessor::getSelectedReference() const
{
    return parameters.state[selectedId].toString();
}

void ClipMeterProcessor::selectReference (const juce::String& id)
{
    parameters.state.setProperty (selectedId, id, nullptr);
    ++referencesVersion;
}

void ClipMeterProcessor::renameReference (const juce::String& id, const juce::String& name)
{
    if (auto child = referencesTree().getChildWithProperty (referenceIdId, id); child.isValid() && name.trim().isNotEmpty())
        child.setProperty ("name", name.trim().substring (0, 100), nullptr);

    ++referencesVersion;
}

void ClipMeterProcessor::removeReference (const juce::String& id)
{
    auto tree = referencesTree();
    tree.removeChild (tree.getChildWithProperty (referenceIdId, id), nullptr);
    selectReference ({});
}

void ClipMeterProcessor::addReference (const Reference& reference)
{
    referencesTree().appendChild (reference.toValueTree(), nullptr);
    selectReference (reference.id);
}

bool ClipMeterProcessor::captureReference()
{
    Reference r;
    r.measurement = getMeasurement();

    if (! r.measurement.spectrum.isValid || ! Measurement::isValid (r.measurement.lufs))
        return false;

    int number = 1;
    const auto nameFor = [&] { return "Cattura " + juce::String (number); };

    while (referencesTree().getChildWithProperty ("name", nameFor()).isValid())
        ++number;

    r.id = juce::Uuid().toString();
    r.name = nameFor();
    addReference (r);
    return true;
}

void ClipMeterProcessor::addReferenceFiles (const juce::Array<juce::File>& files)
{
    referenceError.clear();
    fileAnalyser.add (files);
}

void ClipMeterProcessor::collectFinishedReferences()
{
    const auto finished = fileAnalyser.takeFinished();

    for (const auto& reference : finished.references)
        addReference (reference);

    if (! finished.errors.isEmpty())
        referenceError = finished.errors.joinIntoString ("; ");
}

void ClipMeterProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void ClipMeterProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (parameters.state.getType()))
        {
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
            ++referencesVersion;
        }
}

juce::AudioProcessorEditor* ClipMeterProcessor::createEditor()
{
    return new ClipMeterEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ClipMeterProcessor();
}
