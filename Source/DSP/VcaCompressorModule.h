#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "VCA 160" & "Bus Comp" -- two analog VCA hardware topologies modeled in Logic Pro's
// Compressor, each with its real hardware control surface and sidechain law:
//   1. ClassicVcaModule ("VCA 160"): dbx 160A program-dependent Blackmer RMS VCA
//      (3 knobs + OverEasy switch ONLY: Threshold, Compression 1..20:1, Output -20..+20 dB, OverEasy).
//      Detector and input stage fitted to Waves dbx-160 (Tools/CompReference): one true-RMS pole of
//      36 ms gives its program-dependent attack (19.5 / 7.5 / 3.5 ms to 63 % at 10 / 20 / 30 dB over),
//      ~90 dB/s release at 4:1 and its bass ripple; the VCA stage adds its ~-70 dBc H2 / -78 dBc H3.
//   2. VintageBusVcaModule ("Bus Comp"): SSL 4000 G-Series Bus Compressor
//      (Threshold, stepped Attack [0.1, 0.3, 1, 3, 10, 30 ms], stepped Release
//       [0.1, 0.3, 0.6, 1.2 s, Auto], stepped Ratio [2:1, 4:1, 10:1], Make-Up 0..20 dB).

class ClassicVcaModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        // dbx 160A spec: max output +24 dBu; THD < 0.2% at 1 kHz with any compression up to 40 dB.
        outputRail = VoxalistSignalLevel::railForMaxOutputDbu (24.0f);
        rmsCoeff = 1.0f - std::exp (-1.0f / (rmsSeconds * (float) sampleRate));
        dcBlock = (float) std::exp (-juce::MathConstants<double>::twoPi * 5.0 / sampleRate);

        thresholdSmoothed.reset (sampleRate, 0.02);
        outputSmoothed.reset (sampleRate, 0.02);
        overEasyBlend.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        reset();
    }

    void reset()
    {
        scHpf.reset();
        meanSquare = powerFloor;
        dc.fill (0.0f);
        gainReductionDb = 0.0f;
        thresholdSmoothed.setCurrentAndTargetValue (thresholdSmoothed.getTargetValue());
        outputSmoothed.setCurrentAndTargetValue (outputSmoothed.getTargetValue());
        overEasyBlend.setCurrentAndTargetValue (overEasyBlend.getTargetValue());
    }

    // Exact dbx 160A front panel: Threshold, Compression (Ratio), Output Gain, OverEasy switch.
    void setParameters (float thresholdDbIn, float compressionRatioIn, float outputDbIn, bool overEasyOn)
    {
        thresholdSmoothed.setTargetValue (juce::jlimit (-48.0f, 0.0f, thresholdDbIn));
        ratio = juce::jlimit (1.0f, 20.0f, compressionRatioIn);
        slope = 1.0f - 1.0f / ratio;
        outputSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-20.0f, 20.0f, outputDbIn)));
        overEasyBlend.setTargetValue (overEasyOn ? 1.0f : 0.0f);
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    float getGainReductionDb() const noexcept { return gainReductionDb; }

    // key: external sidechain (2 channels from keyOffset), or nullptr to detect on the input.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float thresh = thresholdSmoothed.getNextValue();
            const float outGain = outputSmoothed.getNextValue();
            const float oe = overEasyBlend.getNextValue();

            const float dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] : left[i]);
            const float dr = scHpf.process (1, key != nullptr ? key[1][keyOffset + i] : (right != nullptr ? right[i] : left[i]));
            meanSquare = juce::jmax (meanSquare + rmsCoeff * (0.5f * (dl * dl + dr * dr) - meanSquare), powerFloor);
            const float l = left[i];
            const float r = right != nullptr ? right[i] : l;

            const float levelDb = dbPerNeper * std::log (meanSquare);
            const float overDb = levelDb - thresh;

            const float hardGr = overDb > 0.0f ? slope * overDb : 0.0f;
            const float softGr = slope * diodeKneeScaleDb * wOfExp (overDb / diodeKneeScaleDb + anchorOffset);
            gainReductionDb = hardGr + oe * (softGr - hardGr);

            // Blackmer VCA -> its gain stage's harmonics -> Output Gain -> output line driver.
            const float g = juce::Decibels::decibelsToGain (-gainReductionDb);
            left[i] = VoxalistSignalLevel::lineDriverRail (vcaStage (l * g, 0) * outGain, outputRail);
            if (right != nullptr)
            {
                right[i] = VoxalistSignalLevel::lineDriverRail (vcaStage (r * g, 1) * outGain, outputRail);
            }
        }
    }

private:
    // After the VCA, before Output (fitted to Waves dbx-160, whose H2 falls as reduction lowers the
    // VCA's output but not with its Output knob): H2 ~-70 dBc and H3 ~-78 dBc on loud signals, easing
    // off below ~-35 dBFS; x + h2 x^2 / (1 + |x| / c2) (DC-blocked) + h3 x |x| / (1 + |x| / c3).
    float vcaStage (float x, int ch) noexcept
    {
        const auto ax = std::abs (x);
        const auto even = 0.0387131f * x * x / (1.0f + ax / 0.021674f);
        dc[(size_t) ch] = even + (dc[(size_t) ch] - even) * dcBlock;
        return x + even - dc[(size_t) ch] + 0.0108669f * x * ax / (1.0f + ax / 0.196251f);
    }

    static float wOfExp (float t) noexcept
    {
        if (t < -20.0f) return std::exp (t);
        auto u = t < 1.0f ? t - 0.5f * std::log1p (std::exp (t)) : std::log (t - std::log (t));
        for (int k = 0; k < 4; ++k)
        {
            const auto w = std::exp (u);
            u -= (w + u - t) / (w + 1.0f);
        }
        return std::exp (u);
    }

    static constexpr float dbPerNeper = 4.3429448f;
    static constexpr float diodeKneeScaleDb = 3.81f;
    static constexpr float anchorOffset = 0.32663f;
    static constexpr float powerFloor = 1.0e-12f;

    static constexpr float rmsSeconds = 0.03608f;

    double sampleRate = 48000.0;
    float ratio = 4.0f, slope = 0.75f, outputRail = 1.5f;
    float rmsCoeff = 0.001f, dcBlock = 0.999f;
    float meanSquare = powerFloor, gainReductionDb = 0.0f;
    std::array<float, 2> dc {};
    juce::SmoothedValue<float> thresholdSmoothed { -20.0f }, outputSmoothed { 1.0f }, overEasyBlend { 0.0f };
    SidechainHighPass scHpf;
};

// SSL 4000 G bus compressor behaviour fitted black-box to Waves SSLComp (Tools/CompReference):
//  * detector: the rectified stereo sum (|L| + |R|) / 2 through a fast level-domain charge / hold
//    (a sine reads below its peak, a square at it), clamped at the 0 dBFS ceiling; |x| is the true
//    (inter-sample) peak, so a loud high tone at 44.1 kHz doesn't beat with the sample grid;
//  * static curve per ratio: its own knee position, slope + steepening with level through a quadratic
//    knee (2:1 starts very soft and keeps steepening, 10:1 is a near-hard 0.9 dB per dB);
//  * Threshold = the sine peak (dBFS) where 4:1 reaches 1 dB of reduction (SSLComp Thresh 0 = -24.3);
//  * gain smoothing in dB like the SSL's timing capacitor: attack charges it only while the target is above it,
//    release always discharges it, so the held reduction settles at target x release / (attack + release) -
//    a slow attack holds less (30 ms ~40 % less on a steady tone), a long release more (SSLComp does both);
//    Auto = two capacitors in series: the fast one discharges into a slow one that charges while the signal
//    stays loud and leaks slowly, so short hits recover fast and held notes keep their reduction.
class VintageBusVcaModule
{
public:
    struct Voicing
    {
        float thrOffsetDb;                       // detector threshold - Threshold control
        std::array<float, 3> slope, curve, kneeDb; // per ratio 2:1 / 4:1 / 10:1: GR = slope k + curve k^2 / 2
        float ceilingDb;                         // detector clamp (peak dBFS)
        float detAttackSec, detReleaseSec;       // level-domain charge / hold on the rectified sum
        float rectAsym;                          // rectifier lean: |x| + rectAsym x (its ripple at f -> H2)
        std::array<float, 6> attackSec;          // switch 0.1 / 0.3 / 1 / 3 / 10 / 30 ms
        std::array<float, 4> releaseSec;         // switch 0.1 / 0.3 / 0.6 / 1.2 s
        float autoFastSec, autoSlowSec, autoChargeSec;
        std::array<float, 3> ratioThrDb;         // per ratio: where its knee sits relative to 4:1's (10:1 starts ~2 dB later)
        std::array<float, 3> ratioAttackScale, ratioReleaseScale; // per ratio x the switch's times (SSLComp: higher ratios
                                                 // charge faster, so a slow attack holds more at 10:1 than at 2:1)
    };

    static constexpr Voicing sslVoicing { -0.7786f, { 0.74606f, 0.75505f, 0.92230f }, { -0.006671f, 0.001099f, -0.000425f }, { 31.6450f, 4.6798f, 0.7168f },
        0.1041f, 0.0000213f, 0.000088f, 0.00101f,
        { 0.000017f, 0.000044f, 0.001702f, 0.003634f, 0.012321f, 0.039626f }, { 0.08277f, 0.12171f, 0.26149f, 0.55811f },
        0.05643f, 4.9628f, 0.72091f, { -1.105f, 0.0f, 3.633f }, { 1.373f, 1.0f, 0.318f }, { 0.893f, 1.0f, 0.987f } };

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        // SSL Bus Compressor (SSL's current reissue of the G-bus) spec: max output +27.5 dBu at 1% THD,
        // 0.004% THD+N at 0 dBu with compression in.
        outputRail = VoxalistSignalLevel::railForMaxOutputDbu (27.5f);
        makeupSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        setVoicing (v);
        reset();
    }

    void reset()
    {
        scHpf.reset();
        env = 0.0f;
        truePeak = {};
        fastEnvDb = slowEnvDb = gainReductionDb = 0.0f;
        makeupSmoothed.setCurrentAndTargetValue (makeupSmoothed.getTargetValue());
    }

    // The fit (Tools/CompReference) drives this directly.
    void setVoicing (const Voicing& nv) noexcept
    {
        v = nv;
        detAttackCoeff = coeff (v.detAttackSec);
        detReleaseCoeff = coeff (v.detReleaseSec);
        ceiling = juce::Decibels::decibelsToGain (v.ceilingDb);
        autoFastCoeff = coeff (v.autoFastSec);
        autoSlowCoeff = coeff (v.autoSlowSec);
        autoChargeCoeff = coeff (v.autoChargeSec);
        lastAttack = lastRelease = -1;
    }

    // Exact SSL 4000 G Bus Compressor controls:
    // attackIndex: 0..5 -> { 0.1, 0.3, 1, 3, 10, 30 } ms
    // releaseIndex: 0..4 -> { 0.1s, 0.3s, 0.6s, 1.2s, Auto }
    // ratioIndex: 0..2 -> { 2:1, 4:1, 10:1 }
    void setParameters (float thresholdDbIn, int attackIndex, int releaseIndex, int ratioIndex, float makeupDbIn)
    {
        const auto newRatio = (size_t) juce::jlimit (0, 2, ratioIndex);
        if (newRatio != ratioIdx) { ratioIdx = newRatio; lastAttack = lastRelease = -1; }
        thresholdDb = juce::jlimit (-48.0f, 4.0f, thresholdDbIn) + v.thrOffsetDb + v.ratioThrDb[ratioIdx];

        if (const int a = juce::jlimit (0, 5, attackIndex); a != lastAttack)
        {
            lastAttack = a;
            attackCoeff = coeff (v.attackSec[(size_t) a] * v.ratioAttackScale[ratioIdx]);
        }
        const int relIdx = juce::jlimit (0, 4, releaseIndex);
        autoRelease = relIdx == 4;
        if (! autoRelease && relIdx != lastRelease)
        {
            lastRelease = relIdx;
            manualReleaseCoeff = coeff (v.releaseSec[(size_t) relIdx] * v.ratioReleaseScale[ratioIdx]);
        }

        makeupSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (0.0f, 20.0f, makeupDbIn)));
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    float getGainReductionDb() const noexcept { return gainReductionDb; }

    // key: external sidechain (2 channels from keyOffset), or nullptr to detect on the input.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;
        const auto slope = v.slope[ratioIdx], curve = v.curve[ratioIdx], kneeDb = v.kneeDb[ratioIdx];

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float makeup = makeupSmoothed.getNextValue();
            const float l = left[i];
            const float r = right != nullptr ? right[i] : l;

            const float dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] : l);
            const float dr = stereo ? scHpf.process (1, key != nullptr ? key[1][keyOffset + i] : r) : dl;
            const float rect = 0.5f * (truePeak[0].process (dl) + truePeak[1].process (dr) + v.rectAsym * (dl + dr));
            env += (rect > env ? detAttackCoeff : detReleaseCoeff) * (rect - env);
            const float over = juce::Decibels::gainToDecibels (juce::jmin (env, ceiling), -120.0f) - thresholdDb;

            float k = 0.0f;
            if (over >= 0.5f * kneeDb)       k = over;
            else if (over > -0.5f * kneeDb) { const float t = over + 0.5f * kneeDb; k = t * t / (2.0f * kneeDb); }
            const float targetGr = slope * k + 0.5f * curve * k * k;

            if (autoRelease)
            {
                fastEnvDb += attackCoeff * juce::jmax (0.0f, targetGr - fastEnvDb) - autoFastCoeff * (fastEnvDb - slowEnvDb);
                slowEnvDb += autoChargeCoeff * juce::jmax (0.0f, fastEnvDb - slowEnvDb) - autoSlowCoeff * slowEnvDb;
                gainReductionDb = fastEnvDb;
            }
            else
            {
                gainReductionDb += attackCoeff * juce::jmax (0.0f, targetGr - gainReductionDb) - manualReleaseCoeff * gainReductionDb;
                fastEnvDb = slowEnvDb = gainReductionDb;
            }

            const float g = juce::Decibels::decibelsToGain (-gainReductionDb) * makeup;
            left[i] = VoxalistSignalLevel::lineDriverRail (l * g, outputRail);
            if (right != nullptr)
            {
                right[i] = VoxalistSignalLevel::lineDriverRail (r * g, outputRail);
            }
        }
    }

private:
    float coeff (double seconds) const noexcept { return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate))); }

    double sampleRate = 48000.0;
    Voicing v = sslVoicing;
    bool autoRelease = true;
    size_t ratioIdx = 1;
    int lastAttack = -1, lastRelease = -1;
    float thresholdDb = -18.0f, outputRail = 2.2f, ceiling = 1.0f;
    float detAttackCoeff = 1.0f, detReleaseCoeff = 0.01f, attackCoeff = 0.02f, manualReleaseCoeff = 0.003f;
    float autoFastCoeff = 0.005f, autoSlowCoeff = 0.0004f, autoChargeCoeff = 0.0001f;
    float env = 0.0f, fastEnvDb = 0.0f, slowEnvDb = 0.0f, gainReductionDb = 0.0f;
    std::array<TruePeak, 2> truePeak {};
    juce::SmoothedValue<float> makeupSmoothed { 1.0f };
    SidechainHighPass scHpf;
};
