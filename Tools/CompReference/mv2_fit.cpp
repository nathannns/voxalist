// mv2_fit <mv2_targets.bin>: fits DynamixModule::Voicing (Dynamix) to Waves MV2 renders exported by comp_probe.py mvexport
// (settings: Low Level, High Level). Stages: static (+ crest, vocal), timing (+ ripple, vocal), static, timing.
#include "DynamixModule.h"
#include "fit_common.h"

using namespace fit;
using V = DynamixModule::Voicing;

static std::vector<double> run (const V& v, const Case& c)
{
    DynamixModule m;
    m.prepare ({ FS, 512, 2 });
    m.setVoicing (v);
    m.setParameters (c.s[0], c.s[1], 0.0f);
    m.reset();
    // Emulated like the slot: the audio delayed by the lookahead, the detector (key) undelayed.
    const int la = DynamixModule::lookaheadForHostRate (FS);
    m.setLookahead (la);
    const int pre = (int) (PRE * FS), n = pre + (int) c.x.size() + la;
    auto at = [&] (int k) { return k >= 0 && k < (int) c.x.size() ? c.x[(size_t) k] : 0.0f; };
    std::vector<double> y;
    y.reserve (c.x.size());
    juce::AudioBuffer<float> b (2, 512), d (2, 512);
    for (int s = 0; s < n; s += 512)
    {
        const int len = std::min (512, n - s);
        juce::AudioBuffer<float> chunk (b.getArrayOfWritePointers(), 2, 0, len);
        for (int i = 0; i < len; ++i)
        {
            const int k = s + i - pre;
            chunk.setSample (0, i, at (k - la)); chunk.setSample (1, i, at (k - la));
            d.setSample (0, i, at (k)); d.setSample (1, i, at (k));
        }
        m.process (chunk, d.getArrayOfReadPointers(), 0);
        for (int i = 0; i < len; ++i) if (s + i >= pre + la) y.push_back (chunk.getSample (0, i));
    }
    y.resize (c.x.size());
    return y;
}

static double error (const V& v, const std::vector<Case>& cs, std::initializer_list<int> kinds, bool print = false)
{
    return fit::weightedError ([&v] (const Case& c) { return run (v, c); }, cs, kinds, print);
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: mv2_fit mv2_targets.bin\n"); return 2; }
    const auto cs = load (argv[1]);
    V v = DynamixModule::mv2Voicing;
    const auto report = [&] (const char* tag)
    {
        std::fprintf (stderr, "%s: static %.3f, timing %.3f, ripple %.3f, crest %.3f, vocal %.3f dB\n", tag,
                      error (v, cs, { 0 }), error (v, cs, { 1 }), error (v, cs, { 2 }), error (v, cs, { 3 }), error (v, cs, { 4 }));
    };
    report ("start");
    auto staticStage = [&] (int iters)
    {
        auto get = [] (const V& a) { return std::vector<double> { a.lowThrDb, std::log (a.lowRatio), std::log (a.lowKneeDb), a.highThrDb,
                                                                   std::log (a.highRatio), std::log (a.highKneeDb), std::log (a.highDepthDb) }; };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.lowThrDb = (float) p[0]; a.lowRatio = (float) juce::jlimit (1.01, 1000.0, std::exp (p[1])); a.lowKneeDb = (float) std::exp (p[2]);
            a.highThrDb = (float) p[3]; a.highRatio = (float) juce::jlimit (1.01, 1000.0, std::exp (p[4])); a.highKneeDb = (float) std::exp (p[5]);
            a.highDepthDb = (float) std::exp (p[6]);
            return a;
        };
        v = put (v, nelderMead ([&] (const std::vector<double>& p) { const auto tv = put (v, p); return std::hypot (error (tv, cs, { 0, 3 }), error (tv, cs, { 4 })); },
                               get (v), 0.25, iters));
        report ("static");
    };
    auto timingStage = [&] (int iters)
    {
        auto get = [] (const V& a) { return std::vector<double> { std::log (a.holdSec), std::log (a.fastReleaseSec), std::log (a.slowReleaseSec), std::log (a.chargeSec) }; };
        auto put = [] (V a, const std::vector<double>& p)
        {
            a.holdSec = (float) juce::jlimit (0.0003, 0.05, std::exp (p[0])); a.fastReleaseSec = (float) juce::jlimit (0.001, 2.0, std::exp (p[1]));
            a.slowReleaseSec = (float) juce::jlimit (0.01, 5.0, std::exp (p[2])); a.chargeSec = (float) juce::jlimit (0.005, 5.0, std::exp (p[3]));
            return a;
        };
        v = put (v, nelderMead ([&] (const std::vector<double>& p)
        {
            const auto tv = put (v, p);
            return std::sqrt (std::pow (error (tv, cs, { 1 }), 2.0) + std::pow (0.1 * error (tv, cs, { 2 }), 2.0) + std::pow (error (tv, cs, { 4 }), 2.0));
        }, get (v), 0.3, iters));
        report ("timing");
    };
    staticStage (400);
    timingStage (250);
    staticStage (250);
    timingStage (150);
    error (v, cs, { 0, 1, 2, 3, 4 }, true);
    std::printf ("{ %.4ff, %.4ff, %.4ff, %.4ff, %.4ff, %.4ff, %.4ff, %.6ff, %.5ff, %.5ff, %.5ff }\n", v.lowThrDb, v.lowRatio, v.lowKneeDb,
                 v.highThrDb, v.highRatio, v.highKneeDb, v.highDepthDb, v.holdSec, v.fastReleaseSec, v.slowReleaseSec, v.chargeSec);
    return 0;
}
