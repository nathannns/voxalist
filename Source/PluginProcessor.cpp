#include "PluginProcessor.h"
#include "PluginEditor.h"

VoxalistAudioProcessor::VoxalistAudioProcessor()
    : AudioProcessor (BusesProperties()
                      .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VOXALIST_STATE", createParameterLayout()),
      rackEngine (*this, apvts)
{
    presetManager.loadFactory (0);
}

juce::AudioProcessorValueTreeState::ParameterLayout VoxalistAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    const auto dBFormat = [] (float v, int) { return juce::String (v, 1) + " dB"; };
    const auto pctFormat = [] (float v, int) { return juce::String (juce::roundToInt (v)) + "%"; };
    const auto qFormat = [] (float v, int) { return juce::String (v, 2); };
    const auto ratioFormat = [] (float v, int) { return juce::String (v, 1) + ":1"; };
    const auto msFormat = [] (float v, int) { return v < 10.0f ? juce::String (v, 1) + " ms" : juce::String (juce::roundToInt (v)) + " ms"; };
    const auto secFormat = [] (float v, int) { return juce::String (v, 2) + " s"; };
    const auto dialFormat = [] (float v, int) { return juce::String (v, 1); };
    const auto hzFormat = [] (float v, int)
    {
        return v >= 1000.0f ? juce::String (v * 0.001f, 2) + " kHz"
                            : juce::String (juce::roundToInt (v)) + " Hz";
    };
    const auto scHpfFormat = [hzFormat] (float v, int n) { return v <= 20.5f ? juce::String ("Off") : hzFormat (v, n); };

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterInGain", 1 }, "Input Gain",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterOutGain", 1 }, "Output Gain",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "masterPhase", 1 }, "Input Phase Invert", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "masterCeiling", 1 }, "Output Safety Ceiling", true));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "masterPower", 1 }, "Master Power", true));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "masterOversampling", 1 }, "Oversampling",
        juce::StringArray { "1x", "2x", "4x" }, 1));

    static constexpr std::array<int, VoxalistRack::numSlots> defaultSlotTypes {{
        (int) VoxalistRack::ModuleType::visualEq,
        (int) VoxalistRack::ModuleType::deEsser,
        (int) VoxalistRack::ModuleType::blackFet,
        (int) VoxalistRack::ModuleType::opto2A,
        (int) VoxalistRack::ModuleType::toneShaper,
        (int) VoxalistRack::ModuleType::saturation,
        (int) VoxalistRack::ModuleType::empty,
        (int) VoxalistRack::ModuleType::empty
    }};

    juce::NormalisableRange<float> scHpfRange (20.0f, 250.0f, 1.0f, 0.55f);
    juce::NormalisableRange<float> veqHpfRange (20.0f, 600.0f, 0.5f, 0.42f);
    juce::NormalisableRange<float> veqB1Range (20.0f, 800.0f, 0.5f, 0.42f);
    juce::NormalisableRange<float> veqB2Range (50.0f, 4000.0f, 1.0f, 0.40f);
    juce::NormalisableRange<float> veqB3Range (250.0f, 12000.0f, 1.0f, 0.42f);
    juce::NormalisableRange<float> veqB4Range (1000.0f, 20000.0f, 1.0f, 0.48f);
    juce::NormalisableRange<float> veqLpfRange (1500.0f, 20000.0f, 1.0f, 0.50f);
    juce::NormalisableRange<float> veqQRange (0.25f, 12.0f, 0.01f, 0.42f);
    juce::NormalisableRange<float> veqShelfQRange (0.25f, 10.0f, 0.01f, 0.45f);
    juce::NormalisableRange<float> deEssFreqRange (2500.0f, 12000.0f, 10.0f, 0.65f);
    juce::NormalisableRange<float> lpfRange (4000.0f, 20000.0f, 10.0f, 0.65f);

    static constexpr std::array<const char*, 10> geqLabels {{
        "50Hz", "100Hz", "200Hz", "350Hz", "700Hz", "1.4kHz", "2.8kHz", "5kHz", "8kHz", "14kHz"
    }};

    for (int s = 0; s < VoxalistRack::numSlots; ++s)
    {
        const auto slotLabel = "Slot " + juce::String (s + 1) + " ";
        const auto pid = [s] (const char* suffix)
        {
            return juce::ParameterID { VoxalistRack::slotParamId (s, suffix), 1 };
        };

        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("type"), slotLabel + "Module", VoxalistRack::moduleTypeChoices(), defaultSlotTypes[(size_t) s]));

        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("on"), slotLabel + "Enabled", true));

        // --- Curve EQ ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqHpf"), slotLabel + "Curve EQ Low Cut", veqHpfRange, 75.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("veqHpf24"), slotLabel + "Curve EQ Low Cut 24dB", true));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB1F"), slotLabel + "Curve EQ Band 1 Freq", veqB1Range, 110.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB1G"), slotLabel + "Curve EQ Band 1 Gain", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB1Q"), slotLabel + "Curve EQ Band 1 Q", veqShelfQRange, 0.75f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("veqB1Shelf"), slotLabel + "Curve EQ Band 1 Shelf", true));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB2F"), slotLabel + "Curve EQ Band 2 Freq", veqB2Range, 320.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB2G"), slotLabel + "Curve EQ Band 2 Gain", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB2Q"), slotLabel + "Curve EQ Band 2 Q", veqQRange, 1.40f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB3F"), slotLabel + "Curve EQ Band 3 Freq", veqB3Range, 2800.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB3G"), slotLabel + "Curve EQ Band 3 Gain", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB3Q"), slotLabel + "Curve EQ Band 3 Q", veqQRange, 1.20f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB4F"), slotLabel + "Curve EQ Band 4 Freq", veqB4Range, 10000.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB4G"), slotLabel + "Curve EQ Band 4 Gain", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqB4Q"), slotLabel + "Curve EQ Band 4 Q", veqShelfQRange, 0.75f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("veqB4Shelf"), slotLabel + "Curve EQ Band 4 Shelf", true));

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqLpf"), slotLabel + "Curve EQ High Cut", veqLpfRange, 20000.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("veqLpf24"), slotLabel + "Curve EQ High Cut 24dB", false));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqOut"), slotLabel + "Curve EQ Output", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- Air Tone ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsWeight"), slotLabel + "Air Tone Weight", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsBody"), slotLabel + "Air Tone Body", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsPresence"), slotLabel + "Air Tone Presence", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsAir"), slotLabel + "Air Tone Air", juce::NormalisableRange<float> (0.0f, 12.0f, 0.1f), 2.5f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("tsAirFreq"), slotLabel + "Air Tone Band", juce::StringArray { "10 kHz", "20 kHz", "40 kHz" }, 2));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsOut"), slotLabel + "Air Tone Output", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- Silk DS ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dsFreq"), slotLabel + "Silk DS Frequency", deEssFreqRange, 6800.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dsSens"), slotLabel + "Silk DS Sensitivity", juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 50.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dsRange"), slotLabel + "Silk DS Range", juce::NormalisableRange<float> (0.0f, 18.0f, 0.1f), 7.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("dsBell"), slotLabel + "Silk DS Bell", false));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("dsListen"), slotLabel + "Silk DS Listen", false));

        // --- 1. Plat Comp (Logic Pro Platinum Digital) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platThresh"), slotLabel + "Plat Threshold", juce::NormalisableRange<float> (-50.0f, 0.0f, 0.2f), -20.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platRatio"), slotLabel + "Plat Ratio", juce::NormalisableRange<float> (1.0f, 30.0f, 0.1f, 0.42f), 3.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (ratioFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platKnee"), slotLabel + "Plat Knee", juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.50f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platAtk"), slotLabel + "Plat Attack", juce::NormalisableRange<float> (0.0f, 200.0f, 0.1f, 0.40f), 8.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platRel"), slotLabel + "Plat Release", juce::NormalisableRange<float> (5.0f, 2500.0f, 1.0f, 0.40f), 120.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("platAuto"), slotLabel + "Plat Auto Release", true));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platMakeup"), slotLabel + "Plat Make Up", juce::NormalisableRange<float> (-20.0f, 20.0f, 0.1f), 2.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- 2. Red VCA (Logic Pro Studio VCA = Focusrite Red 3) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("redThresh"), slotLabel + "Red VCA Threshold", juce::NormalisableRange<float> (-44.0f, 0.0f, 0.2f), -20.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("redRatio"), slotLabel + "Red VCA Ratio", juce::NormalisableRange<float> (1.5f, 10.0f, 0.1f, 0.50f), 3.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (ratioFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("redAtk"), slotLabel + "Red VCA Attack", juce::NormalisableRange<float> (0.1f, 50.0f, 0.1f, 0.45f), 5.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("redRel"), slotLabel + "Red VCA Release", juce::NormalisableRange<float> (0.10f, 4.00f, 0.01f, 0.45f), 0.35f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (secFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("redMakeup"), slotLabel + "Red VCA Make-Up", juce::NormalisableRange<float> (0.0f, 20.0f, 0.1f), 2.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- 3. 160 VCA (Logic Pro Classic VCA = dbx 160A: Threshold, Compression, Output, OverEasy) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("c160Thresh"), slotLabel + "160 Threshold", juce::NormalisableRange<float> (-48.0f, 0.0f, 0.2f), -20.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("c160Ratio"), slotLabel + "160 Compression", juce::NormalisableRange<float> (1.0f, 20.0f, 0.1f, 0.42f), 4.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (ratioFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("c160Out"), slotLabel + "160 Output Gain", juce::NormalisableRange<float> (-20.0f, 20.0f, 0.1f), 2.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("c160OverEasy"), slotLabel + "160 OverEasy", true));

        // --- 4. Bus VCA (Logic Pro Vintage VCA = SSL 4000 G Bus) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("busThresh"), slotLabel + "Bus VCA Threshold", juce::NormalisableRange<float> (-36.0f, 4.0f, 0.2f), -18.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("busAtk"), slotLabel + "Bus VCA Attack",
            juce::StringArray { "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms" }, 3));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("busRel"), slotLabel + "Bus VCA Release",
            juce::StringArray { "0.1 s", "0.3 s", "0.6 s", "1.2 s", "Auto" }, 4));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("busRatio"), slotLabel + "Bus VCA Ratio",
            juce::StringArray { "2:1", "4:1", "10:1" }, 1));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("busMakeup"), slotLabel + "Bus VCA Make-Up", juce::NormalisableRange<float> (0.0f, 20.0f, 0.1f), 2.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- 5 & 6. Black FET / Silver FET (UREI 1176LN Rev E & Silverface Rev F) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("fetIn"), slotLabel + "1176 Input", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("fetOut"), slotLabel + "1176 Output", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("fetAtk"), slotLabel + "1176 Attack", juce::NormalisableRange<float> (1.0f, 7.0f, 0.05f), 4.5f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("fetRel"), slotLabel + "1176 Release", juce::NormalisableRange<float> (1.0f, 7.0f, 0.05f), 5.5f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("fetRatio"), slotLabel + "1176 Ratio", juce::StringArray { "4:1", "8:1", "12:1", "20:1", "ALL" }, 0));

        // --- 7 & 8. 2A Opto / 3A Opto (Teletronix LA-2A & UREI LA-3A) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("optoGain"), slotLabel + "Opto Gain", juce::NormalisableRange<float> (0.0f, 100.0f, 0.2f), 35.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("optoPeak"), slotLabel + "Opto Peak Reduction", juce::NormalisableRange<float> (0.0f, 100.0f, 0.2f), 34.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("optoLimit"), slotLabel + "Opto Limit Mode", false));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("optoEmph"), slotLabel + "Opto HF Emphasis", juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 35.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));

        // --- Compressor rack extras (all 8 compressors): parallel Mix + detector-only SC HPF ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("compMix"), slotLabel + "Comp Mix", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("compScHpf"), slotLabel + "Comp SC HPF", scHpfRange, 20.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (scHpfFormat)));

        // --- Glow Sat ---
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("satType"), slotLabel + "Glow Sat Mode", juce::StringArray { "Tube", "Iron", "Tape" }, 0));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satDrive"), slotLabel + "Glow Sat Drive", juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 50.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satTone"), slotLabel + "Glow Sat Tone", juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satSibSafe"), slotLabel + "Glow Sat Sib Safe", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 65.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satMix"), slotLabel + "Glow Sat Mix", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 55.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satOut"), slotLabel + "Glow Sat Output", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- 10-Band GEQ ---
        for (int b = 0; b < 10; ++b)
        {
            const auto suffix = "geqB" + juce::String (b);
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid (suffix.toRawUTF8()), slotLabel + "10-Band " + geqLabels[(size_t) b],
                juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        }
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("geqPropQ"), slotLabel + "10-Band Prop Q", true));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("geqHpf"), slotLabel + "10-Band Low Cut", scHpfRange, 65.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("geqLpf"), slotLabel + "10-Band High Cut", lpfRange, 20000.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("geqOut"), slotLabel + "10-Band Output", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- Threadline Noise Gate ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("gateAmount"), slotLabel + "Gate Amount", juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 35.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("gateHold"), slotLabel + "Gate Hold", juce::NormalisableRange<float> (5.0f, 250.0f, 1.0f, 0.55f), 45.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("gateDecay"), slotLabel + "Gate Decay", juce::NormalisableRange<float> (60.0f, 1800.0f, 5.0f, 0.50f), 420.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
    }

    return { params.begin(), params.end() };
}

void VoxalistAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (juce::jmax (1, samplesPerBlock));
    spec.numChannels = static_cast<juce::uint32> (juce::jmax (1, getTotalNumOutputChannels()));
    rackEngine.prepare (spec);
}

void VoxalistAudioProcessor::releaseResources()
{
    rackEngine.reset();
}

bool VoxalistAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
    {
        return false;
    }
    return in == out || (in == juce::AudioChannelSet::mono() && out == juce::AudioChannelSet::stereo());
}

void VoxalistAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    runRack (buffer, false);
}

// Host bypass takes the same path as ACTIVE off: dry, but through the oversampler so the
// reported latency still holds and the switch crossfades.
void VoxalistAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    runRack (buffer, true);
}

void VoxalistAudioProcessor::runRack (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    const auto totalIn = getTotalNumInputChannels();
    const auto totalOut = getTotalNumOutputChannels();

    if (totalIn == 1 && totalOut >= 2 && buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
    }
    for (int ch = totalOut; ch < buffer.getNumChannels(); ++ch)
    {
        buffer.clear (ch, 0, buffer.getNumSamples());
    }

    rackEngine.process (buffer, bypassed);
}

int VoxalistAudioProcessor::getNumPrograms()
{
    return static_cast<int> (VoxalistPresets::list().size());
}

void VoxalistAudioProcessor::setCurrentProgram (int index)
{
    presetManager.loadFactory (index);
}

const juce::String VoxalistAudioProcessor::getProgramName (int index)
{
    const auto& p = VoxalistPresets::list();
    if (index >= 0 && index < (int) p.size())
    {
        return p[(size_t) index].name;
    }
    return {};
}

VoxalistRack::ModuleType VoxalistAudioProcessor::getSlotType (int slotIndex) const noexcept
{
    if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
    {
        return VoxalistRack::ModuleType::empty;
    }
    if (const auto* raw = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, "type")))
    {
        const auto idx = juce::jlimit (0, (int) VoxalistRack::ModuleType::count - 1,
                                       juce::roundToInt (raw->load (std::memory_order_relaxed)));
        return static_cast<VoxalistRack::ModuleType> (idx);
    }
    return VoxalistRack::ModuleType::empty;
}

void VoxalistAudioProcessor::setSlotModuleType (int slotIndex, VoxalistRack::ModuleType newType)
{
    if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
    {
        return;
    }
    VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, "type"),
                                    (float) static_cast<int> (newType));
    if (newType != VoxalistRack::ModuleType::empty)
    {
        VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, "on"), 1.0f);
    }
}

void VoxalistAudioProcessor::swapSlots (int slotA, int slotB)
{
    if (slotA == slotB
        || slotA < 0 || slotA >= VoxalistRack::numSlots
        || slotB < 0 || slotB >= VoxalistRack::numSlots)
    {
        return;
    }

    const auto& suffixes = VoxalistRack::allSlotSuffixes();
    for (size_t p = 0; p < suffixes.size(); ++p)
    {
        auto* paramA = apvts.getParameter (VoxalistRack::slotParamId (slotA, suffixes[p]));
        auto* paramB = apvts.getParameter (VoxalistRack::slotParamId (slotB, suffixes[p]));
        if (paramA != nullptr && paramB != nullptr)
        {
            const float valA = paramA->getValue();
            const float valB = paramB->getValue();
            paramA->setValueNotifyingHost (valB);
            paramB->setValueNotifyingHost (valA);
        }
    }
}

void VoxalistAudioProcessor::moveSlotInRack (int fromSlot, int toSlot)
{
    if (fromSlot == toSlot
        || fromSlot < 0 || fromSlot >= VoxalistRack::numSlots
        || toSlot < 0 || toSlot >= VoxalistRack::numSlots)
    {
        return;
    }

    const auto& suffixes = VoxalistRack::allSlotSuffixes();
    std::array<std::array<float, VoxalistRack::numSlotSuffixes>, VoxalistRack::numSlots> snapshot {};

    for (int s = 0; s < VoxalistRack::numSlots; ++s)
    {
        for (size_t p = 0; p < suffixes.size(); ++p)
        {
            if (auto* param = apvts.getParameter (VoxalistRack::slotParamId (s, suffixes[p])))
            {
                snapshot[(size_t) s][p] = param->getValue();
            }
        }
    }

    std::array<int, VoxalistRack::numSlots> order { 0, 1, 2, 3, 4, 5, 6, 7 };
    if (fromSlot < toSlot)
    {
        for (int s = fromSlot; s < toSlot; ++s)
        {
            order[(size_t) s] = s + 1;
        }
        order[(size_t) toSlot] = fromSlot;
    }
    else
    {
        for (int s = fromSlot; s > toSlot; --s)
        {
            order[(size_t) s] = s - 1;
        }
        order[(size_t) toSlot] = fromSlot;
    }

    for (int dst = 0; dst < VoxalistRack::numSlots; ++dst)
    {
        const auto src = order[(size_t) dst];
        if (src == dst)
        {
            continue;
        }
        for (size_t p = 0; p < suffixes.size(); ++p)
        {
            if (auto* param = apvts.getParameter (VoxalistRack::slotParamId (dst, suffixes[p])))
            {
                param->setValueNotifyingHost (snapshot[(size_t) src][p]);
            }
        }
    }
}

bool VoxalistAudioProcessor::duplicateSlot (int sourceSlot)
{
    if (sourceSlot < 0 || sourceSlot >= VoxalistRack::numSlots)
    {
        return false;
    }
    if (getSlotType (sourceSlot) == VoxalistRack::ModuleType::empty)
    {
        return false;
    }

    int emptySlot = -1;
    for (int s = sourceSlot + 1; s < VoxalistRack::numSlots; ++s)
    {
        if (getSlotType (s) == VoxalistRack::ModuleType::empty)
        {
            emptySlot = s;
            break;
        }
    }
    if (emptySlot < 0)
    {
        for (int s = 0; s < sourceSlot; ++s)
        {
            if (getSlotType (s) == VoxalistRack::ModuleType::empty)
            {
                emptySlot = s;
                break;
            }
        }
    }
    if (emptySlot < 0)
    {
        return false;
    }

    const auto& suffixes = VoxalistRack::allSlotSuffixes();
    for (size_t p = 0; p < suffixes.size(); ++p)
    {
        auto* srcParam = apvts.getParameter (VoxalistRack::slotParamId (sourceSlot, suffixes[p]));
        auto* dstParam = apvts.getParameter (VoxalistRack::slotParamId (emptySlot, suffixes[p]));
        if (srcParam != nullptr && dstParam != nullptr)
        {
            dstParam->setValueNotifyingHost (srcParam->getValue());
        }
    }

    if (emptySlot > sourceSlot + 1)
    {
        moveSlotInRack (emptySlot, sourceSlot + 1);
    }
    return true;
}

void VoxalistAudioProcessor::clearSlot (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
    {
        return;
    }
    VoxalistPresets::resetSlotToDefaults (apvts, slotIndex, VoxalistRack::ModuleType::empty);
}

void VoxalistAudioProcessor::resetSlotParameters (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
    {
        return;
    }
    const auto currentType = getSlotType (slotIndex);
    VoxalistPresets::resetSlotToDefaults (apvts, slotIndex, currentType);
}

void VoxalistAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("presetName", presetManager.getCurrentPresetName(), nullptr);
    state.setProperty ("factoryIndex", presetManager.getFactoryIndex(), nullptr);
    if (auto xml = state.createXml())
    {
        copyXmlToBinary (*xml, destData);
    }
}

void VoxalistAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            const auto name = tree.getProperty ("presetName").toString();
            const int factoryIndex = tree.getProperty ("factoryIndex", -1);
            apvts.replaceState (tree);
            presetManager.restoreIdentity (name, factoryIndex);
        }
    }
}

juce::AudioProcessorEditor* VoxalistAudioProcessor::createEditor()
{
    return new VoxalistAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VoxalistAudioProcessor();
}
