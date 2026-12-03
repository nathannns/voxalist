#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"
#include "RenaissanceVoxTables.h"

// "Rebirth": Waves Renaissance Vox (aufx,MXVS,ksWV), measured sample by sample: RVox is a pure gain after its 64-sample
// latency, so y / x reads its gain exactly on any signal (Tools/CompReference: comp_probe rvexport / rvstatic, rvox_fit).
//  * Comp (-36..0 dB): +(-Comp) dB of makeup and RVox's measured static map (RenaissanceVoxTables.h) on its stereo
//    peak reader (HalfBandPeak: |x| and a 2x IIR half-band's in-between points, so DC, tones and pulses of equal peak
//    read alike and hard edges ring ~22 % over, as RVox reads them); 0 dBFS always leaves at the 0.99 (-0.087 dB) ceiling.
//  * Lookahead, as RVox's (64 samples at 44.1 / 48 kHz, 128 at 88.2 / 96, reported as latency): the lowest gain wanted
//    over the next 64 samples, smoothed in linear gain by moving averages of 38 and 27 samples (a trapezoid kernel), so
//    the cut is complete as a peak arrives and lets go over the 64 samples after it.
//  * ARC, in linear reduction (1 - gain) between that hold and the smoothing: a memory charges toward the reduction
//    (~0.25 s) and releases (~0.5 s), so a held phrase keeps its cut and recovers along RVox's exponential; a fast stage
//    lets short hits go at once but releases ever slower as the memory fills (after long ones it merges into it).
//  * Gate (-80..0 dB, -80 = Off): downward expander, gain = envelope / Gate (1 dB per dB below it); the envelope jumps
//    to the true peak and falls toward the signal with a 0.13 s one-pole, so a word's tail closes ~0.3 s later (sooner
//    over deeper silence) along RVox's own curve. Its gain rides the same lookahead smoothing: open as the word arrives.
//  * Gain (-36..0 dB): output trim.
class RenaissanceVoxModule
{
public:
    // RVox's peak reader, fitted to its readings of 24 equal-peak waveforms within 0.002 dB rms (squares, saws, steps,
    // doublets, random +-1 runs) and of 8-22 kHz tones within ~0.005 dB (one 12 kHz phase reads 0.26 dB low): |x| and the
    // two in-between outputs of a 2x polyphase IIR half-band upsampler, one first-order all-pass per branch.
    struct HalfBandPeak
    {
        static constexpr float c0 = 0.357774f, c1 = 0.630372f;
        float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;

        float process (float x) noexcept
        {
            const float a = c0 * (x - ay) + ax; ax = x; ay = a;
            const float b = c1 * (x - by) + bx; bx = x; by = b;
            return juce::jmax (std::abs (x), std::abs (a), std::abs (b));
        }
    };

    struct Voicing
    {
        float memChargeSec, memReleaseSec;       // ARC memory (linear reduction)
        float fastMinSec, fastMaxSec, fastShape, fastDepthShape; // fast release: min + (max - min) (memory / fast)^shape memory^depthShape
        float gateReleaseSec;
    };

    static constexpr Voicing rvoxVoicing {
        0.24974f, 0.49694f,
        0.000001f, 0.50974f, 6.9387f, 3.8925f,
        0.13f
    };

    static constexpr float ceilingDb = -0.0873f; // x 0.99

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        gainSmoothed.reset (sampleRate, 0.02);
        makeupSmoothed.reset (sampleRate, 0.02);
        scHpf.prepare (sampleRate);
        setVoicing (v);
        reset();
    }

    void reset()
    {
        scHpf.reset();
        peakReader = {};
        hold.reset(); box1.reset(); box2.reset();
        mem = fast = 0.0f;
        gateEnv = 0.0f;
        detPeak = 0.0f;
        meterGrDb = meterCompGrDb = 0.0f;
        meterOutDb = -120.0f;
        gainSmoothed.setCurrentAndTargetValue (gainSmoothed.getTargetValue());
        makeupSmoothed.setCurrentAndTargetValue (makeupSmoothed.getTargetValue());
    }

    // Driven directly by Tools/CompReference/rvox_fit.
    void setVoicing (const Voicing& nv) noexcept
    {
        v = nv;
        memChargeCoeff   = coeff (v.memChargeSec);
        memReleaseCoeff  = coeff (v.memReleaseSec);
        gateRelCoeff     = coeff (v.gateReleaseSec);
    }

    // Lookahead in samples at this module's rate (the slot delays the audio by it and hands the undelayed input over as
    // the key); 0 = none.
    void setLookahead (int samples) noexcept
    {
        hold.setLength (samples);
        box1.setLength (juce::roundToInt (samples * 38.0 / 64.0));
        box2.setLength (juce::roundToInt (samples * 27.0 / 64.0));
    }
    static int lookaheadForHostRate (double hostRate) noexcept { return 64 * juce::jmax (1, juce::roundToInt (hostRate / 44100.0)); }

    // Exact Renaissance Vox 3-fader surface: Gate (-80..0 dB, <= -79.5 = Off), Comp (-36..0 dB), Gain (-36..0 dB).
    void setParameters (float gateDbIn, float compDbIn, float gainDbIn)
    {
        gateOn = gateDbIn > -79.5f;
        gateThreshold = juce::Decibels::decibelsToGain (juce::jlimit (-80.0f, 0.0f, gateDbIn));

        const float m = juce::jlimit (0.0f, 36.0f, -compDbIn);
        if (m != rowComp)
        {
            rowComp = m;
            const float pos = m / RenVoxTables::compStepDb;
            const int r0 = juce::jmin ((int) pos, RenVoxTables::numComp - 2);
            const float w = pos - (float) r0;
            for (int i = 0; i < RenVoxTables::numLevel; ++i)
                row[(size_t) i] = RenVoxTables::reductionDb[r0][i] + w * (RenVoxTables::reductionDb[r0 + 1][i] - RenVoxTables::reductionDb[r0][i]);
        }
        makeupSmoothed.setTargetValue (juce::Decibels::decibelsToGain (m + ceilingDb));
        gainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-36.0f, 0.0f, gainDbIn)));
    }

    void setSidechainHighPass (float hz) noexcept { scHpf.setCutoff (hz); }

    float getGainReductionDb() const noexcept { return meterGrDb; }

    // The card's GATE / COMP / GAIN meters (audio thread), dB: the detector's peak, the Comp's
    // reduction (without the gate's) and the output peak.
    float getInputPeakDb() const noexcept { return juce::Decibels::gainToDecibels (detPeak, -120.0f); }
    float getCompReductionDb() const noexcept { return meterCompGrDb; }
    float getOutputPeakDb() const noexcept { return meterOutDb; }

    // key: the detector's input (2 channels from keyOffset): the external sidechain, or the undelayed input while the
    // slot runs the lookahead; nullptr = detect on the audio itself.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const auto stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;

        float peakTotalGr = 0.0f, peakCompGr = 0.0f, outPeak = 0.0f, inPeak = 0.0f;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float makeup = makeupSmoothed.getNextValue();
            const float outGain = gainSmoothed.getNextValue();
            const float l = left[i];
            const float r = right != nullptr ? right[i] : l;

            const float dl = scHpf.process (0, key != nullptr ? key[0][keyOffset + i] : l);
            const float dr = stereo ? scHpf.process (1, key != nullptr ? key[1][keyOffset + i] : r) : dl;
            const float peakAbs = juce::jmax (peakReader[0].process (dl), peakReader[1].process (dr));
            inPeak = juce::jmax (inPeak, peakAbs);

            // 1. Gate: instant-attack envelope, one-pole release toward the signal, 1 dB per dB below the threshold.
            gateEnv = peakAbs >= gateEnv ? peakAbs : gateEnv + gateRelCoeff * (peakAbs - gateEnv);
            const float gateGain = gateOn ? juce::jmin (1.0f, gateEnv / gateThreshold) : 1.0f;

            // 2. Comp: static map -> lookahead hold -> ARC (linear reduction) -> smoothing.
            const float held = hold.process (juce::Decibels::decibelsToGain (-reductionDb (peakAbs)));
            const float want = 1.0f - held;
            mem += (want > mem ? memChargeCoeff : memReleaseCoeff) * (want - mem);
            const float floorU = juce::jmax (want, mem);
            if (floorU >= fast)
            {
                fast = floorU;
            }
            else
            {
                const float tau = v.fastMinSec + (v.fastMaxSec - v.fastMinSec) * std::pow (mem / fast, v.fastShape) * std::pow (mem, v.fastDepthShape);
                fast += (floorU - fast) * (1.0f - std::exp (-1.0f / (juce::jmax (1.0e-6f, tau) * (float) sampleRate)));
            }
            const float dynGain = juce::jmax (1.0e-8f, box2.process (box1.process ((1.0f - fast) * gateGain)));

            peakTotalGr = juce::jmax (peakTotalGr, -juce::Decibels::gainToDecibels (dynGain, -160.0f));
            peakCompGr = juce::jmax (peakCompGr, -juce::Decibels::gainToDecibels (1.0f - fast, -120.0f));

            const float lin = dynGain * makeup * outGain;
            left[i] = l * lin;
            if (right != nullptr)
                right[i] = r * lin;
            outPeak = juce::jmax (outPeak, std::abs (left[i]), right != nullptr ? std::abs (right[i]) : 0.0f);
        }
        detPeak = inPeak;
        meterGrDb = peakTotalGr;
        meterCompGrDb = peakCompGr;
        meterOutDb = juce::Decibels::gainToDecibels (outPeak, -120.0f);
    }

private:
    float coeff (double seconds) const noexcept
    {
        return seconds <= 1.0e-6 ? 1.0f : (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate)));
    }

    // RVox's static reduction (dB below the makeup) at a true-peak level, on the current Comp's row.
    float reductionDb (float peak) const noexcept
    {
        const float pos = (juce::Decibels::gainToDecibels (peak, -200.0f) - RenVoxTables::levelMinDb) / RenVoxTables::levelStepDb;
        if (pos <= 0.0f) return row[0];
        const int i = juce::jmin ((int) pos, RenVoxTables::numLevel - 2); // above +10 dBFS: the last slope carries on
        return row[(size_t) i] + (pos - (float) i) * (row[(size_t) i + 1] - row[(size_t) i]);
    }

    double sampleRate = 48000.0;
    Voicing v = rvoxVoicing;
    bool gateOn = false;
    float gateThreshold = 1.0e-4f, gateEnv = 0.0f, gateRelCoeff = 0.0002f;

    float rowComp = -1.0f;
    std::array<float, RenVoxTables::numLevel> row {};
    float memChargeCoeff = 0.0001f, memReleaseCoeff = 0.0001f;
    float mem = 0.0f, fast = 0.0f, detPeak = 0.0f;
    float meterGrDb = 0.0f, meterCompGrDb = 0.0f, meterOutDb = -120.0f;

    SlidingMin hold;
    MovingAverage box1, box2;
    juce::SmoothedValue<float> makeupSmoothed { 1.0f }, gainSmoothed { 1.0f };
    SidechainHighPass scHpf;
    std::array<HalfBandPeak, 2> peakReader {};
};
