// sat_render in.wav out.wav [type=0..2 drive=0..100 tone= sib= mix= out=]: Voxalist SaturationModule offline
// at the file's rate (no oversampling: render at 96 kHz for the in-rack behaviour). 0 Tube, 1 Iron, 2 Tape.
#include <JuceHeader.h>
#include "SaturationModule.h"
#include <cstdio>

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: sat_render in.wav out.wav [key=value ...]\n"); return 2; }
    juce::StringPairArray kv;
    for (int i = 3; i < argc; ++i) kv.set (juce::String (argv[i]).upToFirstOccurrenceOf ("=", false, false), juce::String (argv[i]).fromFirstOccurrenceOf ("=", false, false));
    const auto get = [&] (const char* k, float d) { return kv.containsKey (k) ? kv[k].getFloatValue() : d; };

    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])));
    if (r == nullptr) return 1;
    juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
    r->read (&b, 0, b.getNumSamples(), 0, true, true);

    SaturationModule sat;
    sat.prepare ({ r->sampleRate, 256, (juce::uint32) b.getNumChannels() });
    sat.setParameters ((int) get ("type", 0.0f), get ("drive", 50.0f), get ("tone", 0.0f), get ("sib", 0.0f), get ("mix", 100.0f), get ("out", 0.0f));
    sat.reset();
    for (int s = 0; s < b.getNumSamples(); s += 256)
    {
        juce::AudioBuffer<float> chunk (b.getArrayOfWritePointers(), b.getNumChannels(), s, juce::jmin (256, b.getNumSamples() - s));
        sat.process (chunk);
    }
    juce::WavAudioFormat wav;
    auto out = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
    out.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (out), r->sampleRate, (unsigned) b.getNumChannels(), 32, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return 0;
}
