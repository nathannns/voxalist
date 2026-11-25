#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

// Three-band frequency-weighted hysteresis + hold Noise Gate adapted from Threadline.
// Splitting the sidechain into low (<180 Hz), mid (180..2600 Hz), and high (>2600 Hz)
// bands with a +2 dB sensitivity boost on upper harmonics lets breath/consonant onsets
// open the gate cleanly without low-end room rumble chattering the threshold.
class NoiseGateModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        reset();
    }

    void reset()
    {
        bandEnvelope.fill (0.0f);
        lowState = 0.0f;
        midState = 0.0f;
        gain = 1.0f;
        holdSamples = 0;
        gateOpen = true;
        attenuationDb = 0.0f;
    }

    void setParameters (float amountPercent, float holdTimeMs = 45.0f, float decayTimeMs = 420.0f)
    {
        amount = juce::jlimit (0.0f, 100.0f, amountPercent) * 0.01f;
        holdMs = juce::jlimit (5.0f, 250.0f, holdTimeMs);
        decayMs = juce::jlimit (60.0f, 1800.0f, decayTimeMs);
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        if (amount <= 0.0001f)
        {
            reset();
            return;
        }

        const auto openThresholdDb = juce::jmap (amount, -78.0f, -28.0f);
        const auto closeThresholdDb = openThresholdDb - 6.0f;
        const auto detectorAttack = std::exp (-1.0f / static_cast<float> (sampleRate * 0.0012));
        const auto detectorRelease = std::exp (-1.0f / static_cast<float> (sampleRate * 0.085));
        const auto gateAttack = std::exp (-1.0f / static_cast<float> (sampleRate * 0.0008));
        const auto gateReleaseSeconds = decayMs * 0.001f;
        const auto gateRelease = std::exp (-1.0f / static_cast<float> (sampleRate * gateReleaseSeconds));

        const auto lowCoefficient = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 180.0f
                                                     / static_cast<float> (sampleRate));
        const auto midCoefficient = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 2600.0f
                                                     / static_cast<float> (sampleRate));
        const auto holdLength = juce::roundToInt (sampleRate * (double) holdMs * 0.001);
        const std::array<float, 3> bandOffsetsDb { 2.0f, 0.0f, -2.0f };

        float minGainBlock = 1.0f;

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            float detector = 0.0f;
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            {
                const auto candidate = buffer.getSample (channel, sample);
                if (std::abs (candidate) > std::abs (detector))
                {
                    detector = candidate;
                }
            }

            lowState += lowCoefficient * (detector - lowState);
            midState += midCoefficient * (detector - midState);
            const std::array<float, 3> bands {
                std::abs (lowState),
                std::abs (midState - lowState),
                std::abs (detector - midState)
            };

            float activityDb = -120.0f;
            for (size_t band = 0; band < bands.size(); ++band)
            {
                auto& envelope = bandEnvelope[band];
                const auto coefficient = bands[band] > envelope ? detectorAttack : detectorRelease;
                envelope = coefficient * envelope + (1.0f - coefficient) * bands[band];
                activityDb = juce::jmax (activityDb,
                    juce::Decibels::gainToDecibels (envelope, -120.0f) - bandOffsetsDb[band]);
            }

            if (activityDb >= openThresholdDb)
            {
                gateOpen = true;
                holdSamples = holdLength;
            }
            else if (holdSamples > 0)
            {
                --holdSamples;
            }
            else if (activityDb < closeThresholdDb)
            {
                gateOpen = false;
            }

            const auto floorDb = juce::jmap (amount, -18.0f, -72.0f);
            const auto belowDb = juce::jmax (0.0f, closeThresholdDb - activityDb);
            const auto closedGainDb = juce::jmax (floorDb, -belowDb * 2.2f);
            const auto targetGain = gateOpen ? 1.0f : juce::Decibels::decibelsToGain (closedGainDb);
            const auto gainCoefficient = targetGain > gain ? gateAttack : gateRelease;
            gain = gainCoefficient * gain + (1.0f - gainCoefficient) * targetGain;

            minGainBlock = juce::jmin (minGainBlock, gain);

            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            {
                buffer.setSample (channel, sample, buffer.getSample (channel, sample) * gain);
            }
        }

        attenuationDb = juce::jlimit (0.0f, 40.0f, -juce::Decibels::gainToDecibels (minGainBlock, -60.0f));
    }

    float getGainReductionDb() const noexcept { return attenuationDb; }

private:
    std::array<float, 3> bandEnvelope { 0.0f, 0.0f, 0.0f };
    float lowState = 0.0f;
    float midState = 0.0f;
    float gain = 1.0f;
    int holdSamples = 0;
    bool gateOpen = true;
    float amount = 0.35f;
    float holdMs = 45.0f;
    float decayMs = 420.0f;
    float attenuationDb = 0.0f;
    double sampleRate = 48000.0;
};
