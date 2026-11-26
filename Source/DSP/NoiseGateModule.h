#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include "VoxalistSignalLevel.h"

// Vocal gate / expander with the control surface of FabFilter Pro-G (Threshold, Ratio, Range,
// Attack, Hold, Release, Knee, Lookahead, 48 dB/oct side-chain filters, Audition) and its
// Classic / Clean / Vocal styles, fitted black box to Pro-G renders (prog_probe.py):
//  - Threshold reads the side chain's peak (a sine opens exactly at its peak). The detector holds
//    a peak 5 ms, then falls with a 5 ms time constant, so steady noise reads ~10 dB over its RMS.
//  - Hysteresis per style: it opens at Threshold and closes hysteresisDb below it.
//  - While it's closed, the reduction is (Ratio - 1) dB per dB under Threshold, minus a 4.2 dB dead
//    band, with the soft knee lying entirely below Threshold, and never more than Range.
//  - Classic: dB-domain gain. Attack crosses the full Range in Attack ms, and release is a dB
//    one-pole that starts after max(Hold, release delay).
//  - Clean: linear-gain one-poles. Release runs up to ~3x faster after short notes.
//  - Vocal: side chain +25 dB above ~5 kHz (breaths and consonants open it), 2-pole linear-gain
//    smoothing (opens over ~30 ms whatever Attack is below that, releases on an S-curve).
// Lookahead: the rack slot delays the audio by a fixed 10 ms whenever Lookahead is on (like Pro-G)
// and hands the gate the undelayed input. The gate then delays its side chain by (10 - Lookahead) ms.
class NoiseGateModule
{
public:
    enum Style { classic = 0, clean = 1, vocal = 2 };
    static constexpr double lookaheadLatencySeconds = 0.010;
    static constexpr int historySize = 2048; // 5 ms points -> 10 s
    static constexpr double historyIntervalSeconds = 0.005;
    static constexpr int maxDelayRing = 16384; // > 10 ms at 4x 384 kHz

    struct Settings
    {
        int style = clean;
        float thresholdDb = -40.0f, ratio = 5.0f, rangeDb = 40.0f, kneeDb = 0.0f;
        float attackMs = 1.0f, holdMs = 25.0f, releaseMs = 300.0f, lookaheadMs = 2.0f;
        float scHpfHz = 80.0f, scLpfHz = 20000.0f;
        bool audition = false;
    };

    // Input / output peak per 5 ms, written by the audio thread, read by the editor.
    struct History
    {
        std::array<float, historySize> inDb {}, outDb {}, detectorDb {}; // detector = what the gate hears
        std::atomic<int> written { 0 }; // total points ever written
        std::atomic<float> thresholdDb { -40.0f }, closeDb { -47.6f }, gainDb { 0.0f };
    };

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        scDelay.setSize (2, maxDelayRing, false, false, true); // fixed: prepare runs on OS switches
        scMask = maxDelayRing - 1;
        detectorHold = (int) std::round (0.005 * sampleRate);
        detectorDecay = (float) std::exp (-1.0 / (0.005 * sampleRate));
        historyInterval = juce::jmax (1, (int) std::round (historyIntervalSeconds * sampleRate));
        audioDelay = 0; // the slot re-applies Lookahead after every prepare
        for (auto& c : vocalHp)
        {
            c[0].set (TptSvf::Mode::highPass, sampleRate, 5000.0, 0.7071067811865476);
            c[1].set (TptSvf::Mode::highPass, sampleRate, 5000.0, 0.7071067811865476);
        }
        filtersDirty = true;
        reset();
    }

    void reset()
    {
        scDelay.clear();
        scWrite = 0;
        for (auto& ch : hpf) for (auto& s : ch) s.reset();
        for (auto& ch : lpf) for (auto& s : ch) s.reset();
        for (auto& ch : vocalHp) for (auto& s : ch) s.reset();
        env = 0.0f;
        envHold = 0;
        open = false; // starts closed, like Pro-G: the first note opens it
        holdLeft = 0;
        openRun = 0;
        releaseScale = 1.0f;
        gainDbState = -200.0f;
        g1 = g2 = gClean = gain = tailGain = 0.0f;
        attenuationDb = 0.0f;
        histCount = 0;
        histIn = histOut = histDetector = 0.0f;
    }

    // delaySamples = the slot's audio delay (0 = Lookahead off). Set while the rack is silent.
    void setLookaheadDelay (int delaySamples) noexcept
    {
        audioDelay = juce::jlimit (0, scMask - 1, delaySamples);
        scDelay.clear();
        scWrite = 0;
    }

    void setParameters (const Settings& s)
    {
        if (std::abs (s.scHpfHz - settings.scHpfHz) > 1.0e-3f || std::abs (s.scLpfHz - settings.scLpfHz) > 1.0e-3f)
            filtersDirty = true;
        settings = s;
        settings.style = juce::jlimit (0, 2, s.style);
        settings.ratio = juce::jlimit (1.0f, 100.0f, s.ratio);
        settings.rangeDb = juce::jlimit (0.0f, 100.0f, s.rangeDb);
        settings.kneeDb = juce::jlimit (0.0f, 30.0f, s.kneeDb);

        const auto ms = [this] (float v) { return juce::jmax (1.0e-3, (double) v * 0.001 * sampleRate); };
        const auto onePole = [] (double samples) { return (float) std::exp (-1.0 / juce::jmax (1.0e-3, samples)); };
        const auto rel = (double) juce::jlimit (1.0f, 5000.0f, s.releaseMs);
        const auto atk = (double) juce::jlimit (0.0f, 1000.0f, s.attackMs);
        hysteresisDb = settings.style == classic ? 7.0f : settings.style == clean ? 11.0f : 7.6f;

        switch (settings.style)
        {
            case classic:
                attackDbStep = atk < 0.005 ? 1.0e9f : (float) ((double) settings.rangeDb / ms ((float) (0.67 * atk)));
                releaseCoeff = onePole (ms ((float) (45.0 + 0.37 * rel)));
                holdSamples = (int) ms (juce::jmax (juce::jlimit (0.0f, 250.0f, s.holdMs), (float) (4.0 + 0.14 * rel)));
                break;
            case clean:
                attackCoeff = onePole (ms ((float) juce::jmax (0.15, atk / 3.0)));
                attackSlew = (float) (1.0 / ms ((float) (0.75 * juce::jmin (1.0, atk))));
                releaseCoeff = onePole (ms ((float) (75.0 + 0.2 * rel)));
                holdSamples = (int) ms (juce::jlimit (0.0f, 250.0f, s.holdMs));
                break;
            default:
                attackCoeff = onePole (ms ((float) juce::jmax (10.0, atk / 3.0)));
                releaseCoeff = onePole (ms ((float) (35.0 + 0.09 * rel)));
                holdSamples = (int) ms (2.0f * juce::jlimit (0.0f, 250.0f, s.holdMs)); // Pro-G's Vocal style holds ~2x Hold
                break;
        }
        scaledReleaseCoeff = std::pow (releaseCoeff, 1.0f / releaseScale);
        tailCoeff = onePole (ms (settings.style == clean ? 800.0f : 1400.0f));
        tailKnee = settings.style == clean ? 0.00316f : 0.01f; // -50 / -40 dB
        lookaheadSamples = juce::jlimit (0, audioDelay, (int) std::round (juce::jlimit (0.0f, 10.0f, s.lookaheadMs) * 0.001 * sampleRate));
        floorGain = juce::Decibels::decibelsToGain (-settings.rangeDb, -200.0f);

        if (filtersDirty)
        {
            // Pro-G's 48 dB/oct filters measure -12 dB at the set frequency and -1 dB an octave
            // away: four Q 0.707 sections at one frequency, not an 8th-order Butterworth.
            static constexpr std::array<double, 4> q { 0.7071067811865476, 0.7071067811865476, 0.7071067811865476, 0.7071067811865476 };
            hpfOn = settings.scHpfHz > 20.5f;
            lpfOn = settings.scLpfHz < 19500.0f;
            for (auto& ch : hpf)
                for (size_t k = 0; k < 4; ++k) ch[k].set (TptSvf::Mode::highPass, sampleRate, settings.scHpfHz, q[k]);
            for (auto& ch : lpf)
                for (size_t k = 0; k < 4; ++k) ch[k].set (TptSvf::Mode::lowPass, sampleRate, settings.scLpfHz, q[k]);
            filtersDirty = false;
        }

        history.thresholdDb.store (settings.thresholdDb, std::memory_order_relaxed);
        history.closeDb.store (settings.thresholdDb - hysteresisDb, std::memory_order_relaxed);
    }

    // sidechain: the external key, or the slot's undelayed input when Lookahead is on (the audio is
    // then delayed by the slot), else nullptr to detect on the audio itself.
    void process (juce::AudioBuffer<float>& buffer, const float* const* sidechain = nullptr, int scOffset = 0)
    {
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());
        const auto threshold = settings.thresholdDb;
        const auto closeAt = threshold - hysteresisDb;
        const auto ratioSlope = settings.ratio - 1.0f;
        const auto knee = settings.kneeDb;
        const auto range = settings.rangeDb;
        const auto scRead = audioDelay - lookaheadSamples;
        float minGain = 1.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float level = 0.0f, inPeak = 0.0f;
            std::array<float, 2> audition { 0.0f, 0.0f };
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto x = buffer.getSample (ch, i);
                inPeak = juce::jmax (inPeak, std::abs (x));
                double s = x;
                if (sidechain != nullptr && audioDelay > 0)
                {
                    auto* ring = scDelay.getWritePointer (ch);
                    ring[scWrite] = sidechain[ch][scOffset + i];
                    s = ring[(scWrite - scRead) & scMask];
                }
                else if (sidechain != nullptr)
                {
                    s = sidechain[ch][scOffset + i]; // external key, no Lookahead
                }
                if (hpfOn) for (auto& f : hpf[(size_t) ch]) s = f.process (s);
                if (lpfOn) for (auto& f : lpf[(size_t) ch]) s = f.process (s);
                audition[(size_t) ch] = (float) s;
                if (settings.style == vocal)
                {
                    auto& v = vocalHp[(size_t) ch];
                    s += 20.0 * v[1].process (v[0].process (s)); // +26 dB above ~5 kHz
                }
                level = juce::jmax (level, (float) std::abs (s));
            }
            if (sidechain != nullptr && audioDelay > 0)
                scWrite = (scWrite + 1) & scMask;

            // Peak detector: instant rise, 10 ms hold, 10 ms fall.
            if (level >= env) { env = level; envHold = detectorHold; }
            else if (envHold > 0) --envHold;
            else env *= detectorDecay;
            const auto levelDb = juce::Decibels::gainToDecibels (env, -200.0f);

            if (levelDb >= threshold)
            {
                if (! open) openRun = 0;
                open = true;
                holdLeft = holdSamples;
            }
            else if (open)
            {
                if (levelDb >= closeAt) holdLeft = holdSamples;
                else if (holdLeft > 0) --holdLeft;
                else
                {
                    open = false;
                    releaseScale = juce::jlimit (0.3f, 1.0f, (float) openRun / (float) (0.25 * sampleRate));
                    if (settings.style == clean)
                        scaledReleaseCoeff = std::pow (releaseCoeff, 1.0f / releaseScale);
                }
            }
            if (open) ++openRun;

            float reductionDb = 0.0f;
            if (! open)
            {
                const auto under = threshold - levelDb;
                const auto curve = under <= knee ? ratioSlope * under * under / (2.0f * juce::jmax (1.0e-3f, knee))
                                                 : ratioSlope * (under - 0.5f * knee);
                reductionDb = juce::jlimit (0.0f, range, curve - 4.2f);
            }
            const auto targetDb = -reductionDb;

            switch (settings.style)
            {
                case classic:
                    gainDbState = juce::jmax (-range, gainDbState);
                    gainDbState = targetDb > gainDbState ? juce::jmin (targetDb, gainDbState + attackDbStep)
                                                         : targetDb + (gainDbState - targetDb) * releaseCoeff;
                    gain = juce::Decibels::decibelsToGain (gainDbState, -200.0f);
                    break;
                case clean:
                {
                    const auto t = juce::Decibels::decibelsToGain (targetDb, -200.0f);
                    if (t > gClean)
                        gClean = juce::jmin (t + (gClean - t) * attackCoeff, gClean + attackSlew);
                    else
                        gClean = t + (gClean - t) * scaledReleaseCoeff;
                    gClean = juce::jmax (gClean, floorGain);
                    gain = gClean;
                    break;
                }
                default:
                {
                    const auto t = juce::Decibels::decibelsToGain (targetDb, -200.0f);
                    const auto c = t > g2 ? attackCoeff : releaseCoeff;
                    g1 = t + (g1 - t) * c;
                    g2 = g1 + (g2 - g1) * c;
                    gain = g2;
                    break;
                }
            }
            gain = juce::jlimit (floorGain, 1.0f, gain);
            g1 = juce::jmax (g1, floorGain);
            g2 = juce::jmax (g2, floorGain);

            // Clean / Vocal: below -50 / -40 dB Pro-G keeps fading only slowly (dB one-pole, 0.8 / 1.4 s),
            // so a deep Range never drops the room tone off a cliff.
            if (settings.style != classic)
            {
                if (gain >= tailKnee || gain >= tailGain)
                    tailGain = gain;
                else
                {
                    const auto fastDb = juce::Decibels::gainToDecibels (gain, -200.0f);
                    const auto tailDb = juce::Decibels::gainToDecibels (tailGain, -200.0f);
                    tailGain = juce::Decibels::decibelsToGain (fastDb + (tailDb - fastDb) * tailCoeff, -200.0f);
                }
                gain = tailGain;
            }
            minGain = juce::jmin (minGain, gain);

            float outPeak = 0.0f;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {
                const auto y = settings.audition ? audition[(size_t) juce::jmin (ch, numChannels - 1)]
                                                 : buffer.getSample (ch, i) * gain;
                buffer.setSample (ch, i, y);
                outPeak = juce::jmax (outPeak, std::abs (y));
            }

            histIn = juce::jmax (histIn, inPeak);
            histDetector = juce::jmax (histDetector, env);
            histOut = juce::jmax (histOut, outPeak);
            if (++histCount >= historyInterval)
            {
                const auto w = history.written.load (std::memory_order_relaxed);
                history.inDb[(size_t) (w % historySize)] = juce::Decibels::gainToDecibels (histIn, -100.0f);
                history.outDb[(size_t) (w % historySize)] = juce::Decibels::gainToDecibels (histOut, -100.0f);
                history.detectorDb[(size_t) (w % historySize)] = juce::Decibels::gainToDecibels (histDetector, -100.0f);
                history.written.store (w + 1, std::memory_order_release);
                histCount = 0;
                histIn = histOut = histDetector = 0.0f;
            }
        }

        attenuationDb = juce::jlimit (0.0f, 100.0f, -juce::Decibels::gainToDecibels (minGain, -100.0f));
        history.gainDb.store (-attenuationDb, std::memory_order_relaxed);
    }

    float getGainReductionDb() const noexcept { return attenuationDb; }
    const History& getHistory() const noexcept { return history; }

private:
    Settings settings;
    double sampleRate = 48000.0;

    juce::AudioBuffer<float> scDelay;
    int scMask = 0, scWrite = 0, audioDelay = 0, lookaheadSamples = 0;

    std::array<std::array<TptSvf, 4>, 2> hpf, lpf;
    std::array<std::array<TptSvf, 2>, 2> vocalHp;
    bool hpfOn = true, lpfOn = false, filtersDirty = true;

    int detectorHold = 480;
    float detectorDecay = 0.998f, env = 0.0f;
    int envHold = 0;

    float hysteresisDb = 7.6f, floorGain = 0.01f;
    float attackDbStep = 1.0f, attackCoeff = 0.99f, attackSlew = 1.0f, releaseCoeff = 0.999f, releaseScale = 1.0f, scaledReleaseCoeff = 0.999f;
    int holdSamples = 1200, holdLeft = 0, openRun = 0;
    bool open = false;
    float gainDbState = -200.0f, g1 = 0.0f, g2 = 0.0f, gain = 0.0f, attenuationDb = 0.0f;

    float tailKnee = 0.01f;
    float tailGain = 0.0f, tailCoeff = 0.9999f, gClean = 0.0f;

    History history;
    int historyInterval = 240, histCount = 0;
    float histIn = 0.0f, histOut = 0.0f, histDetector = 0.0f;
};
