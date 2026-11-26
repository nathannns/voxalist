#include "PluginProcessor.h"
#include "PluginEditor.h"

VoxalistAudioProcessor::VoxalistAudioProcessor()
    : AudioProcessor (BusesProperties()
                      .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                      .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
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

    // Global dry/wet: the dry path takes the rack's own oversampling + lookahead delay.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterMix", 1 }, "Mix",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));

    // EXT keys the Noise Gate and every compressor from the host's sidechain input.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "masterScSource", 1 }, "Sidechain Source",
        juce::StringArray { "INT", "EXT" }, 0));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterScGain", 1 }, "Sidechain Gain",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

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

        for (size_t b = 0; b < CurveEq::bands.size(); ++b)
        {
            const auto& spec = CurveEq::bands[b];
            const auto band = "Curve EQ Band " + juce::String ((int) b + 1);
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid (CurveEq::freqIds[b + 1]), slotLabel + band + " Freq",
                juce::NormalisableRange<float> (spec.minHz, spec.maxHz, spec.maxHz > 1000.0f ? 1.0f : 0.5f, spec.skew), spec.defaultHz,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid (CurveEq::gainIds[b + 1]), slotLabel + band + " Gain", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid (CurveEq::qIds[b + 1]), slotLabel + band + " Q", spec.shelf ? veqShelfQRange : veqQRange, spec.defaultQ,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));
            if (const auto* shelfId = CurveEq::shelfIdFor ((int) b))
            {
                params.push_back (std::make_unique<juce::AudioParameterBool> (
                    pid (shelfId), slotLabel + band + " Shelf", true));
            }
        }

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

        // --- Noise Gate (Pro-G control surface; ranges as Pro-G except Threshold reaches -80) ---
        {
            const auto skewed = [] (float lo, float hi, float interval, float centre)
            {
                juce::NormalisableRange<float> r (lo, hi, interval);
                r.setSkewForCentre (centre);
                return r;
            };
            const auto offBelow = [hzFormat] (float v, int n) { return v <= 20.5f ? juce::String ("Off") : hzFormat (v, n); };
            const auto offAbove = [hzFormat] (float v, int n) { return v >= 19500.0f ? juce::String ("Off") : hzFormat (v, n); };
            params.push_back (std::make_unique<juce::AudioParameterChoice> (
                pid ("gateStyle"), slotLabel + "Gate Style", juce::StringArray { "Classic", "Clean", "Vocal" }, 1));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateThresh"), slotLabel + "Gate Threshold", juce::NormalisableRange<float> (-80.0f, 0.0f, 0.1f), -40.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateRatio"), slotLabel + "Gate Ratio", skewed (1.0f, 100.0f, 0.01f, 5.0f), 5.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (ratioFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateRange"), slotLabel + "Gate Range", skewed (0.0f, 100.0f, 0.1f, 30.0f), 40.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateKnee"), slotLabel + "Gate Knee", juce::NormalisableRange<float> (0.0f, 30.0f, 0.1f), 0.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateAttack"), slotLabel + "Gate Attack", skewed (0.0f, 1000.0f, 0.01f, 5.0f), 1.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateHold"), slotLabel + "Gate Hold", skewed (0.0f, 250.0f, 0.1f, 30.0f), 25.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateRelease"), slotLabel + "Gate Release", skewed (1.0f, 5000.0f, 0.1f, 250.0f), 300.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
            params.push_back (std::make_unique<juce::AudioParameterBool> (
                pid ("gateLaOn"), slotLabel + "Gate Lookahead On", false));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateLookahead"), slotLabel + "Gate Lookahead", juce::NormalisableRange<float> (0.0f, 10.0f, 0.01f), 2.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateScHpf"), slotLabel + "Gate SC High Pass", skewed (20.0f, 2000.0f, 1.0f, 200.0f), 80.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (offBelow)));
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("gateScLpf"), slotLabel + "Gate SC Low Pass", skewed (1000.0f, 20000.0f, 10.0f, 6000.0f), 20000.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (offAbove)));
            params.push_back (std::make_unique<juce::AudioParameterBool> (
                pid ("gateAudition"), slotLabel + "Gate SC Audition", false));
        }

        // --- Ported from Threadline: ranges, skews and defaults as there. ---
        const auto dbRange = [] (float lo, float hi)
        {
            juce::NormalisableRange<float> r (lo, hi, 0.1f);
            r.setSkewForCentre (0.0f);
            return r;
        };
        const auto addFloat = [&] (const char* suffix, const juce::String& name, juce::NormalisableRange<float> range,
                                   float def, std::function<juce::String (float, int)> format)
        {
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid (suffix), slotLabel + name, range, def,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (std::move (format))));
        };

        // Tones
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("tonesModel"), slotLabel + "Tones Model", juce::StringArray { "Smooth", "Focus" }, 0));
        addFloat ("tonesLow", "Tones Low", dbRange (-12.0f, 12.0f), 0.0f, dBFormat);
        addFloat ("tonesMid", "Tones Mid", dbRange (-12.0f, 12.0f), 0.0f, dBFormat);
        addFloat ("tonesHigh", "Tones High", dbRange (-12.0f, 12.0f), 0.0f, dBFormat);
        addFloat ("tonesPresence", "Tones Presence", dbRange (-12.0f, 12.0f), 0.0f, dBFormat);
        addFloat ("tonesVolume", "Tones Volume", dbRange (-24.0f, 12.0f), 0.0f, dBFormat);

        // Redface (Neve 1073)
        addFloat ("rfGain", "Redface Gain", juce::NormalisableRange<float> (-20.0f, 20.0f, 0.1f), 0.0f, dBFormat);
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("rfLowFreq"), slotLabel + "Redface Low Freq", juce::StringArray { "35 Hz", "60 Hz", "110 Hz", "220 Hz" }, 1));
        addFloat ("rfLowGain", "Redface Low Gain", juce::NormalisableRange<float> (-16.0f, 16.0f, 0.1f), 0.0f, dBFormat);
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("rfMidFreq"), slotLabel + "Redface Mid Freq",
            juce::StringArray { "360 Hz", "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz", "7.2 kHz" }, 2));
        addFloat ("rfMidGain", "Redface Mid Gain", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f, dBFormat);
        addFloat ("rfHighGain", "Redface High Gain", juce::NormalisableRange<float> (-16.0f, 16.0f, 0.1f), 0.0f, dBFormat);
        params.push_back (std::make_unique<juce::AudioParameterBool> (pid ("rfHpfOn"), slotLabel + "Redface HPF On", false));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("rfHpfFreq"), slotLabel + "Redface HPF Freq", juce::StringArray { "50 Hz", "80 Hz", "160 Hz", "300 Hz" }, 0));

        // Weftline (WetEQ): HPF/LPF read OFF at their travel extreme, where they leave the circuit.
        const auto offBelow = [hzFormat] (float v, int n) { return v <= 20.0f ? juce::String ("OFF") : hzFormat (v, n); };
        const auto offAbove = [hzFormat] (float v, int n) { return v >= 20000.0f ? juce::String ("OFF") : hzFormat (v, n); };
        addFloat ("weftGain", "Weftline Drive", juce::NormalisableRange<float> (-20.0f, 20.0f, 0.1f), 0.0f, dBFormat);
        addFloat ("weftHpf", "Weftline HPF", juce::NormalisableRange<float> (20.0f, 2000.0f, 1.0f, 0.289f), 20.0f, offBelow);
        addFloat ("weftLpf", "Weftline LPF", juce::NormalisableRange<float> (2000.0f, 20000.0f, 1.0f, 0.486f), 20000.0f, offAbove);
        addFloat ("weftLowFreq", "Weftline Low Freq", juce::NormalisableRange<float> (30.0f, 600.0f, 1.0f, 0.408f), 134.0f, hzFormat);
        addFloat ("weftLow", "Weftline Low", juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, dBFormat);
        addFloat ("weftLmfFreq", "Weftline Lo Mid Freq", juce::NormalisableRange<float> (100.0f, 4000.0f, 1.0f, 0.348f), 632.0f, hzFormat);
        addFloat ("weftLmf", "Weftline Lo Mid", juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, dBFormat);
        addFloat ("weftHmfFreq", "Weftline Hi Mid Freq", juce::NormalisableRange<float> (400.0f, 10000.0f, 1.0f, 0.387f), 2000.0f, hzFormat);
        addFloat ("weftHmf", "Weftline Hi Mid", juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, dBFormat);
        addFloat ("weftHighFreq", "Weftline High Freq", juce::NormalisableRange<float> (1500.0f, 22000.0f, 1.0f, 0.440f), 5745.0f, hzFormat);
        addFloat ("weftHigh", "Weftline High", juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f, dBFormat);

        // Desk
        addFloat ("deskAmount", "Desk Amount", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 35.0f, pctFormat);
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("deskStyle"), slotLabel + "Desk Style", juce::StringArray { "Subtle", "Classic", "Hot" }, 1));

        // Tape: one option switch, named for the machine in use (A800 NAB/CCIR record EQ,
        // or the Tascam 244's dbx).
        addFloat ("tapeDrive", "Tape Drive", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 30.0f, pctFormat);
        addFloat ("tapeComp", "Tape Compression", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 25.0f, pctFormat);
        addFloat ("tapeTone", "Tape Tone", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 60.0f, pctFormat);
        addFloat ("tapeAge", "Tape Age", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pctFormat);
        addFloat ("tapeMix", "Tape Mix", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f, pctFormat);
        addFloat ("tapeVolume", "Tape Volume", juce::NormalisableRange<float> (0.0f, 200.0f, 0.1f), 100.0f, pctFormat);
        auto tapeType = std::make_unique<juce::AudioParameterChoice> (
            pid ("tapeType"), slotLabel + "Tape Type", juce::StringArray { "Studio", "Cassette" }, 0);
        const auto* typeForText = tapeType.get();
        params.push_back (std::move (tapeType));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("tapeOption"), slotLabel + "Tape EQ / DBX", juce::StringArray { "NAB", "CCIR" }, 0,
            juce::AudioParameterChoiceAttributes{}.withStringFromValueFunction ([typeForText] (int index, int)
            {
                return typeForText->getIndex() == 0 ? juce::String (index == 0 ? "NAB" : "CCIR")
                                                    : juce::String (index == 0 ? "Off" : "DBX");
            })));
    }

    return { params.begin(), params.end() };
}

void VoxalistAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (juce::jmax (1, samplesPerBlock));
    spec.numChannels = static_cast<juce::uint32> (juce::jmax (1, getTotalNumOutputChannels()));
    keyScratch.setSize (2, (int) spec.maximumBlockSize);
    keyScratch.clear();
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
    if (layouts.inputBuses.size() > 1)
    {
        const auto key = layouts.getChannelSet (true, 1);
        if (! key.isDisabled() && key != juce::AudioChannelSet::mono() && key != juce::AudioChannelSet::stereo())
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

    // Copy the sidechain out first: its channels share the buffer with the main bus
    // (a mono main input puts the key on output channel 1).
    juce::AudioBuffer<float>* key = nullptr;
    if (auto* scBus = getBus (true, 1); scBus != nullptr && scBus->isEnabled() && scBus->getNumberOfChannels() > 0)
    {
        const auto scBuffer = getBusBuffer (buffer, true, 1);
        const int n = juce::jmin (buffer.getNumSamples(), keyScratch.getNumSamples());
        for (int ch = 0; ch < 2; ++ch)
            keyScratch.copyFrom (ch, 0, scBuffer, juce::jmin (ch, scBuffer.getNumChannels() - 1), 0, n);
        keyView.setDataToReferTo (keyScratch.getArrayOfWritePointers(), 2, n);
        key = &keyView;
    }

    if (totalIn == 1 && totalOut >= 2 && buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
    }
    for (int ch = totalOut; ch < buffer.getNumChannels(); ++ch)
    {
        buffer.clear (ch, 0, buffer.getNumSamples());
    }

    auto main = getBusBuffer (buffer, false, 0);
    rackEngine.process (main, bypassed, key);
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
    clearCurveEqSolos(); // a solo must never land on a different module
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
    clearCurveEqSolos(); // a solo must never land on a different module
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
    clearCurveEqSolos(); // a solo must never land on a different module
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

void VoxalistAudioProcessor::clearSlot (int slotIndex)
{
    clearCurveEqSolos(); // a solo must never land on a different module
    if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
    {
        return;
    }
    VoxalistPresets::resetSlotToDefaults (apvts, slotIndex, VoxalistRack::ModuleType::empty);
}

void VoxalistAudioProcessor::resetSlotParameters (int slotIndex)
{
    clearCurveEqSolos(); // a solo must never land on a different module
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
            VoxalistPresets::replaceState (apvts, tree);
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
