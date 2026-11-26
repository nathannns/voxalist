// gate_render in.wav out.wav [key=value ...]: Voxalist NoiseGateModule offline, slot-style lookahead.
#include <JuceHeader.h>
#include "NoiseGateModule.h"
#include <cstdio>

int main (int argc, char** argv)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (argv[1])));
    const int n = (int) r->lengthInSamples, nch = juce::jmin (2, (int) r->numChannels);
    juce::AudioBuffer<float> io (nch, n);
    r->read (&io, 0, n, 0, true, true);
    NoiseGateModule::Settings s; bool la = false; int block = 64;
    for (int i = 3; i < argc; ++i)
    {
        const juce::String a (argv[i]); const auto k = a.upToFirstOccurrenceOf ("=", false, false); const auto v = a.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        if (k == "style") s.style = (int) v; else if (k == "thr") s.thresholdDb = v; else if (k == "ratio") s.ratio = v;
        else if (k == "range") s.rangeDb = v; else if (k == "attack") s.attackMs = v; else if (k == "hold") s.holdMs = v;
        else if (k == "release") s.releaseMs = v; else if (k == "knee") s.kneeDb = v; else if (k == "hpf") s.scHpfHz = v;
        else if (k == "lpf") s.scLpfHz = v; else if (k == "la") la = v > 0.5f; else if (k == "lams") s.lookaheadMs = v;
        else if (k == "audition") s.audition = v > 0.5f; else if (k == "block") block = (int) v;
    }
    const double sr = r->sampleRate;
    NoiseGateModule g; g.prepare ({ sr, (juce::uint32) block, (juce::uint32) nch });
    const int D = la ? (int) std::round (NoiseGateModule::lookaheadLatencySeconds * sr) : 0;
    g.setLookaheadDelay (D); g.setParameters (s);
    std::vector<std::vector<float>> ring ((size_t) nch, std::vector<float> ((size_t) D + 1, 0.0f)); int w = 0;
    juce::AudioBuffer<float> sc (nch, block);
    for (int s0 = 0; s0 < n; s0 += block)
    {
        const int len = juce::jmin (block, n - s0);
        juce::AudioBuffer<float> b (io.getArrayOfWritePointers(), nch, s0, len);
        if (D > 0)
        {
            for (int i = 0; i < len; ++i)
            {
                for (int ch = 0; ch < nch; ++ch)
                {
                    sc.setSample (ch, i, b.getSample (ch, i));
                    ring[(size_t) ch][(size_t) w] = b.getSample (ch, i);
                    b.setSample (ch, i, ring[(size_t) ch][(size_t) ((w + 1) % (D + 1))]);
                }
                w = (w + 1) % (D + 1);
            }
        }
        g.process (b, D > 0 ? sc.getArrayOfReadPointers() : nullptr, 0);
    }
    juce::WavAudioFormat wav; juce::File out (argv[2]); out.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> wr (wav.createWriterFor (new juce::FileOutputStream (out), sr, (unsigned) nch, 32, {}, 0));
    wr->writeFromAudioSampleBuffer (io, 0, n);
    std::printf ("io latency %d\n", D);
    return 0;
}
