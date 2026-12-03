#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "Opto 2A" / "Opto 3A": Teletronix LA-2A and UREI LA-3A behaviour voiced after Waves CLA-2A and
// CLA-3A, fitted black-box to their renders (Tools/CompReference). One circuit, two models: each has
// its measured dial Laws (Gain, Peak Reduction) and a fitted Voicing:
//  * Peak Reduction -> threshold law; Compress / Limit curves (Limit steepens with level up to a
//    reduction ceiling);
//  * the T4 cell: attack, fast release and a slow memory; detection is rectified and held by the
//    panel's glow, so it ripples on bass like the original (bass gets gritty when squashed);
//  * sidechain: an emphasised path (high shelf, the HF emphasis) plus a flat path that Hi Freq mixes
//    in, then a low-pass. 2A: the flat path adds to the emphasis (more overall sensitivity, less HF
//    bias); 3A: Hi Freq crossfades emphasis -> flat (0 = most HF bias, 100 = flat, 1 kHz unchanged);
//  * output: harmonics that follow the output level (H2 and H3 rising ~1 dB per dB, easing off near
//    0 dBFS); 2A at every frequency, 3A only from the iron's low-passed flux (clean mids and highs);
//    then a high shelf (2A: slight dip, 3A: +1.4 dB at 20 kHz).
//
// Controls: Gain, Peak Reduction (2A 0..100, 3A 0..10 like the hardware), Limit, Hi Freq (0..100).
class OptoCompressorModule
{
public:
    struct Voicing
    {
        float thrBase;                         // threshold (detector peak dB) at Peak Reduction 50
        float compSlope, compKneeDb;
        float limSlope, limCurve, limKneeDb;   // Limit: slope grows by limCurve per dB over
        float maxGrDb;                         // reduction ceiling
        float attackSec, fastReleaseSec, glowDecaySec;
        float memoryShare, memoryChargeSec, memoryReleaseSec, memoryReleaseSpanSec, memorySatDb;
        float emphHz, emphDb;                  // sidechain emphasised path: high shelf
        float flatPerHf, flatPerHf2;           // flat path gain = a hf + b hf^2 (hf 0..100)
        float scLowPassHz;
        float h2, c2, h3, c3;                  // output harmonics: x + h2 x s2(x) + h3 x |s3(x)|, s(x) = x / (1 + |x| / c)
        float outShelfHz, outShelfDb;
        float emphFade;                        // emphasised path gain = 1 - emphFade x flat path gain
        float ironHz;                          // > 0: harmonics come from the flux (one-pole low-pass at ironHz)
        // The cell's speed follows its light (all 0 = fixed speeds): attack x 10^(attackCurve x error / 20),
        // error = how far the reduction is below its target in dB (the output's overshoot lights the cell);
        // fast release x 10^(releaseCurve x reduction / 20) (a brightly lit cell lets go faster, so bass
        // ripple grows with the reduction); memoryAdd x the slow memory adds to the target (the creep).
        float attackCurve, releaseCurve, memoryAdd;
    };

    // Dial laws measured at 1 kHz every dialMax / 20: where 1 dB of reduction starts, relative to the
    // dial's middle, and the Gain dial's gain (shifted so unityDial is 0 dB).
    struct Laws
    {
        float dialMax, unityDial;
        std::array<float, 21> peakReductionDb, gainDb;
    };

    enum class Model { la2a, la3a };

    // CLA-2A: Peak Reduction is an audio taper (below ~38 it never reaches a real signal; 2 dB per step
    // below 50, 0.6 to 75, 0.3 above); Gain an audio taper, 32 = unity like the LA-2A dial.
    static constexpr Laws la2aLaws { 100.0f, 32.0f,
        { 98.0f, 88.2f, 78.4f, 68.6f, 58.8f, 49.0f, 39.2f, 29.4f, 19.6f, 9.8f, 0.0f,
          -3.1f, -6.2f, -9.3f, -12.4f, -15.5f, -17.1f, -18.6f, -20.3f, -21.9f, -23.5f },
        { -51.35f, -43.15f, -34.95f, -26.50f, -18.05f, -10.30f, -2.55f, 2.95f, 8.46f, 12.66f, 16.87f,
          20.78f, 24.70f, 27.21f, 29.72f, 31.73f, 33.74f, 34.49f, 35.25f, 37.00f, 38.76f } };

    // CLA-3A: Peak Reduction 10 dB per step at the bottom easing to 2 near 10 (0 = no reduction at all);
    // Gain linear, 5 dB per step, unity at 4.08.
    static constexpr Laws la3aLaws { 10.0f, 4.078f,
        { 49.41f, 44.38f, 39.35f, 34.33f, 29.32f, 24.31f, 19.30f, 13.76f, 8.19f, 4.09f, 0.0f,
          -3.25f, -6.49f, -8.81f, -11.10f, -13.15f, -15.20f, -16.76f, -18.30f, -19.25f, -20.20f },
        { -20.39f, -17.89f, -15.39f, -12.89f, -10.39f, -7.89f, -5.39f, -2.89f, -0.39f, 2.11f, 4.61f,
          7.11f, 9.61f, 12.11f, 14.61f, 17.11f, 19.61f, 22.11f, 24.61f, 27.11f, 29.61f } };

    // Fitted to Waves CLA-2A / CLA-3A (Tools/CompReference/README.md).
    static constexpr Voicing claVoicing { -15.1156f, 0.6230f, 7.286f, 0.6941f, 0.00505f, 0.384f, 421.046f,
        0.00317f, 0.19953f, 0.00006f, 0.2835f, 0.1887f, 1.4242f, 56.0796f, 1653.508f,
        2480.6f, 7.474f, 0.017567f, 0.00011387f, 12249.3f,
        0.0235f, 0.522f, 0.0389f, 0.539f, 5000.0f, -0.60f, 0.0f, 0.0f, 0.0f, 0.6235f, 0.7780f };
    static constexpr Voicing cla3aVoicing { -19.5019f, 0.7731f, 0.358f, 0.7449f, 0.01558f, 0.086f, 91.906f,
        0.00778f, 0.18747f, 0.00002f, 0.2512f, 1.3490f, 3.6993f, 0.4220f, 388.611f,
        2856.1f, 9.352f, 0.022191f, -0.00012471f, 19187.0f,
        0.034868f, 1.0341f, 0.181188f, 1.1182f, 11524.2f, 1.354f, 1.0f, 28.31f,
        0.6360f, 0.8346f, 0.3493f };   // opto_fit 3a joint 11-29: cell speeds; heavy-GR H3 1.6 dB rms

    explicit OptoCompressorModule (Model m = Model::la2a) noexcept
        : laws (m == Model::la3a ? la3aLaws : la2aLaws), v (m == Model::la3a ? cla3aVoicing : claVoicing) {}

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        makeupSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        dcBlock = (float) std::exp (-juce::MathConstants<double>::twoPi * 5.0 / sampleRate);
        outputRail = VoxalistSignalLevel::railForMaxOutputDbu (30.0f);
        setVoicing (v);
        reset();
    }

    void reset()
    {
        for (auto& f : emphasis) f.reset();
        for (auto& f : scLowPass) f.reset();
        for (auto& f : outShelf) f.reset();
        for (auto& c : character) c = Character {};
        scHpf.reset();
        fast = slow = glow = 0.0f;
        gain = 1.0f;
        makeupSmoothed.setCurrentAndTargetValue (makeupSmoothed.getTargetValue());
    }

    // The fit (Tools/CompReference) drives this directly.
    void setVoicing (const Voicing& newVoicing) noexcept
    {
        v = newVoicing;
        attackCoeff = coeff (v.attackSec);
        fastReleaseCoeff = coeff (v.fastReleaseSec);
        slowChargeCoeff = coeff (v.memoryChargeSec);
        glowDecay = (float) std::exp (-1.0 / (v.glowDecaySec * sampleRate));
        emphasis[0].set (TptSvf::Mode::highShelf, sampleRate, v.emphHz, 0.707, v.emphDb);
        emphasis[1].copyCoefficients (emphasis[0]);
        scLowPass[0].set (TptSvf::Mode::lowPass, sampleRate, v.scLowPassHz, 0.707);
        scLowPass[1].copyCoefficients (scLowPass[0]);
        outShelf[0].set (TptSvf::Mode::highShelf, sampleRate, v.outShelfHz, 0.707, v.outShelfDb);
        outShelf[1].copyCoefficients (outShelf[0]);
        fluxCoeff = v.ironHz > 0.0f ? (float) std::exp (-juce::MathConstants<double>::twoPi * v.ironHz / sampleRate) : 0.0f;
        attackCurveNp = v.attackCurve * dbToNp;
        releaseCurveNp = v.releaseCurve * dbToNp;
        lastPr = lastHf = -1.0f;
    }

    // gainDial & peakReduction: 0..dialMax (the model's Laws); hiFreq 0..100.
    void setParameters (float gainDial, float peakReduction, bool limitMode, float hiFreq)
    {
        const auto pr = juce::jlimit (0.0f, laws.dialMax, peakReduction);
        sideChainOn = pr > 0.0005f * laws.dialMax;
        if (! juce::exactlyEqual (pr, lastPr))
        {
            lastPr = pr;
            thresholdDb = v.thrBase + lookup (laws.peakReductionDb, pr);
        }
        limit = limitMode;
        slope = limit ? v.limSlope : v.compSlope;
        kneeDb = limit ? v.limKneeDb : v.compKneeDb;

        const auto hf = juce::jlimit (0.0f, 100.0f, hiFreq);
        if (! juce::exactlyEqual (hf, lastHf))
        {
            lastHf = hf;
            flatGain = v.flatPerHf * hf + v.flatPerHf2 * hf * hf;
            emphGain = juce::jmax (0.0f, 1.0f - v.emphFade * flatGain);
        }

        makeupSmoothed.setTargetValue (juce::Decibels::decibelsToGain (lookup (laws.gainDb, gainDial) - lookup (laws.gainDb, laws.unityDial)));
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    float getGainReductionDb() const noexcept { return fast; }

    // key: external sidechain (2 channels from keyOffset), or nullptr to detect on the input.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto makeup = makeupSmoothed.getNextValue();

            auto l = left[i] * gain;
            auto r = (stereo ? right[i] : left[i]) * gain;

            // Feedback detection: the emphasised path plus the flat path Hi Freq mixes in, low-passed, rectified.
            const auto dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] * gain : l);
            const auto dr = stereo ? scHpf.process (1, key != nullptr ? key[1][keyOffset + i] * gain : r) : dl;
            const auto sl = (float) scLowPass[0].process (emphGain * emphasis[0].process ((double) dl) + (double) (flatGain * dl));
            const auto sr = stereo ? (float) scLowPass[1].process (emphGain * emphasis[1].process ((double) dr) + (double) (flatGain * dr)) : sl;
            glow = juce::jmax (juce::jmax (std::abs (sl), std::abs (sr)), glow * glowDecay);

            float target = 0.0f;
            if (sideChainOn && glow > 1.0e-7f)
            {
                const auto over = juce::Decibels::gainToDecibels (glow, -140.0f) + fast - thresholdDb;
                const auto k = softKnee (over);
                target = slope * k + (limit ? 0.5f * v.limCurve * k * k : 0.0f);
                target = v.maxGrDb * std::tanh (target / v.maxGrDb); // soft ceiling
            }

            const auto error = target + v.memoryAdd * slow - fast;
            if (error > 0.0f)
                fast += juce::jmin (1.0f, attackCoeff * std::exp (attackCurveNp * error)) * error;
            else
                fast += juce::jmin (1.0f, fastReleaseCoeff * std::exp (releaseCurveNp * fast)) * (juce::jmax (target, slow) - fast);

            if (v.memoryShare * fast > slow)
                slow += slowChargeCoeff * (v.memoryShare * fast - slow);
            else
                slow -= slowReleaseCoeff() * (slow - v.memoryShare * target);

            fast = juce::jmax (fast, slow);
            gain = juce::Decibels::decibelsToGain (-fast);

            left[i] = output (l * makeup, 0);
            if (right != nullptr)
                right[i] = output (r * makeup, 1);
        }
    }

private:
    struct Character
    {
        float dc = 0.0f, flux = 0.0f;
    };

    float output (float x, int ch) noexcept
    {
        auto& c = character[(size_t) ch];
        auto s = x;
        if (v.ironHz > 0.0f)
            s = c.flux = (1.0f - fluxCoeff) * x + fluxCoeff * c.flux;
        const auto even = v.h2 * s * (s / (1.0f + std::abs (s) / v.c2));
        c.dc = even + (c.dc - even) * dcBlock;
        const auto y = x + (even - c.dc) + v.h3 * s * std::abs (s) / (1.0f + std::abs (s) / v.c3);
        return (float) outShelf[(size_t) ch].process ((double) VoxalistSignalLevel::lineDriverRail (y, outputRail));
    }

    float softKnee (float overDb) const noexcept
    {
        const auto half = 0.5f * kneeDb;
        if (overDb <= -half) return 0.0f;
        if (overDb >= half)  return overDb;
        const auto t = overDb + half;
        return t * t / (2.0f * kneeDb);
    }

    float slowReleaseCoeff() const noexcept
    {
        const auto memory = juce::jlimit (0.0f, 1.0f, slow / v.memorySatDb);
        return coeff (v.memoryReleaseSec + v.memoryReleaseSpanSec * memory);
    }

    float coeff (double seconds) const noexcept { return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate))); }

    float lookup (const std::array<float, 21>& table, float dial) const noexcept
    {
        const auto x = juce::jlimit (0.0f, laws.dialMax, dial) * 20.0f / laws.dialMax;
        const auto i = juce::jmin (19, (int) x);
        return table[(size_t) i] + (x - (float) i) * (table[(size_t) i + 1] - table[(size_t) i]);
    }

    double sampleRate = 48000.0;
    const Laws& laws;
    Voicing v;
    bool sideChainOn = false, limit = false;
    float lastPr = -1.0f, lastHf = -1.0f, thresholdDb = -18.0f, slope = 0.75f, kneeDb = 10.0f, flatGain = 0.0f, emphGain = 1.0f, fluxCoeff = 0.0f;
    float attackCoeff = 0.01f, fastReleaseCoeff = 0.005f, slowChargeCoeff = 0.001f, attackCurveNp = 0.0f, releaseCurveNp = 0.0f;
    static constexpr float dbToNp = 0.115129255f; // ln 10 / 20
    float fast = 0.0f, slow = 0.0f, gain = 1.0f, glow = 0.0f, glowDecay = 0.999f, dcBlock = 0.999f, outputRail = 3.0f;

    std::array<TptSvf, 2> emphasis, scLowPass, outShelf;
    std::array<Character, 2> character {};
    SidechainHighPass scHpf;
    juce::SmoothedValue<float> makeupSmoothed { 1.0f };
};
