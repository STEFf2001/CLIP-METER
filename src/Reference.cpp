#include "Reference.h"

#include <cmath>

const juce::Identifier Reference::type { "Reference" };

namespace
{
constexpr int formatVersion = 1;
const juce::Identifier versionId { "version" }, idId { "id" }, nameId { "name" }, lossyId { "lossyFormat" },
                       spectrumId { "spectrum" };

// Nome salvato -> campo: un solo elenco per scrittura e lettura.
template <typename MeasurementType, typename Function>
void forEachValue (MeasurementType& m, Function&& f)
{
    f ("lufs", m.lufs);
    f ("truePeak", m.truePeak);
    f ("crest", m.crest);
    f ("clipPercent", m.clipPercent);
    f ("correlation", m.correlation);
    f ("seconds", m.seconds);
    f ("sampleRate", m.sampleRate);
}
}

bool Measurement::operator== (const Measurement& o) const
{
    // Confronto esatto voluto: serve solo a sapere se è arrivato altro audio.
    const auto values = [] (const Measurement& m)
    {
        return std::array<double, 7> { m.lufs, m.truePeak, m.crest, m.clipPercent, m.correlation, m.seconds, m.sampleRate };
    };

    return values (*this) == values (o) && spectrum.isValid == o.spectrum.isValid && spectrum.energy == o.spectrum.energy;
}

Measurement Measurement::from (const clipmeter::ClipResults* clips, int numChannels,
                               const clipmeter::LoudnessResults& loudness, const clipmeter::StereoResults& stereo,
                               const clipmeter::SpectrumProfile& spectrum)
{
    Measurement m;
    m.lufs = loudness.integrated;
    m.truePeak = loudness.truePeak;
    m.spectrum = spectrum;

    double crest = 0.0, clip = 0.0;
    int crestChannels = 0;
    bool anyCeiling = false;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto& levels = loudness.channels[(size_t) ch];

        if (levels.hasSignal)
        {
            crest += levels.crest;
            ++crestChannels;
        }

        anyCeiling = anyCeiling || clips[ch].hasCeiling;
        clip += clips[ch].hasCeiling ? clips[ch].clipPercent : 0.0;
        m.seconds = juce::jmax (m.seconds, clips[ch].analysedSeconds);
    }

    if (crestChannels > 0)
        m.crest = crest / crestChannels;

    if (anyCeiling)
        m.clipPercent = clip / numChannels;

    if (numChannels == 2 && stereo.total.hasCorrelation)
        m.correlation = stereo.total.correlation;

    return m;
}

//==============================================================================
juce::ValueTree Reference::toValueTree() const
{
    juce::ValueTree tree (type);
    tree.setProperty (versionId, formatVersion, nullptr);
    tree.setProperty (idId, id, nullptr);
    tree.setProperty (nameId, name, nullptr);
    tree.setProperty (lossyId, lossyFormat, nullptr);
    forEachValue (measurement, [&] (const char* key, double value) { tree.setProperty (key, value, nullptr); });

    juce::MemoryBlock block;
    juce::MemoryOutputStream stream (block, false);

    // Come quote del totale: bastano numeri a 32 bit.
    const auto total = measurement.spectrum.energyBetween (0.0, 1.0e6);

    for (const auto energy : measurement.spectrum.energy)
        stream.writeFloat (total > 0.0 ? (float) (energy / total) : 0.0f);

    stream.flush();
    tree.setProperty (spectrumId, block.toBase64Encoding(), nullptr);
    return tree;
}

bool Reference::fromValueTree (const juce::ValueTree& tree, Reference& result)
{
    if (! tree.hasType (type) || (int) tree[versionId] != formatVersion)
        return false;

    Reference r;
    r.id = tree[idId].toString();
    r.name = tree[nameId].toString().substring (0, 100);
    r.lossyFormat = tree[lossyId].toString().substring (0, 20);
    bool valid = r.id.isNotEmpty();

    forEachValue (r.measurement, [&] (const char* key, double& value)
    {
        value = tree.getProperty (key, Measurement::none);
        valid = valid && std::isfinite (value);
    });

    juce::MemoryBlock block;

    if (! valid || ! block.fromBase64Encoding (tree[spectrumId].toString())
        || block.getSize() != sizeof (float) * (size_t) clipmeter::SpectrumProfile::numPoints)
        return false;

    juce::MemoryInputStream stream (block, false);

    for (auto& energy : r.measurement.spectrum.energy)
    {
        energy = stream.readFloat();

        if (! std::isfinite (energy) || energy < 0.0)
            return false;
    }

    r.measurement.spectrum.isValid = r.measurement.spectrum.energyBetween (20.0, 20000.0) > 0.0;
    result = std::move (r);
    return true;
}

bool Reference::saveTo (const juce::File& file) const
{
    const auto xml = toValueTree().createXml();
    return xml != nullptr && xml->writeTo (file);
}

bool Reference::loadFrom (const juce::File& file, Reference& result)
{
    if (file.getSize() > 1024 * 1024)    // un riferimento occupa pochi kB
        return false;

    const auto xml = juce::parseXML (file);

    if (xml == nullptr || ! fromValueTree (juce::ValueTree::fromXml (*xml), result))
        return false;

    result.id = juce::Uuid().toString();   // lo stesso file si può caricare due volte
    return true;
}
