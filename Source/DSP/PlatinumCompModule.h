#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "Comp": a transparent feed-forward digital compressor (Logic's Platinum Digital control set), its
// behaviour fitted black-box to FabFilter Pro-C 2's Clean style at the same settings (Tools/CompReference,
// comp_fit): no colour beyond the detector's own ripple.
//  * detector: peak / RMS hybrid on the louder channel, sqrt (p peak^2 + (1 - p) rms^2), both read from the true
//    (inter-sample) peak so a loud high tone holds a steady gain instead of one that beats with the sample grid;
//  * static: (1 - 1 / ratio) x slopeScale per dB over a quadratic knee (Knee 0..1 x kneeDbPerUnit dB);
//  * attack / release in dB, time constants = scale x the knob + a floor; a second, slower stage takes a share of
//    the reduction (attack slowAttackScale x attack + a floor, release sqrt (release^2 + slowRelease^2)), so short releases end in Pro-C's
//    slowing tail and a long attack charges less of it;
//  * a memory charges slowly from the held reduction (memCharge + slowAttackScale x attack: a long attack charges less)
//    and floors a manual release at memShare of itself, decaying over sqrt (release^2 + memRelease^2): after a held note
//    Pro-C's release slows into a long tail, after a short hit it doesn't (Auto has its own memory);
//  * Auto: the release shortens after short peaks and returns to the knob's once the signal has been held.
class PlatinumCompModule
{
public:
    struct Voicing
    {
        float thrOffsetDb, slopeScale, kneeDbPerUnit;
        float peakShare, rmsSec;
        float attackScale, attackFloorSec, releaseScale, releaseFloorSec;
        float autoShortShare, autoChargeSec, autoForgetSec;   // auto: release x (share + (1 - share) memory)
        float slowShare, slowAttackScale, slowAttackFloorSec, slowReleaseSec;
        float memShare, memChargeSec, memReleaseSec;
    };

    // Fitted to Pro-C 2 Clean (its Attack / Release knobs read as ~0.49 x a time constant).
    static constexpr Voicing proC2Voicing { 1.5716f, 0.99174f, 17.7935f, 1.00000f, 0.000028f, 0.44104f, 0.0007056f, 0.48776f, 0.000015f,
                                            0.51821f, 0.55578f, 3.19440f, 0.06348f, 21.8246f, 0.000000f, 0.28281f, 0.45f, 0.6377f, 0.1f };

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        makeupSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        setVoicing (v);
        reset();
    }

    void reset()
    {
        rmsPower = 1.0e-12f;
        gainReductionDb = fastGr = slowGr = memory = memGr = 0.0f;
        truePeak = {};
        scHpf.reset();
        makeupSmoothed.setCurrentAndTargetValue (makeupSmoothed.getTargetValue());
    }

    // The fit (Tools/CompReference) drives this directly.
    void setVoicing (const Voicing& nv) noexcept
    {
        v = nv;
        rmsCoeff = coeff (v.rmsSec);
        chargeCoeff = coeff (v.autoChargeSec);
        forgetCoeff = coeff (v.autoForgetSec);
        lastAttackMs = lastReleaseMs = -1.0f;
    }

    // Platinum Digital controls: Threshold, Ratio, Knee, Attack, Release, Auto, Make Up.
    void setParameters (float thresholdDbIn, float ratioIn, float knee01In,
                        float attackMsIn, float releaseMsIn, bool autoReleaseIn, float makeupDbIn)
    {
        thresholdDb = juce::jlimit (-50.0f, 0.0f, thresholdDbIn) + v.thrOffsetDb;
        slope = (1.0f - 1.0f / juce::jlimit (1.0f, 30.0f, ratioIn)) * v.slopeScale;
        kneeWidthDb = v.kneeDbPerUnit * juce::jlimit (0.0f, 1.0f, knee01In);
        autoRelease = autoReleaseIn;

        if (const auto a = juce::jlimit (0.0f, 200.0f, attackMsIn); ! juce::exactlyEqual (a, lastAttackMs))
        {
            lastAttackMs = a;
            const auto attackSec = v.attackScale * a * 0.001f + v.attackFloorSec;
            attackCoeff = coeff (attackSec);
            slowAttackCoeff = coeff (v.slowAttackScale * attackSec + v.slowAttackFloorSec);
            memChargeCoeff = coeff (v.memChargeSec + v.slowAttackScale * attackSec);
        }
        if (const auto r = juce::jlimit (5.0f, 2500.0f, releaseMsIn); ! juce::exactlyEqual (r, lastReleaseMs))
        {
            lastReleaseMs = r;
            releaseSec = v.releaseScale * r * 0.001f + v.releaseFloorSec;
            releaseCoeff = coeff (releaseSec);
            slowReleaseCoeff = coeff (slowRelease (releaseSec));
            memReleaseCoeff = coeff (std::sqrt (releaseSec * releaseSec + v.memReleaseSec * v.memReleaseSec));
        }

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
            const float pk = juce::jmax (truePeak[0].process (dl), truePeak[1].process (dr));
            rmsPower += rmsCoeff * (pk * pk - rmsPower); // true peak here too: a short RMS on sample power beats like a sample peak
            const float level = juce::Decibels::gainToDecibels (std::sqrt (v.peakShare * pk * pk + (1.0f - v.peakShare) * rmsPower), -120.0f);
            const float over = level - thresholdDb;

            float targetGr = 0.0f;
            if (over >= 0.5f * kneeWidthDb)       targetGr = slope * over;
            else if (over > -0.5f * kneeWidthDb) { const float k = over + 0.5f * kneeWidthDb; targetGr = slope * k * k / (2.0f * kneeWidthDb); }

            float relCoeff = releaseCoeff, slowRelCoeff = slowReleaseCoeff;
            if (autoRelease)
            {
                memory += (targetGr > 0.5f ? chargeCoeff * (1.0f - memory) : -forgetCoeff * memory);
                const auto sec = releaseSec * (v.autoShortShare + (1.0f - v.autoShortShare) * memory);
                relCoeff = coeff (sec);
                slowRelCoeff = coeff (slowRelease (sec));
            }

            fastGr += (targetGr > fastGr ? attackCoeff : relCoeff) * (targetGr - fastGr);
            slowGr += (targetGr > slowGr ? slowAttackCoeff : slowRelCoeff) * (targetGr - slowGr);
            const auto parallelGr = fastGr + v.slowShare * (slowGr - fastGr);
            memGr += (parallelGr > memGr ? memChargeCoeff : memReleaseCoeff) * (parallelGr - memGr);
            gainReductionDb = autoRelease ? parallelGr : juce::jmax (parallelGr, v.memShare * memGr);

            const float linGain = juce::Decibels::decibelsToGain (-gainReductionDb) * makeup;
            left[i] = l * linGain;
            if (right != nullptr)
                right[i] = r * linGain;
        }
    }

private:
    float slowRelease (float sec) const noexcept { return std::sqrt (sec * sec + v.slowReleaseSec * v.slowReleaseSec); }
    float coeff (double seconds) const noexcept { return seconds <= 1.0e-6 ? 1.0f : (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate))); }

    double sampleRate = 48000.0;
    Voicing v = proC2Voicing;
    bool autoRelease = true;
    float thresholdDb = -20.0f, slope = 0.6667f, kneeWidthDb = 6.0f, releaseSec = 0.1f;
    float lastAttackMs = -1.0f, lastReleaseMs = -1.0f;
    float attackCoeff = 0.05f, releaseCoeff = 0.005f, rmsCoeff = 0.01f, chargeCoeff = 0.0001f, forgetCoeff = 0.0001f;
    float slowAttackCoeff = 0.005f, slowReleaseCoeff = 0.001f, memChargeCoeff = 0.0001f, memReleaseCoeff = 0.001f, memGr = 0.0f;
    float rmsPower = 1.0e-12f, gainReductionDb = 0.0f, fastGr = 0.0f, slowGr = 0.0f, memory = 0.0f;
    std::array<TruePeak, 2> truePeak {};
    juce::SmoothedValue<float> makeupSmoothed { 1.0f };
    SidechainHighPass scHpf;
};
