#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "Dynamix": Waves MV2 behaviour, fitted black-box to its renders (Tools/CompReference, mv2_fit).
//  * Low Level (0..48 dB) is upward compression: a parallel, heavily compressed copy mixed in at
//    10^(Low/20) - 1, so quiet passages come up by Low and loud ones barely move;
//  * High Level (-48..0 dB) is downward compression with automatic makeup: the signal is lifted by
//    |High| into a soft limiter (~-3 dBFS), so loud passages are held while quiet ones come up;
//  * both read the same level and add in parallel: gain = gLow + gHigh - 1 (linear), as MV2 does;
//  * detector: stereo-linked peak with a short hold (clean at 1 kHz, a little bass ripple like MV2's),
//    instant attack, program-dependent release (quick after short peaks, slow after held ones);
//  * lookahead, as MV2's (64 samples at 44.1 / 48 kHz, 128 at 88.2 / 96): the slot delays the audio and the
//    detector reads it early; the gain is the lowest wanted over the lookahead, then two moving averages of half
//    of it, so it glides down along an S-curve and lands exactly as the loud sound arrives, and blips shorter
//    than the lookahead (the hold running out, sample-grid wobble on high notes) never reach the audio;
//  * Output (-48..0 dB).
class DynamixModule
{
public:
    struct Voicing
    {
        float lowThrDb, lowRatio, lowKneeDb;            // the Low path's compressor
        float highThrDb, highRatio, highKneeDb, highDepthDb; // High: limiter on level + |High|; depth 1 - e^(-|High| / highDepthDb)
        float holdSec;                                  // peak hold
        float fastReleaseSec, slowReleaseSec, chargeSec; // release: fast env + a slow env that charges while held
    };

    static constexpr Voicing mv2Voicing { -30.0084f, 867.7932f, 49.8441f, -0.8742f, 59.5896f, 46.8497f, 6.8672f,
                                          0.001043f, 0.00143f, 0.74146f, 0.06114f };

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        outputSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        setVoicing (v);
        reset();
    }

    void reset()
    {
        scHpf.reset();
        held = 0.0f;
        holdLeft = 0;
        fastDb = slowDb = -120.0f;
        smoother.reset();
        outputSmoothed.setCurrentAndTargetValue (outputSmoothed.getTargetValue());
        liveHighGrDb.store (0.0f, std::memory_order_relaxed);
        lowLiftDb = 0.0f;
        outputPeakDb = -120.0f;
    }

    // The fit (Tools/CompReference) drives this directly.
    void setVoicing (const Voicing& nv) noexcept
    {
        v = nv;
        holdSamples = juce::jmax (1, (int) std::lround (v.holdSec * sampleRate));
        fastCoeff = coeff (v.fastReleaseSec);
        slowCoeff = coeff (v.slowReleaseSec);
        chargeCoeff = coeff (v.chargeSec);
    }

    // MV2 controls: Low Level 0..48 dB, High Level -48..0 dB, Output -48..0 dB.
    void setParameters (float lowLevelDb, float highLevelDb, float outputDb)
    {
        lowDb = juce::jlimit (0.0f, 48.0f, lowLevelDb);
        highDb = juce::jlimit (-48.0f, 0.0f, highLevelDb);
        outputSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-48.0f, 0.0f, outputDb)));
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    // Lookahead (samples at this module's rate; 0 = none): the slot delays the audio by it and hands the
    // undelayed input over as the key.
    void setLookahead (int samples) noexcept { smoother.setLength (samples); }
    static int lookaheadForHostRate (double hostRate) noexcept { return 64 * juce::jmax (1, juce::roundToInt (hostRate / 44100.0)); }

    // The High Level path's compression (dB), like MV2's High Level meter (the rack's compressor meter).
    float getGainReductionDb() const noexcept { return liveHighGrDb.load (std::memory_order_relaxed); }

    // The card's LOW and OUT meters (audio thread): the Low path's lift and the output peak, both dB.
    float getLowLiftDb() const noexcept { return lowLiftDb; }
    float getOutputPeakDb() const noexcept { return outputPeakDb; }

    // key: the detector's input (2 channels from keyOffset): the external sidechain, or the undelayed input while the
    // slot runs the lookahead; nullptr = detect on the audio itself.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;
        float lastLevelDb = -120.0f, outPeak = 0.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float l = left[i];
            const float r = right != nullptr ? right[i] : l;
            const float dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] : l);
            const float dr = stereo ? scHpf.process (1, key != nullptr ? key[1][keyOffset + i] : r) : dl;
            const float peak = juce::jmax (std::abs (dl), std::abs (dr));

            // Peak with a short hold: a new peak re-arms it, and so does one within 0.1 dB of it (a steady note's
            // sample peaks differ by a hair, and dropping to each would wobble the gain); once it runs out the level
            // drops to the signal (bass, whose peaks are further apart than the hold, ripples as on MV2).
            if (peak >= held) { held = peak; holdLeft = holdSamples; }
            else if (peak >= held * rearmRatio) holdLeft = holdSamples;
            else if (--holdLeft <= 0) { held = peak; holdLeft = holdSamples; }
            const float inDb = juce::Decibels::gainToDecibels (held, -120.0f);

            // Instant attack; release: a fast envelope, and a slow one that charges while the level is held.
            fastDb = inDb > fastDb ? inDb : fastDb + fastCoeff * (inDb - fastDb);
            slowDb += (fastDb > slowDb ? chargeCoeff : slowCoeff) * (fastDb - slowDb);
            const float levelDb = juce::jmax (fastDb, slowDb);

            const float gain = smoother.process (staticGain (v, levelDb, lowDb, highDb)) * outputSmoothed.getNextValue();
            lastLevelDb = levelDb;
            left[i] = l * gain;
            if (right != nullptr)
                right[i] = r * gain;
            outPeak = juce::jmax (outPeak, std::abs (left[i]), right != nullptr ? std::abs (right[i]) : 0.0f);
        }

        lowLiftDb = juce::Decibels::gainToDecibels (lowGain (v, lastLevelDb, lowDb), -120.0f);
        outputPeakDb = juce::Decibels::gainToDecibels (outPeak, -120.0f);
        liveHighGrDb.store (highReductionDb (v, lastLevelDb, highDb), std::memory_order_relaxed);
    }

private:
    static float compressDb (float x, float thr, float ratio, float knee) noexcept
    {
        const auto over = x - thr, slope = 1.0f - 1.0f / juce::jmax (1.0f, ratio);
        if (over <= -0.5f * knee) return 0.0f;
        if (over >= 0.5f * knee) return slope * over;
        const auto k = over + 0.5f * knee;
        return slope * k * k / (2.0f * knee);
    }

    static float highReductionDb (const Voicing& v, float levelDb, float highDb) noexcept
    {
        const auto amount = -highDb;
        const auto depth = 1.0f - std::exp (-amount / juce::jmax (0.1f, v.highDepthDb));
        return depth * compressDb (levelDb + amount, v.highThrDb, v.highRatio, v.highKneeDb);
    }

    // The Low path alone (linear): 1 + (10^(Low/20) - 1) x its compressor's gain.
    static float lowGain (const Voicing& v, float levelDb, float lowDb) noexcept
    {
        return 1.0f + (juce::Decibels::decibelsToGain (lowDb) - 1.0f)
                    * juce::Decibels::decibelsToGain (-compressDb (levelDb, v.lowThrDb, v.lowRatio, v.lowKneeDb));
    }

    static float staticGain (const Voicing& v, float levelDb, float lowDb, float highDb) noexcept
    {
        const auto gLow = lowGain (v, levelDb, lowDb);
        const auto gHigh = juce::Decibels::decibelsToGain (-highDb - highReductionDb (v, levelDb, highDb));
        return juce::jmax (1.0e-6f, gLow + gHigh - 1.0f);
    }

    float coeff (double seconds) const noexcept { return (float) (1.0 - std::exp (-1.0 / (juce::jmax (1.0e-5, seconds) * sampleRate))); }

    // Sliding minimum over the lookahead, then two moving averages of half of it.
    struct LookaheadGain
    {
        SlidingMin lowest;
        MovingAverage box1, box2;
        int len = 0;

        void setLength (int samples) noexcept
        {
            const auto l = juce::jlimit (0, SlidingMin::maxLen, samples & ~1);
            if (l != len) { len = l; lowest.setLength (l); box1.setLength (l / 2); box2.setLength (l / 2); }
        }
        void reset() noexcept { lowest.reset(); box1.reset(); box2.reset(); }

        float process (float g) noexcept { return len == 0 ? g : box2.process (box1.process (lowest.process (g))); }
    };

    double sampleRate = 48000.0;
    Voicing v = mv2Voicing;
    float lowDb = 0.0f, highDb = 0.0f;
    float held = 0.0f, fastDb = -120.0f, slowDb = -120.0f;
    int holdLeft = 0, holdSamples = 192;
    static constexpr float rearmRatio = 0.98855f; // -0.1 dB
    float fastCoeff = 0.001f, slowCoeff = 0.0001f, chargeCoeff = 0.0001f;
    SidechainHighPass scHpf;
    LookaheadGain smoother;
    juce::SmoothedValue<float> outputSmoothed { 1.0f };
    std::atomic<float> liveHighGrDb { 0.0f };
    float lowLiftDb = 0.0f, outputPeakDb = -120.0f;
};
