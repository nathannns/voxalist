#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "VoxalistSignalLevel.h"

// "AIR-TONE 4" -- 500-series four-band vocal tone shaper combining Pultec-style
// coupled low weight/anti-mud sculpting, asymmetric body/mud control, API-550B-
// style proportional-Q presence, and a Nyquist-decramped Maag-EQ4-inspired
// 10 / 20 / 40 kHz Air Band shelf.
//
// WHY THE AIR BAND IS A MAGNITUDE-MATCHED BIQUAD:
// A bilinear high-shelf cramps f_Nyquist -> infinity, making a 20 kHz or 40 kHz
// shelf impossible at 44.1/48 kHz. The air band instead matches the analog 1st-order
// shelf's magnitude at five frequencies (see MatchedAirShelf), tracking the true
// 20/40 kHz analog skirt within 0.07 dB to 20 kHz with zero latency and H == 1 at 0 dB.
class ToneShaperModule
{
public:
    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        sampleRate = spec.sampleRate;
        weightDb.reset (sampleRate, 0.02);
        bodyDb.reset (sampleRate, 0.02);
        presenceDb.reset (sampleRate, 0.02);
        airDb.reset (sampleRate, 0.02);
        outputGain.reset (sampleRate, 0.02);
        airFreqBlend.reset (sampleRate, 0.025);
        reset();
    }

    void reset()
    {
        for (auto& ch : channels)
        {
            ch.lowShelf.reset();
            ch.pultecDip.reset();
            ch.bodyBell.reset();
            ch.presenceBell.reset();
            ch.airSlot[0].reset();
            ch.airSlot[1].reset();
        }
        weightDb.setCurrentAndTargetValue (weightDb.getTargetValue());
        bodyDb.setCurrentAndTargetValue (bodyDb.getTargetValue());
        presenceDb.setCurrentAndTargetValue (presenceDb.getTargetValue());
        airDb.setCurrentAndTargetValue (airDb.getTargetValue());
        outputGain.setCurrentAndTargetValue (outputGain.getTargetValue());
        airFreqBlend.setCurrentAndTargetValue (1.0f);
        activeAirSlot = 0;
        coeffCountdown = 0;
        updateCoefficients (weightDb.getCurrentValue(), bodyDb.getCurrentValue(),
                            presenceDb.getCurrentValue(), airDb.getCurrentValue(), false);
    }

    // airFreqIndex: 0 = 10 kHz, 1 = 20 kHz, 2 = 40 kHz.
    void setParameters (float weight, float body, float presence, float air, int airFreqIndex, float outDb)
    {
        weightDb.setTargetValue (juce::jlimit (-12.0f, 12.0f, weight));
        bodyDb.setTargetValue (juce::jlimit (-12.0f, 12.0f, body));
        presenceDb.setTargetValue (juce::jlimit (-12.0f, 12.0f, presence));
        airDb.setTargetValue (juce::jlimit (0.0f, 12.0f, air));
        outputGain.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 12.0f, outDb)));

        const auto clampedIdx = juce::jlimit (0, 2, airFreqIndex);
        if (clampedIdx != targetAirFreqIndex)
        {
            targetAirFreqIndex = clampedIdx;
            airFreqDirty = true;
        }
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const auto numChannels = juce::jmin (2, buffer.getNumChannels());

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto w = weightDb.getNextValue();
            const auto b = bodyDb.getNextValue();
            const auto p = presenceDb.getNextValue();
            const auto a = airDb.getNextValue();
            const auto out = outputGain.getNextValue();

            if (airFreqDirty)
            {
                airFreqDirty = false;
                updateCoefficients (w, b, p, a, true);
                coeffCountdown = 16;
            }
            else if (--coeffCountdown <= 0)
            {
                updateCoefficients (w, b, p, a, false);
                coeffCountdown = 16;
            }

            const auto airBlend = (double) airFreqBlend.getNextValue();

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& state = channels[(size_t) ch];
                auto y = (double) buffer.getSample (ch, i);
                y = state.lowShelf.process (y);
                y = state.pultecDip.process (y);
                y = state.bodyBell.process (y);
                y = state.presenceBell.process (y);

                const auto airActive = state.airSlot[(size_t) activeAirSlot].process (y);
                const auto airInactive = state.airSlot[(size_t) (1 - activeAirSlot)].process (y);
                y = airBlend >= 0.9999 ? airActive : (airInactive * (1.0 - airBlend) + airActive * airBlend);

                const auto sampleOut = (float) y * out;
                buffer.setSample (ch, i, sampleOut);
            }
        }
    }

    // Band Q laws, shared with the card's curve screen.
    static double bodyQFor (double bodyDb) noexcept { return bodyDb >= 0.0 ? 0.70 : 0.70 + 0.85 * std::abs (bodyDb) / 12.0; }
    static double presenceQFor (double presenceDb) noexcept { return 0.65 + 1.25 * std::abs (presenceDb) / 12.0; }

private:
    // Biquad whose |H|^2 equals the analog 1st-order shelf |Ha|^2 = (1 + G^2 r) / (1 + r),
    // r = (f / fc)^2, exactly at DC, Nyquist and 6 / 13 / 19 kHz. |H|^2 of a biquad is a ratio
    // of quadratics in cos(w), so the five matches are one 5x5 linear solve; numerator and
    // denominator are then factored into minimum-phase sections. Measured worst error vs the
    // analog shelf: 0.065 dB up to 20 kHz, 44.1-192 kHz, 10/20/40 kHz corners, 0-12 dB.
    struct MatchedAirShelf
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, s1 = 0.0, s2 = 0.0;

        void reset() noexcept { s1 = s2 = 0.0; }

        void set (double sr, double cornerHz, double gainDb) noexcept
        {
            if (gainDb < 0.01)
            {
                b0 = 1.0; b1 = b2 = a1 = a2 = 0.0;
                return;
            }
            const auto g2 = std::pow (10.0, gainDb / 10.0);
            const std::array<double, 5> pointsHz { 0.0, 0.5 * sr, juce::jmin (6000.0, 0.20 * sr),
                                                   juce::jmin (13000.0, 0.32 * sr), juce::jmin (19000.0, 0.45 * sr) };
            // Rows: n0 + n1 c + n2 c^2 - T (d1 c + d2 c^2) = T, with c = cos(w), T = |Ha|^2.
            double m[5][6];
            for (size_t i = 0; i < 5; ++i)
            {
                const auto c = std::cos (juce::MathConstants<double>::twoPi * pointsHz[i] / sr);
                const auto r = (pointsHz[i] / cornerHz) * (pointsHz[i] / cornerHz);
                const auto t = (1.0 + g2 * r) / (1.0 + r);
                const double row[6] { 1.0, c, c * c, -t * c, -t * c * c, t };
                std::copy (row, row + 6, m[i]);
            }
            for (int col = 0; col < 5; ++col)
            {
                int pivot = col;
                for (int row = col + 1; row < 5; ++row)
                {
                    if (std::abs (m[row][col]) > std::abs (m[pivot][col])) pivot = row;
                }
                std::swap (m[col], m[pivot]);
                if (std::abs (m[col][col]) < 1.0e-300) return; // keep the previous coefficients
                for (int row = 0; row < 5; ++row)
                {
                    if (row == col) continue;
                    const auto k = m[row][col] / m[col][col];
                    for (int j = col; j < 6; ++j) m[row][j] -= k * m[col][j];
                }
            }
            double x[5];
            for (int i = 0; i < 5; ++i) x[i] = m[i][5] / m[i][i];

            std::array<double, 3> num {}, den {};
            if (! minimumPhaseFactor (x[0], x[1], x[2], num) || ! minimumPhaseFactor (1.0, x[3], x[4], den))
            {
                return; // keep the previous coefficients
            }
            b0 = num[0] / den[0]; b1 = num[1] / den[0]; b2 = num[2] / den[0];
            a1 = den[1] / den[0]; a2 = den[2] / den[0];
        }

        double process (double x) noexcept
        {
            const auto y = b0 * x + s1;
            s1 = b1 * x - a1 * y + s2;
            s2 = b2 * x - a2 * y;
            return y;
        }

    private:
        // p0 + p1 c + p2 c^2 = |q0 + q1 z^-1 + q2 z^-2|^2 on the unit circle. Each real root c_r
        // (|c_r| >= 1) of the quadratic is one section (1 + beta z^-1), beta = -c_r + sgn(c_r)
        // sqrt(c_r^2 - 1) inside the unit circle; the DC value then fixes the scale.
        static bool minimumPhaseFactor (double p0, double p1, double p2, std::array<double, 3>& q) noexcept
        {
            std::array<double, 2> roots {};
            int numRoots = 0;
            if (std::abs (p2) < 1.0e-12 * (std::abs (p0) + std::abs (p1)))
            {
                if (std::abs (p1) < 1.0e-300) return false;
                roots[0] = -p0 / p1;
                numRoots = 1;
            }
            else
            {
                const auto disc = p1 * p1 - 4.0 * p2 * p0;
                if (disc < 0.0) return false;
                const auto sq = std::sqrt (disc);
                const auto qq = -0.5 * (p1 + std::copysign (sq, p1));
                roots[0] = qq / p2;
                roots[1] = std::abs (qq) > 1.0e-300 ? p0 / qq : roots[0];
                numRoots = 2;
            }
            q = { 1.0, 0.0, 0.0 };
            for (int i = 0; i < numRoots; ++i)
            {
                const auto cr = roots[(size_t) i];
                if (std::abs (cr) < 1.0) return false;
                const auto beta = -cr + std::copysign (std::sqrt (cr * cr - 1.0), cr);
                q = { q[0], q[1] + beta * q[0], q[2] + beta * q[1] };
            }
            const auto dc = q[0] + q[1] + q[2];
            const auto target = p0 + p1 + p2;
            if (target <= 0.0 || std::abs (dc) < 1.0e-300) return false;
            const auto scale = std::sqrt (target) / dc;
            for (auto& v : q) v *= scale;
            return true;
        }
    };

    void updateCoefficients (float w, float b, float p, float a, bool switchAirSlot)
    {
        static constexpr std::array<double, 3> airCorners { 10000.0, 20000.0, 40000.0 };

        // Pultec coupled low shelf + subtle 240 Hz mud relief when boosting Weight.
        const auto dipDb = w > 0.0f ? -0.18 * (double) w : 0.0;
        const auto bodyQ = bodyQFor ((double) b);
        const auto presQ = presenceQFor ((double) p);

        if (switchAirSlot)
        {
            activeAirSlot = 1 - activeAirSlot;
            airFreqBlend.setCurrentAndTargetValue (0.0f);
            airFreqBlend.setTargetValue (1.0f);
        }

        const auto cornerHz = airCorners[(size_t) juce::jlimit (0, 2, targetAirFreqIndex)];
        for (auto& ch : channels)
        {
            ch.lowShelf.set (TptSvf::Mode::lowShelf, sampleRate, 92.0, 0.68, (double) w);
            ch.pultecDip.set (TptSvf::Mode::bell, sampleRate, 240.0, 1.15, dipDb);
            ch.bodyBell.set (TptSvf::Mode::bell, sampleRate, 320.0, bodyQ, (double) b);
            ch.presenceBell.set (TptSvf::Mode::bell, sampleRate, 3200.0, presQ, (double) p);
            ch.airSlot[(size_t) activeAirSlot].set (sampleRate, cornerHz, (double) a);
        }
    }

    struct ChannelState
    {
        TptSvf lowShelf, pultecDip, bodyBell, presenceBell;
        std::array<MatchedAirShelf, 2> airSlot;
    };

    std::array<ChannelState, 2> channels;
    juce::SmoothedValue<float> weightDb { 0.0f }, bodyDb { 0.0f }, presenceDb { 0.0f }, airDb { 0.0f };
    juce::SmoothedValue<float> outputGain { 1.0f }, airFreqBlend { 1.0f };
    double sampleRate = 48000.0;
    int targetAirFreqIndex = 2; // defaults to 40 kHz signature Air Band
    int activeAirSlot = 0;
    int coeffCountdown = 0;
    bool airFreqDirty = false;
};
