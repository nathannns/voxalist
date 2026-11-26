#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "Black FET" (Logic Pro Studio FET = UREI 1176LN Rev E Blackface) and
// "Silver FET" (Logic Pro Vintage FET = UREI 1176 Rev F/G Silverface).
//
// Exposes ONLY the authentic UREI 1176 hardware front-panel controls:
//   * Input  (-24..+24 dB, drives into the fixed threshold)
//   * Output (-24..+24 dB, post-stage amplifier level)
//   * Attack (1..7 dial, 800 us down to 20 us, 7 fastest)
//   * Release (1..7 dial, 1100 ms down to 50 ms, 7 fastest)
//   * Ratio  (4:1, 8:1, 12:1, 20:1, ALL-Buttons)
//
// Physical circuit distinction:
//   * Blackface (Rev E): Class-A transformer-coupled output amplifier (rich H2
//     even-order warmth, 85 Hz output iron saturation).
//   * Silverface (Rev F/G): Higher-headroom Push-Pull Class-AB BJT output amp +
//     brighter FET sidechain HF response (+1.6 dB above 2.8 kHz) for snappier,
//     edgier transient bite.
class FetCompressorModule
{
public:
    enum class Variant { blackfaceRevE, silverfaceRevF };

    explicit FetCompressorModule (Variant v = Variant::blackfaceRevE) : variant (v) {}

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        const double outTopHz = (variant == Variant::silverfaceRevF) ? 22500.0 : 18500.0;
        const double outFluxHz = (variant == Variant::silverfaceRevF) ? 55.0 : 85.0;

        inputIronL.prepare (sampleRate, 110.0, 21500.0);
        inputIronR.prepare (sampleRate, 110.0, 21500.0);
        outputIronL.prepare (sampleRate, outFluxHz, outTopHz);
        outputIronR.prepare (sampleRate, outFluxHz, outTopHz);
        silverScShelf.set (TptSvf::Mode::highShelf, sampleRate, 2800.0, 0.707, 1.8);

        inputGainSmoothed.reset (sampleRate, 0.02);
        outputGainSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        reset();
    }

    void reset()
    {
        inputIronL.reset();
        inputIronR.reset();
        outputIronL.reset();
        outputIronR.reset();
        silverScShelf.reset();
        scHpf.reset();
        sidechainFast = 0.0f;
        sidechainSlow = 0.0f;
        lastGain = 1.0f;
        inputGainSmoothed.setCurrentAndTargetValue (inputGainSmoothed.getTargetValue());
        outputGainSmoothed.setCurrentAndTargetValue (outputGainSmoothed.getTargetValue());
    }

    void setParameters (float inputDb, float outputDb, float attackDial, float releaseDial, int ratioIndex)
    {
        inputGainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 24.0f, inputDb)));
        outputGainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 24.0f, outputDb)));

        const auto r = ratioTable[(size_t) juce::jlimit (0, 4, ratioIndex)];
        allButtons = (ratioIndex == 4);
        ratio = r.ratio;
        thresholdDb = baseThresholdDb + r.thresholdOffsetDb;
        kneeDb = r.kneeDb;
        plateau = r.plateau;

        const auto aNorm = (juce::jlimit (1.0f, 7.0f, attackDial) - 1.0f) / 6.0f;
        const auto rNorm = (juce::jlimit (1.0f, 7.0f, releaseDial) - 1.0f) / 6.0f;
        auto attackSec = 800.0e-6f * std::pow (20.0f / 800.0f, aNorm);
        auto releaseSec = 1.1f * std::pow (0.05f / 1.1f, rNorm);
        if (allButtons)
        {
            attackSec = attackSec * 3.0f + 0.4e-3f;
            releaseSec *= 0.35f;
        }
        attackCoeff = timeCoefficient (attackSec);
        releaseFastCoeff = timeCoefficient (releaseSec);
        releaseSlowCoeff = timeCoefficient (releaseSec * 4.0f);
        slowWeight = allButtons ? 0.0f : 0.35f;
        channelMod = allButtons ? baseChannelMod * 4.0f : baseChannelMod;
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    float getGainReductionDb() const noexcept
    {
        return -juce::Decibels::gainToDecibels (lastGain, -120.0f);
    }

    // key: external sidechain (2 channels from keyOffset), or nullptr to detect on the input.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;
        const bool isSilver = (variant == Variant::silverfaceRevF);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto inGain = inputGainSmoothed.getNextValue();
            const auto outGain = outputGainSmoothed.getNextValue();

            auto l = inputIronL.process (left[i] * inGain, isSilver ? 0.95f : 1.08f);
            auto r = inputIronR.process ((right != nullptr ? right[i] : left[i]) * inGain, isSilver ? 0.95f : 1.08f);

            const auto g = lastGain;
            l = gainCellProcess (l, g, channelMod);
            r = gainCellProcess (r, g, channelMod);

            {
                // Feedback detector (after the gain cell); an external key is fed forward at the Input knob's gain.
                const auto dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] * inGain : l);
                const auto dr = stereo ? scHpf.process (1, key != nullptr ? key[1][keyOffset + i] * inGain : r) : dl;
                auto detSample = std::abs (dl) >= std::abs (dr) ? dl : dr;
                if (isSilver)
                {
                    detSample = (float) silverScShelf.process ((double) detSample);
                }
                const auto rect = std::abs (detSample);
                float request = 0.0f;
                if (rect > 1.0e-7f)
                {
                    const auto inputDb = juce::Decibels::gainToDecibels (rect, -140.0f) + getGainReductionDb();
                    request = plateau * (1.0f - 1.0f / ratio) * softKnee (inputDb - thresholdDb);
                }
                sidechainFast += (request - sidechainFast) * (request > sidechainFast ? attackCoeff : releaseFastCoeff);
                sidechainSlow += (request - sidechainSlow) * (request > sidechainSlow ? attackCoeff : releaseSlowCoeff);
                const auto cv = sidechainFast * (1.0f - slowWeight) + sidechainSlow * slowWeight;
                lastGain = gainFor (cv);
            }

            if (isSilver)
            {
                // Rev F/G Class-AB push-pull output stage: higher headroom, crisp odd-harmonic snap.
                l = outputIronL.process (pushPullClassAB (l), 0.92f) * outGain;
                r = outputIronR.process (pushPullClassAB (r), 0.92f) * outGain;
            }
            else
            {
                // Rev E Blackface single-ended Class-A preamp into transformer push-pull output.
                l = outputIronL.process (pushPullRevE (classARevE (l)), 1.05f) * outGain;
                r = outputIronR.process (pushPullRevE (classARevE (r)), 1.05f) * outGain;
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

    struct RatioSetting { float ratio, thresholdOffsetDb, kneeDb, plateau; };
    static constexpr std::array<RatioSetting, 5> ratioTable {{
        { 4.0f,  0.0f, 10.0f, 1.0f },
        { 8.0f,  2.0f,  7.0f, 1.0f },
        { 12.0f, 3.5f,  5.0f, 1.0f },
        { 20.0f, 5.0f,  3.0f, 1.0f },
        { 20.0f, -2.5f, 2.0f, 1.08f }
    }};

    float timeCoefficient (float seconds) const noexcept
    {
        return 1.0f - std::exp (-1.0f / juce::jmax (1.0e-6f, seconds * (float) sampleRate));
    }

    float softKnee (float overDb) const noexcept
    {
        const auto half = 0.5f * kneeDb;
        if (overDb <= -half) return 0.0f;
        if (overDb >= half)  return overDb;
        const auto t = overDb + half;
        return t * t / (2.0f * kneeDb);
    }

    static float gainFor (float cv) noexcept
    {
        if (cv <= 0.0f) return 1.0f;
        const auto want = std::exp (-cv * 0.115129255f);
        const auto rNeed = want / juce::jmax (1.0f - want, 1.0e-6f);
        constexpr auto soft = rdsOn * 0.5f;
        const auto z = (rNeed - rdsOn) / soft;
        const auto rds = rdsOn + soft * (z > 20.0f ? z : std::log1p (std::exp (z)));
        return rds / (rds + 1.0f);
    }

    static float gainCellProcess (float x, float g, float modDepth) noexcept
    {
        const auto work = juce::jmin (1.0f, (1.0f - g) + qBiasFloor);
        const auto mod = modDepth * work;
        const auto xs = x / (1.0f + std::abs (x));
        const auto e = 0.20f * xs + 0.60f * xs * xs * xs;
        return x * g / (1.0f + mod * e);
    }

    static float classARevE (float x) noexcept
    {
        const auto k = x / 2.10f;
        const auto b = k > 0.0f ? 0.72f : 1.0f;
        return 2.10f * std::tanh (k * b) / b;
    }

    static float pushPullRevE (float x) noexcept
    {
        const auto k = x / 1.55f;
        return (std::tanh (k) + 0.010f * k * k * (k > 0.0f ? 0.5f : -0.5f)) * 1.55f;
    }

    static float pushPullClassAB (float x) noexcept
    {
        const auto k = x / 2.35f;
        return 2.35f * std::tanh (k);
    }

    static constexpr float baseThresholdDb = -22.0f;
    static constexpr float rdsOn = 0.0126f, baseChannelMod = 0.055f, qBiasFloor = 0.0395f;

    Variant variant;
    double sampleRate = 48000.0;
    bool allButtons = false;
    float ratio = 4.0f, thresholdDb = baseThresholdDb, kneeDb = 10.0f, plateau = 1.0f, channelMod = baseChannelMod;
    float attackCoeff = 0.1f, releaseFastCoeff = 0.01f, releaseSlowCoeff = 0.001f, slowWeight = 0.35f;
    float sidechainFast = 0.0f, sidechainSlow = 0.0f, lastGain = 1.0f;

    Transformer inputIronL, inputIronR, outputIronL, outputIronR;
    TptSvf silverScShelf;
    SidechainHighPass scHpf;
    juce::SmoothedValue<float> inputGainSmoothed { 1.0f }, outputGainSmoothed { 1.0f };
};
