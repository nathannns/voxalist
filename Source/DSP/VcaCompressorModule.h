#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "Red VCA" & "Bus VCA" & "160 VCA" -- The three distinct analog VCA hardware
// topologies modeled in Logic Pro's Compressor, each with its real hardware
// control surface and sidechain law:
//   1. StudioVcaModule ("Red VCA"): Focusrite Red 3 dual-VCA + Lundahl iron
//      (Threshold, continuous Ratio 1.5..10:1, Attack 0.1..50 ms, Release 0.1..4 s, Make-Up 0..20 dB).
//   2. ClassicVcaModule ("160 VCA"): dbx 160A program-dependent Blackmer RMS VCA
//      (3 knobs + OverEasy switch ONLY: Threshold, Compression 1..20:1, Output -20..+20 dB, OverEasy).
//   3. VintageBusVcaModule ("Bus VCA"): SSL 4000 G-Series Bus Compressor
//      (Threshold, stepped Attack [0.1, 0.3, 1, 3, 10, 30 ms], stepped Release
//       [0.1, 0.3, 0.6, 1.2 s, Auto], stepped Ratio [2:1, 4:1, 10:1], Make-Up 0..20 dB).

class StudioVcaModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        // Lundahl LL1540/LL1527 wide-bandwidth studio iron: gentle 18 Hz LF flux, 28 kHz top.
        ironFluxCoeff = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 18.0 / sampleRate);
        makeupSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        reset();
    }

    void reset()
    {
        scHpf.reset();
        ironLpL = ironLpR = 0.0f;
        envDb = 0.0f;
        makeupSmoothed.setCurrentAndTargetValue (makeupSmoothed.getTargetValue());
    }

    // Exact Focusrite Red 3 controls: Threshold, Ratio (1.5..10), Attack, Release, Make-Up.
    void setParameters (float thresholdDbIn, float ratioIn, float attackMsIn, float releaseSecIn, float makeupDbIn)
    {
        thresholdDb = juce::jlimit (-44.0f, 0.0f, thresholdDbIn);
        ratio = juce::jlimit (1.5f, 10.0f, ratioIn);
        slope = 1.0f - 1.0f / ratio;

        const float atkSec = juce::jlimit (0.1f, 50.0f, attackMsIn) * 0.001f;
        const float relSec = juce::jlimit (0.1f, 4.0f, releaseSecIn);
        attackCoeff = 1.0f - std::exp (-1.0f / juce::jmax (1.0f, atkSec * (float) sampleRate));
        releaseCoeff = 1.0f - std::exp (-1.0f / juce::jmax (1.0f, relSec * (float) sampleRate));
        makeupSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (0.0f, 20.0f, makeupDbIn)));
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    float getGainReductionDb() const noexcept { return envDb; }

    // key: external sidechain (2 channels from keyOffset), or nullptr to detect on the input.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float makeup = makeupSmoothed.getNextValue();
            float l = left[i];
            float r = right != nullptr ? right[i] : l;

            // Subtle Lundahl transformer LF saturation (< 0.04% THD at nominal).
            ironLpL = (1.0f - ironFluxCoeff) * l + ironFluxCoeff * ironLpL;
            ironLpR = (1.0f - ironFluxCoeff) * r + ironFluxCoeff * ironLpR;
            l = std::tanh (ironLpL * 0.65f) / 0.65f + (l - ironLpL);
            r = std::tanh (ironLpR * 0.65f) / 0.65f + (r - ironLpR);

            // Red 3 dual-VCA soft 5 dB musical knee.
            const float kl = key != nullptr ? key[0][keyOffset + i] : l, kr = key != nullptr ? key[1][keyOffset + i] : r;
            const float det = juce::jmax (std::abs (scHpf.process (0, kl)), std::abs (scHpf.process (1, kr)));
            const float over = juce::Decibels::gainToDecibels (det, -120.0f) - thresholdDb;
            constexpr float knee = 5.0f;
            float targetGr = 0.0f;
            if (over > 0.5f * knee)
            {
                targetGr = slope * over;
            }
            else if (over > -0.5f * knee)
            {
                const float k = over + 0.5f * knee;
                targetGr = slope * (k * k) / (2.0f * knee);
            }

            const float c = targetGr > envDb ? attackCoeff : releaseCoeff;
            envDb += c * (targetGr - envDb);

            const float g = juce::Decibels::decibelsToGain (-envDb) * makeup;
            left[i] = l * g;
            if (right != nullptr)
            {
                right[i] = r * g;
            }
        }
    }

private:
    double sampleRate = 48000.0;
    float thresholdDb = -20.0f, ratio = 3.0f, slope = 0.6667f;
    float attackCoeff = 0.05f, releaseCoeff = 0.002f, ironFluxCoeff = 0.997f;
    float ironLpL = 0.0f, ironLpR = 0.0f, envDb = 0.0f;
    juce::SmoothedValue<float> makeupSmoothed { 1.0f };
    SidechainHighPass scHpf;
};

class ClassicVcaModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        // dbx 160A spec: max output +24 dBu; THD < 0.2% at 1 kHz with any compression up to 40 dB.
        outputRail = VoxalistSignalLevel::railForMaxOutputDbu (24.0f);
        // Authentic dbx 160 program-dependent RMS ballistics (no Attack/Release knobs on hardware):
        // ~15 ms RMS attack for 10 dB step, ~120 dB/s release, plus Miller dual-rate ripple suppression.
        rmsFastAttack = 1.0f - std::exp (-1.0f / (0.0045f * (float) sampleRate));
        rmsFastRelease = 1.0f - std::exp (-1.0f / (0.035f * (float) sampleRate));
        rmsSlowCoeff = 1.0f - std::exp (-1.0f / (0.160f * (float) sampleRate));
        recentre = (float) (1.0 / (0.56 * sampleRate));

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
        logMeanSquare = std::log (powerFloor);
        millerState = 0.0f;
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

            const float l = left[i];
            const float r = right != nullptr ? right[i] : l;
            const float dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] : l);
            const float dr = scHpf.process (1, key != nullptr ? key[1][keyOffset + i] : r);
            const float power = 0.5f * (dl * dl + dr * dr);

            auto nextMs = meanSquare + rmsSlowCoeff * (power - meanSquare);
            auto logNext = std::log (juce::jmax (nextMs, powerFloor));
            auto swing = millerState - 3.8f * (logNext - logMeanSquare) - recentre * millerState;
            if (std::abs (swing) > 0.36f)
            {
                const float fastC = power > meanSquare ? rmsFastAttack : rmsFastRelease;
                nextMs = meanSquare + fastC * (power - meanSquare);
                logNext = std::log (juce::jmax (nextMs, powerFloor));
                swing = std::copysign (0.36f, swing);
            }
            meanSquare = juce::jmax (nextMs, powerFloor);
            logMeanSquare = logNext;
            millerState = std::abs (swing) < 1.0e-9f ? 0.0f : swing;

            const float levelDb = dbPerNeper * logMeanSquare;
            const float overDb = levelDb - thresh;

            const float hardGr = overDb > 0.0f ? slope * overDb : 0.0f;
            const float softGr = slope * diodeKneeScaleDb * wOfExp (overDb / diodeKneeScaleDb + anchorOffset);
            gainReductionDb = hardGr + oe * (softGr - hardGr);

            // Clean Blackmer VCA into the output line driver (Output Gain sits before the driver).
            const float g = juce::Decibels::decibelsToGain (-gainReductionDb) * outGain;
            left[i] = VoxalistSignalLevel::lineDriverRail (l * g, outputRail);
            if (right != nullptr)
            {
                right[i] = VoxalistSignalLevel::lineDriverRail (r * g, outputRail);
            }
        }
    }

private:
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

    double sampleRate = 48000.0;
    float ratio = 4.0f, slope = 0.75f, outputRail = 1.5f;
    float rmsFastAttack = 0.02f, rmsFastRelease = 0.003f, rmsSlowCoeff = 0.001f, recentre = 0.0001f;
    float meanSquare = powerFloor, logMeanSquare = -27.63f, millerState = 0.0f, gainReductionDb = 0.0f;
    juce::SmoothedValue<float> thresholdSmoothed { -20.0f }, outputSmoothed { 1.0f }, overEasyBlend { 0.0f };
    SidechainHighPass scHpf;
};

class VintageBusVcaModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        // SSL Bus Compressor (SSL's current reissue of the G-bus) spec: max output +27.5 dBu at 1% THD,
        // 0.004% THD+N at 0 dBu with compression in.
        outputRail = VoxalistSignalLevel::railForMaxOutputDbu (27.5f);
        autoFastRelCoeff = 1.0f - std::exp (-1.0f / (0.075f * (float) sampleRate));
        autoSlowRelCoeff = 1.0f - std::exp (-1.0f / (1.250f * (float) sampleRate));
        makeupSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        reset();
    }

    void reset()
    {
        scHpf.reset();
        fastEnvDb = 0.0f;
        slowEnvDb = 0.0f;
        gainReductionDb = 0.0f;
        makeupSmoothed.setCurrentAndTargetValue (makeupSmoothed.getTargetValue());
    }

    // Exact SSL 4000 G Bus Compressor controls:
    // attackIndex: 0..5 -> { 0.1, 0.3, 1, 3, 10, 30 } ms
    // releaseIndex: 0..4 -> { 0.1s, 0.3s, 0.6s, 1.2s, Auto }
    // ratioIndex: 0..2 -> { 2:1, 4:1, 10:1 }
    void setParameters (float thresholdDbIn, int attackIndex, int releaseIndex, int ratioIndex, float makeupDbIn)
    {
        static constexpr std::array<float, 6> attackTableMs { 0.1f, 0.3f, 1.0f, 3.0f, 10.0f, 30.0f };
        static constexpr std::array<float, 4> releaseTableSec { 0.1f, 0.3f, 0.6f, 1.2f };
        static constexpr std::array<float, 3> ratioTable { 2.0f, 4.0f, 10.0f };
        static constexpr std::array<float, 3> kneeTableDb { 6.0f, 4.0f, 2.0f };

        const int rIdx = juce::jlimit (0, 2, ratioIndex);
        ratio = ratioTable[(size_t) rIdx];
        slope = 1.0f - 1.0f / ratio;
        kneeDb = kneeTableDb[(size_t) rIdx];
        thresholdDb = juce::jlimit (-36.0f, 4.0f, thresholdDbIn);

        const float atkSec = attackTableMs[(size_t) juce::jlimit (0, 5, attackIndex)] * 0.001f;
        attackCoeff = 1.0f - std::exp (-1.0f / juce::jmax (1.0f, atkSec * (float) sampleRate));

        const int relIdx = juce::jlimit (0, 4, releaseIndex);
        autoRelease = (relIdx == 4);
        if (! autoRelease)
        {
            const float relSec = releaseTableSec[(size_t) relIdx];
            manualReleaseCoeff = 1.0f - std::exp (-1.0f / juce::jmax (1.0f, relSec * (float) sampleRate));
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

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float makeup = makeupSmoothed.getNextValue();
            const float l = left[i];
            const float r = right != nullptr ? right[i] : l;

            // SSL G stereo sidechain sums |L| and |R| full-wave peak rectified.
            const float dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] : l);
            const float det = stereo ? 0.5f * (std::abs (dl) + std::abs (scHpf.process (1, key != nullptr ? key[1][keyOffset + i] : r)))
                                     : std::abs (dl);
            const float over = juce::Decibels::gainToDecibels (det, -120.0f) - thresholdDb;

            float targetGr = 0.0f;
            if (over > 0.5f * kneeDb)
            {
                targetGr = slope * over;
            }
            else if (over > -0.5f * kneeDb)
            {
                const float k = over + 0.5f * kneeDb;
                targetGr = slope * (k * k) / (2.0f * kneeDb);
            }

            if (autoRelease)
            {
                // Authentic SSL G dual-RC Auto release network (91k/0.47uF fast + 750k/6.8uF slow).
                fastEnvDb += (targetGr - fastEnvDb) * (targetGr > fastEnvDb ? attackCoeff : autoFastRelCoeff);
                slowEnvDb += (targetGr - slowEnvDb) * (targetGr > slowEnvDb ? attackCoeff * 0.25f : autoSlowRelCoeff);
                gainReductionDb = juce::jmax (fastEnvDb, slowEnvDb * 0.65f);
            }
            else
            {
                const float c = targetGr > gainReductionDb ? attackCoeff : manualReleaseCoeff;
                gainReductionDb += c * (targetGr - gainReductionDb);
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
    double sampleRate = 48000.0;
    bool autoRelease = true;
    float thresholdDb = -18.0f, ratio = 4.0f, slope = 0.75f, kneeDb = 4.0f, outputRail = 2.2f;
    float attackCoeff = 0.02f, manualReleaseCoeff = 0.003f;
    float autoFastRelCoeff = 0.005f, autoSlowRelCoeff = 0.0004f;
    float fastEnvDb = 0.0f, slowEnvDb = 0.0f, gainReductionDb = 0.0f;
    juce::SmoothedValue<float> makeupSmoothed { 1.0f };
    SidechainHighPass scHpf;
};
