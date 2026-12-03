// eq_render in.wav out.wav [hpf= hpf24= lpf= lpf24= b1f= b1g= b1q= b1shelf= ... b5shelf= out=]: Voxalist
// VisualEQModule (the "EQ" module) offline. Q values are the knob's (Pro-Q 2 scale).
#include <JuceHeader.h>
#include "VisualEQModule.h"
#include <cstdio>

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: eq_render in.wav out.wav [key=value ...]\n"); return 2; }
    juce::StringPairArray kv;
    for (int i = 3; i < argc; ++i) kv.set (juce::String (argv[i]).upToFirstOccurrenceOf ("=", false, false), juce::String (argv[i]).fromFirstOccurrenceOf ("=", false, false));
    const auto get = [&] (juce::String k, float d) { return kv.containsKey (k) ? kv[k].getFloatValue() : d; };

    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])));
    if (r == nullptr) return 1;
    juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&b, 0, b.getNumSamples(), 0, true, true);

    VisualEQModule::Parameters p;
    p.hpfHz = get ("hpf", 20.0f);   p.hpf24dB = get ("hpf24", 1.0f) >= 0.5f;
    p.lpfHz = get ("lpf", 20000.0f); p.lpf24dB = get ("lpf24", 0.0f) >= 0.5f;
    p.outputDb = get ("out", 0.0f);
    for (int i = 0; i < CurveEq::numBands; ++i)
    {
        const auto n = "b" + juce::String (i + 1);
        p.freq[(size_t) i] = get (n + "f", p.freq[(size_t) i]);
        p.gainDb[(size_t) i] = get (n + "g", 0.0f);
        p.q[(size_t) i] = get (n + "q", p.q[(size_t) i]);
        p.shelf[(size_t) i] = get (n + "shelf", p.shelf[(size_t) i] ? 1.0f : 0.0f) >= 0.5f;
    }

    VisualEQModule eq;
    eq.prepare ({ r->sampleRate, 256, (juce::uint32) b.getNumChannels() });
    eq.setParameters (p);
    eq.reset(); // settle every smoother on the target values
    for (int s = 0; s < b.getNumSamples(); s += 256)
    {
        juce::AudioBuffer<float> chunk (b.getArrayOfWritePointers(), b.getNumChannels(), s, juce::jmin (256, b.getNumSamples() - s));
        eq.process (chunk);
    }
    juce::WavAudioFormat wav;
    auto out = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
    out.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (out), r->sampleRate, (unsigned) b.getNumChannels(), 32, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return 0;
}
