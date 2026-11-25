#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "Silk DS" -- dbx-902-inspired relative-threshold differential-RMS vocal
// de-esser. Compares short-window sibilance energy against complementary
// non-sibilant vowel energy:
//
//   deltaDb = 10 * log10( (P_sib + eps) / (P_vowel + eps) )
//
// Because P_sib and P_vowel are complementary bands, vowels produce strongly
// negative deltaDb (-20..-40 dB) regardless of singing loudness, while unvoiced
// fricatives ('s', 'sh', 'ch', 't') drive deltaDb strongly positive (+5..+25 dB)
// identically on -36 dBFS whispers and -3 dBFS belts.
class DeEsserModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        rmsCoeff = (float) (1.0 - std::exp (-1.0 / (0.0035 * sampleRate)));
        attackCoeff = (float) (1.0 - std::exp (-1.0 / (0.0004 * sampleRate)));
        releaseCoeff = (float) (1.0 - std::exp (-1.0 / (0.038 * sampleRate)));

        freqHz.reset (sampleRate, 0.02);
        sensitivity.reset (sampleRate, 0.02);
        maxRangeDb.reset (sampleRate, 0.02);
        bellModeBlend.reset (sampleRate, 0.02);
        listenBlend.reset (sampleRate, 0.015);
        reset();
    }

    void reset()
    {
        for (auto& ch : channels)
        {
            ch.lpA.reset();
            ch.lpB.reset();
            ch.hpA.reset();
            ch.hpB.reset();
            ch.bell.reset();
            ch.detectorBand.reset();
        }
        sibPower = 1.0e-12f;
        vowelPower = 1.0e-12f;
        gainReductionDb = 0.0f;
        freqHz.setCurrentAndTargetValue (freqHz.getTargetValue());
        sensitivity.setCurrentAndTargetValue (sensitivity.getTargetValue());
        maxRangeDb.setCurrentAndTargetValue (maxRangeDb.getTargetValue());
        bellModeBlend.setCurrentAndTargetValue (bellModeBlend.getTargetValue());
        listenBlend.setCurrentAndTargetValue (listenBlend.getTargetValue());
        coeffCountdown = 0;
        updateFilterBank (freqHz.getCurrentValue(), gainReductionDb);
    }

    void setParameters (float frequencyHz, float sensitivityPercent, float rangeDb, bool bellMode, bool listenMode)
    {
        freqHz.setTargetValue (juce::jlimit (2500.0f, 12000.0f, frequencyHz));
        sensitivity.setTargetValue (juce::jlimit (0.0f, 1.0f, sensitivityPercent * 0.01f));
        maxRangeDb.setTargetValue (juce::jlimit (0.0f, 18.0f, rangeDb));
        bellModeBlend.setTargetValue (bellMode ? 1.0f : 0.0f);
        listenBlend.setTargetValue (listenMode ? 1.0f : 0.0f);
    }

    float getGainReductionDb() const noexcept { return gainReductionDb; }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto fc = freqHz.getNextValue();
            const auto sens = sensitivity.getNextValue();
            const auto range = maxRangeDb.getNextValue();
            const auto modeMix = (double) bellModeBlend.getNextValue();
            const auto listenMix = (double) listenBlend.getNextValue();

            if (--coeffCountdown <= 0)
            {
                updateFilterBank (fc, gainReductionDb);
                coeffCountdown = 8;
            }

            double vowelEnergySample = 0.0;
            double sibEnergySample = 0.0;
            std::array<double, 2> lpOut { 0.0, 0.0 };
            std::array<double, 2> hpOut { 0.0, 0.0 };
            std::array<double, 2> dryIn { 0.0, 0.0 };
            std::array<double, 2> soloTap { 0.0, 0.0 };

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& state = channels[(size_t) ch];
                const auto x = (double) buffer.getSample (ch, i);
                dryIn[(size_t) ch] = x;

                // LR4 split-band crossover placed at 0.72 * fc so sibilance centered
                // at fc sits squarely inside the attenuated high passband.
                const auto lp = state.lpB.process (state.lpA.process (x));
                const auto hp = state.hpB.process (state.hpA.process (x));
                lpOut[(size_t) ch] = lp;
                hpOut[(size_t) ch] = hp;

                const auto bp = state.detectorBand.process (x);
                const auto sibSig = modeMix > 0.5 ? bp : hp;
                const auto vowSig = modeMix > 0.5 ? (x - bp) : lp;
                soloTap[(size_t) ch] = sibSig;

                sibEnergySample += sibSig * sibSig;
                vowelEnergySample += vowSig * vowSig;
            }
            sibEnergySample /= (double) juce::jmax (1, numChannels);
            vowelEnergySample /= (double) juce::jmax (1, numChannels);

            sibPower += rmsCoeff * ((float) sibEnergySample - sibPower);
            vowelPower += rmsCoeff * ((float) vowelEnergySample - vowelPower);

            float targetGrDb = 0.0f;
            const float totalPower = sibPower + vowelPower;
            if (range > 0.01f && totalPower > 1.0e-7f)
            {
                const auto deltaDb = 10.0f * std::log10 ((sibPower + 1.0e-11f) / (vowelPower + 1.0e-11f));
                // Sensitivity 0% -> +8 dB (only pure sharp whistles); 100% -> -14 dB.
                const auto relThresholdDb = juce::jmap (sens, 8.0f, -14.0f);
                const auto over = deltaDb - relThresholdDb;

                constexpr float kneeDb = 4.0f;
                float rawReduction = 0.0f;
                if (over > 0.5f * kneeDb)
                {
                    rawReduction = 1.5f * over;
                }
                else if (over > -0.5f * kneeDb)
                {
                    const auto k = over + 0.5f * kneeDb;
                    rawReduction = 1.5f * (k * k) / (2.0f * kneeDb);
                }

                if (rawReduction > 0.0f)
                {
                    targetGrDb = range * std::tanh (rawReduction / juce::jmax (0.1f, range));
                }
            }

            const auto coeff = targetGrDb > gainReductionDb ? attackCoeff : releaseCoeff;
            gainReductionDb += coeff * (targetGrDb - gainReductionDb);
            const auto hfLinearGain = (double) juce::Decibels::decibelsToGain (-gainReductionDb);

            if (modeMix > 0.001 && (i & 3) == 0)
            {
                for (auto& ch : channels)
                {
                    ch.bell.set (TptSvf::Mode::bell, sampleRate, (double) fc, 2.4, (double) -gainReductionDb);
                }
            }

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& state = channels[(size_t) ch];
                const auto splitOut = lpOut[(size_t) ch] + hpOut[(size_t) ch] * hfLinearGain;
                const auto bellOut = state.bell.process (dryIn[(size_t) ch]);
                const auto wet = splitOut + modeMix * (bellOut - splitOut);
                const auto finalSample = wet + listenMix * (soloTap[(size_t) ch] - wet);
                buffer.setSample (ch, i, (float) finalSample);
            }
        }
    }

private:
    void updateFilterBank (float fc, float currentGrDb)
    {
        constexpr double butterworthQ = 0.7071067811865475;
        const double splitCorner = juce::jmax (1800.0, (double) fc * 0.72);
        for (auto& ch : channels)
        {
            ch.lpA.set (TptSvf::Mode::lowPass, sampleRate, splitCorner, butterworthQ);
            ch.lpB.set (TptSvf::Mode::lowPass, sampleRate, splitCorner, butterworthQ);
            ch.hpA.set (TptSvf::Mode::highPass, sampleRate, splitCorner, butterworthQ);
            ch.hpB.set (TptSvf::Mode::highPass, sampleRate, splitCorner, butterworthQ);
            ch.bell.set (TptSvf::Mode::bell, sampleRate, (double) fc, 2.4, (double) -currentGrDb);
            ch.detectorBand.set (TptSvf::Mode::bandPass, sampleRate, (double) fc, 1.25);
        }
    }

    struct ChannelState
    {
        TptSvf lpA, lpB, hpA, hpB;
        TptSvf bell;
        TptSvf detectorBand;
    };

    std::array<ChannelState, 2> channels;
    juce::SmoothedValue<float> freqHz { 6500.0f }, sensitivity { 0.50f }, maxRangeDb { 8.0f };
    juce::SmoothedValue<float> bellModeBlend { 0.0f }, listenBlend { 0.0f };
    double sampleRate = 48000.0;
    float rmsCoeff = 0.01f, attackCoeff = 0.05f, releaseCoeff = 0.001f;
    float sibPower = 1.0e-12f, vowelPower = 1.0e-12f, gainReductionDb = 0.0f;
    int coeffCountdown = 0;
};
