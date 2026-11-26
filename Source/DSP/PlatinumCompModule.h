#pragma once

#include <JuceHeader.h>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "Plat Comp" -- Logic Pro "Platinum Digital" archetype: an original transparent,
// zero-coloration feed-forward digital compressor supporting 0.0 ms instantaneous
// peak/RMS hybrid attack, variable knee (0.0 hard .. 1.0 soft), manual or
// program-dependent Auto release, and zero harmonic distortion.
class PlatinumCompModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        rmsWindowCoeff = 1.0f - std::exp (-1.0f / (0.0025f * (float) sampleRate));
        autoSlowCoeff = 1.0f - std::exp (-1.0f / (0.850f * (float) sampleRate));
        makeupSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        reset();
    }

    void reset()
    {
        rmsPower = 1.0e-12f;
        gainReductionDb = 0.0f;
        slowMemoryDb = 0.0f;
        scHpf.reset();
        makeupSmoothed.setCurrentAndTargetValue (makeupSmoothed.getTargetValue());
    }

    // Exact Platinum Digital controls: Threshold, Ratio, Knee, Attack, Release, Auto, Make Up.
    void setParameters (float thresholdDbIn, float ratioIn, float knee01In,
                        float attackMsIn, float releaseMsIn, bool autoReleaseIn, float makeupDbIn)
    {
        thresholdDb = juce::jlimit (-50.0f, 0.0f, thresholdDbIn);
        ratio = juce::jlimit (1.0f, 30.0f, ratioIn);
        slope = 1.0f - 1.0f / ratio;
        kneeWidthDb = 18.0f * juce::jlimit (0.0f, 1.0f, knee01In);
        autoRelease = autoReleaseIn;

        const float atkSec = juce::jlimit (0.0f, 200.0f, attackMsIn) * 0.001f;
        attackCoeff = atkSec <= 0.00005f
            ? 1.0f
            : (1.0f - std::exp (-1.0f / juce::jmax (1.0f, atkSec * (float) sampleRate)));

        const float relSec = juce::jlimit (5.0f, 2500.0f, releaseMsIn) * 0.001f;
        manualReleaseCoeff = 1.0f - std::exp (-1.0f / juce::jmax (1.0f, relSec * (float) sampleRate));

        makeupSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-20.0f, 20.0f, makeupDbIn)));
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
            const float makeup = makeupSmoothed.getNextValue();
            const float l = left[i];
            const float r = right != nullptr ? right[i] : l;

            const float dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] : l);
            const float dr = scHpf.process (1, key != nullptr ? key[1][keyOffset + i] : r);
            const float peakSq = juce::jmax (dl * dl, dr * dr);
            rmsPower += rmsWindowCoeff * (peakSq - rmsPower);
            // Hybrid crest detector: instantaneous peak at very fast attack, smooth RMS otherwise.
            const float detLin = std::sqrt (0.35f * peakSq + 0.65f * rmsPower);
            const float inputDb = juce::Decibels::gainToDecibels (detLin, -120.0f);
            const float over = inputDb - thresholdDb;

            float targetGr = 0.0f;
            if (kneeWidthDb <= 0.05f)
            {
                targetGr = over > 0.0f ? slope * over : 0.0f;
            }
            else if (over > 0.5f * kneeWidthDb)
            {
                targetGr = slope * over;
            }
            else if (over > -0.5f * kneeWidthDb)
            {
                const float k = over + 0.5f * kneeWidthDb;
                targetGr = slope * (k * k) / (2.0f * kneeWidthDb);
            }

            slowMemoryDb += autoSlowCoeff * (gainReductionDb - slowMemoryDb);
            float relCoeff = manualReleaseCoeff;
            if (autoRelease)
            {
                const float sustained = juce::jlimit (0.0f, 1.0f, slowMemoryDb / 12.0f);
                const float dynSec = 0.045f + 0.650f * sustained;
                relCoeff = 1.0f - std::exp (-1.0f / (dynSec * (float) sampleRate));
            }

            const float c = targetGr > gainReductionDb ? attackCoeff : relCoeff;
            gainReductionDb += c * (targetGr - gainReductionDb);

            const float linGain = juce::Decibels::decibelsToGain (-gainReductionDb) * makeup;
            left[i] = l * linGain;
            if (right != nullptr)
            {
                right[i] = r * linGain;
            }
        }
    }

private:
    double sampleRate = 48000.0;
    bool autoRelease = true;
    float thresholdDb = -20.0f, ratio = 3.0f, slope = 0.6667f, kneeWidthDb = 6.0f;
    float attackCoeff = 0.05f, manualReleaseCoeff = 0.005f;
    float rmsWindowCoeff = 0.01f, autoSlowCoeff = 0.0001f;
    float rmsPower = 1.0e-12f, gainReductionDb = 0.0f, slowMemoryDb = 0.0f;
    juce::SmoothedValue<float> makeupSmoothed { 1.0f };
    SidechainHighPass scHpf;
};
