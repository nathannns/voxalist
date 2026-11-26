#pragma once
#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// Ported from Threadline (Source/DSP/TapeModule.h/.cpp). Changes for Voxalist:
//   * Drive is anchored to a vocal: Drive noon records the nominal -18 dBFS RMS vocal
//     (0 VU, +4 dBu) at the A80's reference level, where Threadline anchored its
//     calibrated 100 mV RMS guitar. Everything after the record gain is unchanged.
//   * No oversampler of its own: Voxalist runs the whole rack oversampled, so the
//     module works at the slot rate with zero latency, and the dry-delay path that
//     compensated its oversampler is gone with it.
//   * Allocation-free prepare(): Voxalist re-prepares modules on the audio thread when
//     the oversampling changes, so the wow buffer is sized once (40 ms at 768 kHz) and
//     per-channel state is a fixed array.
//
// A calibrated tape machine: the record level (Drive) pushes a fixed magnetic
// transfer curve between the standard record pre-emphasis and its exact
// playback inverse, and the playback response follows the machine. Both
// machines are fitted to black-box measurements of IK Multimedia's T-RackS
// models (2026-10-24, HostRender sweeps):
//
//   Studio   -- Tape Machine 80 (Studer A80), 15 ips, 456 tape. Its THD
//               (3rd harmonic dominant, 2nd ~20 dB under) and compression
//               against level fit u / (1 + |u/1.70|^1.5)^(1/1.5) within
//               0.5 dB of gain and ~2 dB of H3 from -18 to +6 dBFS at both
//               100 Hz and 1 kHz. Above about +7 dBFS into tape the record
//               electronics clip (the plugin's own top end, THD -8..-14 dB).
//   Cassette -- TASCAM PORTA ONE (4-track Portastudio), Type II. A much
//               harder knee, u / (1 + |u/0.84|^4.2)^(1/4.2), and more even
//               harmonic (2nd dominant at low level).
//
// Pre-emphasis: NAB 50 us or CCIR 35 us at 15 ips (the A800 manual's record
// amplifier switch), 70 us for Type II cassette, each limited to +14 dB.
// Small-signal, the pair cancels exactly. Drive sweeps the A80 plugin's
// -6..+18 dB input range and the output is compensated by the same amount, so
// engaging Tape does not change the small-signal level at any Drive. Mix blends
// the saturated and the linear signal inside the path; the machine's response
// stays on whenever Mix is up (Mix 0 is the exact dry signal).
class TapeModule
{
public:
    enum Type { studio, cassette };

    TapeModule() : wowBuffer (2, maxWowSamples) { wowBuffer.clear(); }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        wetMix.reset (sampleRate, 0.02);
        processingBlend.reset (sampleRate, 0.02);
        outputLevel.reset (sampleRate, 0.02);
        recordGain.reset (sampleRate, 0.02);
        wowBlend.reset (sampleRate, 0.02);
        responseType = -1;
        updateResponse();
        reset();
    }

    void reset()
    {
        wowBuffer.clear();
        writeIndex = 0; validSamples = 0; lfoPhase = 0.0f;
        for (auto& state : channels)
        {
            const auto response = state.response;
            state = {};
            state.response = response;
            for (auto& section : state.response)
                section.reset();
        }
        wetMix.setCurrentAndTargetValue (wetMix.getTargetValue());
        processingBlend.setCurrentAndTargetValue (processingBlend.getTargetValue());
        outputLevel.setCurrentAndTargetValue (outputLevel.getTargetValue());
        recordGain.setCurrentAndTargetValue (recordGain.getTargetValue());
        wowBlend.setCurrentAndTargetValue (wowBlend.getTargetValue());
    }

    // option: Studio's NAB/CCIR record EQ switch, or Cassette's dbx noise reduction.
    void setParameters (float drive, float compression, float tone, float age,
                        float mix, float volume, int type, bool option)
    {
        eqStandardCcir = option;
        dbxOn = option;
        tapeType = juce::jlimit (0, 1, type);
        compValue = std::pow (juce::jlimit (0.0f, 1.0f, compression * 0.01f), 0.82f);
        toneValue = juce::jlimit (0.0f, 1.0f, tone * 0.01f);
        ageValue = juce::jlimit (0.0f, 1.0f, age * 0.01f);
        wowBlend.setTargetValue (ageValue > 0.0001f ? 1.0f : 0.0f);
        // Record level: the A80 plugin's -6..+18 dB input range across Drive, anchored so
        // that Drive noon puts the nominal vocal at the tape's reference level (0.172 RMS
        // on the fitted curve's scale: 320 nWb/m, 0.8% THD). Divided back out after playback.
        const auto anchorDb = juce::Decibels::gainToDecibels (tapeReferenceRms / VoxalistSignalLevel::nominalRmsLinear) - 12.0f;
        recordGain.setTargetValue (juce::Decibels::decibelsToGain (anchorDb + 0.24f * juce::jlimit (0.0f, 100.0f, drive)));
        // Volume is a plain output trim, unity at 100 and up to +6 dB at 200.
        outputLevel.setTargetValue (juce::jlimit (0.0f, 2.0f, volume * 0.01f));
        processingBlend.setTargetValue (mix > 0.0f ? 1.0f : 0.0f);
        wetMix.setTargetValue (juce::jlimit (0.0f, 1.0f, mix * 0.01f));
        if (tapeType != responseType || std::abs (toneValue - responseTone) > 0.0005f)
            updateResponse();
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto numChannels = juce::jmin (buffer.getNumChannels(), (int) channels.size());
        const auto cassetteMode = tapeType == cassette;
        const auto knee = cassetteMode ? 0.840f : 1.696f;
        const auto exponent = cassetteMode ? 4.21f : 1.50f;
        // A small offset of the operating point: the 2nd harmonic the machines
        // show beside the 3rd (Studio's ~-63 dB at reference, 10 dB under the
        // 3rd; Cassette's leads at low level).
        const auto bias = cassetteMode ? 0.0983f : 0.006f;
        const auto biasOffset = saturate (bias, knee, exponent);

        // Record pre-emphasis (1 + s tau) / (1 + s tau / 5), bilinear, and its
        // exact playback inverse. The A800 manual: NAB 50 us, CCIR 35 us at
        // 15 ips; Type II cassette plays back at 70 us.
        const auto tau = cassetteMode ? 70.0e-6 : (eqStandardCcir ? 35.0e-6 : 50.0e-6);
        const auto zeroTerm = tau * 2.0 * sampleRate, poleTerm = zeroTerm / 5.0;
        const auto recordB0 = (1.0 + zeroTerm) / (1.0 + poleTerm), recordB1 = (1.0 - zeroTerm) / (1.0 + poleTerm);
        const auto recordA1 = (1.0 - poleTerm) / (1.0 + poleTerm);
        const auto playB0 = (1.0 + poleTerm) / (1.0 + zeroTerm), playB1 = (1.0 - poleTerm) / (1.0 + zeroTerm);
        const auto playA1 = (1.0 - zeroTerm) / (1.0 + zeroTerm);

        // dbx II-style 2:1 / 1:2 companding (Cassette only; the Tascam 244 has a
        // DBX PCB between input and record amp), pivoting on the tape's reference
        // level, after the record level as on a Portastudio's channel path.
        // Two-pole 10 ms RMS detectors so the gain does not ripple inside a cycle.
        const auto dbxPole = 1.0f - std::exp (-1.0f / (static_cast<float> (sampleRate) * 0.010f));
        constexpr float dbxFloor = tapeReferenceRms * 0.001f;
        const auto useDbx = cassetteMode && dbxOn;

        auto attack = 0.0f, release = 0.0f;
        if (compValue > 0.000001f)
        {
            attack = std::exp (-1.0f / (static_cast<float> (sampleRate) * juce::jmap (compValue, 0.014f, 0.006f)));
            release = std::exp (-1.0f / (static_cast<float> (sampleRate) * juce::jmap (compValue, 0.145f, 0.300f)));
        }
        constexpr float kneeDb = 8.0f;
        const auto thresholdDb = (cassetteMode ? -12.0f : -10.0f) - compValue * 12.0f;
        const auto ratio = 1.0f + compValue * 4.5f;
        const auto detectorLowCoefficient = 1.0f - std::exp (-juce::MathConstants<float>::twoPi
                                                              * 120.0f / static_cast<float> (sampleRate));

        // Age is the transport: a slow wow, kept subtle on Studio. The read sits
        // just behind the write by the wow depth so the sweep never reads ahead.
        const auto wowRate = cassetteMode ? 0.75f : 0.32f;
        const auto wowDepth = std::pow (ageValue, 0.78f) * (cassetteMode ? 1.15f : 0.28f) * 0.001f
                            * static_cast<float> (sampleRate);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const auto record = recordGain.getNextValue();
            const auto saturation = wetMix.getNextValue();
            const auto blend = processingBlend.getNextValue();
            const auto level = outputLevel.getNextValue();
            const auto wowMix = wowBlend.getNextValue();
            const auto wow = wowDepth * (1.0f + std::sin (lfoPhase)) + 2.0f;
            for (int channel = 0; channel < numChannels; ++channel)
            {
                auto& state = channels[(size_t) channel];
                const auto dry = buffer.getSample (channel, sample);
                auto linear = dry;
                // The transport line is always written, and Age crossfades into it, so
                // raising Age from 0 never reads a stale or empty line (it clicked at -25 dBFS).
                wowBuffer.setSample (channel, writeIndex, linear);
                if (wowMix > 0.0f)
                    linear += wowMix * (readWow (channel, wow) - linear);
                auto x = linear;

                auto driven = (double) x * record;
                if (useDbx)
                {
                    const auto power = (float) (driven * driven);
                    state.encodePower[0] += dbxPole * (power - state.encodePower[0]);
                    state.encodePower[1] += dbxPole * (state.encodePower[0] - state.encodePower[1]);
                    driven *= std::pow (juce::jmax (dbxFloor, std::sqrt (state.encodePower[1])) / tapeReferenceRms, -0.5f);
                }
                const auto emphasised = recordB0 * driven + recordB1 * state.recordIn - recordA1 * state.recordOut;
                state.recordIn = driven;
                state.recordOut = emphasised;
                auto u = (float) emphasised;
                if (! cassetteMode)
                    u = recordRail (u);
                const auto magnetised = (double) (saturate (u + bias, knee, exponent) - biasOffset);
                auto played = playB0 * magnetised + playB1 * state.playIn - playA1 * state.playOut;
                state.playIn = magnetised;
                state.playOut = played;
                if (useDbx)
                {
                    const auto power = (float) (played * played);
                    state.decodePower[0] += dbxPole * (power - state.decodePower[0]);
                    state.decodePower[1] += dbxPole * (state.decodePower[0] - state.decodePower[1]);
                    played *= juce::jmax (dbxFloor, std::sqrt (state.decodePower[1])) / tapeReferenceRms;
                }
                // Mix: the same path saturated and linear. The emphasis pair cancels and
                // the curve has no memory, so the two are phase-aligned.
                x = linear + saturation * ((float) (played / record) - linear);

                // Compression knob: a feed-forward peak compressor after the tape, no make-up.
                if (compValue > 0.000001f)
                {
                    state.detectorLow += detectorLowCoefficient * (x - state.detectorLow);
                    const auto detected = std::abs (x - state.detectorLow * 0.76f);
                    state.envelope = detected > state.envelope ? attack * state.envelope + (1.0f - attack) * detected
                                                               : release * state.envelope + (1.0f - release) * detected;
                    const auto overDb = juce::Decibels::gainToDecibels (state.envelope, -120.0f) - thresholdDb;
                    auto reductionDb = 0.0f;
                    if (overDb >= kneeDb * 0.5f)
                        reductionDb = overDb * (1.0f - 1.0f / ratio);
                    else if (overDb > -kneeDb * 0.5f)
                    {
                        const auto kneePosition = overDb + kneeDb * 0.5f;
                        reductionDb = (1.0f - 1.0f / ratio) * kneePosition * kneePosition / (2.0f * kneeDb);
                    }
                    x *= juce::Decibels::decibelsToGain (-reductionDb);
                }

                auto voiced = (double) x;
                for (auto& section : state.response)
                    voiced = section.process (voiced);
                // processingBlend only fades the whole path in and out, so Mix 0 is the exact dry signal.
                buffer.setSample (channel, sample, (dry + ((float) voiced - dry) * blend) * level);
            }
            writeIndex = (writeIndex + 1) % maxWowSamples;
            validSamples = juce::jmin (validSamples + 1, maxWowSamples);
            lfoPhase += juce::MathConstants<float>::twoPi * wowRate / static_cast<float> (sampleRate);
            if (lfoPhase >= juce::MathConstants<float>::twoPi)
                lfoPhase -= juce::MathConstants<float>::twoPi;
        }
    }

private:
    // The fitted magnetic transfer curve (see the class comment).
    static float saturate (float u, float knee, float exponent) noexcept
    {
        return u / std::pow (1.0f + std::pow (std::abs (u / knee), exponent), 1.0f / exponent);
    }

    // The A80's record electronics: a hard knee at +7 dBFS into tape, where
    // the Tape Machine 80 plugin stops following the tape curve.
    static float recordRail (float u) noexcept
    {
        constexpr float rail = 2.24f;
        const auto r = u / rail;
        const auto r2 = r * r;
        return u / std::pow (1.0f + r2 * r2 * r2, 1.0f / 6.0f);
    }

    // Transposed direct form II in double: the playback response has poles
    // at 15 Hz, which float coefficients do not hold at 192k.
    struct Biquad
    {
        void setCoefficients (const std::array<double, 6>& c) noexcept
        {
            b0 = c[0] / c[3]; b1 = c[1] / c[3]; b2 = c[2] / c[3];
            a1 = c[4] / c[3]; a2 = c[5] / c[3];
        }
        void reset() noexcept { s1 = s2 = 0.0; }
        double process (double x) noexcept
        {
            const auto y = b0 * x + s1;
            s1 = b1 * x - a1 * y + s2;
            s2 = b2 * x - a2 * y;
            return y;
        }
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, s1 = 0.0, s2 = 0.0;
    };
    static constexpr int responseSections = 8;

    struct ChannelState
    {
        double recordIn = 0.0, recordOut = 0.0, playIn = 0.0, playOut = 0.0;
        float envelope = 0.0f, detectorLow = 0.0f;
        // dbx RMS detectors, two poles each (encode, decode).
        std::array<float, 2> encodePower {}, decodePower {};
        std::array<Biquad, responseSections> response;
    };

    // Playback response and Tone, fitted (analog prototypes, least squares) to
    // the two plugins' small-signal responses from 20 Hz to 20 kHz: Studio
    // within 0.7 dB (head bump at 46 Hz with its contour ripple at 113/133 Hz),
    // Cassette within 1 dB to 14 kHz (its stop band above that within 3 dB).
    // Tone is each machine's HF playback adjustment: 60 is the calibrated
    // position, 0 and 100 its two ends (A80: -4.8/+5.9 dB at 15 kHz; Porta One:
    // a +-10 dB shelf). Designed at the processing rate.
    void updateResponse()
    {
        using Design = juce::dsp::IIR::ArrayCoefficients<double>;
        const auto rate = sampleRate;
        const auto cut = juce::jlimit (0.0f, 1.0f, (0.6f - toneValue) / 0.6f);
        const auto boost = juce::jlimit (0.0f, 1.0f, (toneValue - 0.6f) / 0.4f);
        const auto top = [rate] (double hz) { return juce::jmin (hz, rate * 0.45); };
        const auto gain = [] (double db) { return juce::Decibels::decibelsToGain (db); };
        const std::array<double, 6> flat { 1.0, 0.0, 0.0, 1.0, 0.0, 0.0 };
        std::array<std::array<double, 6>, responseSections> sections;
        sections.fill (flat);

        if (tapeType == cassette)
        {
            const auto tilt = (double) (boost - cut);
            sections[0] = Design::makeHighPass (rate, 43.4, 0.655);
            sections[1] = Design::makePeakFilter (rate, 129.0, 8.0, gain (1.21));
            sections[2] = Design::makeLowPass (rate, top (10607.0), 2.435);
            sections[3] = Design::makeLowPass (rate, top (9000.0), 0.372);
            sections[4] = Design::makeNotch (rate, top (15445.0), 10.0);
            sections[5] = Design::makePeakFilter (rate, 5704.0, 0.473, gain (3.0));
            sections[6] = Design::makeHighShelf (rate, 1951.0, 1.18, gain (2.72 * tilt));
            sections[7] = Design::makePeakFilter (rate, top (19900.0), 0.33, gain (7.6 * tilt));
        }
        else
        {
            sections[0] = Design::makeHighPass (rate, 15.3, 0.30);
            sections[1] = Design::makePeakFilter (rate, 45.6, 0.688, gain (6.16));
            sections[2] = Design::makePeakFilter (rate, 132.7, 3.32, gain (3.0));
            sections[3] = Design::makePeakFilter (rate, 113.2, 1.19, gain (-3.0));
            if (cut > 0.0f)
            {
                sections[4] = Design::makeHighShelf (rate, 4637.0, 0.55, gain (-3.86 * cut));
                sections[5] = Design::makePeakFilter (rate, top (22000.0), 1.35, gain (-3.05 * cut));
            }
            else if (boost > 0.0f)
            {
                sections[4] = Design::makeHighShelf (rate, 9695.0, 0.66, gain (3.51 * boost));
                sections[5] = Design::makePeakFilter (rate, top (17332.0), 2.5, gain (4.29 * boost));
            }
        }
        for (auto& state : channels)
            for (int section = 0; section < responseSections; ++section)
                state.response[(size_t) section].setCoefficients (sections[(size_t) section]);
        responseType = tapeType;
        responseTone = toneValue;
    }

    float readWow (int channel, float distance) const
    {
        if (distance + 1.0f > static_cast<float> (validSamples))
            return 0.0f;
        constexpr auto size = maxWowSamples;
        auto position = static_cast<float> (writeIndex) - distance;
        while (position < 0.0f) position += static_cast<float> (size);
        while (position >= static_cast<float> (size)) position -= static_cast<float> (size);
        // 4-point Hermite (Catmull-Rom), as Threadline's other modulated delay reads.
        const auto index1 = static_cast<int> (position);
        const auto index0 = (index1 - 1 + size) % size;
        const auto index2 = (index1 + 1) % size;
        const auto index3 = (index1 + 2) % size;
        const auto fraction = position - static_cast<float> (index1);
        const auto y0 = wowBuffer.getSample (channel, index0);
        const auto y1 = wowBuffer.getSample (channel, index1);
        const auto y2 = wowBuffer.getSample (channel, index2);
        const auto y3 = wowBuffer.getSample (channel, index3);
        const auto c0 = y1;
        const auto c1 = 0.5f * (y2 - y0);
        const auto c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const auto c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * fraction + c2) * fraction + c1) * fraction + c0;
    }

    // Tape reference level (320 nWb/m) on the fitted curve's scale.
    static constexpr float tapeReferenceRms = 0.172f;
    // 40 ms of transport at up to 192 kHz x 4.
    static constexpr int maxWowSamples = (int) (768000 * 0.04) + 4;

    juce::AudioBuffer<float> wowBuffer;
    std::array<ChannelState, 2> channels;
    juce::SmoothedValue<float> wetMix, processingBlend, outputLevel, wowBlend;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> recordGain { 1.0f };
    double sampleRate = 48000.0;
    int writeIndex = 0, validSamples = 0, tapeType = studio;
    int responseType = -1;
    float compValue = 0.0f, toneValue = 0.6f, ageValue = 0.0f, responseTone = -1.0f;
    bool eqStandardCcir = false, dbxOn = false;
    float lfoPhase = 0.0f;
};
