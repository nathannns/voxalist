// vx_render in.wav out.wav type=<ModuleType int> [slot param suffix=plain value ...] [keyfile=key.wav]
// One Voxalist module in slot 1 of the real processor (rack at 1x, ceiling off), offline; keyfile feeds the
// Sidechain bus (Sidechain Source = EXT).
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PresetBank.h"
#include <cstdio>

int main (int argc, char** argv)
{
    if (argc < 4) { std::fprintf (stderr, "usage: vx_render in.wav out.wav type=N [suffix=value ...]\n"); return 2; }
    juce::ScopedJuceInitialiser_GUI gui;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (cwd.getChildFile (argv[1])));
    if (r == nullptr) return 1;
    juce::AudioBuffer<float> b (2, (int) r->lengthInSamples);
    r->read (&b, 0, b.getNumSamples(), 0, true, true);

    VoxalistAudioProcessor proc;
    auto& apvts = proc.getApvts();
    juce::AudioBuffer<float> keyAudio;
    for (int i = 3; i < argc; ++i)
        if (juce::String (argv[i]).startsWith ("keyfile="))
        {
            std::unique_ptr<juce::AudioFormatReader> kr (fm.createReaderFor (cwd.getChildFile (juce::String (argv[i]).fromFirstOccurrenceOf ("=", false, false))));
            if (kr == nullptr) return 1;
            keyAudio.setSize (2, b.getNumSamples()); keyAudio.clear();
            kr->read (&keyAudio, 0, (int) juce::jmin ((juce::int64) b.getNumSamples(), kr->lengthInSamples), 0, true, true);
            auto layout = proc.getBusesLayout();
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            if (! proc.setBusesLayout (layout)) return 1;
            VoxalistPresets::setPlainValue (apvts, "masterScSource", 1.0f);
        }
    VoxalistPresets::setPlainValue (apvts, "masterOversampling", 0.0f);
    VoxalistPresets::setPlainValue (apvts, "masterCeiling", 0.0f);
    proc.prepareToPlay (r->sampleRate, 256);
    for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
    for (int i = 3; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a.startsWith ("keyfile=")) continue;
        const auto key = a.upToFirstOccurrenceOf ("=", false, false);
        const auto value = a.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        if (key == "type") proc.setSlotModuleType (0, (VoxalistRack::ModuleType) (int) value);
        else VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (0, key.toRawUTF8()), value);
    }
    proc.reset();
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> warm (juce::jmax (2, proc.getTotalNumInputChannels()), 256);
    for (int k = 0; k < 40; ++k) { warm.clear(); proc.processBlock (warm, midi); } // glides + any latency switch settle
    proc.reset();
    juce::AudioBuffer<float> four (4, 256);
    for (int s = 0; s < b.getNumSamples(); s += 256)
    {
        const int n = juce::jmin (256, b.getNumSamples() - s);
        if (keyAudio.getNumChannels() > 0)
        {
            juce::AudioBuffer<float> chunk (four.getArrayOfWritePointers(), 4, 0, n);
            for (int c = 0; c < 2; ++c) { chunk.copyFrom (c, 0, b, c, s, n); chunk.copyFrom (2 + c, 0, keyAudio, c, s, n); }
            proc.processBlock (chunk, midi);
            for (int c = 0; c < 2; ++c) b.copyFrom (c, s, chunk, c, 0, n);
        }
        else
        {
            juce::AudioBuffer<float> chunk (b.getArrayOfWritePointers(), 2, s, n);
            proc.processBlock (chunk, midi);
        }
    }
    juce::WavAudioFormat wav;
    auto out = cwd.getChildFile (argv[2]); out.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (out), r->sampleRate, 2, 32, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    std::printf ("latency %d\n", proc.getLatencySamples());
    return 0;
}
