#pragma once

#include <JuceHeader.h>
#include "DSP/RackChainEngine.h"

namespace VoxalistPresets
{
    struct PresetInfo
    {
        const char* name;
        const char* category;
    };

    // Menu order of the categories; presets keep their index (host program number) forever,
    // so new ones are only ever appended.
    inline constexpr std::array<const char*, 6> categories { "Lead", "Rap & Rock", "Spoken", "Backing", "Effect", "Utility" };

    inline const std::array<PresetInfo, 17>& list()
    {
        static const std::array<PresetInfo, 17> presets {{
            { "Lead Warmth", "Lead" },
            { "Pop Silk", "Lead" },
            { "Rock Bite", "Rap & Rock" },
            { "Velvet Air", "Lead" },
            { "Tight Pocket", "Rap & Rock" },
            { "Clean", "Utility" },
            { "R&B Smooth", "Lead" },
            { "Bright Pop Lead", "Lead" },
            { "Rap Upfront", "Rap & Rock" },
            { "Aggressive Shout", "Rap & Rock" },
            { "Podcast Voice", "Spoken" },
            { "Radio Voice", "Spoken" },
            { "Voiceover Clean", "Spoken" },
            { "Backing Tuck", "Backing" },
            { "Airy Doubles", "Backing" },
            { "Telephone", "Effect" },
            { "Gate & Clean Up", "Utility" }
        }};
        return presets;
    }

    // Factory indices in menu order: grouped by category, list order within each.
    inline const std::vector<int>& menuOrder()
    {
        static const std::vector<int> order = []
        {
            std::vector<int> o;
            for (const auto* category : categories)
                for (size_t i = 0; i < list().size(); ++i)
                    if (juce::String (list()[i].category) == category)
                        o.push_back ((int) i);
            return o;
        }();
        return order;
    }

    inline void setPlainValue (juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId, float plainValue)
    {
        if (auto* param = apvts.getParameter (paramId))
        {
            const auto norm = apvts.getParameterRange (paramId).convertTo0to1 (plainValue);
            param->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, norm));
        }
    }

    // APVTS::replaceState skips a parameter whose restored value equals its cached one, so a
    // switch the host left at e.g. 0.89 (already acting as ON) kept reporting 0.89 instead of
    // the restored 1. Snap the switches/choices so hosts read back exactly what was saved.
    inline void replaceState (juce::AudioProcessorValueTreeState& apvts, const juce::ValueTree& tree)
    {
        apvts.replaceState (tree);
        for (auto* p : apvts.processor.getParameters())
        {
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p); rp != nullptr && rp->isDiscrete())
            {
                const auto target = rp->convertTo0to1 (apvts.getRawParameterValue (rp->getParameterID())->load());
                if (rp->getValue() != target)
                {
                    rp->setValueNotifyingHost (target);
                }
            }
        }
    }

    inline void resetSlotToDefaults (juce::AudioProcessorValueTreeState& apvts, int slotIndex, VoxalistRack::ModuleType moduleType)
    {
        for (const auto* suffix : VoxalistRack::allSlotSuffixes())
        {
            const auto id = VoxalistRack::slotParamId (slotIndex, suffix);
            if (auto* param = apvts.getParameter (id))
            {
                param->setValueNotifyingHost (param->getDefaultValue());
            }
        }
        setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, "type"), (float) static_cast<int> (moduleType));
        setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, "on"), 1.0f);
    }

    inline void applyPreset (juce::AudioProcessorValueTreeState& apvts, int index)
    {
        using MT = VoxalistRack::ModuleType;
        for (int s = 0; s < VoxalistRack::numSlots; ++s)
        {
            resetSlotToDefaults (apvts, s, MT::empty);
        }

        const auto set = [&] (int s, const char* suffix, float val)
        {
            setPlainValue (apvts, VoxalistRack::slotParamId (s, suffix), val);
        };

        switch (juce::jlimit (0, (int) list().size() - 1, index))
        {
            case 0: // Lead Warmth: Curve EQ -> Silk DS -> Black FET (1176LN) -> 2A Opto -> Air Tone -> Glow Sat
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 82.0f); set (0, "veqB2F", 310.0f); set (0, "veqB2G", -2.4f); set (0, "veqB2Q", 2.2f);
                set (0, "veqB4F", 3200.0f); set (0, "veqB4G", 1.8f); set (0, "veqB5F", 11000.0f); set (0, "veqB5G", 2.2f);
                resetSlotToDefaults (apvts, 1, MT::deEsser);
                set (1, "dsFreq", 6800.0f); set (1, "dsSens", 52.0f); set (1, "dsRange", 7.0f);
                resetSlotToDefaults (apvts, 2, MT::blackFet);
                set (2, "fetIn", 2.0f); set (2, "fetOut", 1.5f); set (2, "fetAtk", 4.5f); set (2, "fetRel", 6.0f);
                resetSlotToDefaults (apvts, 3, MT::opto2A);
                set (3, "optoPeak", 34.0f); set (3, "optoGain", 36.0f); set (3, "optoEmph", 40.0f);
                resetSlotToDefaults (apvts, 4, MT::toneShaper);
                set (4, "tsWeight", 1.5f); set (4, "tsBody", -1.0f); set (4, "tsPresence", 1.5f); set (4, "tsAir", 3.5f);
                resetSlotToDefaults (apvts, 5, MT::saturation);
                set (5, "satType", 0.0f); set (5, "satDrive", 55.0f); set (5, "satMix", 55.0f); set (5, "satOut", 5.9f);
                break;

            case 1: // Pop Silk: Curve EQ -> Dual Silk DS -> Plat Comp -> Red VCA -> Air Tone
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 95.0f); set (0, "veqB2F", 280.0f); set (0, "veqB2G", -3.0f); set (0, "veqB2Q", 2.5f);
                resetSlotToDefaults (apvts, 1, MT::deEsser);
                set (1, "dsFreq", 5200.0f); set (1, "dsSens", 48.0f); set (1, "dsRange", 5.5f); set (1, "dsBell", 1.0f);
                resetSlotToDefaults (apvts, 2, MT::deEsser);
                set (2, "dsFreq", 8600.0f); set (2, "dsSens", 55.0f); set (2, "dsRange", 6.5f);
                resetSlotToDefaults (apvts, 3, MT::platComp);
                set (3, "platThresh", -18.0f); set (3, "platRatio", 4.0f); set (3, "platAtk", 1.5f); set (3, "platMakeup", 2.0f);
                resetSlotToDefaults (apvts, 4, MT::redVca);
                set (4, "redThresh", -22.0f); set (4, "redRatio", 2.5f); set (4, "redMakeup", 2.5f);
                resetSlotToDefaults (apvts, 5, MT::toneShaper);
                set (5, "tsWeight", 1.0f); set (5, "tsPresence", 2.0f); set (5, "tsAir", 5.5f); set (5, "tsOut", 3.5f);
                break;

            case 2: // Rock Bite: Curve EQ -> Silver FET (All-Buttons) -> 3A Opto -> Glow Sat (Iron) -> 10-Band
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 105.0f); set (0, "veqB2F", 360.0f); set (0, "veqB2G", -2.8f);
                resetSlotToDefaults (apvts, 1, MT::silverFet);
                set (1, "fetIn", 4.0f); set (1, "fetOut", 1.5f); set (1, "fetRatio", 3.0f);
                resetSlotToDefaults (apvts, 2, MT::opto3A);
                set (2, "optoPeak", 38.0f); set (2, "optoGain", 37.0f);
                resetSlotToDefaults (apvts, 3, MT::saturation);
                set (3, "satType", 1.0f); set (3, "satDrive", 70.0f); set (3, "satTone", 18.0f); set (3, "satMix", 70.0f);
                resetSlotToDefaults (apvts, 4, MT::deEsser);
                set (4, "dsFreq", 6400.0f); set (4, "dsSens", 58.0f); set (4, "dsRange", 8.0f);
                resetSlotToDefaults (apvts, 5, MT::graphicEq);
                set (5, "geqHpf", 95.0f); set (5, "geqB6", 2.5f); set (5, "geqLpf", 16000.0f); set (5, "geqOut", 5.2f);
                break;

            case 3: // Velvet Air: Glow Sat (Tube) -> Dual 2A Opto -> Silk DS -> Bus VCA -> Air Tone
                resetSlotToDefaults (apvts, 0, MT::saturation);
                set (0, "satType", 0.0f); set (0, "satDrive", 60.0f); set (0, "satMix", 65.0f);
                resetSlotToDefaults (apvts, 1, MT::opto2A);
                set (1, "optoPeak", 28.0f); set (1, "optoGain", 35.0f); set (1, "optoEmph", 25.0f);
                resetSlotToDefaults (apvts, 2, MT::busVca);
                set (2, "busThresh", -20.0f); set (2, "busAtk", 4.0f); set (2, "busRel", 4.0f); set (2, "busRatio", 0.0f); set (2, "busMakeup", 2.0f);
                resetSlotToDefaults (apvts, 3, MT::deEsser);
                set (3, "dsFreq", 7200.0f); set (3, "dsSens", 45.0f); set (3, "dsRange", 5.0f); set (3, "dsBell", 1.0f);
                resetSlotToDefaults (apvts, 4, MT::toneShaper);
                set (4, "tsWeight", 2.0f); set (4, "tsAir", 4.5f); set (4, "tsOut", 0.9f);
                break;

            case 4: // Tight Pocket: Noise Gate -> Curve EQ -> 160 VCA -> Bus VCA -> Silk DS -> Glow Sat
                resetSlotToDefaults (apvts, 0, MT::noiseGate);
                set (0, "gateStyle", 1.0f); set (0, "gateThresh", -42.0f); set (0, "gateRatio", 5.0f); set (0, "gateRange", 30.0f); set (0, "gateHold", 25.0f); set (0, "gateRelease", 250.0f);
                resetSlotToDefaults (apvts, 1, MT::visualEq);
                set (1, "veqHpf", 85.0f); set (1, "veqB2F", 260.0f); set (1, "veqB2G", -2.5f); set (1, "veqB4F", 3400.0f); set (1, "veqB4G", 2.2f);
                resetSlotToDefaults (apvts, 2, MT::classic160);
                set (2, "c160Thresh", -19.0f); set (2, "c160Ratio", 6.0f); set (2, "c160Out", 2.5f); set (2, "c160OverEasy", 0.0f);
                resetSlotToDefaults (apvts, 3, MT::busVca);
                set (3, "busThresh", -22.0f); set (3, "busAtk", 3.0f); set (3, "busRel", 4.0f); set (3, "busRatio", 1.0f); set (3, "busMakeup", 2.0f);
                resetSlotToDefaults (apvts, 4, MT::deEsser);
                set (4, "dsFreq", 5800.0f); set (4, "dsSens", 58.0f); set (4, "dsRange", 7.5f); set (4, "dsBell", 1.0f);
                resetSlotToDefaults (apvts, 5, MT::saturation);
                set (5, "satType", 1.0f); set (5, "satDrive", 55.0f); set (5, "satMix", 60.0f); set (5, "satOut", 2.9f);
                break;

            case 5: // Clean
                break;

            case 6: // R&B Smooth: Curve EQ -> Silk DS (bell) -> 2A Opto -> Air Tone -> Glow Sat (Tube)
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 80.0f); set (0, "veqB2F", 300.0f); set (0, "veqB2G", -2.0f); set (0, "veqB2Q", 1.6f);
                set (0, "veqB4F", 3800.0f); set (0, "veqB4G", 1.2f); set (0, "veqB4Q", 0.9f);
                resetSlotToDefaults (apvts, 1, MT::deEsser);
                set (1, "dsFreq", 6500.0f); set (1, "dsSens", 45.0f); set (1, "dsRange", 5.0f); set (1, "dsBell", 1.0f);
                resetSlotToDefaults (apvts, 2, MT::opto2A);
                set (2, "optoPeak", 40.0f); set (2, "optoGain", 38.0f); set (2, "optoEmph", 30.0f);
                resetSlotToDefaults (apvts, 3, MT::toneShaper);
                set (3, "tsWeight", 1.0f); set (3, "tsAir", 4.0f);
                resetSlotToDefaults (apvts, 4, MT::saturation);
                set (4, "satType", 0.0f); set (4, "satDrive", 40.0f); set (4, "satMix", 40.0f); set (4, "satOut", 3.0f);
                break;

            case 7: // Bright Pop Lead: Curve EQ -> Silk DS -> Black FET -> Bus VCA -> Air Tone
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 100.0f); set (0, "veqB2F", 250.0f); set (0, "veqB2G", -3.0f); set (0, "veqB2Q", 2.0f);
                set (0, "veqB4F", 3000.0f); set (0, "veqB4G", 2.0f); set (0, "veqB5F", 10000.0f); set (0, "veqB5G", 3.0f);
                resetSlotToDefaults (apvts, 1, MT::deEsser);
                set (1, "dsFreq", 7000.0f); set (1, "dsSens", 55.0f); set (1, "dsRange", 7.0f);
                resetSlotToDefaults (apvts, 2, MT::blackFet);
                set (2, "fetIn", 4.0f); set (2, "fetOut", 0.0f); set (2, "fetAtk", 6.0f); set (2, "fetRel", 6.0f);
                resetSlotToDefaults (apvts, 3, MT::busVca);
                set (3, "busThresh", -20.0f); set (3, "busRatio", 0.0f); set (3, "busAtk", 3.0f); set (3, "busRel", 4.0f); set (3, "busMakeup", 2.0f);
                resetSlotToDefaults (apvts, 4, MT::toneShaper);
                set (4, "tsPresence", 1.5f); set (4, "tsAir", 5.0f); set (4, "tsOut", 5.5f);
                break;

            case 8: // Rap Upfront: Curve EQ -> Black FET (8:1) -> Silk DS -> Glow Sat (Iron)
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 90.0f); set (0, "veqB2F", 350.0f); set (0, "veqB2G", -3.0f); set (0, "veqB2Q", 1.8f);
                set (0, "veqB4F", 2500.0f); set (0, "veqB4G", 2.5f); set (0, "veqB4Q", 1.2f);
                resetSlotToDefaults (apvts, 1, MT::blackFet);
                set (1, "fetIn", 6.0f); set (1, "fetOut", -1.0f); set (1, "fetRatio", 1.0f); set (1, "fetAtk", 6.0f); set (1, "fetRel", 5.5f);
                resetSlotToDefaults (apvts, 2, MT::deEsser);
                set (2, "dsFreq", 6000.0f); set (2, "dsSens", 60.0f); set (2, "dsRange", 8.0f);
                resetSlotToDefaults (apvts, 3, MT::saturation);
                set (3, "satType", 1.0f); set (3, "satDrive", 45.0f); set (3, "satMix", 50.0f); set (3, "satOut", 8.5f);
                break;

            case 9: // Aggressive Shout: Curve EQ -> Silver FET (All-Buttons) -> Glow Sat (Iron) -> Silk DS
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 140.0f); set (0, "veqB3F", 1600.0f); set (0, "veqB3G", 3.0f); set (0, "veqB3Q", 1.0f);
                resetSlotToDefaults (apvts, 1, MT::silverFet);
                set (1, "fetIn", 6.0f); set (1, "fetOut", 0.0f); set (1, "fetRatio", 4.0f);
                resetSlotToDefaults (apvts, 2, MT::saturation);
                set (2, "satType", 1.0f); set (2, "satDrive", 75.0f); set (2, "satTone", 10.0f); set (2, "satMix", 70.0f); set (2, "satOut", 11.5f);
                resetSlotToDefaults (apvts, 3, MT::deEsser);
                set (3, "dsFreq", 6200.0f); set (3, "dsSens", 60.0f); set (3, "dsRange", 9.0f);
                break;

            case 10: // Podcast Voice: Noise Gate -> Curve EQ -> Silk DS -> 2A Opto -> Bus VCA (safety) -> Air Tone
                resetSlotToDefaults (apvts, 0, MT::noiseGate);
                set (0, "gateStyle", 1.0f); set (0, "gateThresh", -50.0f); set (0, "gateRatio", 3.0f); set (0, "gateRange", 15.0f);
                set (0, "gateHold", 50.0f); set (0, "gateRelease", 200.0f);
                resetSlotToDefaults (apvts, 1, MT::visualEq);
                set (1, "veqHpf", 75.0f); set (1, "veqB2F", 250.0f); set (1, "veqB2G", -2.5f); set (1, "veqB2Q", 1.5f);
                set (1, "veqB4F", 4000.0f); set (1, "veqB4G", 2.0f);
                resetSlotToDefaults (apvts, 2, MT::deEsser);
                set (2, "dsFreq", 6500.0f); set (2, "dsSens", 50.0f); set (2, "dsRange", 6.0f);
                resetSlotToDefaults (apvts, 3, MT::opto2A);
                set (3, "optoPeak", 45.0f); set (3, "optoGain", 40.0f);
                resetSlotToDefaults (apvts, 4, MT::busVca);
                set (4, "busThresh", -12.0f); set (4, "busRatio", 1.0f); set (4, "busAtk", 2.0f); set (4, "busRel", 1.0f); set (4, "busMakeup", 0.0f);
                resetSlotToDefaults (apvts, 5, MT::toneShaper);
                set (5, "tsAir", 2.0f); set (5, "tsOut", 4.0f);
                break;

            case 11: // Radio Voice: Curve EQ -> Black FET (8:1) -> 160 VCA -> Silk DS -> Air Tone
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 90.0f); set (0, "veqB1F", 120.0f); set (0, "veqB1G", 3.0f);
                set (0, "veqB2F", 400.0f); set (0, "veqB2G", -2.0f); set (0, "veqB4F", 3200.0f); set (0, "veqB4G", 3.0f);
                resetSlotToDefaults (apvts, 1, MT::blackFet);
                set (1, "fetIn", 8.0f); set (1, "fetOut", -2.0f); set (1, "fetRatio", 1.0f); set (1, "fetAtk", 6.5f); set (1, "fetRel", 6.0f);
                resetSlotToDefaults (apvts, 2, MT::classic160);
                set (2, "c160Thresh", -24.0f); set (2, "c160Ratio", 4.0f); set (2, "c160Out", 2.0f);
                resetSlotToDefaults (apvts, 3, MT::deEsser);
                set (3, "dsFreq", 6800.0f); set (3, "dsSens", 55.0f); set (3, "dsRange", 8.0f);
                resetSlotToDefaults (apvts, 4, MT::toneShaper);
                set (4, "tsPresence", 2.0f); set (4, "tsAir", 3.0f); set (4, "tsOut", 8.0f);
                break;

            case 12: // Voiceover Clean: Curve EQ -> Silk DS (bell) -> 2A Opto -> Air Tone
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 70.0f); set (0, "veqB2F", 300.0f); set (0, "veqB2G", -1.5f);
                resetSlotToDefaults (apvts, 1, MT::deEsser);
                set (1, "dsFreq", 7000.0f); set (1, "dsSens", 45.0f); set (1, "dsRange", 5.0f); set (1, "dsBell", 1.0f);
                resetSlotToDefaults (apvts, 2, MT::opto2A);
                set (2, "optoPeak", 35.0f); set (2, "optoGain", 36.0f);
                resetSlotToDefaults (apvts, 3, MT::toneShaper);
                set (3, "tsAir", 2.5f); set (3, "tsOut", 2.8f);
                break;

            case 13: // Backing Tuck: Curve EQ (thin, dipped presence) -> Bus VCA -> Silk DS
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 160.0f); set (0, "veqB2F", 400.0f); set (0, "veqB2G", -3.0f); set (0, "veqB2Q", 1.2f);
                set (0, "veqB4F", 3000.0f); set (0, "veqB4G", -2.0f); set (0, "veqB4Q", 1.0f); set (0, "veqLpf", 12000.0f);
                resetSlotToDefaults (apvts, 1, MT::busVca);
                set (1, "busThresh", -24.0f); set (1, "busRatio", 1.0f); set (1, "busAtk", 4.0f); set (1, "busRel", 4.0f); set (1, "busMakeup", 6.4f);
                resetSlotToDefaults (apvts, 2, MT::deEsser);
                set (2, "dsFreq", 6000.0f); set (2, "dsSens", 60.0f); set (2, "dsRange", 9.0f);
                break;

            case 14: // Airy Doubles: Curve EQ -> 3A Opto -> Silk DS -> Air Tone
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 200.0f); set (0, "veqB2F", 300.0f); set (0, "veqB2G", -3.0f); set (0, "veqB5F", 10000.0f); set (0, "veqB5G", 3.0f);
                resetSlotToDefaults (apvts, 1, MT::opto3A);
                set (1, "optoPeak", 40.0f); set (1, "optoGain", 36.0f);
                resetSlotToDefaults (apvts, 2, MT::deEsser);
                set (2, "dsFreq", 6500.0f); set (2, "dsSens", 60.0f); set (2, "dsRange", 9.0f);
                resetSlotToDefaults (apvts, 3, MT::toneShaper);
                set (3, "tsAir", 6.0f); set (3, "tsOut", 6.2f);
                break;

            case 15: // Telephone: Curve EQ (420 Hz - 3.4 kHz) -> Glow Sat (Iron) -> Black FET (20:1)
                resetSlotToDefaults (apvts, 0, MT::visualEq);
                set (0, "veqHpf", 420.0f); set (0, "veqHpf24", 1.0f); set (0, "veqLpf", 3400.0f); set (0, "veqLpf24", 1.0f);
                set (0, "veqB3F", 1600.0f); set (0, "veqB3G", 4.0f); set (0, "veqB3Q", 1.0f);
                resetSlotToDefaults (apvts, 1, MT::saturation);
                set (1, "satType", 1.0f); set (1, "satDrive", 80.0f); set (1, "satTone", 20.0f); set (1, "satMix", 100.0f);
                resetSlotToDefaults (apvts, 2, MT::blackFet);
                set (2, "fetIn", 8.0f); set (2, "fetOut", 6.8f); set (2, "fetRatio", 3.0f);
                break;

            case 16: // Gate & Clean Up: Noise Gate -> Curve EQ (low cut) -> Silk DS
                resetSlotToDefaults (apvts, 0, MT::noiseGate);
                set (0, "gateStyle", 1.0f); set (0, "gateThresh", -45.0f); set (0, "gateRatio", 5.0f); set (0, "gateRange", 30.0f);
                resetSlotToDefaults (apvts, 1, MT::visualEq);
                set (1, "veqHpf", 80.0f);
                resetSlotToDefaults (apvts, 2, MT::deEsser);
                break;
        }
    }
}

// User preset library, ported from Threadline's PresetManager: one XML file per
// preset (a copy of the APVTS tree) in ~/Library/Voxalist/Presets, with
// Add / Save / Delete / Prev / Next and Import / Export. Voxalist's factory presets
// come first in the Prev/Next order and their names are reserved, so saving never
// shadows one. Factory loads also go through here: it is the single source of truth
// for which preset is current (the host program list is the factory list).
class PresetManager
{
public:
    explicit PresetManager (juce::AudioProcessorValueTreeState& stateToManage, juce::File folderOverride = {})
        : apvts (stateToManage),
          presetsFolder (folderOverride.getFullPathName().isEmpty() ? getDefaultFolder() : std::move (folderOverride))
    {
        presetsFolder.createDirectory();
    }

    static juce::File getDefaultFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Voxalist")
                   .getChildFile ("Presets");
    }

    juce::File getLibraryFolder() const { return presetsFolder; }
    juce::String getCurrentPresetName() const { return currentPresetName; }
    int getFactoryIndex() const noexcept { return factoryIndex; }

    static int getNumFactoryPresets() { return (int) VoxalistPresets::list().size(); }
    static juce::String getFactoryName (int index) { return VoxalistPresets::list()[(size_t) index].name; }
    static juce::String getFactoryCategory (int index) { return VoxalistPresets::list()[(size_t) index].category; }

    // Sorted alphabetically (case-insensitive) so prev/next order is stable.
    juce::Array<juce::File> getUserPresets() const
    {
        juce::Array<juce::File> presets;
        for (const auto& entry : juce::RangedDirectoryIterator (presetsFolder, false, "*.xml"))
        {
            presets.add (entry.getFile());
        }
        std::sort (presets.begin(), presets.end(), [] (const juce::File& a, const juce::File& b)
        {
            return a.getFileNameWithoutExtension().compareIgnoreCase (b.getFileNameWithoutExtension()) < 0;
        });
        return presets;
    }

    void loadFactory (int index)
    {
        factoryIndex = juce::jlimit (0, getNumFactoryPresets() - 1, index);
        VoxalistPresets::applyPreset (apvts, factoryIndex);
        currentPresetName = getFactoryName (factoryIndex);
    }

    // Restores which preset a saved session was on, without touching the (already
    // restored) parameters.
    void restoreIdentity (const juce::String& name, int savedFactoryIndex)
    {
        currentPresetName = name.isNotEmpty() ? name : juce::String ("Init");
        factoryIndex = juce::isPositiveAndBelow (savedFactoryIndex, getNumFactoryPresets()) ? savedFactoryIndex : -1;
    }

    // Returns false (leaving the current preset untouched) if the file could not be written.
    bool savePreset (const juce::String& name)
    {
        if (name.isEmpty() || isFactoryName (name))
        {
            return false;
        }
        auto xml = apvts.copyState().createXml();
        if (xml == nullptr || ! xml->writeTo (fileFor (name)))
        {
            return false;
        }
        currentPresetName = name;
        factoryIndex = -1;
        return true;
    }

    bool loadPreset (const juce::File& file)
    {
        if (! file.existsAsFile())
        {
            return false;
        }
        auto xml = juce::XmlDocument::parse (file);
        if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        {
            return false;
        }
        auto tree = juce::ValueTree::fromXml (*xml);
        if (! tree.isValid())
        {
            return false;
        }

        restoreState (tree);
        currentPresetName = file.getFileNameWithoutExtension();
        factoryIndex = -1;
        return true;
    }

    // Applies a saved tone (preset, A/B side, undo step), keeping the session settings
    // (power, oversampling, sidechain) as they are.
    void restoreState (const juce::ValueTree& tree)
    {
        std::array<float, globalParameterIds.size()> preserved {};
        for (size_t i = 0; i < globalParameterIds.size(); ++i)
        {
            preserved[i] = apvts.getRawParameterValue (globalParameterIds[i])->load();
        }
        VoxalistPresets::replaceState (apvts, tree);
        for (size_t i = 0; i < globalParameterIds.size(); ++i)
        {
            if (auto* parameter = apvts.getParameter (globalParameterIds[i]))
            {
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (preserved[i]));
            }
        }
    }

    // A copy of the tone without the session settings, for comparing states.
    juce::ValueTree copyTone() const
    {
        auto tree = apvts.copyState();
        for (const auto* id : globalParameterIds)
        {
            const auto child = tree.getChildWithProperty ("id", id);
            if (child.isValid()) tree.removeChild (child, nullptr);
        }
        return tree;
    }

    // Factory presets, then user presets. Returns false only if a user file failed to load.
    bool loadNext() { return stepPreset (1); }
    bool loadPrevious() { return stepPreset (-1); }

    // Removes the current user preset, then moves to the first user preset left, or the
    // first factory preset when none are left. Factory presets cannot be deleted.
    void deleteCurrentPreset()
    {
        if (factoryIndex >= 0)
        {
            return;
        }
        const auto file = fileFor (currentPresetName);
        if (file.existsAsFile())
        {
            file.deleteFile();
        }
        const auto remaining = getUserPresets();
        if (remaining.isEmpty() || ! loadPreset (remaining.getReference (0)))
        {
            loadFactory (0);
        }
    }

    bool isCurrentUserPreset() const { return factoryIndex < 0 && fileFor (currentPresetName).existsAsFile(); }

    juce::String generateUniqueName (const juce::String& baseName) const
    {
        juce::StringArray taken;
        for (const auto& f : getUserPresets())
        {
            taken.add (f.getFileNameWithoutExtension());
        }
        for (int i = 0; i < getNumFactoryPresets(); ++i)
        {
            taken.add (getFactoryName (i));
        }
        if (! taken.contains (baseName, true))
        {
            return baseName;
        }
        int suffix = 2;
        while (taken.contains (baseName + " " + juce::String (suffix), true))
        {
            ++suffix;
        }
        return baseName + " " + juce::String (suffix);
    }

    static bool isFactoryName (const juce::String& name)
    {
        for (int i = 0; i < getNumFactoryPresets(); ++i)
        {
            if (getFactoryName (i).equalsIgnoreCase (name.trim()))
            {
                return true;
            }
        }
        return false;
    }

    // --- Sharing: the same XML a saved preset is, under its own extension. ---
    static constexpr const char* shareFileExtension = ".vxpreset";
    static juce::String getShareFileWildcard() { return "*.vxpreset;*.xml"; }
    static bool isImportableFile (const juce::File& file)
    {
        return file.hasFileExtension ("vxpreset") || file.hasFileExtension ("xml");
    }

    juce::String getSuggestedExportFileName() const
    {
        auto base = juce::File::createLegalFileName (currentPresetName).trim();
        return (base.isEmpty() ? juce::String ("Voxalist Preset") : base) + shareFileExtension;
    }

    // Writes the live state, so exporting never depends on having pressed Save first.
    bool exportPresetTo (const juce::File& destination) const
    {
        auto xml = apvts.copyState().createXml();
        return xml != nullptr && xml->writeTo (destination);
    }

    enum class ImportOutcome { success, unreadable, notAPreset, writeFailed, loadFailed };

    // Copies a shared preset into the library under a non-colliding name, then loads it.
    // Never overwrites an existing preset of the same name.
    ImportOutcome importPresetFrom (const juce::File& source, juce::String& importedNameOut)
    {
        importedNameOut = {};
        if (! source.existsAsFile())
        {
            return ImportOutcome::unreadable;
        }
        auto xml = juce::XmlDocument::parse (source);
        if (xml == nullptr)
        {
            return ImportOutcome::unreadable;
        }
        if (! xml->hasTagName (apvts.state.getType()))
        {
            return ImportOutcome::notAPreset;
        }
        auto base = source.getFileNameWithoutExtension().trim();
        const auto name = generateUniqueName (base.isEmpty() ? juce::String ("Imported Preset") : base);
        const auto destination = fileFor (name);
        if (! xml->writeTo (destination))
        {
            return ImportOutcome::writeFailed;
        }
        if (! loadPreset (destination))
        {
            return ImportOutcome::loadFailed;
        }
        importedNameOut = name;
        return ImportOutcome::success;
    }

private:
    juce::File fileFor (const juce::String& name) const
    {
        return presetsFolder.getChildFile (juce::File::createLegalFileName (name) + ".xml");
    }

    bool stepPreset (int direction)
    {
        // Positions follow the menu: factory presets by category, then user presets.
        const auto user = getUserPresets();
        const auto& order = VoxalistPresets::menuOrder();
        const auto total = getNumFactoryPresets() + user.size();
        int index = 0;
        if (factoryIndex >= 0)
        {
            index = (int) (std::find (order.begin(), order.end(), factoryIndex) - order.begin());
        }
        else
        {
            const auto userIndex = user.indexOf (fileFor (currentPresetName));
            index = userIndex >= 0 ? getNumFactoryPresets() + userIndex
                                   : (direction > 0 ? -1 : 0); // not on a saved preset: next -> first, prev -> last
        }
        index = (index + direction + total) % total;
        if (index < getNumFactoryPresets())
        {
            loadFactory (order[(size_t) index]);
            return true;
        }
        return loadPreset (user.getReference (index - getNumFactoryPresets()));
    }

    // Session settings kept across every preset load (see loadPreset()).
    static constexpr std::array<const char*, 4> globalParameterIds { "masterPower", "masterOversampling", "masterScSource", "masterScGain" };

    juce::AudioProcessorValueTreeState& apvts;
    juce::File presetsFolder;
    juce::String currentPresetName { "Init" };
    int factoryIndex = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetManager)
};

// Undo/Redo and A/B. The editor calls commit() on every mouse press and release, so each
// gesture (a knob drag, a click, a menu pick) becomes one undo step and host automation
// never fills the history. Restores keep the session settings, like a preset load.
class EditSession
{
public:
    explicit EditSession (PresetManager& manager) : presets (manager) {}

    void commit()
    {
        auto now = presets.copyTone();
        if (! committed.isValid())
        {
            committed = now;
            return;
        }
        if (now.isEquivalentTo (committed))
            return;
        undoSteps.push_back (committed);
        if (undoSteps.size() > maxSteps)
            undoSteps.erase (undoSteps.begin());
        redoSteps.clear();
        committed = now;
    }

    bool canUndo() const noexcept { return ! undoSteps.empty(); }
    bool canRedo() const noexcept { return ! redoSteps.empty(); }

    void undo() { step (undoSteps, redoSteps); }
    void redo() { step (redoSteps, undoSteps); }

    int getActiveSide() const noexcept { return active; }

    // Stores the current tone on the active side and switches to the other (the first time,
    // the other side starts as a copy).
    void selectSide (int side)
    {
        side = juce::jlimit (0, 1, side);
        if (side == active)
            return;
        commit();
        sides[(size_t) active] = presets.copyTone();
        if (! sides[(size_t) side].isValid())
            sides[(size_t) side] = sides[(size_t) active].createCopy();
        presets.restoreState (sides[(size_t) side]);
        active = side;
        commit();
    }

    void copyToOtherSide() { sides[(size_t) (1 - active)] = presets.copyTone(); }

private:
    void step (std::vector<juce::ValueTree>& from, std::vector<juce::ValueTree>& to)
    {
        commit();
        if (from.empty())
            return;
        to.push_back (presets.copyTone());
        presets.restoreState (from.back());
        from.pop_back();
        committed = presets.copyTone();
    }

    static constexpr size_t maxSteps = 64;
    PresetManager& presets;
    juce::ValueTree committed;
    std::vector<juce::ValueTree> undoSteps, redoSteps;
    std::array<juce::ValueTree, 2> sides;
    int active = 0;
};
