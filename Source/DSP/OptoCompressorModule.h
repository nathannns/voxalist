#pragma once

#include <JuceHeader.h>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "2A Opto" (Logic Pro Vintage Opto = Teletronix LA-2A Tube Optical Leveler) and
// "3A Opto" (UREI LA-3A Solid-State Optical Leveler).
//
// Exposes ONLY the authentic Teletronix LA-2A / UREI LA-3A hardware controls:
//   * Gain (0..100 dial, calibrated so 32.0 = 0.0 dB unity, matching hardware!)
//   * Peak Reduction (0..100 dial, electroluminescent sidechain drive)
//   * Limit (Compress vs Limit toggle)
//   * R37 / HF Contour (0..100 trimmer screw, flat at 0, HF sidechain emphasis CW)
//
// Physical circuit distinction:
//   * LA-2A (tube2A): ~10 ms attack, long 0.5-5.0 s T4 memory tail, HA-100X iron
//     + 12AX7 asymmetric H2 tube amp + 12BH7 follower + UTC A-24 output iron.
//   * LA-3A (solid3A): ~2.2 ms brisker solid-state luminescent driver attack,
//     tighter 0.35-2.8 s release tail, discrete Class-AB transistor amp + LO-1173
//     output autoformer (+0.9 dB 1.8 kHz midrange presence forwardness).
class OptoCompressorModule
{
public:
    enum class Variant { tube2A, solid3A };

    explicit OptoCompressorModule (Variant v = Variant::tube2A) : variant (v) {}

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        const bool is3A = (variant == Variant::solid3A);

        inIronL.prepare (sampleRate, is3A ? 38.0 : 30.0, is3A ? 21000.0 : 20000.0);
        inIronR.prepare (sampleRate, is3A ? 38.0 : 30.0, is3A ? 21000.0 : 20000.0);
        outIronL.prepare (sampleRate, is3A ? 35.0 : 25.0, is3A ? 20000.0 : 18500.0);
        outIronR.prepare (sampleRate, is3A ? 35.0 : 25.0, is3A ? 20000.0 : 18500.0);

        midContour3AL.set (TptSvf::Mode::bell, sampleRate, 1850.0, 0.80, 0.90);
        midContour3AR.set (TptSvf::Mode::bell, sampleRate, 1850.0, 0.80, 0.90);
        // Hardware gain is calibrated at 1 kHz: take the LO-1173 contour's 1 kHz lift back out
        // of the makeup so Gain 32 is exactly unity there.
        contourTrim = is3A ? juce::Decibels::decibelsToGain (
                                 (float) -TptSvf::magnitudeDb (TptSvf::Mode::bell, sampleRate, 1850.0, 0.80, 0.90, 1000.0))
                           : 1.0f;

        const auto coeff = [this] (double seconds)
        {
            return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate)));
        };
        attackCoeff = coeff (is3A ? 0.0022 : 0.010);
        fastReleaseCoeff = coeff (is3A ? 0.030 : 0.048);
        slowChargeCoeff = coeff (is3A ? 1.1 : 1.5);
        glowDecay = (float) std::exp (-1.0 / ((is3A ? 0.012 : 0.020) * sampleRate));

        makeupSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        reset();
    }

    void reset()
    {
        inIronL.reset();
        inIronR.reset();
        outIronL.reset();
        outIronR.reset();
        midContour3AL.reset();
        midContour3AR.reset();
        emphasisFilter.reset();
        scHpf.reset();
        fast = 0.0f;
        slow = 0.0f;
        glow = 0.0f;
        gain = 1.0f;
        makeupSmoothed.setCurrentAndTargetValue (makeupSmoothed.getTargetValue());
    }

    // gainDial & peakReduction: 0..100 hardware dials (Gain 32.0 == 0.0 dB unity).
    void setParameters (float gainDial, float peakReduction, bool limitMode, float emphasisDial)
    {
        const auto pr = juce::jlimit (0.0f, 100.0f, peakReduction);
        sideChainOn = pr > 0.05f;
        thresholdDb = -2.0f - 0.44f * pr;

        const bool is3A = (variant == Variant::solid3A);
        ratio = limitMode ? (is3A ? 10.0f : 12.0f) : (is3A ? 2.6f : 3.0f);
        kneeDb = limitMode ? 5.0f : (is3A ? 11.0f : 14.0f);

        const auto emphDb = 10.0 * (double) juce::jlimit (0.0f, 1.0f, emphasisDial * 0.01f);
        if (std::abs (emphDb - lastEmphasisDb) > 0.02)
        {
            lastEmphasisDb = emphDb;
            emphasisFilter.set (TptSvf::Mode::highShelf, sampleRate, 1600.0, 0.707, emphDb);
        }

        // Hardware Gain 0..100 dial: 0 -> -16 dB, 32 -> 0.0 dB unity, 100 -> +34 dB.
        const float gainDb = (juce::jlimit (0.0f, 100.0f, gainDial) - 32.0f) * 0.5f;
        makeupSmoothed.setTargetValue (juce::Decibels::decibelsToGain (gainDb));
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    float getGainReductionDb() const noexcept { return fast; }

    // key: external sidechain (2 channels from keyOffset), or nullptr to detect on the input.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;
        const bool is3A = (variant == Variant::solid3A);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto makeup = makeupSmoothed.getNextValue() * contourTrim;

            auto l = inIronL.process (left[i], 1.04f);
            auto r = stereo ? inIronR.process (right[i], 1.04f) : l;

            l *= gain;
            r *= gain;

            const auto dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] * gain : l);
            const auto dr = stereo ? scHpf.process (1, key != nullptr ? key[1][keyOffset + i] * gain : r) : dl;
            const auto monoTap = std::abs (dl) >= std::abs (dr) ? dl : dr;
            const auto emphasizedTap = (float) emphasisFilter.process ((double) monoTap);
            glow = juce::jmax (std::abs (emphasizedTap), glow * glowDecay);

            float target = 0.0f;
            if (sideChainOn && glow > 1.0e-7f)
            {
                const auto inputDb = juce::Decibels::gainToDecibels (glow, -140.0f) + fast;
                target = (1.0f - 1.0f / ratio) * softKnee (inputDb - thresholdDb);
            }

            if (target > fast)
            {
                fast += attackCoeff * (target - fast);
            }
            else
            {
                fast += fastReleaseCoeff * (juce::jmax (target, slow) - fast);
            }

            if (0.5f * fast > slow)
            {
                slow += slowChargeCoeff * (0.5f * fast - slow);
            }
            else
            {
                slow -= slowReleaseCoeff() * (slow - 0.5f * target);
            }

            fast = juce::jmax (fast, slow);
            gain = juce::Decibels::decibelsToGain (-juce::jmin (fast, 40.0f));

            if (is3A)
            {
                l = (float) midContour3AL.process ((double) outputStage3A (l, outIronL)) * makeup;
                if (right != nullptr)
                {
                    r = (float) midContour3AR.process ((double) outputStage3A (r, outIronR)) * makeup;
                }
            }
            else
            {
                l = outputStage2A (l, outIronL) * makeup;
                if (right != nullptr)
                {
                    r = outputStage2A (r, outIronR) * makeup;
                }
            }

            left[i] = l;
            if (right != nullptr)
            {
                right[i] = r;
            }
        }
    }

private:
    class Transformer
    {
    public:
        void prepare (double sr, double fluxHz, double topHz)
        {
            fluxCoeff = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * fluxHz / sr);
            topCoeff = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * topHz / sr);
            reset();
        }

        void reset() noexcept { lp = 0.0f; top = 0.0f; }

        float process (float x, float drive) noexcept
        {
            lp = (1.0f - fluxCoeff) * x + fluxCoeff * lp;
            const auto y = std::tanh (lp * drive) / drive + (x - lp);
            top = (1.0f - topCoeff) * y + topCoeff * top;
            return top;
        }

    private:
        float fluxCoeff = 0.0f, topCoeff = 0.0f, lp = 0.0f, top = 0.0f;
    };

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
        const bool is3A = (variant == Variant::solid3A);
        const auto memory = juce::jlimit (0.0f, 1.0f, slow / 8.0f);
        const double baseSec = is3A ? 0.35 : 0.50;
        const double spanSec = is3A ? 2.45 : 4.20;
        return (float) (1.0 - std::exp (-1.0 / ((baseSec + spanSec * memory) * sampleRate)));
    }

    // Knees in digital units of the VoxalistSignalLevel contract (0 dBFS = +22 dBu), fitted so
    // 1 kHz THD at Gain 32 meets the published specs:
    //   LA-2A (UA spec): max output +16 dBm at 1% THD, 0.25% typical at +10 dBm.
    //   LA-3A (UREI spec): "capable of +24 dBm output" -> 1% THD at +24 dBu.
    static constexpr float knee2A = 1.739f, rail2A = 2.173f, knee3A = 3.503f;

    static float outputStage2A (float x, Transformer& iron) noexcept
    {
        const auto k = x / knee2A;
        const auto bias = k > 0.0f ? 0.80f : 1.0f;
        const auto y = rail2A * std::tanh ((knee2A * std::tanh (k * bias) / bias) / rail2A);
        return iron.process (y, 1.07f);
    }

    static float outputStage3A (float x, Transformer& iron) noexcept
    {
        // Discrete Class-AB transistor stage into LO-1173 output autoformer.
        const auto k = x / knee3A;
        const auto y = knee3A * (std::tanh (k) + 0.015f * k * k * k / (1.0f + k * k));
        return iron.process (y, 1.12f);
    }

    Variant variant;
    double sampleRate = 48000.0;
    double lastEmphasisDb = -1.0;
    bool sideChainOn = false;
    float thresholdDb = -18.0f, ratio = 3.0f, kneeDb = 14.0f;
    float attackCoeff = 0.01f, fastReleaseCoeff = 0.005f, slowChargeCoeff = 0.001f;
    float fast = 0.0f, slow = 0.0f, gain = 1.0f, glow = 0.0f, glowDecay = 0.999f, contourTrim = 1.0f;

    Transformer inIronL, inIronR, outIronL, outIronR;
    TptSvf emphasisFilter, midContour3AL, midContour3AR;
    SidechainHighPass scHpf;
    juce::SmoothedValue<float> makeupSmoothed { 1.0f };
};
