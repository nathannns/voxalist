#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include "VoxalistSignalLevel.h"

// Vocal gate / expander with the control surface of FabFilter Pro-G (Threshold, Ratio, Range,
// Attack, Hold, Release, Knee, Lookahead, 48 dB/oct side-chain filters, Audition) and its
// Classic / Clean / Vocal styles. Fitted on Pro-G's gain read sample by sample (it is a pure gain at
// zero latency) on steps, ramps, low tones, HF bursts and real vocal takes (Tools/GateReference):
//  - Threshold reads the side chain's peak: DC, sines, squares and pulses of equal peak all read the
//    same. Open / close follows a short-hold peak detector; the expander level below Threshold
//    follows a longer-held one, so a low voice does not ripple the gain.
//  - Closed-state law: Offset - (Ratio - 1) x dB under Threshold (soft knee below Threshold),
//    floored at -Range; Offset is 8 dB (Classic), 4.4 dB (Clean), 0 (Vocal). Classic's Knee also
//    steepens the slope by 1 + Knee (Ratio - 1) / 150.
//  - Classic works in dB and holds its gain state 8 dB above unity while open (clipped at the
//    output), so a release first falls through that headroom: a deep Range starts falling sooner,
//    as in Pro-G. Attack = a one-pole covering 90% in Attack ms, release = Release / ln 10 + ~10 ms,
//    then a release-only ~43 ms smoother. Effective Hold is about half the knob.
//  - Clean and Vocal work on linear gain and ease into a deep Range: Clean adds a slow tail (a
//    -50..-44 dB share of the gain that fades over ~0.7-1.1 s, longer for longer Release), Vocal a
//    soft floor (the floor itself starts near -50 dB and fades to -Range over ~0.9 s). Clean also
//    releases faster after short notes (program dependence).
//  - Vocal: side chain +26 dB above ~5 kHz, and the attack slows in proportion to that HF band's
//    level, so breaths, clicks and esses fade in gently while voiced onsets follow Attack.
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

    // Per-style constants fitted to Pro-G (Tools/GateReference/prog_fit.py). Times in ms; "Per"
    // terms scale the knob.
    struct Voicing
    {
        bool linearGain;                 // gain state in linear gain (Clean, Vocal) or dB (Classic)
        float headroomDb, offsetDb;      // state above unity while open; closed-state law offset
        float hysteresisDb;
        float holdPer, holdOffsetMs;     // effective hold = holdPer x Hold + offset
        float detectorHoldMs, detectorFallMs, levelHoldMs, levelFallMs; // open/close and expander-level peak readers
        float attackBaseMs, attackPer;   // attack one-pole
        float hfSlowMs, hfFallMs;        // Vocal: attack + hfSlowMs per unit of HF-band peak (falling over hfFallMs)
        float releaseBaseMs, releasePer; // release one-pole
        float shortNoteScale, chargeMs;  // release x (scale + (1 - scale) x note clock), the clock rises while open
        float smoothMs, smoothPer;       // release-only second stage
        float softFloorBase, softFloorPer, softFloorMs; // linear gain where the soft floor starts, and its fade
        float tailBase, tailPer, tailMs, tailMsPer;     // slow tail: (1 - w) g + w x tail, tail falls toward g
    };

    static const Voicing& voicing (int style) noexcept
    {
        static const std::array<Voicing, 3> table { {
            // Classic
            { false, 8.0f, 8.0f, 7.79935f, 0.511114f, -1.78444f, 4.0f, 1.80712f, 10.0f, 2.00144f, 0.0f, 0.434547f, 0.0f, 10.0f, 9.7576f, 0.435555f, 1.0f, 100.0f, 42.4099f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
            // Clean
            { true, 0.0f, 4.4f, 6.52321f, 1.2021f, 0.146794f, 2.0f, 2.31193f, 0.0f, 0.0f, 2.42061f, 0.376973f, 0.0f, 10.0f, 94.3558f, 0.134205f, 0.11768f, 149.962f, 0.693533f, 0.0771898f, 0.0f, 0.0f, 0.0f, 0.000295415f, 0.00000769f, 576.755f, 1.07492f },
            // Vocal
            { true, 0.0f, 0.0f, 4.12832f, 1.95061f, -8.30458f, 2.0f, 6.20567f, 0.0f, 0.0f, 2.1743f, 0.306983f, 509.869f, 12.6104f, 47.9628f, 0.151883f, 1.0f, 100.0f, 22.9862f, 0.00283454f, 0.00334487f, 0.00001815f, 887.747f, 0.0f, 0.0f, 0.0f, 0.0f },
        } };
        return table[(size_t) juce::jlimit (0, 2, style)];
    }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        scDelay.setSize (2, maxDelayRing, false, false, true); // fixed: prepare runs on OS switches
        scMask = maxDelayRing - 1;
        historyInterval = juce::jmax (1, (int) std::round (historyIntervalSeconds * sampleRate));
        audioDelay = 0; // the slot re-applies Lookahead after every prepare
        for (auto& c : vocalHp)
        {
            c[0].set (TptSvf::Mode::highPass, sampleRate, 5000.0, 0.7071067811865476);
            c[1].set (TptSvf::Mode::highPass, sampleRate, 5000.0, 0.7071067811865476);
        }
        filtersDirty = true;
        styleApplied = -1;
        reset();
    }

    void reset()
    {
        scDelay.clear();
        scWrite = 0;
        for (auto& ch : hpf) for (auto& s : ch) s.reset();
        for (auto& ch : lpf) for (auto& s : ch) s.reset();
        for (auto& ch : vocalHp) for (auto& s : ch) s.reset();
        env = levelEnv = hfEnv = 0.0f;
        envHold = levelHold = 0;
        open = false; // starts closed, like Pro-G: the first note opens it
        holdLeft = 0;
        charge = 0.0f;
        resetGainState();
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
        const auto& v = voicing (settings.style);
        if (settings.style != styleApplied)
        {
            if (styleApplied < 0)
                resetGainState(); // first settings after prepare: closed, in this style's domain
            else if (v.linearGain != voicing (styleApplied).linearGain)
                resetGainState (gainNow); // carry the current gain across a domain switch
            styleApplied = settings.style;
        }

        const auto coeff = [this] (double ms) { return ms <= 1.0e-6 ? 0.0f : (float) std::exp (-1.0 / (ms * 0.001 * sampleRate)); };
        const auto rel = (double) juce::jlimit (0.0f, 5000.0f, s.releaseMs);
        const auto atk = (double) juce::jlimit (0.0f, 1000.0f, s.attackMs);
        const auto hold = (double) juce::jlimit (0.0f, 250.0f, s.holdMs);
        detectorHold = (int) std::round (v.detectorHoldMs * 0.001 * sampleRate);
        detectorFall = coeff (v.detectorFallMs);
        levelHoldSamples = (int) std::round (v.levelHoldMs * 0.001 * sampleRate);
        levelFall = coeff (v.levelFallMs);
        holdSamples = (int) std::round (juce::jmax (0.0, v.holdPer * hold + v.holdOffsetMs) * 0.001 * sampleRate);
        attackMs = v.attackBaseMs + v.attackPer * atk;
        attackCoeff = coeff (attackMs);
        hfFall = coeff (v.hfFallMs);
        releaseMs = v.releaseBaseMs + v.releasePer * rel;
        chargeCoeff = coeff (v.chargeMs);
        smoothRelease = coeff (v.smoothMs + v.smoothPer * rel);
        softStart = v.softFloorBase + v.softFloorPer * (float) rel;
        softFall = coeff (v.softFloorMs);
        tailWeight = v.tailBase + v.tailPer * (float) rel;
        tailFall = coeff (v.tailMs + v.tailMsPer * rel);
        releaseScaleApplied = -1.0f;

        lookaheadSamples = juce::jlimit (0, audioDelay, (int) std::round (juce::jlimit (0.0f, 10.0f, s.lookaheadMs) * 0.001 * sampleRate));
        floorDb = -settings.rangeDb;
        floorGain = juce::Decibels::decibelsToGain (floorDb, -200.0f);
        slope = (settings.ratio - 1.0f) * (settings.style == classic ? 1.0f + settings.kneeDb * (settings.ratio - 1.0f) / 150.0f : 1.0f);

        if (filtersDirty)
        {
            // Pro-G's 48 dB/oct filters measure -12 dB at the set frequency and -1 dB an octave
            // away: four Q 0.707 sections at one frequency, not an 8th-order Butterworth.
            hpfOn = settings.scHpfHz > 20.5f;
            lpfOn = settings.scLpfHz < 19500.0f;
            for (auto& ch : hpf)
                for (auto& f : ch) f.set (TptSvf::Mode::highPass, sampleRate, settings.scHpfHz, 0.7071067811865476);
            for (auto& ch : lpf)
                for (auto& f : ch) f.set (TptSvf::Mode::lowPass, sampleRate, settings.scLpfHz, 0.7071067811865476);
            filtersDirty = false;
        }

        history.thresholdDb.store (settings.thresholdDb, std::memory_order_relaxed);
        history.closeDb.store (settings.thresholdDb - v.hysteresisDb, std::memory_order_relaxed);
    }

    // sidechain: the external key, or the slot's undelayed input when Lookahead is on (the audio is
    // then delayed by the slot), else nullptr to detect on the audio itself.
    void process (juce::AudioBuffer<float>& buffer, const float* const* sidechain = nullptr, int scOffset = 0)
    {
        const auto& v = voicing (settings.style);
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());
        const auto threshold = settings.thresholdDb;
        const auto closeAt = threshold - v.hysteresisDb;
        const auto knee = settings.kneeDb;
        const auto headroom = v.headroomDb;
        const auto scRead = audioDelay - lookaheadSamples;
        const auto openTarget = v.linearGain ? juce::Decibels::decibelsToGain (headroom) : headroom;
        const bool ownLevel = v.levelHoldMs > 0.0f || v.levelFallMs > 0.0f, hfSlow = v.hfSlowMs > 0.0f;
        float minGain = 1.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float level = 0.0f, inPeak = 0.0f, hfBand = 0.0f;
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
                    auto& h = vocalHp[(size_t) ch];
                    const auto band = 20.0 * h[1].process (h[0].process (s)); // +26 dB above ~5 kHz
                    hfBand = juce::jmax (hfBand, (float) std::abs (band));
                    s += band;
                }
                level = juce::jmax (level, (float) std::abs (s));
            }
            if (sidechain != nullptr && audioDelay > 0)
                scWrite = (scWrite + 1) & scMask;

            // Peak detector: instant rise, short hold, fast fall.
            if (level >= env) { env = level; envHold = detectorHold; }
            else if (envHold > 0) --envHold;
            else env *= detectorFall;
            const auto levelDb = juce::Decibels::gainToDecibels (env, -200.0f);
            // The expander level below Threshold holds its peaks longer than the open / close reader.
            if (level >= levelEnv) { levelEnv = level; levelHold = levelHoldSamples; }
            else if (levelHold > 0) --levelHold;
            else levelEnv *= levelFall;
            hfEnv = hfBand >= hfEnv ? hfBand : hfEnv * hfFall;

            if (levelDb >= threshold)
            {
                if (! open) charge = 0.0f; // the note-length clock restarts with every opening
                open = true;
                holdLeft = holdSamples;
            }
            else if (open)
            {
                if (levelDb >= closeAt) holdLeft = holdSamples;
                else if (holdLeft > 0) --holdLeft;
                else open = false;
            }
            if (open) charge = 1.0f + (charge - 1.0f) * chargeCoeff;

            float targetDb = headroom;
            if (! open)
            {
                const auto under = threshold - (ownLevel ? juce::Decibels::gainToDecibels (levelEnv, -200.0f) : levelDb);
                const auto curve = under <= knee ? slope * under * under / (2.0f * juce::jmax (1.0e-3f, knee))
                                                 : slope * (under - 0.5f * knee);
                targetDb = juce::jlimit (floorDb, headroom, v.offsetDb - curve);
            }
            // Vocal: HF in the side chain slows the attack (breaths and clicks fade in gently).
            const auto attack = hfSlow ? (float) std::exp (-1.0 / ((attackMs + v.hfSlowMs * hfEnv) * 0.001 * sampleRate)) : attackCoeff;

            float gain;
            if (v.linearGain)
            {
                const auto t = juce::Decibels::decibelsToGain (targetDb, -200.0f);
                const auto up = open ? openTarget : t;
                state = juce::jmax (floorGain, state);
                state = up > state ? up + (state - up) * attack : t + (state - t) * release (v);
                const auto m = juce::jmin (1.0f, state);
                smooth = m > smooth ? m : m + (smooth - m) * smoothRelease;
                gain = juce::jmax (floorGain, smooth);
                if (softStart > 0.0f && floorGain < 1.0f)
                {
                    // Soft floor: starts softStart below unity when the gate closes and fades toward -Range.
                    soft = open ? softStart : soft * softFall;
                    const auto f = juce::jmax (floorGain, soft);
                    gain = f + (1.0f - f) * (gain - floorGain) / (1.0f - floorGain);
                }
                else if (tailWeight > 0.0f)
                {
                    // Slow tail: a small share of the gain fades over ~1 s, so a deep Range eases in.
                    tail = gain >= tail ? gain : gain + (tail - gain) * tailFall;
                    gain = (1.0f - tailWeight) * gain + tailWeight * tail;
                }
            }
            else
            {
                const auto up = open ? openTarget : targetDb;
                state = juce::jmax (floorDb, state);
                state = up > state ? up + (state - up) * attack : targetDb + (state - targetDb) * release (v);
                const auto m = juce::jmin (0.0f, state);
                smooth = m > smooth ? m : m + (smooth - m) * smoothRelease;
                gain = juce::Decibels::decibelsToGain (juce::jmax (floorDb, smooth), -200.0f);
            }
            gainNow = gain;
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
    // Release coefficient, slower after longer notes (Clean); recomputed only when the note clock moved.
    float release (const Voicing& v) noexcept
    {
        const auto scale = v.shortNoteScale + (1.0f - v.shortNoteScale) * charge;
        if (scale != releaseScaleApplied)
        {
            releaseScaleApplied = scale;
            releaseCoeff = (float) std::exp (-1.0 / (juce::jmax (1.0e-3, releaseMs * scale) * 0.001 * sampleRate));
        }
        return releaseCoeff;
    }

    // Gain state at `gain` (closed = the floor), in the current style's domain.
    void resetGainState (float gain = 0.0f) noexcept
    {
        const bool lin = voicing (settings.style).linearGain;
        state = smooth = lin ? gain : juce::Decibels::gainToDecibels (gain, -200.0f);
        gainNow = tail = gain;
        soft = 0.0f;
    }

    Settings settings;
    double sampleRate = 48000.0;
    int styleApplied = -1;

    juce::AudioBuffer<float> scDelay;
    int scMask = 0, scWrite = 0, audioDelay = 0, lookaheadSamples = 0;

    std::array<std::array<TptSvf, 4>, 2> hpf, lpf;
    std::array<std::array<TptSvf, 2>, 2> vocalHp;
    bool hpfOn = true, lpfOn = false, filtersDirty = true;

    int detectorHold = 96, envHold = 0, levelHoldSamples = 0, levelHold = 0;
    float detectorFall = 0.99f, env = 0.0f, levelFall = 0.0f, levelEnv = 0.0f, hfFall = 0.0f, hfEnv = 0.0f;

    float floorDb = -40.0f, floorGain = 0.01f, slope = 4.0f;
    int holdSamples = 1200, holdLeft = 0;
    bool open = false;
    float attackCoeff = 0.99f, releaseCoeff = 0.999f, chargeCoeff = 0.999f, smoothRelease = 0.999f, softFall = 0.9999f;
    double releaseMs = 100.0, attackMs = 1.0;
    float releaseScaleApplied = -1.0f, charge = 0.0f, softStart = 0.0f, soft = 0.0f, tailWeight = 0.0f, tailFall = 0.0f, tail = 0.0f;
    float state = 0.0f, smooth = 0.0f, gainNow = 0.0f, attenuationDb = 0.0f;

    History history;
    int historyInterval = 240, histCount = 0;
    float histIn = 0.0f, histOut = 0.0f, histDetector = 0.0f;
};
