#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include "VoxalistSignalLevel.h"
#include "VisualEQModule.h"
#include "ToneShaperModule.h"
#include "DeEsserModule.h"
#include "PlatinumCompModule.h"
#include "FetCompressorModule.h"
#include "OptoCompressorModule.h"
#include "VcaCompressorModule.h"
#include "DynamixModule.h"
#include "VocalRiderModule.h"
#include "RenaissanceVoxModule.h"
#include "SaturationModule.h"
#include "DynamicEQModule.h"
#include "NoiseGateModule.h"
#include "PultecModule.h"
#include "Neve73Module.h"

namespace VoxalistRack
{
    static constexpr int numSlots = 15;

    enum class ModuleType : int
    {
        empty      = 0,
        visualEq   = 1,
        dynamicEq  = 2, // three bands that move only when their band gets loud
        toneShaper = 3,
        platComp   = 4, // Logic Pro Platinum Digital
        classic160 = 5, // Logic Pro Classic VCA (dbx 160A)
        busVca     = 6, // Logic Pro Vintage VCA (SSL 4000 G Bus)
        blackFet   = 7, // Logic Pro Studio FET (UREI 1176LN Blackface Rev E)
        opto2A     = 8, // Logic Pro Vintage Opto (Teletronix LA-2A Tube)
        deEsser    = 9,
        saturation = 10,
        noiseGate  = 11, // vocal gate / expander, Pro-G control surface and styles
        opto3A     = 12, // UREI LA-3A (CLA-3A voicing); appended so saved slot types keep their meaning
        dynamix    = 13, // Waves MV2 behaviour: Low Level (upward) + High Level (downward with makeup)
        vocalRider = 14, // rides the vocal's level towards a Target (Vocal Rider style), before the compressors
        renVox     = 15, // Waves Renaissance Vox vocal compressor / gate / ceiling
        pultec     = 16, // Pulse Techniques EQP-1A passive program EQ: VINTAGE (PuigTec fit) | MODERN (IK fit)
        neve73     = 17, // Neve 1073 class-A preamp + EQ: VNTG (IK EQ-73 fit) | BTQ (Waves Scheps 73 fit)
        count      = 18
    };

    inline juce::StringArray moduleTypeChoices()
    {
        return { "None", "EQ", "Dynamic EQ", "Tone", "Comp", "VCA 160", "Bus Comp",
                 "FET 76", "Opto 2A", "De-Esser", "Saturation", "Gate", "Opto 3A", "Dynamix", "Rider", "Rebirth", "EQ 1A", "EQ 73" };
    }

    inline juce::String displayNameFor (ModuleType type)
    {
        const auto index = (int) type;
        return index > 0 && index < (int) ModuleType::count ? moduleTypeChoices()[index] : juce::String();
    }

    inline bool isCompressor (ModuleType t) noexcept
    {
        return (t >= ModuleType::platComp && t <= ModuleType::opto2A)
            || t == ModuleType::opto3A
            || t == ModuleType::dynamix
            || t == ModuleType::renVox;
    }

    inline juce::String slotParamId (int slotIndex, const char* suffix)
    {
        return "s" + juce::String (slotIndex + 1) + "_" + suffix;
    }

    static constexpr size_t numSlotSuffixes = 140;

    inline const std::array<const char*, numSlotSuffixes>& allSlotSuffixes()
    {
        static const std::array<const char*, numSlotSuffixes> suffixes {{
            "type", "on",
            "veqHpf", "veqHpf24",
            "veqB1F", "veqB1G", "veqB1Q", "veqB1Shelf",
            "veqB2F", "veqB2G", "veqB2Q",
            "veqB3F", "veqB3G", "veqB3Q",
            "veqB4F", "veqB4G", "veqB4Q",
            "veqB5F", "veqB5G", "veqB5Q", "veqB5Shelf",
            "veqLpf", "veqLpf24", "veqOut",
            "deqB1F", "deqB1Q", "deqB1T", "deqB1R", "deqB2F", "deqB2Q", "deqB2T", "deqB2R",
            "deqB3F", "deqB3Q", "deqB3T", "deqB3R",
            "tsWeight", "tsBody", "tsPresence", "tsAir", "tsAirFreq", "tsOut",
            "dsThresh", "dsRange", "dsMode", "dsBand", "dsHp", "dsLp", "dsListen", "dsLaOn",
            "platThresh", "platRatio", "platKnee", "platAtk", "platRel", "platAuto", "platMakeup",
            "c160Thresh", "c160Ratio", "c160Out", "c160OverEasy",
            "busThresh", "busAtk", "busRel", "busRatio", "busMakeup",
            "fetIn", "fetOut", "fetAtk", "fetRel", "fetRatio", "fetRev",
            "optoGain", "optoPeak", "optoLimit", "optoEmph", "o3Gain", "o3Peak",
            "dynLow", "dynHigh", "dynOut",
            "vrTarget", "vrSens", "vrMin", "vrMax", "vrIdle", "vrAttack", "vrOut", "vrMusic",
            "rvGate", "rvComp", "rvGain",
            "compMix", "compScHpf",
            "satType", "satDrive", "satTone", "satSibSafe", "satMix", "satOut",
            "gateStyle", "gateThresh", "gateRatio", "gateRange", "gateKnee", "gateAttack", "gateHold", "gateRelease",
            "gateLaOn", "gateLookahead", "gateScHpf", "gateScLpf", "gateAudition",
            "eqpVoice", "eqpLf", "eqpLb", "eqpLa", "eqpHf", "eqpHb", "eqpBw", "eqpAs", "eqpHa", "eqpOut",
            "n73Voice", "n73Mic", "n73Pre", "n73PreOn", "n73Drive", "n73Hpf", "n73Lf", "n73Lg", "n73Mf", "n73Mg", "n73Hon", "n73Hg",
            "n73Eq", "n73Phase", "n73In", "n73Out", "n73Link"
        }};
        return suffixes;
    }
}

struct SlotParamPointers
{
    std::atomic<float>* type = nullptr;
    std::atomic<float>* on = nullptr;

    std::atomic<float>* veqHpf = nullptr;
    std::atomic<float>* veqHpf24 = nullptr;
    std::array<std::atomic<float>*, CurveEq::numBands> veqF {}, veqG {}, veqQ {};
    std::atomic<float>* veqB1Shelf = nullptr;
    std::atomic<float>* veqB5Shelf = nullptr;
    std::atomic<float>* veqLpf = nullptr;
    std::atomic<float>* veqLpf24 = nullptr;
    std::atomic<float>* veqOut = nullptr;

    std::array<std::atomic<float>*, DynamicEQModule::numBands> deqF {}, deqQ {}, deqT {}, deqR {};

    std::atomic<float>* tsWeight = nullptr;
    std::atomic<float>* tsBody = nullptr;
    std::atomic<float>* tsPresence = nullptr;
    std::atomic<float>* tsAir = nullptr;
    std::atomic<float>* tsAirFreq = nullptr;
    std::atomic<float>* tsOut = nullptr;

    std::atomic<float>* dsThresh = nullptr;
    std::atomic<float>* dsRange = nullptr;
    std::atomic<float>* dsMode = nullptr;
    std::atomic<float>* dsBand = nullptr;
    std::atomic<float>* dsHp = nullptr;
    std::atomic<float>* dsLp = nullptr;
    std::atomic<float>* dsListen = nullptr;
    std::atomic<float>* dsLaOn = nullptr;

    std::atomic<float>* platThresh = nullptr;
    std::atomic<float>* platRatio = nullptr;
    std::atomic<float>* platKnee = nullptr;
    std::atomic<float>* platAtk = nullptr;
    std::atomic<float>* platRel = nullptr;
    std::atomic<float>* platAuto = nullptr;
    std::atomic<float>* platMakeup = nullptr;

    std::atomic<float>* c160Thresh = nullptr;
    std::atomic<float>* c160Ratio = nullptr;
    std::atomic<float>* c160Out = nullptr;
    std::atomic<float>* c160OverEasy = nullptr;

    std::atomic<float>* busThresh = nullptr;
    std::atomic<float>* busAtk = nullptr;
    std::atomic<float>* busRel = nullptr;
    std::atomic<float>* busRatio = nullptr;
    std::atomic<float>* busMakeup = nullptr;

    std::atomic<float>* fetIn = nullptr;
    std::atomic<float>* fetOut = nullptr;
    std::atomic<float>* fetAtk = nullptr;
    std::atomic<float>* fetRel = nullptr;
    std::atomic<float>* fetRatio = nullptr;
    std::atomic<float>* fetRev = nullptr;

    std::atomic<float>* optoGain = nullptr;
    std::atomic<float>* optoPeak = nullptr;
    std::atomic<float>* optoLimit = nullptr;
    std::atomic<float>* optoEmph = nullptr;
    std::atomic<float>* o3Gain = nullptr;
    std::atomic<float>* o3Peak = nullptr;

    std::atomic<float>* dynLow = nullptr;
    std::atomic<float>* dynHigh = nullptr;
    std::atomic<float>* dynOut = nullptr;
    std::atomic<float>* vrTarget = nullptr;
    std::atomic<float>* vrSens = nullptr;
    std::atomic<float>* vrMin = nullptr;
    std::atomic<float>* vrMax = nullptr;
    std::atomic<float>* vrIdle = nullptr;
    std::atomic<float>* vrAttack = nullptr;
    std::atomic<float>* vrOut = nullptr;
    std::atomic<float>* vrMusic = nullptr;
    std::atomic<float>* rvGate = nullptr;
    std::atomic<float>* rvComp = nullptr;
    std::atomic<float>* rvGain = nullptr;

    std::atomic<float>* compMix = nullptr;
    std::atomic<float>* compScHpf = nullptr;

    std::atomic<float>* satType = nullptr;
    std::atomic<float>* satDrive = nullptr;
    std::atomic<float>* satTone = nullptr;
    std::atomic<float>* satSibSafe = nullptr;
    std::atomic<float>* satMix = nullptr;
    std::atomic<float>* satOut = nullptr;

    std::atomic<float>* gateStyle = nullptr;
    std::atomic<float>* gateThresh = nullptr;
    std::atomic<float>* gateRatio = nullptr;
    std::atomic<float>* gateRange = nullptr;
    std::atomic<float>* gateKnee = nullptr;
    std::atomic<float>* gateAttack = nullptr;
    std::atomic<float>* gateHold = nullptr;
    std::atomic<float>* gateRelease = nullptr;
    std::atomic<float>* gateLaOn = nullptr;
    std::atomic<float>* gateLookahead = nullptr;
    std::atomic<float>* gateScHpf = nullptr;
    std::atomic<float>* gateScLpf = nullptr;
    std::atomic<float>* gateAudition = nullptr;

    std::atomic<float>* eqpVoice = nullptr;
    std::atomic<float>* eqpLf = nullptr;
    std::atomic<float>* eqpLb = nullptr;
    std::atomic<float>* eqpLa = nullptr;
    std::atomic<float>* eqpHf = nullptr;
    std::atomic<float>* eqpHb = nullptr;
    std::atomic<float>* eqpBw = nullptr;
    std::atomic<float>* eqpAs = nullptr;
    std::atomic<float>* eqpHa = nullptr;
    std::atomic<float>* eqpOut = nullptr;

    std::atomic<float>* n73Voice = nullptr;
    std::atomic<float>* n73Mic = nullptr;
    std::atomic<float>* n73Pre = nullptr;
    std::atomic<float>* n73PreOn = nullptr;
    std::atomic<float>* n73Drive = nullptr;
    std::atomic<float>* n73Hpf = nullptr;
    std::atomic<float>* n73Lf = nullptr;
    std::atomic<float>* n73Lg = nullptr;
    std::atomic<float>* n73Mf = nullptr;
    std::atomic<float>* n73Mg = nullptr;
    std::atomic<float>* n73Hon = nullptr;
    std::atomic<float>* n73Hg = nullptr;
    std::atomic<float>* n73Eq = nullptr;
    std::atomic<float>* n73Phase = nullptr;
    std::atomic<float>* n73In = nullptr;
    std::atomic<float>* n73Out = nullptr;

    void bind (juce::AudioProcessorValueTreeState& apvts, int slotIdx)
    {
        const auto get = [&] (const char* suffix)
        {
            return apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIdx, suffix));
        };

        type = get ("type");
        on = get ("on");

        veqHpf = get ("veqHpf"); veqHpf24 = get ("veqHpf24");
        for (size_t b = 0; b < CurveEq::bands.size(); ++b)
        {
            veqF[b] = get (CurveEq::freqIds[b + 1]);
            veqG[b] = get (CurveEq::gainIds[b + 1]);
            veqQ[b] = get (CurveEq::qIds[b + 1]);
        }
        veqB1Shelf = get ("veqB1Shelf"); veqB5Shelf = get ("veqB5Shelf");
        veqLpf = get ("veqLpf"); veqLpf24 = get ("veqLpf24"); veqOut = get ("veqOut");

        for (size_t b = 0; b < (size_t) DynamicEQModule::numBands; ++b)
        {
            const auto band = "deqB" + juce::String ((int) b + 1);
            deqF[b] = get ((band + "F").toRawUTF8()); deqQ[b] = get ((band + "Q").toRawUTF8());
            deqT[b] = get ((band + "T").toRawUTF8()); deqR[b] = get ((band + "R").toRawUTF8());
        }

        tsWeight = get ("tsWeight");
        tsBody = get ("tsBody");
        tsPresence = get ("tsPresence");
        tsAir = get ("tsAir");
        tsAirFreq = get ("tsAirFreq");
        tsOut = get ("tsOut");

        dsThresh = get ("dsThresh");
        dsRange = get ("dsRange");
        dsMode = get ("dsMode");
        dsBand = get ("dsBand");
        dsHp = get ("dsHp");
        dsLp = get ("dsLp");
        dsListen = get ("dsListen");
        dsLaOn = get ("dsLaOn");

        platThresh = get ("platThresh"); platRatio = get ("platRatio"); platKnee = get ("platKnee");
        platAtk = get ("platAtk"); platRel = get ("platRel"); platAuto = get ("platAuto"); platMakeup = get ("platMakeup");

        c160Thresh = get ("c160Thresh"); c160Ratio = get ("c160Ratio");
        c160Out = get ("c160Out"); c160OverEasy = get ("c160OverEasy");

        busThresh = get ("busThresh"); busAtk = get ("busAtk"); busRel = get ("busRel");
        busRatio = get ("busRatio"); busMakeup = get ("busMakeup");

        fetIn = get ("fetIn"); fetOut = get ("fetOut");
        fetAtk = get ("fetAtk"); fetRel = get ("fetRel"); fetRatio = get ("fetRatio"); fetRev = get ("fetRev");

        optoGain = get ("optoGain"); optoPeak = get ("optoPeak");
        optoLimit = get ("optoLimit"); optoEmph = get ("optoEmph");
        o3Gain = get ("o3Gain"); o3Peak = get ("o3Peak");
        dynLow = get ("dynLow"); dynHigh = get ("dynHigh"); dynOut = get ("dynOut");
        vrTarget = get ("vrTarget"); vrSens = get ("vrSens"); vrMin = get ("vrMin"); vrMax = get ("vrMax");
        vrIdle = get ("vrIdle"); vrAttack = get ("vrAttack"); vrOut = get ("vrOut"); vrMusic = get ("vrMusic");
        rvGate = get ("rvGate"); rvComp = get ("rvComp"); rvGain = get ("rvGain");
        compMix = get ("compMix"); compScHpf = get ("compScHpf");

        satType = get ("satType");
        satDrive = get ("satDrive");
        satTone = get ("satTone");
        satSibSafe = get ("satSibSafe");
        satMix = get ("satMix");
        satOut = get ("satOut");

        gateStyle = get ("gateStyle"); gateThresh = get ("gateThresh"); gateRatio = get ("gateRatio");
        gateRange = get ("gateRange"); gateKnee = get ("gateKnee"); gateAttack = get ("gateAttack");
        gateHold = get ("gateHold"); gateRelease = get ("gateRelease"); gateLaOn = get ("gateLaOn");
        gateLookahead = get ("gateLookahead"); gateScHpf = get ("gateScHpf"); gateScLpf = get ("gateScLpf");
        gateAudition = get ("gateAudition");

        eqpVoice = get ("eqpVoice"); eqpLf = get ("eqpLf"); eqpLb = get ("eqpLb"); eqpLa = get ("eqpLa");
        eqpHf = get ("eqpHf"); eqpHb = get ("eqpHb"); eqpBw = get ("eqpBw");
        eqpAs = get ("eqpAs"); eqpHa = get ("eqpHa"); eqpOut = get ("eqpOut");

        n73Voice = get ("n73Voice"); n73Mic = get ("n73Mic");
        n73Pre = get ("n73Pre"); n73PreOn = get ("n73PreOn"); n73Drive = get ("n73Drive"); n73Hpf = get ("n73Hpf");
        n73Lf = get ("n73Lf"); n73Lg = get ("n73Lg"); n73Mf = get ("n73Mf"); n73Mg = get ("n73Mg");
        n73Hon = get ("n73Hon"); n73Hg = get ("n73Hg"); n73Eq = get ("n73Eq"); n73Phase = get ("n73Phase");
        n73In = get ("n73In"); n73Out = get ("n73Out");
    }
};

class RackSlotUnit
{
public:
    void bind (juce::AudioProcessorValueTreeState& apvts, int slotIndex)
    {
        params.bind (apvts, slotIndex);
    }

    void prepare (const juce::dsp::ProcessSpec& spec, int osFactor = 1)
    {
        oversampleFactor = juce::jmax (1, osFactor);
        hostRate = spec.sampleRate / (double) oversampleFactor;
        lookaheadHostSamples = (int) std::round (NoiseGateModule::lookaheadLatencySeconds * hostRate);
        // Sized for the 4x worst case once, so oversampling switches (on the audio thread) never allocate.
        lookaheadRing.setSize (2, NoiseGateModule::maxDelayRing, false, false, true);
        lookaheadRing.clear();
        lookaheadMask = NoiseGateModule::maxDelayRing - 1;
        lookaheadWrite = 0;
        lookaheadDelay = 0;
        lookaheadSidechain.setSize (2, (int) spec.maximumBlockSize / oversampleFactor * 4, false, false, true);
        visualEq.prepare (spec);
        dynamicEq.prepare (spec);
        toneShaper.prepare (spec);
        deEsser.prepare (spec);
        platComp.prepare (spec);
        classic160.prepare (spec);
        busVca.prepare (spec);
        blackFet.prepare (spec, hostRate);
        opto2A.prepare (spec);
        opto3A.prepare (spec);
        dynamix.prepare (spec);
        dynamix.setLookahead (lookaheadDelay); // the engine sets the slot's lookahead right after
        vocalRider.prepare (spec);
        renVox.prepare (spec);
        renVox.setLookahead (lookaheadDelay);
        // Saturation runs inside its own linear-phase 2x when the rack runs at 1x. Built once at the
        // host block size (prepare also runs on the audio thread for oversampling switches).
        const auto hostBlock = spec.maximumBlockSize / (juce::uint32) oversampleFactor;
        if (saturationOs == nullptr || hostBlock > saturationOsBlock)
        {
            saturationOs = std::make_unique<juce::dsp::Oversampling<float>> (
                2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, false, false);
            saturationOs->initProcessing ((size_t) hostBlock);
            saturationOsBlock = hostBlock;
        }
        saturationInside = oversampleFactor == 1;
        saturation.prepare (saturationInside ? juce::dsp::ProcessSpec { spec.sampleRate * 2.0, spec.maximumBlockSize * 2, spec.numChannels } : spec);
        saturationOs->reset();
        // EQ 1A and EQ 73 run at >= 176.4 kHz (the bilinear map's top-octave cramp stays < 0.5 dB to
        // 20 kHz there): 4x inside a 44.1/48 kHz slot, 2x inside 88.2/96 kHz. Both built once at the
        // largest block they can see (prepare also runs on the audio thread for oversampling switches).
        if (pultecOs2 == nullptr || hostBlock > pultecOsBlock)
        {
            pultecOs4 = std::make_unique<juce::dsp::Oversampling<float>> (
                2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, false, true);
            pultecOs2 = std::make_unique<juce::dsp::Oversampling<float>> (
                2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, false, true);
            pultecOs4->initProcessing ((size_t) hostBlock);
            pultecOs2->initProcessing ((size_t) hostBlock * 2);
            pultecOsBlock = hostBlock;
        }
        // Only an oversampler sized for this slot's block: the 4x one sees host blocks (rack at 1x), the 2x one up
        // to 2x host blocks (rack at 1x or 2x). A 2x / 4x rack at a very low host rate runs EQ 1A below 176.4 kHz.
        pultecOs = (oversampleFactor == 1 && spec.sampleRate < 88000.0) ? pultecOs4.get()
                 : (oversampleFactor <= 2 && spec.sampleRate < 176000.0) ? pultecOs2.get() : nullptr;
        pultec.prepare (spec.sampleRate * (pultecOs != nullptr ? (double) pultecOs->getOversamplingFactor() : 1.0));
        neve73.prepare (spec.sampleRate * (pultecOs != nullptr ? (double) pultecOs->getOversamplingFactor() : 1.0));
        if (pultecOs != nullptr) pultecOs->reset();
        // The slot delays dry by whole host samples: pad the oversampler's latency (slot samples) up to that.
        pultecLatencyHost = pultecOs != nullptr ? (juce::roundToInt (pultecOs->getLatencyInSamples()) + oversampleFactor - 1) / oversampleFactor : 0;
        pultecPad = pultecOs != nullptr ? pultecLatencyHost * oversampleFactor - juce::roundToInt (pultecOs->getLatencyInSamples()) : 0;
        pultecPadRing = {};
        noiseGate.prepare (spec);
        slotSpectrumFifo.clear();
        fifoSubsample = 0;

        glideCoeff = 1.0f - (float) std::exp (-(double) glideStep / (0.020 * spec.sampleRate));
        bypassBlend.reset (spec.sampleRate, 0.015);
        swapBlend.reset (spec.sampleRate, 0.010);
        mixBlend.reset (spec.sampleRate, 0.020);
        reset();
    }

    void reset()
    {
        snapGlides();
        visualEq.reset();
        dynamicEq.reset();
        toneShaper.reset();
        deEsser.reset();
        platComp.reset();
        classic160.reset();
        busVca.reset();
        blackFet.reset();
        opto2A.reset();
        opto3A.reset();
        dynamix.reset();
        vocalRider.reset();
        renVox.reset();
        saturation.reset();
        noiseGate.reset();
        pultec.reset();
        neve73.reset();

        const auto reqType = readRequestedType();
        const auto enabled = params.on != nullptr && params.on->load (std::memory_order_relaxed) >= 0.5f;
        activeType = reqType;
        swapFadingOut = false;
        bypassBlend.setCurrentAndTargetValue ((enabled && activeType != VoxalistRack::ModuleType::empty) ? 1.0f : 0.0f);
        swapBlend.setCurrentAndTargetValue (1.0f);
        mixBlend.setCurrentAndTargetValue (readMixTarget());
        meterValueDb.store (0.0f, std::memory_order_relaxed);
    }

    // key: the external sidechain at slot rate (2 channels), or nullptr for the slot's own input.
    void process (juce::AudioBuffer<float>& buffer, juce::AudioBuffer<float>& dryScratch, bool forceBypass,
                  const float* const* key = nullptr)
    {
        currentKey = key;
        if (lookaheadDelay > 0)
            applyLookaheadDelay (buffer);

        const auto reqType = readRequestedType();
        const auto enabled = ! forceBypass && params.on != nullptr && params.on->load (std::memory_order_relaxed) >= 0.5f;

        if (reqType != activeType)
        {
            const bool alreadyDry = (activeType == VoxalistRack::ModuleType::empty)
                                 || (! bypassBlend.isSmoothing() && bypassBlend.getCurrentValue() <= 0.0001f);
            if (alreadyDry)
            {
                activeType = reqType;
                resetActiveModule();
                updateActiveModuleParameters();
                swapFadingOut = false;
                swapBlend.setCurrentAndTargetValue (1.0f);
                bypassBlend.setCurrentAndTargetValue (0.0f);
            }
            else if (! swapFadingOut)
            {
                swapFadingOut = true;
                swapBlend.setTargetValue (0.0f);
            }
        }

        if (swapFadingOut && ! swapBlend.isSmoothing() && swapBlend.getCurrentValue() <= 0.0001f)
        {
            activeType = reqType;
            resetActiveModule();
            updateActiveModuleParameters();
            swapFadingOut = false;
            swapBlend.setTargetValue (1.0f);
        }

        const auto shouldBeWet = enabled && activeType != VoxalistRack::ModuleType::empty;
        bypassBlend.setTargetValue (shouldBeWet ? 1.0f : 0.0f);

        const bool wantsRta = activeType == VoxalistRack::ModuleType::visualEq || activeType == VoxalistRack::ModuleType::dynamicEq;

        if (activeType == VoxalistRack::ModuleType::empty
            || (! shouldBeWet && ! bypassBlend.isSmoothing() && bypassBlend.getCurrentValue() <= 0.0001f))
        {
            if (wantsRta)
            {
                const int nCh = juce::jmin (2, buffer.getNumChannels());
                const int step = juce::jmax (1, oversampleFactor);
                for (int i = 0; i < buffer.getNumSamples(); ++i)
                {
                    if (++fifoSubsample >= step)
                    {
                        fifoSubsample = 0;
                        float m = buffer.getSample (0, i);
                        if (nCh > 1) m = 0.5f * (m + buffer.getSample (1, i));
                        slotSpectrumFifo.pushSample (m, m);
                    }
                }
            }
            if (wasRunningActive)
            {
                resetActiveModule();
                wasRunningActive = false;
            }
            mixBlend.setCurrentAndTargetValue (readMixTarget());
            meterValueDb.store (0.0f, std::memory_order_relaxed);
            storeFaderMeters ({ -120.0f, 0.0f, -120.0f });
            return;
        }

        wasRunningActive = true;
        updateActiveModuleParameters();

        const auto numChannels = juce::jmin (buffer.getNumChannels(), dryScratch.getNumChannels());
        const auto numSamples = buffer.getNumSamples();
        mixBlend.setTargetValue (readMixTarget());
        const auto needsBlend = bypassBlend.isSmoothing() || bypassBlend.getCurrentValue() < 0.9999f
                              || swapBlend.isSmoothing() || swapBlend.getCurrentValue() < 0.9999f
                              || mixBlend.isSmoothing() || mixBlend.getCurrentValue() < 0.9999f;

        if (needsBlend || wantsRta)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                dryScratch.copyFrom (ch, 0, buffer, ch, 0, numSamples);
            }
        }

        if (! gliding)
        {
            chunkStart = 0;
            runActiveModule (buffer);
        }
        else
        {
            // Refers to buffer's channels (JUCE keeps <= 32 channel pointers inline: no allocation).
            for (int start = 0; start < numSamples; start += glideStep)
            {
                if (start > 0)
                    updateActiveModuleParameters();
                juce::AudioBuffer<float> chunk (buffer.getArrayOfWritePointers(), buffer.getNumChannels(),
                                                start, juce::jmin (glideStep, numSamples - start));
                chunkStart = start;
                runActiveModule (chunk);
            }
        }

        if (needsBlend)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const auto w = bypassBlend.getNextValue() * swapBlend.getNextValue() * mixBlend.getNextValue();
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    const auto d = dryScratch.getSample (ch, i);
                    const auto s = buffer.getSample (ch, i);
                    buffer.setSample (ch, i, d + w * (s - d));
                }
            }
        }
        else
        {
            bypassBlend.skip (numSamples);
            swapBlend.skip (numSamples);
            mixBlend.skip (numSamples);
        }

        if (wantsRta)
        {
            const int nCh = juce::jmin (2, numChannels);
            const int step = juce::jmax (1, oversampleFactor);
            for (int i = 0; i < numSamples; ++i)
            {
                if (++fifoSubsample >= step)
                {
                    fifoSubsample = 0;
                    float preM = dryScratch.getSample (0, i);
                    float postM = buffer.getSample (0, i);
                    if (nCh > 1)
                    {
                        preM = 0.5f * (preM + dryScratch.getSample (1, i));
                        postM = 0.5f * (postM + buffer.getSample (1, i));
                    }
                    slotSpectrumFifo.pushSample (preM, postM);
                }
            }
        }

        meterValueDb.store (shouldBeWet ? readActiveMeterDb() : 0.0f, std::memory_order_relaxed);
        storeFaderMeters (readActiveFaderMeters());
    }

    float getMeterDb() const noexcept
    {
        return meterValueDb.load (std::memory_order_relaxed);
    }

    const PrePostSpectrumFifo& getSlotSpectrumFifo() const noexcept
    {
        return slotSpectrumFifo;
    }

    const NoiseGateModule::History& getGateHistory() const noexcept { return noiseGate.getHistory(); }
    float getDynamicEqGain (int band) const noexcept { return dynamicEq.getBandGainDb (band); }
    float getFaderMeterDb (int k) const noexcept { return faderMeterDb[(size_t) k].load (std::memory_order_relaxed); }

    // EQ band solo, set from the editor (monitoring only: not a parameter).
    std::atomic<int> curveEqSolo { -1 };

    // Lookahead (Gate, De-Esser) = a fixed 10 ms audio delay, the module hearing the undelayed
    // input; Dynamix and Rebirth use 64 samples (128 at 88.2 / 96 kHz), as MV2 and RVox do. Saturation's own 2x uses the same path for its filters' fixed latency (31 samples).
    // The engine applies it while the rack is faded out, so the latency it reports always
    // matches the audio.
    int desiredLookaheadHost() const noexcept
    {
        const auto t = readRequestedType();
        if (t == VoxalistRack::ModuleType::dynamix)
            return DynamixModule::lookaheadForHostRate (hostRate);
        if (t == VoxalistRack::ModuleType::renVox)
            return RenaissanceVoxModule::lookaheadForHostRate (hostRate);
        if (t == VoxalistRack::ModuleType::saturation)
            return saturationInside ? juce::roundToInt (saturationOs->getLatencyInSamples()) : 0;
        if (t == VoxalistRack::ModuleType::pultec || t == VoxalistRack::ModuleType::neve73)
            return pultecLatencyHost;
        const bool on = (t == VoxalistRack::ModuleType::noiseGate && load (params.gateLaOn) >= 0.5f)
                     || (t == VoxalistRack::ModuleType::deEsser && load (params.dsLaOn) >= 0.5f);
        return on ? lookaheadHostSamples : 0;
    }

    int lookaheadHost() const noexcept { return lookaheadDelay / oversampleFactor; }

    void setLookaheadHost (int hostSamples)
    {
        lookaheadDelay = juce::jlimit (0, lookaheadMask, hostSamples * oversampleFactor);
        lookaheadRing.clear();
        lookaheadWrite = 0;
        noiseGate.setLookaheadDelay (lookaheadDelay);
        dynamix.setLookahead (lookaheadDelay);
        renVox.setLookahead (lookaheadDelay);
    }

private:
    VoxalistRack::ModuleType readRequestedType() const noexcept
    {
        if (params.type == nullptr)
        {
            return VoxalistRack::ModuleType::empty;
        }
        const auto idx = juce::jlimit (0, (int) VoxalistRack::ModuleType::count - 1,
                                       juce::roundToInt (params.type->load (std::memory_order_relaxed)));
        return static_cast<VoxalistRack::ModuleType> (idx);
    }

    // Parallel Mix is a compressor-only rack control: any other module always runs 100% wet,
    // so a value left over from a compressor never leaks into an EQ dropped into the slot.
    float readMixTarget() const noexcept
    {
        return VoxalistRack::isCompressor (activeType) ? juce::jlimit (0.0f, 1.0f, load (params.compMix, 100.0f) * 0.01f) : 1.0f;
    }

    static float load (const std::atomic<float>* p, float fallback = 0.0f) noexcept
    {
        return p != nullptr ? p->load (std::memory_order_relaxed) : fallback;
    }

    // Knob glide: a continuous control reaches the module through a 20 ms one-pole, advanced
    // once per glideStep sub-block, so automation and knob moves never step filters or gains
    // once per host block (they clicked at -25..-55 dBFS before). Switches and choices stay on load().
    float glide (const std::atomic<float>* p, float fallback = 0.0f) noexcept
    {
        const auto target = load (p, fallback);
        if (p == nullptr)
            return target;
        for (int i = 0; i < numGlides; ++i)
        {
            auto& g = glides[(size_t) i];
            if (g.source != p)
                continue;
            g.value += glideCoeff * (target - g.value);
            if (std::abs (target - g.value) <= 1.0e-5f * (1.0f + std::abs (target)))
                g.value = target;
            else
                gliding = true;
            return g.value;
        }
        if (numGlides < (int) glides.size())
            glides[(size_t) numGlides++] = { p, target };
        return target;
    }

    void snapGlides() noexcept
    {
        numGlides = 0;
        gliding = false;
    }

    void resetActiveModule()
    {
        snapGlides();
        using MT = VoxalistRack::ModuleType;
        switch (activeType)
        {
            case MT::visualEq:   visualEq.reset(); break;
            case MT::dynamicEq:  dynamicEq.reset(); break;
            case MT::toneShaper: toneShaper.reset(); break;
            case MT::deEsser:    deEsser.reset(); break;
            case MT::platComp:   platComp.reset(); break;
            case MT::classic160: classic160.reset(); break;
            case MT::busVca:     busVca.reset(); break;
            case MT::blackFet:   blackFet.reset(); break;
            case MT::opto2A:     opto2A.reset(); break;
            case MT::opto3A:     opto3A.reset(); break;
            case MT::dynamix:    dynamix.reset(); break;
            case MT::vocalRider: vocalRider.reset(); break;
            case MT::renVox:     renVox.reset(); break;
            case MT::saturation: saturation.reset(); saturationOs->reset(); break;
            case MT::noiseGate:  noiseGate.reset(); break;
            case MT::pultec:
            case MT::neve73:
                pultec.reset();
                neve73.reset();
                if (pultecOs != nullptr) pultecOs->reset();
                pultecPadRing = {};
                break;
            case MT::empty:
            case MT::count:      break;
        }
    }

    void updateActiveModuleParameters()
    {
        gliding = false;
        using MT = VoxalistRack::ModuleType;
        switch (activeType)
        {
            case MT::visualEq:
            {
                VisualEQModule::Parameters vp;
                vp.hpfHz = glide (params.veqHpf, 75.0f);
                vp.hpf24dB = load (params.veqHpf24, 1.0f) >= 0.5f;
                for (size_t b = 0; b < CurveEq::bands.size(); ++b)
                {
                    vp.freq[b] = glide (params.veqF[b], CurveEq::bands[b].defaultHz);
                    vp.gainDb[b] = glide (params.veqG[b], 0.0f);
                    vp.q[b] = glide (params.veqQ[b], CurveEq::bands[b].defaultQ);
                }
                vp.shelf.front() = load (params.veqB1Shelf, 1.0f) >= 0.5f;
                vp.shelf.back() = load (params.veqB5Shelf, 1.0f) >= 0.5f;
                vp.lpfHz = glide (params.veqLpf, 20000.0f);
                vp.lpf24dB = load (params.veqLpf24, 0.0f) >= 0.5f;
                vp.outputDb = glide (params.veqOut, 0.0f);
                visualEq.setParameters (vp);
                visualEq.setSoloNode (curveEqSolo.load (std::memory_order_relaxed));
                break;
            }

            case MT::dynamicEq:
            {
                std::array<DynamicEQModule::Band, DynamicEQModule::numBands> bands {};
                for (size_t b = 0; b < bands.size(); ++b)
                    bands[b] = { glide (params.deqF[b], 1000.0f), glide (params.deqQ[b], 1.4f),
                                 glide (params.deqT[b], -30.0f), glide (params.deqR[b]) };
                dynamicEq.setParameters (bands);
                break;
            }

            case MT::toneShaper:
                toneShaper.setParameters (glide (params.tsWeight), glide (params.tsBody),
                                          glide (params.tsPresence), glide (params.tsAir),
                                          juce::roundToInt (load (params.tsAirFreq, 2.0f)),
                                          glide (params.tsOut));
                break;

            case MT::deEsser:
                deEsser.setParameters (glide (params.dsThresh, -36.0f), glide (params.dsRange, 6.0f), load (params.dsMode) < 0.5f,
                                       (DeEsserModule::Shape) juce::jlimit (0, 2, juce::roundToInt (load (params.dsBand))),
                                       glide (params.dsHp, 7500.0f), glide (params.dsLp, 14000.0f),
                                       load (params.dsListen) >= 0.5f);
                break;

            case MT::platComp:
                platComp.setParameters (glide (params.platThresh, -20.0f), glide (params.platRatio, 3.0f),
                                        glide (params.platKnee, 0.5f), glide (params.platAtk, 10.0f),
                                        glide (params.platRel, 120.0f), load (params.platAuto, 1.0f) >= 0.5f,
                                        glide (params.platMakeup, 0.0f));
                platComp.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::classic160:
                classic160.setParameters (glide (params.c160Thresh, -20.0f), glide (params.c160Ratio, 4.0f),
                                          glide (params.c160Out, 2.0f), load (params.c160OverEasy, 1.0f) >= 0.5f);
                classic160.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::busVca:
                busVca.setParameters (glide (params.busThresh, -18.0f),
                                      juce::roundToInt (load (params.busAtk, 3.0f)),
                                      juce::roundToInt (load (params.busRel, 4.0f)),
                                      juce::roundToInt (load (params.busRatio, 1.0f)),
                                      glide (params.busMakeup, 2.0f));
                busVca.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::blackFet:
                blackFet.setRevision (juce::roundToInt (load (params.fetRev, 1.0f)));
                blackFet.setParameters (glide (params.fetIn), glide (params.fetOut),
                                        glide (params.fetAtk, 4.5f), glide (params.fetRel, 5.5f),
                                        juce::roundToInt (load (params.fetRatio)));
                blackFet.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::opto2A:
                opto2A.setParameters (glide (params.optoGain, 35.0f), glide (params.optoPeak, 34.0f),
                                      load (params.optoLimit) >= 0.5f, glide (params.optoEmph, 35.0f));
                opto2A.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::opto3A:
                opto3A.setParameters (glide (params.o3Gain, 4.1f), glide (params.o3Peak, 4.0f),
                                      load (params.optoLimit) >= 0.5f, glide (params.optoEmph, 50.0f));
                opto3A.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::dynamix:
                dynamix.setParameters (glide (params.dynLow), glide (params.dynHigh), glide (params.dynOut));
                dynamix.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::vocalRider:
                vocalRider.setParameters (glide (params.vrTarget, -21.0f), glide (params.vrSens), glide (params.vrMin, -6.0f),
                                          glide (params.vrMax, 6.0f), glide (params.vrIdle), load (params.vrAttack) > 0.5f, glide (params.vrOut),
                                          glide (params.vrMusic, -13.0f));
                break;

            case MT::renVox:
                renVox.setParameters (glide (params.rvGate, -80.0f), glide (params.rvComp, -12.0f), glide (params.rvGain, 0.0f));
                renVox.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::saturation:
                saturation.setParameters (juce::roundToInt (load (params.satType)),
                                          glide (params.satDrive, 25.0f), glide (params.satTone),
                                          glide (params.satSibSafe, 65.0f), glide (params.satMix, 50.0f),
                                          glide (params.satOut));
                break;

            case MT::noiseGate:
            {
                NoiseGateModule::Settings gs;
                gs.style = juce::roundToInt (load (params.gateStyle, 1.0f));
                gs.thresholdDb = glide (params.gateThresh, -40.0f);
                gs.ratio = glide (params.gateRatio, 5.0f);
                gs.rangeDb = glide (params.gateRange, 40.0f);
                gs.kneeDb = glide (params.gateKnee, 0.0f);
                gs.attackMs = glide (params.gateAttack, 1.0f);
                gs.holdMs = glide (params.gateHold, 25.0f);
                gs.releaseMs = glide (params.gateRelease, 300.0f);
                gs.lookaheadMs = glide (params.gateLookahead, 2.0f);
                gs.scHpfHz = glide (params.gateScHpf, 80.0f);
                gs.scLpfHz = glide (params.gateScLpf, 20000.0f);
                gs.audition = load (params.gateAudition) >= 0.5f;
                noiseGate.setParameters (gs);
                break;
            }

            case MT::pultec:
            {
                PultecModule::Settings ps;
                ps.voice = juce::roundToInt (load (params.eqpVoice));
                ps.lowFreq = juce::roundToInt (load (params.eqpLf, 1.0f));
                ps.lowBoost = glide (params.eqpLb);
                ps.lowAtten = glide (params.eqpLa);
                ps.highFreq = juce::roundToInt (load (params.eqpHf, 5.0f));
                ps.highBoost = glide (params.eqpHb);
                ps.bandwidth = glide (params.eqpBw, 10.0f);
                ps.attenSel = juce::roundToInt (load (params.eqpAs, 1.0f));
                ps.highAtten = glide (params.eqpHa);
                pultec.setParameters (ps, glide (params.eqpOut));
                break;
            }

            case MT::neve73:
            {
                Neve73Module::Settings ns;
                ns.voice = juce::roundToInt (load (params.n73Voice)) == 0 ? Neve73Module::vntg : Neve73Module::btq;
                ns.mic = load (params.n73Mic) >= 0.5f ? 1 : 0;
                ns.pre = juce::roundToInt (load (params.n73Pre, 2.0f));
                ns.preOn = load (params.n73PreOn, 1.0f) >= 0.5f ? 1 : 0;
                ns.drive = load (params.n73Drive) >= 0.5f ? 1 : 0;
                ns.hpf = juce::roundToInt (load (params.n73Hpf));
                ns.lowFreq = juce::roundToInt (load (params.n73Lf, 3.0f));
                ns.lowGain = glide (params.n73Lg);
                ns.midFreq = juce::roundToInt (load (params.n73Mf, 2.0f));
                ns.midGain = glide (params.n73Mg);
                ns.highOn = load (params.n73Hon, 1.0f) >= 0.5f ? 1 : 0;
                ns.highGain = glide (params.n73Hg);
                ns.eqIn = load (params.n73Eq, 1.0f) >= 0.5f ? 1 : 0;
                ns.phase = load (params.n73Phase) >= 0.5f ? 1 : 0;
                neve73.setParameters (ns, glide (params.n73In), glide (params.n73Out));
                break;
            }

            case MT::empty:
            case MT::count:
                break;
        }
    }

    void runActiveModule (juce::AudioBuffer<float>& buffer)
    {
        using MT = VoxalistRack::ModuleType;
        switch (activeType)
        {
            case MT::visualEq:   visualEq.process (buffer); break;
            case MT::dynamicEq:  dynamicEq.process (buffer); break;
            case MT::toneShaper: toneShaper.process (buffer); break;
            case MT::deEsser:
                deEsser.process (buffer, lookaheadDelay > 0 ? lookaheadSidechain.getArrayOfReadPointers() : nullptr, chunkStart);
                break;
            case MT::platComp:   platComp.process (buffer, currentKey, chunkStart); break;
            case MT::classic160: classic160.process (buffer, currentKey, chunkStart); break;
            case MT::busVca:     busVca.process (buffer, currentKey, chunkStart); break;
            case MT::blackFet:   blackFet.process (buffer, currentKey, chunkStart); break;
            case MT::opto2A:     opto2A.process (buffer, currentKey, chunkStart); break;
            case MT::opto3A:     opto3A.process (buffer, currentKey, chunkStart); break;
            case MT::dynamix:
                dynamix.process (buffer, currentKey != nullptr ? currentKey
                                     : lookaheadDelay > 0 ? lookaheadSidechain.getArrayOfReadPointers() : nullptr, chunkStart);
                break;
            case MT::vocalRider: vocalRider.process (buffer, currentKey, chunkStart); break;
            case MT::renVox:
                renVox.process (buffer, currentKey != nullptr ? currentKey
                                    : lookaheadDelay > 0 ? lookaheadSidechain.getArrayOfReadPointers() : nullptr, chunkStart);
                break;
            case MT::saturation:
                if (saturationInside) runSaturationOversampled (buffer);
                else                  saturation.process (buffer);
                break;
            case MT::noiseGate:
                noiseGate.process (buffer, currentKey != nullptr ? currentKey
                                         : lookaheadDelay > 0 ? lookaheadSidechain.getArrayOfReadPointers() : nullptr, chunkStart);
                break;
            case MT::pultec:
                if (pultecOs != nullptr) runCircuitOversampled (buffer, pultec);
                else                     pultec.process (buffer);
                break;
            case MT::neve73:
                if (pultecOs != nullptr) runCircuitOversampled (buffer, neve73);
                else                     neve73.process (buffer);
                break;
            case MT::empty:
            case MT::count:      break;
        }
    }

    // EQ 1A / EQ 73 inside their own FIR oversampler (integer latency), padded to whole host samples; like
    // Saturation they read the undelayed input while the slot delays dry by the same amount.
    template <typename Module>
    void runCircuitOversampled (juce::AudioBuffer<float>& buffer, Module& module)
    {
        const auto nch = (size_t) juce::jmin (2, buffer.getNumChannels());
        const auto n = (size_t) buffer.getNumSamples();
        std::array<const float*, 2> in {};
        for (size_t ch = 0; ch < nch; ++ch)
            in[ch] = lookaheadDelay > 0 ? lookaheadSidechain.getReadPointer ((int) ch, chunkStart) : buffer.getReadPointer ((int) ch);
        auto up = pultecOs->processSamplesUp (juce::dsp::AudioBlock<const float> (in.data(), nch, n));
        std::array<float*, 2> upPtrs { up.getChannelPointer (0), nch > 1 ? up.getChannelPointer (1) : nullptr };
        juce::AudioBuffer<float> upBuffer (upPtrs.data(), (int) nch, (int) up.getNumSamples());
        module.process (upBuffer);
        juce::dsp::AudioBlock<float> out (buffer.getArrayOfWritePointers(), nch, n);
        pultecOs->processSamplesDown (out);
        if (pultecPad > 0)
            for (size_t ch = 0; ch < nch; ++ch)
            {
                auto* x = buffer.getWritePointer ((int) ch);
                auto& ring = pultecPadRing[ch];
                for (size_t i = 0; i < n; ++i)
                {
                    const auto y = ring[(size_t) pultecPad - 1];
                    for (int k = pultecPad - 1; k > 0; --k) ring[(size_t) k] = ring[(size_t) k - 1];
                    ring[0] = x[i];
                    x[i] = y;
                }
            }
    }

    // Saturation inside its linear-phase 2x (FIR, flat to 20 kHz, whole-sample latency): its whole
    // path, Mix dry included, comes out late by the filters' latency, which the slot's delay gives
    // the dry and bypass paths, so the module reads the undelayed input.
    void runSaturationOversampled (juce::AudioBuffer<float>& buffer)
    {
        const auto nch = (size_t) juce::jmin (2, buffer.getNumChannels());
        const auto n = (size_t) buffer.getNumSamples();
        std::array<const float*, 2> in {};
        for (size_t ch = 0; ch < nch; ++ch)
            in[ch] = lookaheadDelay > 0 ? lookaheadSidechain.getReadPointer ((int) ch, chunkStart) : buffer.getReadPointer ((int) ch);
        auto up = saturationOs->processSamplesUp (juce::dsp::AudioBlock<const float> (in.data(), nch, n));
        std::array<float*, 2> upPtrs { up.getChannelPointer (0), nch > 1 ? up.getChannelPointer (1) : nullptr };
        juce::AudioBuffer<float> upBuffer (upPtrs.data(), (int) nch, (int) up.getNumSamples());
        saturation.process (upBuffer);
        juce::dsp::AudioBlock<float> out (buffer.getArrayOfWritePointers(), nch, n);
        saturationOs->processSamplesDown (out);
    }

    float readActiveMeterDb() const noexcept
    {
        using MT = VoxalistRack::ModuleType;
        switch (activeType)
        {
            case MT::visualEq:   return 0.0f;
            case MT::dynamicEq:  return dynamicEq.getGainReductionDb();
            case MT::toneShaper: return 0.0f;
            case MT::deEsser:    return deEsser.getGainReductionDb();
            case MT::platComp:   return platComp.getGainReductionDb();
            case MT::classic160: return classic160.getGainReductionDb();
            case MT::busVca:     return busVca.getGainReductionDb();
            case MT::blackFet:   return blackFet.getGainReductionDb();
            case MT::opto2A:     return opto2A.getGainReductionDb();
            case MT::opto3A:     return opto3A.getGainReductionDb();
            case MT::dynamix:    return dynamix.getGainReductionDb();
            case MT::vocalRider: return juce::jmax (0.0f, -vocalRider.getRideDb());
            case MT::renVox:     return renVox.getGainReductionDb();
            case MT::saturation: return 0.0f;
            case MT::noiseGate:  return noiseGate.getGainReductionDb();
            case MT::pultec:     return 0.0f;
            case MT::neve73:     return 0.0f;
            case MT::empty:
            case MT::count:      break;
        }
        return 0.0f;
    }

    // The fader cards' meters (dB), in fader order. Levels idle at -120, reductions at 0.
    std::array<float, 3> readActiveFaderMeters() const noexcept
    {
        using MT = VoxalistRack::ModuleType;
        switch (activeType)
        {
            case MT::dynamix:    return { dynamix.getLowLiftDb(), dynamix.getGainReductionDb(), dynamix.getOutputPeakDb() };
            case MT::renVox:     return { renVox.getInputPeakDb(), renVox.getCompReductionDb(), renVox.getOutputPeakDb() };
            case MT::vocalRider: return { vocalRider.getLevelDb(), vocalRider.getRideDb(), 0.0f };
            default:             return { -120.0f, 0.0f, -120.0f };
        }
    }

    void storeFaderMeters (const std::array<float, 3>& m) noexcept
    {
        for (size_t k = 0; k < m.size(); ++k)
            faderMeterDb[k].store (m[k], std::memory_order_relaxed);
    }

    SlotParamPointers params;
    VisualEQModule visualEq;
    DynamicEQModule dynamicEq;
    ToneShaperModule toneShaper;
    DeEsserModule deEsser;
    PlatinumCompModule platComp;
    ClassicVcaModule classic160;
    VintageBusVcaModule busVca;
    FetCompressorModule blackFet;
    OptoCompressorModule opto2A;
    OptoCompressorModule opto3A { OptoCompressorModule::Model::la3a };
    DynamixModule dynamix;
    VocalRiderModule vocalRider;
    RenaissanceVoxModule renVox;
    SaturationModule saturation;
    NoiseGateModule noiseGate;
    PultecModule pultec;
    Neve73Module neve73;
    PrePostSpectrumFifo slotSpectrumFifo;
    int fifoSubsample = 0;

    VoxalistRack::ModuleType activeType = VoxalistRack::ModuleType::empty;
    int oversampleFactor = 1;
    bool swapFadingOut = false, wasRunningActive = false;
    juce::SmoothedValue<float> bypassBlend { 0.0f }, swapBlend { 1.0f }, mixBlend { 1.0f };
    std::atomic<float> meterValueDb { 0.0f };
    std::array<std::atomic<float>, 3> faderMeterDb { -120.0f, 0.0f, -120.0f };

    void applyLookaheadDelay (juce::AudioBuffer<float>& buffer) noexcept
    {
        const int numChannels = juce::jmin (2, buffer.getNumChannels());
        const int numSamples = juce::jmin (buffer.getNumSamples(), lookaheadSidechain.getNumSamples());
        int w = lookaheadWrite;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* x = buffer.getWritePointer (ch);
            auto* sc = lookaheadSidechain.getWritePointer (ch);
            auto* ring = lookaheadRing.getWritePointer (ch);
            w = lookaheadWrite;
            for (int i = 0; i < numSamples; ++i)
            {
                sc[i] = x[i];
                ring[w] = x[i];
                x[i] = ring[(w - lookaheadDelay) & lookaheadMask];
                w = (w + 1) & lookaheadMask;
            }
        }
        lookaheadWrite = w;
    }

    juce::AudioBuffer<float> lookaheadRing, lookaheadSidechain;
    int lookaheadMask = 0, lookaheadWrite = 0, lookaheadDelay = 0, lookaheadHostSamples = 480, chunkStart = 0;
    double hostRate = 48000.0;
    std::unique_ptr<juce::dsp::Oversampling<float>> saturationOs;
    juce::uint32 saturationOsBlock = 0;
    bool saturationInside = true;
    std::unique_ptr<juce::dsp::Oversampling<float>> pultecOs2, pultecOs4;
    juce::dsp::Oversampling<float>* pultecOs = nullptr;
    juce::uint32 pultecOsBlock = 0;
    int pultecLatencyHost = 0, pultecPad = 0;
    std::array<std::array<float, 4>, 2> pultecPadRing {};
    const float* const* currentKey = nullptr;

    struct Glide { const std::atomic<float>* source = nullptr; float value = 0.0f; };
    static constexpr int glideStep = 8;
    std::array<Glide, 24> glides {};
    int numGlides = 0;
    bool gliding = false;
    float glideCoeff = 1.0f;
};

class RackChainEngine : private juce::AsyncUpdater
{
public:
    explicit RackChainEngine (juce::AudioProcessor& owner, juce::AudioProcessorValueTreeState& state)
        : owningProcessor (owner), apvts (state)
    {
        inGainParam = apvts.getRawParameterValue ("masterInGain");
        outGainParam = apvts.getRawParameterValue ("masterOutGain");
        phaseInvertParam = apvts.getRawParameterValue ("masterPhase");
        ceilingOnParam = apvts.getRawParameterValue ("masterCeiling");
        globalPowerParam = apvts.getRawParameterValue ("masterPower");
        muteParam = apvts.getRawParameterValue ("masterMute");
        oversamplingParam = apvts.getRawParameterValue ("masterOversampling");
        mixParam = apvts.getRawParameterValue ("masterMix");
        scSourceParam = apvts.getRawParameterValue ("masterScSource");
        scGainParam = apvts.getRawParameterValue ("masterScGain");

        for (int s = 0; s < VoxalistRack::numSlots; ++s)
        {
            slots[(size_t) s].bind (apvts, s);
        }
    }

    ~RackChainEngine() override
    {
        cancelPendingUpdate();
    }

    void prepare (const juce::dsp::ProcessSpec& spec)
    {
        hostSpec = spec;
        hostSampleRateAtomic.store (spec.sampleRate, std::memory_order_relaxed);
        const auto maxChannels = juce::jmax (2u, spec.numChannels);
        const auto maxBlock = (int) juce::jmax (64u, spec.maximumBlockSize);

        oversampler2x = std::make_unique<juce::dsp::Oversampling<float>> (
            maxChannels, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
        oversampler4x = std::make_unique<juce::dsp::Oversampling<float>> (
            maxChannels, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);

        oversampler2x->initProcessing ((size_t) maxBlock);
        oversampler4x->initProcessing ((size_t) maxBlock);

        dryScratch.setSize ((int) maxChannels, maxBlock * 4);

        keyOversampler2x = std::make_unique<juce::dsp::Oversampling<float>> (
            2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
        keyOversampler4x = std::make_unique<juce::dsp::Oversampling<float>> (
            2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
        keyOversampler2x->initProcessing ((size_t) maxBlock);
        keyOversampler4x->initProcessing ((size_t) maxBlock);
        keyGainSmoothed.reset (spec.sampleRate, 0.02);
        mixDry.setSize (2, maxBlock * 4);
        mixRing.setSize (2, VoxalistRack::numSlots * NoiseGateModule::maxDelayRing); // every slot's Lookahead, 4x
        mixRing.clear();
        mixRingWrite = 0;
        mixCurrent = mixParam != nullptr ? juce::jlimit (0.0f, 1.0f, mixParam->load() * 0.01f) : 1.0f;
        dryScratch.clear();

        inGainSmoothed.reset (spec.sampleRate, 0.02);
        outGainSmoothed.reset (spec.sampleRate, 0.02);
        muteSmoothed.reset (spec.sampleRate, 0.01);
        qualityFadeSmoothed.reset (spec.sampleRate, 0.012);
        lufsCoeff = 1.0f - std::exp (-1.0f / (0.400f * (float) spec.sampleRate));
        ceilingRelease = 1.0f - std::exp (-1.0f / (0.050f * (float) spec.sampleRate));

        activeOversamplingMode = readOversamplingMode();
        pendingOversamplingMode = activeOversamplingMode;
        qualitySwitching = false;

        prepareSlotsForMode (activeOversamplingMode);
        applyLookahead();
        qualityFadeSmoothed.setCurrentAndTargetValue (1.0f);
        publishLatencyFor (activeOversamplingMode);
    }

    void reset()
    {
        if (oversampler2x != nullptr) oversampler2x->reset();
        if (oversampler4x != nullptr) oversampler4x->reset();
        for (auto& slot : slots)
        {
            slot.reset();
        }
        inMeanSquare = 1.0e-10f;
        lufsMeanSquare = 1.0e-10f;
        inEnvL = inEnvR = outEnvL = outEnvR = 0.0f;
        ceilingGain = 1.0f;
        ceilingPeak = {};
        inPeakL.store (0.0f, std::memory_order_relaxed);
        inPeakR.store (0.0f, std::memory_order_relaxed);
        outPeakL.store (0.0f, std::memory_order_relaxed);
        outPeakR.store (0.0f, std::memory_order_relaxed);
        inputRmsDb.store (-90.0f, std::memory_order_relaxed);
        outputRmsDb.store (-90.0f, std::memory_order_relaxed);
    }

    // bypassed = ACTIVE off or host bypass: every slot fades dry and the master gains go to
    // unity, while audio still runs through the oversampler so latency and phase match and
    // the switch crossfades without a click.
    // key: the host's sidechain at host rate (2 channels), or nullptr when the bus is off.
    void process (juce::AudioBuffer<float>& buffer, bool bypassed, juce::AudioBuffer<float>* key = nullptr)
    {
        juce::ScopedNoDenormals noDenormals;

        const auto numChannels = buffer.getNumChannels();
        const auto numSamples = buffer.getNumSamples();
        if (numChannels == 0 || numSamples == 0)
        {
            return;
        }

        const auto active = ! bypassed && readPowerOn();

        const auto requestedOs = readOversamplingMode();
        bool lookaheadChanged = false;
        for (const auto& slot : slots)
            lookaheadChanged = lookaheadChanged || slot.desiredLookaheadHost() != slot.lookaheadHost();

        if ((requestedOs != activeOversamplingMode || lookaheadChanged) && ! qualitySwitching)
        {
            pendingOversamplingMode = requestedOs;
            qualitySwitching = true;
            qualityFadeSmoothed.setTargetValue (0.0f);
        }

        if (qualitySwitching && ! qualityFadeSmoothed.isSmoothing() && qualityFadeSmoothed.getCurrentValue() <= 0.0001f)
        {
            if (pendingOversamplingMode != activeOversamplingMode)
            {
                activeOversamplingMode = pendingOversamplingMode;
                if (oversampler2x != nullptr) oversampler2x->reset();
                if (oversampler4x != nullptr) oversampler4x->reset();
                if (keyOversampler2x != nullptr) keyOversampler2x->reset();
                if (keyOversampler4x != nullptr) keyOversampler4x->reset();
                prepareSlotsForMode (activeOversamplingMode);
            }
            applyLookahead();
            publishLatencyFor (activeOversamplingMode);
            qualitySwitching = false;
            qualityFadeSmoothed.setTargetValue (1.0f);
        }

        const auto phaseSign = (phaseInvertParam != nullptr && phaseInvertParam->load (std::memory_order_relaxed) >= 0.5f) ? -1.0f : 1.0f;
        inGainSmoothed.setTargetValue (active ? juce::Decibels::decibelsToGain (
            inGainParam != nullptr ? inGainParam->load (std::memory_order_relaxed) : 0.0f) * phaseSign : 1.0f);
        muteSmoothed.setTargetValue (muteParam != nullptr && muteParam->load (std::memory_order_relaxed) >= 0.5f ? 0.0f : 1.0f);
        outGainSmoothed.setTargetValue (active ? juce::Decibels::decibelsToGain (
            outGainParam != nullptr ? outGainParam->load (std::memory_order_relaxed) : 0.0f) : 1.0f);

        const float blockPeakDecay = std::exp (-(float) numSamples / (0.18f * (float) juce::jmax (8000.0, hostSpec.sampleRate)));

        float peakIn0 = 0.0f, peakIn1 = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const auto g = inGainSmoothed.getNextValue();
            float sampleInPower = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto v = buffer.getSample (ch, i) * g;
                buffer.setSample (ch, i, v);
                sampleInPower += v * v;
                if (ch == 0) peakIn0 = juce::jmax (peakIn0, std::abs (v));
                if (ch == 1) peakIn1 = juce::jmax (peakIn1, std::abs (v));
            }
            sampleInPower /= (float) numChannels;
            inMeanSquare += lufsCoeff * (sampleInPower - inMeanSquare);
        }
        const float pInR = numChannels > 1 ? peakIn1 : peakIn0;
        inEnvL = juce::jmax (peakIn0, inEnvL * blockPeakDecay);
        inEnvR = juce::jmax (pInR,    inEnvR * blockPeakDecay);
        inPeakL.store (inEnvL, std::memory_order_relaxed);
        inPeakR.store (inEnvR, std::memory_order_relaxed);
        inputRmsDb.store (10.0f * std::log10 (juce::jmax (1.0e-10f, inMeanSquare)), std::memory_order_relaxed);

        auto* activeOs = activeOversamplingMode == 1 ? oversampler2x.get()
                       : (activeOversamplingMode == 2 ? oversampler4x.get() : nullptr);
        auto* keyOs = activeOversamplingMode == 1 ? keyOversampler2x.get()
                    : (activeOversamplingMode == 2 ? keyOversampler4x.get() : nullptr);

        // External key: gained, metered, then oversampled by the same filters as the audio.
        const bool useKey = key != nullptr && scSourceParam != nullptr && scSourceParam->load (std::memory_order_relaxed) >= 0.5f;
        keyConnected.store (key != nullptr, std::memory_order_relaxed);
        std::array<const float*, 2> keyPtrs {};
        if (useKey)
        {
            keyGainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (scGainParam != nullptr ? scGainParam->load (std::memory_order_relaxed) : 0.0f));
            float peak = 0.0f;
            for (int i = 0; i < numSamples; ++i)
            {
                const auto g = keyGainSmoothed.getNextValue();
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto v = key->getSample (ch, i) * g;
                    key->setSample (ch, i, v);
                    peak = juce::jmax (peak, std::abs (v));
                }
            }
            keyEnv = juce::jmax (peak, keyEnv * blockPeakDecay);
            if (keyOs != nullptr)
            {
                juce::dsp::AudioBlock<float> keyBlock (*key);
                auto up = keyOs->processSamplesUp (keyBlock);
                keyPtrs = { up.getChannelPointer (0), up.getChannelPointer (1) };
            }
            else
            {
                keyPtrs = { key->getReadPointer (0), key->getReadPointer (1) };
            }
        }
        else
        {
            keyEnv *= blockPeakDecay;
        }
        keyPeak.store (keyEnv, std::memory_order_relaxed);
        const float* const* keyForSlots = useKey ? keyPtrs.data() : nullptr;

        const auto mixTarget = mixParam != nullptr ? juce::jlimit (0.0f, 1.0f, mixParam->load (std::memory_order_relaxed) * 0.01f) : 1.0f;
        const auto mixStart = mixCurrent;
        mixCurrent += (mixTarget - mixCurrent) * (1.0f - std::exp (-(float) numSamples / (0.02f * (float) hostSpec.sampleRate)));
        if (std::abs (mixTarget - mixCurrent) < 1.0e-4f) mixCurrent = mixTarget;
        const bool mixing = mixStart < 0.9999f || mixCurrent < 0.9999f;

        const auto runSlots = [&] (juce::AudioBuffer<float>& rack)
        {
            const int n = rack.getNumSamples(), nch = juce::jmin (2, rack.getNumChannels());
            if (mixing)
                captureMixDry (rack, nch, n);
            for (auto& slot : slots)
                slot.process (rack, dryScratch, ! active, keyForSlots);
            if (mixing)
            {
                for (int ch = 0; ch < nch; ++ch)
                {
                    auto* y = rack.getWritePointer (ch);
                    const auto* d = mixDry.getReadPointer (ch);
                    for (int i = 0; i < n; ++i)
                    {
                        const auto m = mixStart + (mixCurrent - mixStart) * (float) (i + 1) / (float) n;
                        y[i] = d[i] + m * (y[i] - d[i]);
                    }
                }
            }
            else if (mixDelay > 0)
            {
                captureMixDry (rack, nch, n); // keep the dry delay line current for the next Mix move
            }
        };

        if (activeOs != nullptr)
        {
            juce::dsp::AudioBlock<float> baseBlock (buffer);
            // The oversampler is built for two channels; on a mono track its second channel is
            // silence, which stereo-linked detectors (160, Bus Comp) and Weftline's crosstalk
            // would read as a real side. Hand the slots only the host's channels.
            auto upBlock = activeOs->processSamplesUp (baseBlock).getSubsetChannelBlock (0, (size_t) numChannels);
            const auto upChannels = (int) upBlock.getNumChannels();
            const auto upSamples = (int) upBlock.getNumSamples();

            std::array<float*, 8> channelPtrs {};
            for (int ch = 0; ch < juce::jmin (upChannels, 8); ++ch)
            {
                channelPtrs[(size_t) ch] = upBlock.getChannelPointer ((size_t) ch);
            }
            juce::AudioBuffer<float> upBuffer (channelPtrs.data(), juce::jmin (upChannels, 8), upSamples);

            runSlots (upBuffer);
            activeOs->processSamplesDown (baseBlock);
        }
        else
        {
            runSlots (buffer);
        }

        const auto ceilingEnabled = active && ceilingOnParam != nullptr && ceilingOnParam->load (std::memory_order_relaxed) >= 0.5f;
        float peakOut0 = 0.0f, peakOut1 = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            const auto masterGain = outGainSmoothed.getNextValue() * qualityFadeSmoothed.getNextValue() * muteSmoothed.getNextValue();

            // Safety ceiling: zero-latency stereo-linked peak limiter (instant attack, 50 ms
            // release, as Threadline's output stage). Exact unity below the ceiling, no waveshaper
            // harmonics to alias. It reads the true (inter-sample) peak, so held overs stay under
            // -0.1 dBTP; only the first few samples of a sudden over can pass it (no lookahead).
            // Switching it off (or bypassing) releases any held reduction over the same 50 ms.
            float framePeak = 0.0f;
            for (int ch = 0; ch < juce::jmin (numChannels, 2); ++ch)
            {
                framePeak = juce::jmax (framePeak, ceilingPeak[(size_t) ch].process (buffer.getSample (ch, i)));
            }
            framePeak *= masterGain;
            const float needed = ceilingEnabled && framePeak > ceilingLinear ? ceilingLinear / framePeak : 1.0f;
            ceilingGain = juce::jmin (needed, ceilingGain + ceilingRelease * (1.0f - ceilingGain));

            const auto g = masterGain * ceilingGain;
            float samplePower = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto y = buffer.getSample (ch, i) * g;
                buffer.setSample (ch, i, y);
                samplePower += y * y;
                if (ch == 0) peakOut0 = juce::jmax (peakOut0, std::abs (y));
                if (ch == 1) peakOut1 = juce::jmax (peakOut1, std::abs (y));
            }
            samplePower /= (float) numChannels;
            lufsMeanSquare += lufsCoeff * (samplePower - lufsMeanSquare);
        }

        const float pOutR = numChannels > 1 ? peakOut1 : peakOut0;
        outEnvL = juce::jmax (peakOut0, outEnvL * blockPeakDecay);
        outEnvR = juce::jmax (pOutR,    outEnvR * blockPeakDecay);
        outPeakL.store (outEnvL, std::memory_order_relaxed);
        outPeakR.store (outEnvR, std::memory_order_relaxed);
        outputRmsDb.store (10.0f * std::log10 (juce::jmax (1.0e-10f, lufsMeanSquare)), std::memory_order_relaxed);
    }

    double getHostSampleRate() const noexcept { return hostSampleRateAtomic.load (std::memory_order_relaxed); }
    float getInputPeakLeft() const noexcept { return inPeakL.load (std::memory_order_relaxed); }
    float getKeyPeak() const noexcept { return keyPeak.load (std::memory_order_relaxed); }
    bool isKeyConnected() const noexcept { return keyConnected.load (std::memory_order_relaxed); }
    float getInputPeakRight() const noexcept { return inPeakR.load (std::memory_order_relaxed); }
    float getOutputPeakLeft() const noexcept { return outPeakL.load (std::memory_order_relaxed); }
    float getOutputPeakRight() const noexcept { return outPeakR.load (std::memory_order_relaxed); }
    float getInputRmsDb() const noexcept { return inputRmsDb.load (std::memory_order_relaxed); }
    float getOutputRmsDb() const noexcept { return outputRmsDb.load (std::memory_order_relaxed); }

    float getSlotMeterDb (int slotIndex) const noexcept
    {
        if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
        {
            return 0.0f;
        }
        return slots[(size_t) slotIndex].getMeterDb();
    }

    // EQ band solo per slot (-1 = off). Monitoring state: never saved or automated.
    void setCurveEqSolo (int slotIndex, int node) noexcept
    {
        if (slotIndex >= 0 && slotIndex < VoxalistRack::numSlots)
            slots[(size_t) slotIndex].curveEqSolo.store (node, std::memory_order_relaxed);
    }

    int getCurveEqSolo (int slotIndex) const noexcept
    {
        return slotIndex >= 0 && slotIndex < VoxalistRack::numSlots ? slots[(size_t) slotIndex].curveEqSolo.load (std::memory_order_relaxed) : -1;
    }

    void clearCurveEqSolos() noexcept
    {
        for (auto& slot : slots) slot.curveEqSolo.store (-1, std::memory_order_relaxed);
    }

    float getSlotDynamicEqGain (int slotIndex, int band) const noexcept
    {
        return slotIndex >= 0 && slotIndex < VoxalistRack::numSlots ? slots[(size_t) slotIndex].getDynamicEqGain (band) : 0.0f;
    }

    const NoiseGateModule::History* getSlotGateHistory (int slotIndex) const noexcept
    {
        return slotIndex >= 0 && slotIndex < VoxalistRack::numSlots ? &slots[(size_t) slotIndex].getGateHistory() : nullptr;
    }

    // Fader cards' slot meters (dB), k = fader: Dynamix Low lift / High reduction / output peak,
    // Rebirth input peak / Comp reduction / output peak, Rider level / ride.
    float getSlotFaderMeterDb (int slotIndex, int k) const noexcept
    {
        return slotIndex >= 0 && slotIndex < VoxalistRack::numSlots && k >= 0 && k < 3 ? slots[(size_t) slotIndex].getFaderMeterDb (k) : 0.0f;
    }

    const PrePostSpectrumFifo* getSlotSpectrumFifo (int slotIndex) const noexcept
    {
        if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
        {
            return nullptr;
        }
        return &slots[(size_t) slotIndex].getSlotSpectrumFifo();
    }

private:
    void handleAsyncUpdate() override
    {
        owningProcessor.setLatencySamples (reportedLatencySamples.load (std::memory_order_relaxed));
    }

    bool readPowerOn() const noexcept
    {
        return globalPowerParam == nullptr || globalPowerParam->load (std::memory_order_relaxed) >= 0.5f;
    }

    // 0 = 1x, 1 = 2x, 2 = 4x.
    int readOversamplingMode() const noexcept
    {
        if (oversamplingParam == nullptr)
        {
            return 0;
        }
        return juce::jlimit (0, 2, juce::roundToInt (oversamplingParam->load (std::memory_order_relaxed)));
    }

    void applyLookahead()
    {
        mixDelay = 0;
        for (auto& slot : slots)
        {
            slot.setLookaheadHost (slot.desiredLookaheadHost());
            mixDelay += slot.lookaheadHost() * (activeOversamplingMode == 2 ? 4 : activeOversamplingMode == 1 ? 2 : 1);
        }
        mixDelay = juce::jmin (mixDelay, mixRing.getNumSamples() - 1);
        mixRing.clear();
        mixRingWrite = 0;
    }

    // Mix's dry path: the rack input at slot rate, delayed by every slot's Lookahead.
    void captureMixDry (const juce::AudioBuffer<float>& rack, int nch, int n) noexcept
    {
        const int size = mixRing.getNumSamples();
        int w = mixRingWrite;
        for (int ch = 0; ch < nch; ++ch)
        {
            const auto* x = rack.getReadPointer (ch);
            auto* d = mixDry.getWritePointer (ch);
            auto* ring = mixRing.getWritePointer (ch);
            w = mixRingWrite;
            for (int i = 0; i < n; ++i)
            {
                ring[w] = x[i];
                const int r = w - mixDelay;
                d[i] = ring[r < 0 ? r + size : r];
                if (++w == size) w = 0;
            }
        }
        if (nch == 1) mixDry.copyFrom (1, 0, mixDry, 0, 0, n);
        mixRingWrite = w;
    }

    void prepareSlotsForMode (int osMode)
    {
        const int factor = osMode == 2 ? 4 : (osMode == 1 ? 2 : 1);
        auto slotSpec = hostSpec;
        slotSpec.sampleRate = hostSpec.sampleRate * (double) factor;
        slotSpec.maximumBlockSize = hostSpec.maximumBlockSize * (juce::uint32) factor;
        for (auto& slot : slots)
        {
            slot.prepare (slotSpec, factor);
        }
    }

    void publishLatencyFor (int osMode)
    {
        const auto* os = osMode == 2 ? oversampler4x.get() : (osMode == 1 ? oversampler2x.get() : nullptr);
        auto lat = os != nullptr ? juce::roundToInt (os->getLatencyInSamples()) : 0;
        for (const auto& slot : slots)
            lat += slot.lookaheadHost();
        reportedLatencySamples.store (lat, std::memory_order_relaxed);
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
            && juce::MessageManager::getInstanceWithoutCreating()->isThisTheMessageThread())
        {
            owningProcessor.setLatencySamples (lat);
        }
        else
        {
            triggerAsyncUpdate();
        }
    }

    juce::AudioProcessor& owningProcessor;
    juce::AudioProcessorValueTreeState& apvts;

    std::atomic<float>* inGainParam = nullptr;
    std::atomic<float>* outGainParam = nullptr;
    std::atomic<float>* phaseInvertParam = nullptr;
    std::atomic<float>* ceilingOnParam = nullptr;
    std::atomic<float>* globalPowerParam = nullptr;
    std::atomic<float>* muteParam = nullptr; // MUTE: whole output to silence (10 ms fade), bypass included
    std::atomic<float>* oversamplingParam = nullptr;
    std::atomic<float>* mixParam = nullptr;
    std::atomic<float>* scSourceParam = nullptr;
    std::atomic<float>* scGainParam = nullptr;

    std::unique_ptr<juce::dsp::Oversampling<float>> keyOversampler2x, keyOversampler4x;
    juce::SmoothedValue<float> keyGainSmoothed { 1.0f };
    float keyEnv = 0.0f;
    std::atomic<float> keyPeak { 0.0f };
    std::atomic<bool> keyConnected { false };
    juce::AudioBuffer<float> mixDry, mixRing;
    int mixRingWrite = 0, mixDelay = 0;
    float mixCurrent = 1.0f;

    juce::dsp::ProcessSpec hostSpec { 48000.0, 512, 2 };
    std::atomic<double> hostSampleRateAtomic { 48000.0 };
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler2x, oversampler4x;
    juce::AudioBuffer<float> dryScratch;
    std::array<RackSlotUnit, VoxalistRack::numSlots> slots;

    int activeOversamplingMode = 0, pendingOversamplingMode = 0;
    bool qualitySwitching = false;
    float lufsCoeff = 0.001f, inMeanSquare = 1.0e-10f, lufsMeanSquare = 1.0e-10f;
    float inEnvL = 0.0f, inEnvR = 0.0f, outEnvL = 0.0f, outEnvR = 0.0f;
    static constexpr float ceilingLinear = 0.98855f; // -0.1 dBTP
    std::array<TruePeak, 2> ceilingPeak {};
    float ceilingGain = 1.0f, ceilingRelease = 0.0005f;

    juce::SmoothedValue<float> inGainSmoothed { 1.0f }, outGainSmoothed { 1.0f }, muteSmoothed { 1.0f };
    juce::SmoothedValue<float> qualityFadeSmoothed { 1.0f };

    std::atomic<float> inPeakL { 0.0f }, inPeakR { 0.0f }, outPeakL { 0.0f }, outPeakR { 0.0f };
    std::atomic<float> inputRmsDb { -90.0f }, outputRmsDb { -90.0f };
    std::atomic<int> reportedLatencySamples { 0 };
};
