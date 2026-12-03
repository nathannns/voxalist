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

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "masterMute", 1 }, "Mute", false));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "masterOversampling", 1 }, "Oversampling",
        juce::StringArray { "1x", "2x", "4x" }, 0)); // 1x: EQs matched to analog, Saturation oversamples itself

    // Global dry/wet: the dry path takes the rack's own oversampling + lookahead delay.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "masterMix", 1 }, "Mix",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));

    // EXT keys the Gate and every compressor from the host's sidechain input.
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
        (int) VoxalistRack::ModuleType::saturation
    }}; // the rest start empty

    juce::NormalisableRange<float> scHpfRange (20.0f, 250.0f, 1.0f, 0.55f);
    juce::NormalisableRange<float> veqHpfRange (20.0f, 600.0f, 0.5f, 0.42f);
    juce::NormalisableRange<float> veqLpfRange (1500.0f, 20000.0f, 1.0f, 0.50f);
    juce::NormalisableRange<float> veqQRange (0.3f, 18.0f, 0.01f, 0.42f);      // Pro-Q 2 Q scale (CurveEq::designQ)
    juce::NormalisableRange<float> veqShelfQRange (0.1f, 40.0f, 0.01f, 0.3f);
    juce::NormalisableRange<float> deEssBandRange (2000.0f, 20000.0f, 1.0f);
    deEssBandRange.setSkewForCentre (7500.0f);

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

        // --- EQ ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqHpf"), slotLabel + "EQ Low Cut", veqHpfRange, 75.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("veqHpf24"), slotLabel + "EQ Low Cut 24dB", true));

        for (size_t b = 0; b < CurveEq::bands.size(); ++b)
        {
            const auto& spec = CurveEq::bands[b];
            const auto band = "EQ Band " + juce::String ((int) b + 1);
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
            pid ("veqLpf"), slotLabel + "EQ High Cut", veqLpfRange, 20000.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("veqLpf24"), slotLabel + "EQ High Cut 24dB", false));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("veqOut"), slotLabel + "EQ Output", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- Dynamic EQ: three bands; Range 0 = band off ---
        {
            static constexpr std::array<float, 3> defaultHz { 300.0f, 3000.0f, 6500.0f }, defaultRange { 0.0f, -4.0f, 0.0f };
            juce::NormalisableRange<float> freqRange (20.0f, 20000.0f, 1.0f);
            freqRange.setSkewForCentre (1000.0f);
            juce::NormalisableRange<float> qRange (0.3f, 8.0f, 0.01f);
            qRange.setSkewForCentre (1.4f);
            for (int b = 0; b < 3; ++b)
            {
                const auto band = "deqB" + juce::String (b + 1);
                const auto name = slotLabel + "Dynamic EQ " + juce::String (b + 1) + " ";
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid ((band + "F").toRawUTF8()), name + "Freq", freqRange, defaultHz[(size_t) b],
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid ((band + "Q").toRawUTF8()), name + "Q", qRange, 1.4f,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid ((band + "T").toRawUTF8()), name + "Threshold", juce::NormalisableRange<float> (-60.0f, 0.0f, 0.1f), -30.0f,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid ((band + "R").toRawUTF8()), name + "Range", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.1f), defaultRange[(size_t) b],
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
            }
        }

        // --- Tone ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsWeight"), slotLabel + "Tone Weight", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsBody"), slotLabel + "Tone Body", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsPresence"), slotLabel + "Tone Presence", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsAir"), slotLabel + "Tone Air", juce::NormalisableRange<float> (0.0f, 12.0f, 0.1f), 2.5f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("tsAirFreq"), slotLabel + "Tone Band", juce::StringArray { "10 kHz", "20 kHz", "40 kHz" }, 2));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("tsOut"), slotLabel + "Tone Output", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- De-Esser (FabFilter Pro-DS control set) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dsThresh"), slotLabel + "De-Esser Threshold", juce::NormalisableRange<float> (-60.0f, 0.0f, 0.1f), -36.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dsRange"), slotLabel + "De-Esser Range", juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("dsMode"), slotLabel + "De-Esser Mode", juce::StringArray { "Single Vocal", "Allround" }, 0));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("dsBand"), slotLabel + "De-Esser Band", juce::StringArray { "Wide", "Shelf", "Bell" }, 0));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dsHp"), slotLabel + "De-Esser High-Pass", deEssBandRange, 7500.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dsLp"), slotLabel + "De-Esser Low-Pass", deEssBandRange, 14000.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (hzFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("dsListen"), slotLabel + "De-Esser Listen", false));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("dsLaOn"), slotLabel + "De-Esser Lookahead", false));

        // --- Comp (Logic Pro Platinum Digital) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platThresh"), slotLabel + "Comp Threshold", juce::NormalisableRange<float> (-50.0f, 0.0f, 0.2f), -20.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platRatio"), slotLabel + "Comp Ratio", juce::NormalisableRange<float> (1.0f, 30.0f, 0.1f, 0.42f), 3.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (ratioFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platKnee"), slotLabel + "Comp Knee", juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.50f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platAtk"), slotLabel + "Comp Attack", juce::NormalisableRange<float> (0.0f, 200.0f, 0.1f, 0.40f), 8.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platRel"), slotLabel + "Comp Release", juce::NormalisableRange<float> (5.0f, 2500.0f, 1.0f, 0.40f), 120.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (msFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("platAuto"), slotLabel + "Comp Auto Release", true));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("platMakeup"), slotLabel + "Comp Make Up", juce::NormalisableRange<float> (-20.0f, 20.0f, 0.1f), 2.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- VCA 160 (Logic Pro Classic VCA = dbx 160A: Threshold, Compression, Output, OverEasy) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("c160Thresh"), slotLabel + "VCA 160 Threshold", juce::NormalisableRange<float> (-48.0f, 0.0f, 0.2f), -20.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("c160Ratio"), slotLabel + "VCA 160 Compression", juce::NormalisableRange<float> (1.0f, 20.0f, 0.1f, 0.42f), 4.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (ratioFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("c160Out"), slotLabel + "VCA 160 Output Gain", juce::NormalisableRange<float> (-20.0f, 20.0f, 0.1f), 2.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("c160OverEasy"), slotLabel + "VCA 160 OverEasy", true));

        // --- Bus Comp (Logic Pro Vintage VCA = SSL 4000 G Bus) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("busThresh"), slotLabel + "Bus Comp Threshold", juce::NormalisableRange<float> (-48.0f, 4.0f, 0.2f), -18.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("busAtk"), slotLabel + "Bus Comp Attack",
            juce::StringArray { "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms" }, 3));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("busRel"), slotLabel + "Bus Comp Release",
            juce::StringArray { "0.1 s", "0.3 s", "0.6 s", "1.2 s", "Auto" }, 4));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("busRatio"), slotLabel + "Bus Comp Ratio",
            juce::StringArray { "2:1", "4:1", "10:1" }, 1));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("busMakeup"), slotLabel + "Bus Comp Make-Up", juce::NormalisableRange<float> (0.0f, 20.0f, 0.1f), 2.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- FET 76 (UREI 1176LN Rev E) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("fetIn"), slotLabel + "FET 76 Input", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("fetOut"), slotLabel + "FET 76 Output", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("fetAtk"), slotLabel + "FET 76 Attack", juce::NormalisableRange<float> (1.0f, 7.0f, 0.05f), 4.5f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("fetRel"), slotLabel + "FET 76 Release", juce::NormalisableRange<float> (1.0f, 7.0f, 0.05f), 5.5f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("fetRatio"), slotLabel + "FET 76 Ratio", juce::StringArray { "4:1", "8:1", "12:1", "20:1", "ALL" }, 0));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("fetRev"), slotLabel + "FET 76 Revision", juce::StringArray { "Blue", "Black" }, 1));

        // --- Opto 2A (Teletronix LA-2A) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("optoGain"), slotLabel + "Opto 2A Gain", juce::NormalisableRange<float> (0.0f, 100.0f, 0.2f), 35.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("optoPeak"), slotLabel + "Opto 2A Peak Reduction", juce::NormalisableRange<float> (0.0f, 100.0f, 0.2f), 34.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
        params.push_back (std::make_unique<juce::AudioParameterBool> (
            pid ("optoLimit"), slotLabel + "Opto Limit Mode", false));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("optoEmph"), slotLabel + "Opto Hi Freq", juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 50.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));

        // --- Opto 3A (UREI LA-3A): 0..10 dials like the hardware; Limit + Hi Freq shared with the 2A ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("o3Gain"), slotLabel + "Opto 3A Gain", juce::NormalisableRange<float> (0.0f, 10.0f, 0.02f), 4.1f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("o3Peak"), slotLabel + "Opto 3A Peak Reduction", juce::NormalisableRange<float> (0.0f, 10.0f, 0.02f), 4.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (qFormat)));

        // --- Dynamix (Waves MV2 behaviour: Low Level upward + High Level downward with makeup) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dynLow"), slotLabel + "Dynamix Low Level", juce::NormalisableRange<float> (0.0f, 48.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dynHigh"), slotLabel + "Dynamix High Level", juce::NormalisableRange<float> (-48.0f, 0.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("dynOut"), slotLabel + "Dynamix Output", juce::NormalisableRange<float> (-48.0f, 0.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- Ren Vox (Waves Renaissance Vox: Gate, Compression, Gain) ---
        const auto rvGateFormat = [dBFormat] (float v, int n) { return v <= -79.5f ? juce::String ("Off") : dBFormat (v, n); };
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("rvGate"), slotLabel + "Rebirth Gate", juce::NormalisableRange<float> (-80.0f, 0.0f, 0.5f), -80.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (rvGateFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("rvComp"), slotLabel + "Rebirth Comp", juce::NormalisableRange<float> (-36.0f, 0.0f, 0.1f), -12.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("rvGain"), slotLabel + "Rebirth Gain", juce::NormalisableRange<float> (-36.0f, 0.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- Rider (automatic fader ride, Waves Vocal Rider controls) ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("vrTarget"), slotLabel + "Rider Target", juce::NormalisableRange<float> (-42.0f, 0.0f, 0.1f), -21.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("vrSens"), slotLabel + "Rider Vocal Sensitivity", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("vrMin"), slotLabel + "Rider Range Min", juce::NormalisableRange<float> (-12.0f, 11.0f, 0.1f), -6.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("vrMax"), slotLabel + "Rider Range Max", juce::NormalisableRange<float> (-11.0f, 12.0f, 0.1f), 6.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("vrIdle"), slotLabel + "Rider Idle", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("vrAttack"), slotLabel + "Rider Attack", juce::StringArray { "Slow", "Fast" }, 0));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("vrOut"), slotLabel + "Rider Output", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (   // the EXT sidechain key = the music; bottom = Off
            pid ("vrMusic"), slotLabel + "Rider Music Sensitivity", juce::NormalisableRange<float> (-13.0f, 12.0f, 0.1f), -13.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([dBFormat] (float v, int n) { return v <= -12.5f ? juce::String ("Off") : dBFormat (v, n); })));

        // --- Compressor rack extras (every compressor): parallel Mix + detector-only SC HPF ---
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("compMix"), slotLabel + "Comp Mix", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("compScHpf"), slotLabel + "Comp SC HPF", scHpfRange, 20.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (scHpfFormat)));

        // --- Saturation ---
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            pid ("satType"), slotLabel + "Saturation Mode", juce::StringArray { "Tube", "Iron", "Tape" }, 0));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satDrive"), slotLabel + "Saturation Drive", juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 50.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satTone"), slotLabel + "Saturation Tone", juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satSibSafe"), slotLabel + "Saturation Sib Safe", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 65.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satMix"), slotLabel + "Saturation Mix", juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 55.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (pctFormat)));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            pid ("satOut"), slotLabel + "Saturation Output", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));

        // --- Gate (Pro-G control surface; ranges as Pro-G except Threshold reaches -80) ---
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

        // --- EQ 1A (EQP-1A panel: 0..10 dials, stepped frequency switches; VINTAGE = PuigTec, MODERN = IK) ---
        {
            params.push_back (std::make_unique<juce::AudioParameterChoice> (
                pid ("eqpVoice"), slotLabel + "EQ 1A Voicing", juce::StringArray { "Vintage", "Modern" }, 0));
            const auto dialFormat = [] (float v, int) { return juce::String (v, 1); };
            const auto dial = [&] (const char* suffix, const char* name, float def)
            {
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid (suffix), slotLabel + "EQ 1A " + name, juce::NormalisableRange<float> (0.0f, 10.0f, 0.1f), def,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (dialFormat)));
            };
            params.push_back (std::make_unique<juce::AudioParameterChoice> (
                pid ("eqpLf"), slotLabel + "EQ 1A Low Frequency", juce::StringArray { "20 Hz", "30 Hz", "60 Hz", "100 Hz" }, 1));
            dial ("eqpLb", "Low Boost", 0.0f);
            dial ("eqpLa", "Low Atten", 0.0f);
            params.push_back (std::make_unique<juce::AudioParameterChoice> (
                pid ("eqpHf"), slotLabel + "EQ 1A High Frequency",
                juce::StringArray { "3 kHz", "4 kHz", "5 kHz", "8 kHz", "10 kHz", "12 kHz", "16 kHz" }, 5));
            dial ("eqpHb", "High Boost", 0.0f);
            dial ("eqpBw", "Bandwidth", 10.0f);
            params.push_back (std::make_unique<juce::AudioParameterChoice> (
                pid ("eqpAs"), slotLabel + "EQ 1A Atten Select", juce::StringArray { "5 kHz", "10 kHz", "20 kHz" }, 1));
            dial ("eqpHa", "High Atten", 0.0f);
            params.push_back (std::make_unique<juce::AudioParameterFloat> (
                pid ("eqpOut"), slotLabel + "EQ 1A Output", juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f), 0.0f,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
        }

        // --- EQ 73 (Neve 1073: VNTG = IK EQ-73's panel, Line / Mic + Input drive; BTQ = Scheps 73's, the PreAmp switch
        //     adds colour, not level). The EQ controls are shared, so flipping the voicing keeps the settings. ---
        {
            const auto n73Name = [&slotLabel] (const char* name) { return slotLabel + "EQ 73 " + name; };
            params.push_back (std::make_unique<juce::AudioParameterChoice> (pid ("n73Voice"), n73Name ("Voicing"), juce::StringArray { "VNTG", "BTQ" }, 0));
            params.push_back (std::make_unique<juce::AudioParameterBool> (pid ("n73Mic"), n73Name ("Mic"), false));
            juce::StringArray preSteps;
            for (const auto* s : { "+10 L", "+5 L", "0 L", "-5 L", "-10 L", "-15 L", "-20 L" }) preSteps.add (s);
            for (int m = 20; m <= 80; m += 5) preSteps.add ("-" + juce::String (m) + " M");
            params.push_back (std::make_unique<juce::AudioParameterChoice> (pid ("n73Pre"), n73Name ("PreAmp"), preSteps, 2));
            params.push_back (std::make_unique<juce::AudioParameterBool> (pid ("n73PreOn"), n73Name ("PreAmp On"), true));
            params.push_back (std::make_unique<juce::AudioParameterBool> (pid ("n73Drive"), n73Name ("Drive"), false));
            params.push_back (std::make_unique<juce::AudioParameterChoice> (
                pid ("n73Hpf"), n73Name ("High Pass"), juce::StringArray { "Off", "50 Hz", "80 Hz", "160 Hz", "300 Hz" }, 0));
            params.push_back (std::make_unique<juce::AudioParameterChoice> (
                pid ("n73Lf"), n73Name ("Low Frequency"), juce::StringArray { "Off", "35 Hz", "60 Hz", "110 Hz", "220 Hz" }, 3));
            const auto bandGain = [&] (const char* suffix, const char* name)
            {
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid (suffix), n73Name (name), juce::NormalisableRange<float> (-16.0f, 16.0f, 0.1f), 0.0f, // VNTG +-16, BTQ +-15
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
            };
            bandGain ("n73Lg", "Low Gain");
            params.push_back (std::make_unique<juce::AudioParameterChoice> (
                pid ("n73Mf"), n73Name ("Mid Frequency"),
                juce::StringArray { "360 Hz", "700 Hz", "1.6 kHz", "3.2 kHz", "4.8 kHz", "7.2 kHz", "10 kHz" }, 2));
            bandGain ("n73Mg", "Mid Gain");
            params.push_back (std::make_unique<juce::AudioParameterBool> (pid ("n73Hon"), n73Name ("High On"), true));
            bandGain ("n73Hg", "High Gain");
            params.push_back (std::make_unique<juce::AudioParameterBool> (pid ("n73Eq"), n73Name ("EQ In"), true));
            params.push_back (std::make_unique<juce::AudioParameterBool> (pid ("n73Phase"), n73Name ("Phase"), false));
            // Input reaches +20 dB (IK's IN, the VNTG preamp's drive); Output stays -24..+12.
            for (const auto* io : { "n73In", "n73Out" })
                params.push_back (std::make_unique<juce::AudioParameterFloat> (
                    pid (io), n73Name (juce::String (io) == "n73In" ? "Input" : "Output"),
                    juce::NormalisableRange<float> (-24.0f, juce::String (io) == "n73In" ? 20.0f : 12.0f, 0.1f), 0.0f,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction (dBFormat)));
            params.push_back (std::make_unique<juce::AudioParameterBool> (pid ("n73Link"), n73Name ("Link I/O"), false));
        }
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

void VoxalistAudioProcessor::applySlotOrder (const SlotOrder& order)
{
    clearCurveEqSolos(); // a solo must never land on a different module
    const auto& suffixes = VoxalistRack::allSlotSuffixes();
    std::array<std::array<float, VoxalistRack::numSlotSuffixes>, VoxalistRack::numSlots> snapshot {};

    for (int s = 0; s < VoxalistRack::numSlots; ++s)
        for (size_t p = 0; p < suffixes.size(); ++p)
            if (auto* param = apvts.getParameter (VoxalistRack::slotParamId (s, suffixes[p])))
                snapshot[(size_t) s][p] = param->getValue();

    for (int dst = 0; dst < VoxalistRack::numSlots; ++dst)
    {
        const auto src = juce::jlimit (0, VoxalistRack::numSlots - 1, order[(size_t) dst]);
        if (src == dst)
            continue;
        for (size_t p = 0; p < suffixes.size(); ++p)
            if (auto* param = apvts.getParameter (VoxalistRack::slotParamId (dst, suffixes[p])))
                param->setValueNotifyingHost (snapshot[(size_t) src][p]);
    }
}

int VoxalistAudioProcessor::compactOrder (SlotOrder& order) const
{
    int filled = 0;
    for (int s = 0; s < VoxalistRack::numSlots; ++s)
        if (getSlotType (s) != VoxalistRack::ModuleType::empty)
            order[(size_t) filled++] = s;
    int next = filled;
    for (int s = 0; s < VoxalistRack::numSlots; ++s)
        if (getSlotType (s) == VoxalistRack::ModuleType::empty)
            order[(size_t) next++] = s;
    return filled;
}

void VoxalistAudioProcessor::moveSlotInRack (int fromSlot, int toSlot)
{
    if (fromSlot == toSlot
        || fromSlot < 0 || fromSlot >= VoxalistRack::numSlots
        || toSlot < 0 || toSlot >= VoxalistRack::numSlots)
    {
        return;
    }
    SlotOrder order;
    std::iota (order.begin(), order.end(), 0);
    if (fromSlot < toSlot)
        std::rotate (order.begin() + fromSlot, order.begin() + fromSlot + 1, order.begin() + toSlot + 1);
    else
        std::rotate (order.begin() + toSlot, order.begin() + fromSlot, order.begin() + fromSlot + 1);
    applySlotOrder (order);
}

bool VoxalistAudioProcessor::insertSlot (int position, VoxalistRack::ModuleType type)
{
    SlotOrder order;
    const int filled = compactOrder (order);
    if (filled == VoxalistRack::numSlots || type == VoxalistRack::ModuleType::empty)
        return false;
    position = juce::jlimit (0, filled, position);
    // The first free slot moves in at `position`; the modules from there on shift right.
    std::rotate (order.begin() + position, order.begin() + filled, order.begin() + filled + 1);
    applySlotOrder (order);
    VoxalistPresets::resetSlotToDefaults (apvts, position, type);
    return true;
}

void VoxalistAudioProcessor::removeSlot (int slotIndex)
{
    clearSlot (slotIndex);
    SlotOrder order;
    compactOrder (order);
    applySlotOrder (order); // close the gap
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
