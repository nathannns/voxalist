#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "Rider": an automatic fader ride (no added colour, zero latency), fitted black-box to the installed
// Waves Vocal Rider (aufx,RDRS,ksWV) with Tools/CompReference (rider_fit). What the renders showed:
//  * detector = weighted mean square (low shelf ~103 Hz -17.4 dB, gentle top tilt), read two ways:
//    a "fast" level smoothed in dB (attack per Attack switch: Slow ~80 ms, Fast ~17 ms; hold; release) and a slow power;
//  * desired gain X: X^2 = (k * P_target + a * P_slow) / (P_fast + P_floor), so the output aims at a mix of
//    the Target and the singer's own slow loudness (a ~0.41, k ~2.19), ducks hard on onsets (P_slow lags)
//    and comes back up at a fixed rate (~7.6 dB/s);
//  * the fader = the linear average of the Range Min gain and X, clamped to Min..Max;
//  * voice activity: the short level must be within ~14 dB of the fast level and above an absolute floor
//    (both move with Vocal Sensitivity, 1 dB per dB); without voice the level estimate decays ~1.7 dB/s and,
//    after a short hold, the fader parks at Idle (a position in the range: 0 = its middle).
//  * Music Sensitivity (the sidechain key = the music, Tools/CompReference/rider_key.py): the key, weighted like the vocal,
//    smoothed (~0.4 s twice up, ~2.6 s down), raises the Target as a power sum: P_target + c x 10^(Music / 10) x P_music,
//    so music 11 dB over the Target at 0 dB lifts it ~4 dB (the fader ~3 dB); Off = no key.
// Controls: Target (dBFS), Vocal Sensitivity (+-12 dB), Music Sensitivity (Off, +-12 dB), Range Min / Max, Idle,
// Attack Slow / Fast, Output.
class VocalRiderModule
{
public:
    struct Voicing
    {
        float k, a, floorDb;
        std::array<float, 2> atkSec, holdSec, relSec; // per Attack: Slow, Fast
        float slowAtkSec, slowRelSec, msSec;
        float vadRelDb, vadAbsDb, idleDecayDbPerSec, parkHoldSec, slewDbPerSec, parkSlewDbPerSec, gainSec;
        float absWidthDb, absSlope, absCurve; // soft floor: rise rate 1 - exp (-(level - floor) / width); floor moves with Sens
        float musicGain, musicAtkSec, musicRelSec; // Music Sensitivity: P_target += musicGain x 10^(Music / 10) x P_music
    };
    static constexpr Voicing vocalRiderVoicing { 2.4876f, 0.3797f, -47.947f, { 0.04814f, 0.00365f }, { 0.1193f, 0.3231f }, { 0.9806f, 1.9694f },
                                                 0.7221f, 3.6129f, 0.00045f, 14.130f, -58.844f, 1.6911f, 0.2009f, 7.5790f, 6.1095f, 0.002828f,
                                                 3.936f, 1.2482f, 0.01813f,   // rider_fit 11-27: all 0.80, vocal 0.58 dB rms
                                                 0.188f, 0.25f, 2.6f };       // music key (rider_key.py, 11-29)

    void setVoicing (const Voicing& v) noexcept { voicing = v; updateCoefficients(); }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        weightL[0].set (TptSvf::Mode::lowShelf, sampleRate, 103.17, 0.504, -17.365);
        weightH[0].setMatched (TptSvf::Mode::highShelf, sampleRate, 16775.7, 0.367, -12.565);
        weightL[1].copyCoefficients (weightL[0]);
        weightH[1].copyCoefficients (weightH[0]);
        for (size_t c = 0; c < 2; ++c) { keyWeightL[c].copyCoefficients (weightL[0]); keyWeightH[c].copyCoefficients (weightH[0]); }
        outputSmoothed.reset (sampleRate, 0.02);
        updateCoefficients();
        reset();
    }

    void reset()
    {
        for (auto& f : weightL) f.reset();
        for (auto& f : weightH) f.reset();
        for (auto& f : keyWeightL) f.reset();
        for (auto& f : keyWeightH) f.reset();
        musicA = musicB = 0.0;
        meanSquare = slowPower = 1.0e-10;
        fastDb = -100.0;
        holdLeft = 0;
        offSamples = 1 << 30;
        xDb = rideToX (parkDb());
        rideDb = smoothedRideDb = parkDb();
        outputSmoothed.setCurrentAndTargetValue (outputSmoothed.getTargetValue());
    }

    // target dBFS; sensitivity +-12 dB; range min/max dB; idle -12..12 (0 = middle of the range); attackFast.
    // musicDb: Music Sensitivity, below -12.5 = Off.
    void setParameters (float targetDbIn, float sensitivityDbIn, float minDbIn, float maxDbIn, float idleIn, bool attackFastIn, float outputDb = 0.0f,
                        float musicDb = -13.0f)
    {
        musicScale = musicDb > -12.5f ? voicing.musicGain * std::pow (10.0, juce::jmin (12.0f, musicDb) / 10.0) : 0.0;
        outputSmoothed.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 12.0f, outputDb)));
        targetPower = std::pow (10.0, juce::jlimit (-42.0f, 0.0f, targetDbIn) / 10.0);
        sensitivityDb = juce::jlimit (-12.0f, 12.0f, sensitivityDbIn);
        minDb = juce::jlimit (-12.0f, 11.0f, minDbIn);
        maxDb = juce::jlimit (minDb + 1.0f, 12.0f, maxDbIn);
        idle = juce::jlimit (-12.0f, 12.0f, idleIn);
        minGain = std::pow (10.0, minDb / 20.0);
        if (attackFastIn != attackFast) { attackFast = attackFastIn; updateCoefficients(); }
        updateThresholds();
    }

    // Current fader (dB): positive = turned up, negative = turned down.
    float getRideDb() const noexcept { return (float) smoothedRideDb; }

    // The level it rides (dB, the same scale as Target): the card's TARGET meter (audio thread).
    float getLevelDb() const noexcept { return (float) (10.0 * std::log10 (meanSquare + 1.0e-20)); }

    // key: the sidechain (2 channels from keyOffset) = the music for Music Sensitivity, or nullptr.
    void process (juce::AudioBuffer<float>& buffer, const float* const* key = nullptr, int keyOffset = 0)
    {
        const bool music = key != nullptr && musicScale > 0.0;
        if (! music) musicA = musicB = 0.0;
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());
        const auto& v = voicing;
        const double xLo = minGain, xHi = 2.0 * std::pow (10.0, maxDb / 20.0) - minGain;
        const double xLoDb = 20.0 * std::log10 (xLo), xHiDb = 20.0 * std::log10 (xHi), xParkDb = rideToX (parkDb());
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            double power = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto w = weightH[(size_t) ch].process (weightL[(size_t) ch].process ((double) buffer.getSample (ch, i)));
                power += w * w;
            }
            meanSquare += msCoeff * (power * weightCalib / numChannels - meanSquare);
            if (music)
            {
                double keyPower = 0.0;
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    const auto w = keyWeightH[ch].process (keyWeightL[ch].process ((double) key[ch][keyOffset + i]));
                    keyPower += w * w;
                }
                keyPower *= 0.5 * weightCalib;
                musicA += (keyPower > musicA ? musicAtkCoeff : musicRelCoeff) * (keyPower - musicA);
                musicB = musicA > musicB ? musicB + musicAtkCoeff * (musicA - musicB) : musicA;
            }
            const auto levelDb = 10.0 * std::log10 (meanSquare + 1.0e-20);

            const bool voice = levelDb > fastDb - vadRelDb && levelDb > absFloorDb;
            if (voice)
            {
                offSamples = 0;
                if (levelDb >= fastDb) { fastDb += atkCoeff * (levelDb - fastDb); holdLeft = holdSamples; }
                else if (holdLeft > 0) --holdLeft;
                else fastDb += relCoeff * (levelDb - fastDb);
                const auto fastPower = std::pow (10.0, fastDb / 10.0);
                slowPower += (fastPower > slowPower ? slowAtkCoeff : slowRelCoeff) * (fastPower - slowPower);

                const auto wantDb = 10.0 * std::log10 ((v.k * (targetPower + musicScale * musicB) + v.a * slowPower) / (fastPower + floorPower));
                const auto confidence = 1.0 - std::exp ((absFloorDb - levelDb) / v.absWidthDb);
                xDb = wantDb < xDb ? wantDb : juce::jmin (wantDb, xDb + slewStep * confidence);
            }
            else
            {
                fastDb -= idleDecayStep;
                slowPower *= idleDecay;
                if (offSamples < parkHoldSamples) ++offSamples;
                else xDb = xDb < xParkDb ? juce::jmin (xParkDb, xDb + parkStep) : juce::jmax (xParkDb, xDb - parkStep);
            }
            xDb = juce::jlimit (xLoDb, xHiDb, xDb);
            rideDb = juce::jlimit ((double) minDb, (double) maxDb, 20.0 * std::log10 (0.5 * (minGain + std::pow (10.0, xDb / 20.0))));
            smoothedRideDb += gainCoeff * (rideDb - smoothedRideDb);

            const auto gain = (float) std::pow (10.0, smoothedRideDb / 20.0) * outputSmoothed.getNextValue();
            for (int ch = 0; ch < numChannels; ++ch)
                buffer.setSample (ch, i, buffer.getSample (ch, i) * gain);
        }
    }

private:
    // Idle is a position in the range: 0 = middle, +-12 = the ends.
    double parkDb() const noexcept { return juce::jlimit ((double) minDb, (double) maxDb, 0.5 * (minDb + maxDb) + idle / 12.0 * 0.5 * (maxDb - minDb)); }
    double rideToX (double db) const noexcept { return 20.0 * std::log10 (juce::jmax (1.0e-6, 2.0 * std::pow (10.0, db / 20.0) - minGain)); }

    void updateCoefficients() noexcept
    {
        const auto& v = voicing;
        const auto m = attackFast ? 1 : 0;
        atkCoeff = coeff (v.atkSec[(size_t) m]);
        relCoeff = coeff (v.relSec[(size_t) m]);
        holdSamples = (int) std::lround (v.holdSec[(size_t) m] * sampleRate);
        slowAtkCoeff = coeff (v.slowAtkSec);
        slowRelCoeff = coeff (v.slowRelSec);
        msCoeff = coeff (v.msSec);
        gainCoeff = coeff (v.gainSec);
        musicAtkCoeff = coeff (v.musicAtkSec);
        musicRelCoeff = coeff (v.musicRelSec);
        floorPower = std::pow (10.0, v.floorDb / 10.0);
        idleDecay = std::pow (10.0, -v.idleDecayDbPerSec / 10.0 / sampleRate);
        idleDecayStep = v.idleDecayDbPerSec / sampleRate;
        parkHoldSamples = (int) std::lround (v.parkHoldSec * sampleRate);
        slewStep = v.slewDbPerSec / sampleRate;
        parkStep = v.parkSlewDbPerSec / sampleRate;
        updateThresholds();
    }

    void updateThresholds() noexcept
    {
        vadRelDb = voicing.vadRelDb + sensitivityDb;
        absFloorDb = voicing.vadAbsDb - sensitivityDb * voicing.absSlope + sensitivityDb * sensitivityDb * voicing.absCurve;
    }

    double coeff (double seconds) const noexcept { return 1.0 - std::exp (-1.0 / (juce::jmax (1.0e-5, seconds) * sampleRate)); }

    Voicing voicing = vocalRiderVoicing;
    std::array<TptSvf, 2> weightL, weightH, keyWeightL, keyWeightH;
    double sampleRate = 48000.0;
    static constexpr double weightCalib = 1.0809; // +0.338 dB: the weighting reads 0 dB at 1 kHz
    double targetPower = 0.0079, minGain = 0.5;
    float sensitivityDb = 0.0f, minDb = -6.0f, maxDb = 6.0f, idle = 0.0f;
    bool attackFast = false;
    double atkCoeff = 0, relCoeff = 0, slowAtkCoeff = 0, slowRelCoeff = 0, msCoeff = 0, gainCoeff = 0;
    double musicAtkCoeff = 0, musicRelCoeff = 0, musicScale = 0, musicA = 0, musicB = 0;
    double floorPower = 0, idleDecay = 1, idleDecayStep = 0, slewStep = 0, parkStep = 0, vadRelDb = 14, absFloorDb = -60;
    int holdSamples = 0, parkHoldSamples = 0, holdLeft = 0, offSamples = 0;
    double meanSquare = 0, fastDb = -100, slowPower = 0, xDb = 0, rideDb = 0, smoothedRideDb = 0;
    juce::SmoothedValue<float> outputSmoothed { 1.0f };
};
