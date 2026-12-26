// Test di loudness e dinamica. Senza argomenti verifica casi con risultato
// noto (EBU Tech 3341 e 3342). Con una cartella come argomento vi scrive file
// WAV e le proprie misure, che compare_with_ffmpeg.py confronta con ffmpeg.

#include "LoudnessMeter.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <future>
#include <iostream>
#include <string>
#include <vector>

using namespace clipmeter;

namespace
{
constexpr double pi = 3.14159265358979323846;
std::atomic<int> failures { 0 };

using Audio = std::vector<std::vector<float>>;   // [canale][campione]

double gain (double db) { return std::pow (10.0, db / 20.0); }

void expectNear (double value, double expected, double tolerance, const std::string& what)
{
    if (! (std::abs (value - expected) <= tolerance))
    {
        ++failures;
        std::cout << "ERRORE: " << what << ": " << value << ", atteso " << expected << "\n";
    }
}

struct Noise
{
    std::uint32_t state = 12345;
    double next()
    {
        state = state * 1664525u + 1013904223u;
        return (double) state / 2147483648.0 - 1.0;
    }
};

// Un attacco brusco crea picchi tra i campioni che dipendono dal filtro usato:
// 10 ms di dissolvenza, come nei segnali di prova EBU.
double fade (std::size_t i, std::size_t n, double rate)
{
    return std::min ({ 1.0, (double) i / (0.01 * rate), (double) (n - 1 - i) / (0.01 * rate) });
}

void addSine (Audio& audio, double rate, double frequency, double db, double seconds, double phase = 0.0)
{
    const auto n = (std::size_t) std::lround (seconds * rate);

    for (std::size_t i = 0; i < n; ++i)
        for (auto& channel : audio)
            channel.push_back ((float) (fade (i, n, rate) * gain (db) * std::sin (2.0 * pi * frequency * (double) i / rate + phase)));
}

LoudnessResults measure (const Audio& audio, double rate, int blockSize = 512)
{
    LoudnessMeter meter;
    meter.prepare (rate, (int) audio.size());

    for (std::size_t i = 0; i < audio[0].size(); i += (std::size_t) blockSize)
    {
        const float* pointers[LoudnessMeter::maxChannels] {};

        for (std::size_t ch = 0; ch < audio.size(); ++ch)
            pointers[ch] = audio[ch].data() + i;

        meter.process (pointers, (int) std::min (audio[0].size() - i, (std::size_t) blockSize));
    }

    return meter.results();
}

void testKnownValues (double rate)
{
    const auto at = " a " + std::to_string ((int) rate);

    // Tech 3341, casi 1, 3 e 4: loudness e gating.
    Audio steady (2);
    addSine (steady, rate, 1000.0, -23.0, 20.0);
    const auto r = measure (steady, rate);
    expectNear (r.integrated, -23.0, 0.1, "integrated" + at);
    expectNear (r.momentary, -23.0, 0.1, "momentary" + at);
    expectNear (r.shortTerm, -23.0, 0.1, "short-term" + at);
    expectNear (r.loudnessRange, 0.0, 0.05, "LRA costante" + at);
    expectNear (r.truePeak, -23.0, 0.05, "true peak" + at);
    expectNear (r.peakToLoudness, 0.0, 0.1, "PLR" + at);
    expectNear (r.channels[0].crest, 3.01, 0.02, "crest" + at);

    Audio gated (2);
    addSine (gated, rate, 1000.0, -72.0, 10.0);
    addSine (gated, rate, 1000.0, -36.0, 10.0);
    addSine (gated, rate, 1000.0, -23.0, 60.0);
    addSine (gated, rate, 1000.0, -36.0, 10.0);
    expectNear (measure (gated, rate).integrated, -23.0, 0.1, "gating" + at);

    // Tech 3342, casi 1 e 3: LRA.
    Audio range (2);
    addSine (range, rate, 1000.0, -20.0, 20.0);
    addSine (range, rate, 1000.0, -30.0, 20.0);
    expectNear (measure (range, rate).loudnessRange, 10.0, 0.2, "LRA 10" + at);

    // Tech 3341, caso 15 e seguenti: il massimo cade tra due campioni.
    Audio between (1);
    const bool oversampled = rate < 160000.0;
    addSine (between, rate, oversampled ? rate / 4.0 : 12000.0, 20.0 * std::log10 (0.5), 2.0, pi / 4.0);
    const auto p = measure (between, rate);
    expectNear (p.truePeak, -6.02, 0.1, "true peak tra i campioni" + at);

    if (oversampled)
        expectNear (p.channels[0].samplePeak, -9.03, 0.02, "sample peak" + at);
}

void testBehaviour()
{
    Audio audio (2);
    addSine (audio, 48000.0, 440.0, -12.0, 5.0);
    for (auto& x : audio[1])
        x += 0.05f;

    const auto reference = measure (audio, 48000.0);
    expectNear (reference.channels[0].dcOffset, 0.0, 1.0e-5, "senza offset");
    expectNear (reference.channels[1].dcOffset, 0.05, 1.0e-4, "offset continuo");

    for (int block : { 1, 32, 4096 })
    {
        const auto r = measure (audio, 48000.0, block);
        expectNear (r.integrated, reference.integrated, 0.0, "integrated con altri blocchi");
        expectNear (r.shortTerm, reference.shortTerm, 1.0e-9, "short-term con altri blocchi");
        expectNear (r.truePeak, reference.truePeak, 0.0, "true peak con altri blocchi");
        expectNear (r.channels[1].rms, reference.channels[1].rms, 0.0, "RMS con altri blocchi");
    }

    // Reset ad audio fermo, valori non numerici, silenzio.
    LoudnessMeter meter;
    meter.prepare (48000.0, 2);
    const float* pointers[] { audio[0].data(), audio[1].data() };
    meter.process (pointers, 96000);
    meter.requestReset();
    expectNear (meter.results().integrated, LoudnessResults::none, 0.0, "reset");
    std::vector<float> bad (48000, 0.0f);
    bad[100] = std::nanf ("");
    bad[200] = HUGE_VALF;
    const float* badPointers[] { bad.data(), bad.data() };
    meter.process (badPointers, 48000);
    expectNear (meter.results().integrated, LoudnessResults::none, 0.0, "silenzio");
    meter.process (pointers, 240000);
    expectNear (meter.results().integrated, reference.integrated, 0.2, "misura dopo valori non numerici");
}

//==============================================================================
void writeWav (const std::string& path, const Audio& audio, int rate)
{
    std::ofstream out (path, std::ios::binary);
    const auto channels = (std::uint32_t) audio.size();
    const auto dataSize = (std::uint32_t) (audio[0].size() * channels * 4);
    const auto u32 = [&] (std::uint32_t v) { out.write (reinterpret_cast<const char*> (&v), 4); };
    const auto u16 = [&] (std::uint32_t v) { const auto s = (std::uint16_t) v; out.write (reinterpret_cast<const char*> (&s), 2); };
    out << "RIFF"; u32 (36 + dataSize); out << "WAVEfmt ";
    u32 (16); u16 (3); u16 (channels); u32 ((std::uint32_t) rate); u32 ((std::uint32_t) rate * channels * 4); u16 (channels * 4); u16 (32);
    out << "data"; u32 (dataSize);

    std::vector<float> interleaved;
    interleaved.reserve (audio[0].size() * channels);
    for (std::size_t i = 0; i < audio[0].size(); ++i)
        for (const auto& channel : audio)
            interleaved.push_back (channel[i]);
    out.write (reinterpret_cast<const char*> (interleaved.data()), (std::streamsize) dataSize);
}

// Segnale simile a musica: basso, rumore a banda larga, colpi e dinamica.
Audio makeProgramme (double rate, int channels)
{
    Audio audio ((std::size_t) channels);
    const auto n = (std::size_t) (rate * 24.0);

    for (std::size_t ch = 0; ch < audio.size(); ++ch)
    {
        Noise noise;
        noise.state += (std::uint32_t) ch * 777u;
        double smooth = 0;

        for (std::size_t i = 0; i < n; ++i)
        {
            const auto t = (double) i / rate;
            const auto section = t < 6 ? 0.08 : t < 14 ? 0.5 : t < 18 ? 0.02 : 0.8;
            const auto hit = std::exp (-12.0 * std::fmod (t, 0.5));
            smooth += 0.15 * (noise.next() - smooth);
            audio[ch].push_back ((float) (section * (0.4 * std::sin (2 * pi * 55 * t) + 0.9 * hit * smooth
                                                    + 0.15 * std::sin (2 * pi * 2500 * t + (double) ch)) + 0.004));
        }
    }

    return audio;
}

void writeComparison (const std::string& folder)
{
    std::ofstream csv (folder + "/results.csv");
    csv << "file,momentary,shortTerm,integrated,lra,truePeak,crest,dc\n";

    const auto add = [&] (const std::string& name, const Audio& audio, double rate)
    {
        writeWav (folder + "/" + name + ".wav", audio, (int) rate);
        const auto r = measure (audio, rate);
        csv << name << ".wav," << r.momentary << ',' << r.shortTerm << ',' << r.integrated << ','
            << r.loudnessRange << ',' << r.truePeak << ',' << r.channels[0].crest << ',' << r.channels[0].dcOffset << "\n";
    };

    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const auto suffix = "_" + std::to_string ((int) rate);
        add ("programma_stereo" + suffix, makeProgramme (rate, 2), rate);
        add ("programma_mono" + suffix, makeProgramme (rate, 1), rate);

        Audio clipped = makeProgramme (rate, 2);
        for (auto& channel : clipped)
            for (auto& x : channel)
                x = std::clamp (x * 2.5f, -0.9f, 0.9f);
        add ("clippato" + suffix, clipped, rate);

        Audio high (2);
        addSine (high, rate, 15000.0, -3.0, 5.0, 0.3);
        add ("sinusoide_15k" + suffix, high, rate);
    }
}
}

int main (int argc, char** argv)
{
    if (argc > 1)
    {
        writeComparison (argv[1]);
        return 0;
    }

    {
        std::vector<std::future<void>> parallel;
        for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
            parallel.push_back (std::async (std::launch::async, testKnownValues, rate));
    }

    testBehaviour();
    std::cout << (failures == 0 ? "Loudness: tutti i test superati" : "Loudness: test falliti") << "\n";
    return failures == 0 ? 0 : 1;
}
