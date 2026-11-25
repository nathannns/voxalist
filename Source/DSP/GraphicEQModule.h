#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

// "560-GEQ" -- 10-band vocal gyrator graphic EQ adapted from Threadline's
// GraphicEQModule.h. Uses a delay-free closed-form feedback cut / forward boost
// solver so H_cut = 1 / H_boost with zero inter-band centre drift and bit-exact
// bypass when all bands sit at 0 dB:
//
//   y = [ x + sum_boost (g_i - 1) * BP_i(x) ]
//       / [ 1 + sum_cut (1/g_i - 1) * BP_i(y) ]
//
// Vocal upgrades over Threadline's 9-band guitar version:
//   * 10 vocal-formant-aligned centres (50, 100, 200, 350, 700, 1.4k, 2.8k,
//     5k, 8k, 14k Hz) targeting rumble, chest, warmth, mud/box, nasal honk,
//     vowel core, bite, presence, sibilance, and air.
//   * API-560-inspired Proportional Q toggle: narrows Q progressively from 1.25
//     near 0 dB up to 2.85 at +/-12 dB for surgical resonance cuts, or holds a
//     broad Q = 1.55 when off.
//   * 18 dB/oct vocal plosive HPF (Off at 20 Hz, 20..250 Hz) + 12 dB/oct LPF.
struct VocalBoostCutBandPass
{
    void setCoefficients (const std::array<float, 6>& c) noexcept
    {
        const auto invA0 = 1.0f / c[3];
        b0 = c[0] * invA0;
        b1 = c[1] * invA0;
        b2 = c[2] * invA0;
        a1 = c[4] * invA0;
        a2 = c[5] * invA0;
    }

    void reset() noexcept
    {
        s1 = 0.0f;
        s2 = 0.0f;
    }

    float stateTerm() const noexcept { return s1; }

    float process (float x) noexcept
    {
        const auto y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }

    float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float s1 = 0.0f, s2 = 0.0f;
};

class GraphicEQModule
{
public:
    static constexpr int numBands = 10;

    static const std::array<float, numBands>& getCentreFrequencies()
    {
        static const std::array<float, numBands> freqs {
            50.0f, 100.0f, 200.0f, 350.0f, 700.0f, 1400.0f, 2800.0f, 5000.0f, 8000.0f, 14000.0f
        };
        return freqs;
    }

    GraphicEQModule()
    {
        bandGainLinear.fill (1.0f);
    }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        updateBandCoefficients();
        updateFilterCoefficients();
        reset();
        for (int b = 0; b < numBands; ++b)
        {
            bandGainSmoothed[(size_t) b].reset (sampleRate, 0.02);
            bandGainSmoothed[(size_t) b].setCurrentAndTargetValue (bandGainLinear[(size_t) b]);
        }
        outputGainSmoothed.reset (sampleRate, 0.02);
        outputGainSmoothed.setCurrentAndTargetValue (outputGainLinear);
    }

    void reset()
    {
        for (auto& ch : channelState)
        {
            for (auto& band : ch.bands)
            {
                band.reset();
            }
            ch.hpf2.reset();
            ch.hpf1.reset();
            ch.lpf2.reset();
        }
    }

    void setParameters (const std::array<float, numBands>& bandGainsDb, bool proportionalQ,
                        float hpfFrequencyHz, float lpfFrequencyHz, float outputDb)
    {
        bool bandsChanged = (proportionalQ != propQEnabled);
        for (int b = 0; b < numBands; ++b)
        {
            const auto clamped = juce::jlimit (-12.0f, 12.0f, bandGainsDb[(size_t) b]);
            if (std::abs (clamped - gainsDb[(size_t) b]) > 0.005f)
            {
                gainsDb[(size_t) b] = clamped;
                bandsChanged = true;
            }
        }
        propQEnabled = proportionalQ;
        if (bandsChanged)
        {
            updateBandCoefficients();
            for (int b = 0; b < numBands; ++b)
            {
                bandGainSmoothed[(size_t) b].setTargetValue (bandGainLinear[(size_t) b]);
            }
        }

        const auto clampedHpf = juce::jlimit (20.0f, 250.0f, hpfFrequencyHz);
        const auto clampedLpf = juce::jlimit (4000.0f, 20000.0f, lpfFrequencyHz);
        if (std::abs (clampedHpf - hpfHz) > 0.05f || std::abs (clampedLpf - lpfHz) > 1.0f)
        {
            hpfHz = clampedHpf;
            lpfHz = clampedLpf;
            hpfEnabled = hpfHz > 20.5f;
            lpfEnabled = lpfHz < 19900.0f;
            updateFilterCoefficients();
        }

        outputGainLinear = juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 12.0f, outputDb));
        outputGainSmoothed.setTargetValue (outputGainLinear);
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto numChannels = juce::jmin (buffer.getNumChannels(), 2);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            std::array<float, numBands> boostK, cutK;
            for (int b = 0; b < numBands; ++b)
            {
                const auto linear = juce::jmax (minBandGain, bandGainSmoothed[(size_t) b].getNextValue());
                boostK[(size_t) b] = linear >= 1.0f ? linear - 1.0f : 0.0f;
                cutK[(size_t) b] = linear < 1.0f ? 1.0f / linear - 1.0f : 0.0f;
            }
            const auto outGain = outputGainSmoothed.getNextValue();

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* samples = buffer.getWritePointer (ch);
                auto& state = channelState[(size_t) ch];

                auto x = samples[i];
                if (hpfEnabled)
                {
                    x = state.hpf1.processSample (state.hpf2.processSample (x));
                }

                auto numerator = x;
                auto denominator = 1.0f;
                for (int b = 0; b < numBands; ++b)
                {
                    auto& band = state.bands[(size_t) b];
                    if (cutK[(size_t) b] > 0.0f)
                    {
                        numerator -= cutK[(size_t) b] * band.stateTerm();
                        denominator += cutK[(size_t) b] * band.b0;
                    }
                    else
                    {
                        numerator += band.process (x) * boostK[(size_t) b];
                    }
                }

                auto wet = numerator / denominator;
                for (int b = 0; b < numBands; ++b)
                {
                    if (cutK[(size_t) b] > 0.0f)
                    {
                        state.bands[(size_t) b].process (wet);
                    }
                }

                if (lpfEnabled)
                {
                    wet = state.lpf2.processSample (wet);
                }

                samples[i] = wet * outGain;
            }
        }
    }

private:
    void updateBandCoefficients()
    {
        for (int b = 0; b < numBands; ++b)
        {
            const auto centre = juce::jmin (getCentreFrequencies()[(size_t) b], (float) (sampleRate * 0.45));
            const auto absDb = std::abs (gainsDb[(size_t) b]);
            const auto q = propQEnabled ? (1.25f + 1.60f * (absDb / 12.0f)) : fixedBandQ;
            const auto coeffs = juce::dsp::IIR::ArrayCoefficients<float>::makeBandPass (sampleRate, centre, q);
            for (auto& ch : channelState)
            {
                ch.bands[(size_t) b].setCoefficients (coeffs);
            }
            bandGainLinear[(size_t) b] = juce::Decibels::decibelsToGain (gainsDb[(size_t) b]);
        }
    }

    void updateFilterCoefficients()
    {
        // 3rd-order (18 dB/oct) Butterworth HPF = 2nd-order Q=1.0 + 1st-order HPF.
        const auto hpf2Coeffs = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass (sampleRate, hpfHz, 1.0f);
        const auto hpf1Coeffs = juce::dsp::IIR::ArrayCoefficients<float>::makeFirstOrderHighPass (sampleRate, hpfHz);
        const auto lpf2Coeffs = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass (sampleRate,
                                    juce::jmin (lpfHz, (float) (sampleRate * 0.46)), 0.7071f);
        for (auto& ch : channelState)
        {
            *ch.hpf2.coefficients = hpf2Coeffs;
            *ch.hpf1.coefficients = hpf1Coeffs;
            *ch.lpf2.coefficients = lpf2Coeffs;
        }
    }

    struct ChannelState
    {
        std::array<VocalBoostCutBandPass, numBands> bands;
        juce::dsp::IIR::Filter<float> hpf2, hpf1, lpf2;
    };

    std::array<ChannelState, 2> channelState;
    std::array<float, numBands> gainsDb {};
    std::array<float, numBands> bandGainLinear {};
    std::array<juce::SmoothedValue<float>, numBands> bandGainSmoothed;
    juce::SmoothedValue<float> outputGainSmoothed { 1.0f };
    float outputGainLinear = 1.0f;
    bool propQEnabled = true;
    bool hpfEnabled = false, lpfEnabled = false;
    float hpfHz = 20.0f, lpfHz = 20000.0f;
    static constexpr float minBandGain = 0.01f;
    static constexpr float fixedBandQ = 1.55f;
    double sampleRate = 48000.0;
};
