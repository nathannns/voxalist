// deq_render in.wav out.wav freq=1000 q=1.4 thr=-30 range=-12: Voxalist DynamicEQModule offline, band 1 only.
#include <JuceHeader.h>
#include "DynamicEQModule.h"
#include <cstdio>

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: deq_render in.wav out.wav [freq= q= thr= range=]\n"); return 2; }
    juce::StringPairArray kv;
    for (int i = 3; i < argc; ++i) kv.set (juce::String (argv[i]).upToFirstOccurrenceOf ("=", false, false), juce::String (argv[i]).fromFirstOccurrenceOf ("=", false, false));
    const auto get = [&] (const char* k, float d) { return kv.containsKey (k) ? kv[k].getFloatValue() : d; };

    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]))));
    if (r == nullptr) return 1;
    juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&b, 0, b.getNumSamples(), 0, true, true);

    DynamicEQModule deq;
    deq.prepare ({ r->sampleRate, 256, (juce::uint32) b.getNumChannels() });
    std::array<DynamicEQModule::Band, DynamicEQModule::numBands> bands {};
    bands[0] = { get ("freq", 1000.0f), get ("q", 1.4f), get ("thr", -30.0f), get ("range", -12.0f) };
    deq.setParameters (bands);
    for (int s = 0; s < b.getNumSamples(); s += 256)
    {
        juce::AudioBuffer<float> chunk (b.getArrayOfWritePointers(), b.getNumChannels(), s, juce::jmin (256, b.getNumSamples() - s));
        deq.process (chunk);
    }
    juce::WavAudioFormat wav;
    auto out = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
    out.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (out), r->sampleRate, (unsigned) b.getNumChannels(), 32, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    std::printf ("latency 0\n");
    return 0;
}
