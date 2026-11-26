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
#include "SaturationModule.h"
#include "GraphicEQModule.h"
#include "NoiseGateModule.h"
#include "TonesModule.h"
#include "ChannelEQModule.h"
#include "WeftlineModule.h"
#include "DeskModule.h"
#include "TapeModule.h"

namespace VoxalistRack
{
    static constexpr int numSlots = 8;

    enum class ModuleType : int
    {
        empty      = 0,
        visualEq   = 1,
        graphicEq  = 2,
        toneShaper = 3,
        platComp   = 4, // Logic Pro Platinum Digital
        redVca     = 5, // Logic Pro Studio VCA (Focusrite Red 3)
        classic160 = 6, // Logic Pro Classic VCA (dbx 160A)
        busVca     = 7, // Logic Pro Vintage VCA (SSL 4000 G Bus)
        blackFet   = 8, // Logic Pro Studio FET (UREI 1176LN Blackface Rev E)
        silverFet  = 9, // Logic Pro Vintage FET (UREI 1176 Silverface Rev F)
        opto2A     = 10, // Logic Pro Vintage Opto (Teletronix LA-2A Tube)
        opto3A     = 11, // UREI LA-3A Solid-State Opto
        deEsser    = 12,
        saturation = 13,
        noiseGate  = 14, // vocal gate / expander, Pro-G control surface and styles
        tones      = 15, // Threadline Tones (Smooth / Focus 4-band EQ)
        redface    = 16, // Threadline Redface (Neve 1073 EQ + line path)
        weftline   = 17, // Threadline Weftline (WetEQ British console EQ)
        desk       = 18, // Threadline Desk (Airwindows-style console colour)
        tape       = 19, // Threadline Tape (Studer A80 / Portastudio)
        count      = 20
    };

    inline juce::StringArray moduleTypeChoices()
    {
        return {
            "None",
            "Curve EQ",
            "10-Band",
            "Air Tone",
            "Plat Comp",
            "Red VCA",
            "160 VCA",
            "Bus VCA",
            "Black FET",
            "Silver FET",
            "2A Opto",
            "3A Opto",
            "Silk DS",
            "Glow Sat",
            "Noise Gate",
            "Tones",
            "Redface",
            "Weftline",
            "Desk",
            "Tape"
        };
    }

    inline juce::String displayNameFor (ModuleType type)
    {
        switch (type)
        {
            case ModuleType::empty:      return {};
            case ModuleType::visualEq:   return "Curve EQ";
            case ModuleType::graphicEq:  return "10-Band";
            case ModuleType::toneShaper: return "Air Tone";
            case ModuleType::platComp:   return "Plat Comp";
            case ModuleType::redVca:     return "Red VCA";
            case ModuleType::classic160: return "160 VCA";
            case ModuleType::busVca:     return "Bus VCA";
            case ModuleType::blackFet:   return "Black FET";
            case ModuleType::silverFet:  return "Silver FET";
            case ModuleType::opto2A:     return "2A Opto";
            case ModuleType::opto3A:     return "3A Opto";
            case ModuleType::deEsser:    return "Silk DS";
            case ModuleType::saturation: return "Glow Sat";
            case ModuleType::noiseGate:  return "Noise Gate";
            case ModuleType::tones:      return "Tones";
            case ModuleType::redface:    return "Redface";
            case ModuleType::weftline:   return "Weftline";
            case ModuleType::desk:       return "Desk";
            case ModuleType::tape:       return "Tape";
            case ModuleType::count:      break;
        }
        return {};
    }

    inline bool isCompressor (ModuleType t) noexcept
    {
        return t >= ModuleType::platComp && t <= ModuleType::opto3A;
    }

    inline juce::String slotParamId (int slotIndex, const char* suffix)
    {
        return "s" + juce::String (slotIndex + 1) + "_" + suffix;
    }

    static constexpr size_t numSlotSuffixes = 135;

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
            "tsWeight", "tsBody", "tsPresence", "tsAir", "tsAirFreq", "tsOut",
            "dsFreq", "dsSens", "dsRange", "dsBell", "dsListen",
            "platThresh", "platRatio", "platKnee", "platAtk", "platRel", "platAuto", "platMakeup",
            "redThresh", "redRatio", "redAtk", "redRel", "redMakeup",
            "c160Thresh", "c160Ratio", "c160Out", "c160OverEasy",
            "busThresh", "busAtk", "busRel", "busRatio", "busMakeup",
            "fetIn", "fetOut", "fetAtk", "fetRel", "fetRatio",
            "optoGain", "optoPeak", "optoLimit", "optoEmph",
            "compMix", "compScHpf",
            "satType", "satDrive", "satTone", "satSibSafe", "satMix", "satOut",
            "geqB0", "geqB1", "geqB2", "geqB3", "geqB4", "geqB5", "geqB6", "geqB7", "geqB8", "geqB9",
            "geqPropQ", "geqHpf", "geqLpf", "geqOut",
            "gateStyle", "gateThresh", "gateRatio", "gateRange", "gateKnee", "gateAttack", "gateHold", "gateRelease",
            "gateLaOn", "gateLookahead", "gateScHpf", "gateScLpf", "gateAudition",
            "tonesModel", "tonesLow", "tonesMid", "tonesHigh", "tonesPresence", "tonesVolume",
            "rfGain", "rfLowFreq", "rfLowGain", "rfMidFreq", "rfMidGain", "rfHighGain", "rfHpfOn", "rfHpfFreq",
            "weftGain", "weftHpf", "weftLpf", "weftLowFreq", "weftLow", "weftLmfFreq", "weftLmf",
            "weftHmfFreq", "weftHmf", "weftHighFreq", "weftHigh",
            "deskAmount", "deskStyle",
            "tapeDrive", "tapeComp", "tapeTone", "tapeAge", "tapeMix", "tapeVolume", "tapeType", "tapeOption"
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

    std::atomic<float>* tsWeight = nullptr;
    std::atomic<float>* tsBody = nullptr;
    std::atomic<float>* tsPresence = nullptr;
    std::atomic<float>* tsAir = nullptr;
    std::atomic<float>* tsAirFreq = nullptr;
    std::atomic<float>* tsOut = nullptr;

    std::atomic<float>* dsFreq = nullptr;
    std::atomic<float>* dsSens = nullptr;
    std::atomic<float>* dsRange = nullptr;
    std::atomic<float>* dsBell = nullptr;
    std::atomic<float>* dsListen = nullptr;

    std::atomic<float>* platThresh = nullptr;
    std::atomic<float>* platRatio = nullptr;
    std::atomic<float>* platKnee = nullptr;
    std::atomic<float>* platAtk = nullptr;
    std::atomic<float>* platRel = nullptr;
    std::atomic<float>* platAuto = nullptr;
    std::atomic<float>* platMakeup = nullptr;

    std::atomic<float>* redThresh = nullptr;
    std::atomic<float>* redRatio = nullptr;
    std::atomic<float>* redAtk = nullptr;
    std::atomic<float>* redRel = nullptr;
    std::atomic<float>* redMakeup = nullptr;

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

    std::atomic<float>* optoGain = nullptr;
    std::atomic<float>* optoPeak = nullptr;
    std::atomic<float>* optoLimit = nullptr;
    std::atomic<float>* optoEmph = nullptr;

    std::atomic<float>* compMix = nullptr;
    std::atomic<float>* compScHpf = nullptr;

    std::atomic<float>* satType = nullptr;
    std::atomic<float>* satDrive = nullptr;
    std::atomic<float>* satTone = nullptr;
    std::atomic<float>* satSibSafe = nullptr;
    std::atomic<float>* satMix = nullptr;
    std::atomic<float>* satOut = nullptr;

    std::array<std::atomic<float>*, 10> geqBands {};
    std::atomic<float>* geqPropQ = nullptr;
    std::atomic<float>* geqHpf = nullptr;
    std::atomic<float>* geqLpf = nullptr;
    std::atomic<float>* geqOut = nullptr;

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

    std::atomic<float>* tonesModel = nullptr;
    std::atomic<float>* tonesLow = nullptr;
    std::atomic<float>* tonesMid = nullptr;
    std::atomic<float>* tonesHigh = nullptr;
    std::atomic<float>* tonesPresence = nullptr;
    std::atomic<float>* tonesVolume = nullptr;

    std::atomic<float>* rfGain = nullptr;
    std::atomic<float>* rfLowFreq = nullptr;
    std::atomic<float>* rfLowGain = nullptr;
    std::atomic<float>* rfMidFreq = nullptr;
    std::atomic<float>* rfMidGain = nullptr;
    std::atomic<float>* rfHighGain = nullptr;
    std::atomic<float>* rfHpfOn = nullptr;
    std::atomic<float>* rfHpfFreq = nullptr;

    std::atomic<float>* weftGain = nullptr;
    std::atomic<float>* weftHpf = nullptr;
    std::atomic<float>* weftLpf = nullptr;
    std::atomic<float>* weftLowFreq = nullptr;
    std::atomic<float>* weftLow = nullptr;
    std::atomic<float>* weftLmfFreq = nullptr;
    std::atomic<float>* weftLmf = nullptr;
    std::atomic<float>* weftHmfFreq = nullptr;
    std::atomic<float>* weftHmf = nullptr;
    std::atomic<float>* weftHighFreq = nullptr;
    std::atomic<float>* weftHigh = nullptr;

    std::atomic<float>* deskAmount = nullptr;
    std::atomic<float>* deskStyle = nullptr;

    std::atomic<float>* tapeDrive = nullptr;
    std::atomic<float>* tapeComp = nullptr;
    std::atomic<float>* tapeTone = nullptr;
    std::atomic<float>* tapeAge = nullptr;
    std::atomic<float>* tapeMix = nullptr;
    std::atomic<float>* tapeVolume = nullptr;
    std::atomic<float>* tapeType = nullptr;
    std::atomic<float>* tapeOption = nullptr;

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

        tsWeight = get ("tsWeight");
        tsBody = get ("tsBody");
        tsPresence = get ("tsPresence");
        tsAir = get ("tsAir");
        tsAirFreq = get ("tsAirFreq");
        tsOut = get ("tsOut");

        dsFreq = get ("dsFreq");
        dsSens = get ("dsSens");
        dsRange = get ("dsRange");
        dsBell = get ("dsBell");
        dsListen = get ("dsListen");

        platThresh = get ("platThresh"); platRatio = get ("platRatio"); platKnee = get ("platKnee");
        platAtk = get ("platAtk"); platRel = get ("platRel"); platAuto = get ("platAuto"); platMakeup = get ("platMakeup");

        redThresh = get ("redThresh"); redRatio = get ("redRatio");
        redAtk = get ("redAtk"); redRel = get ("redRel"); redMakeup = get ("redMakeup");

        c160Thresh = get ("c160Thresh"); c160Ratio = get ("c160Ratio");
        c160Out = get ("c160Out"); c160OverEasy = get ("c160OverEasy");

        busThresh = get ("busThresh"); busAtk = get ("busAtk"); busRel = get ("busRel");
        busRatio = get ("busRatio"); busMakeup = get ("busMakeup");

        fetIn = get ("fetIn"); fetOut = get ("fetOut");
        fetAtk = get ("fetAtk"); fetRel = get ("fetRel"); fetRatio = get ("fetRatio");

        optoGain = get ("optoGain"); optoPeak = get ("optoPeak");
        optoLimit = get ("optoLimit"); optoEmph = get ("optoEmph");
        compMix = get ("compMix"); compScHpf = get ("compScHpf");

        satType = get ("satType");
        satDrive = get ("satDrive");
        satTone = get ("satTone");
        satSibSafe = get ("satSibSafe");
        satMix = get ("satMix");
        satOut = get ("satOut");

        for (int b = 0; b < 10; ++b)
        {
            const auto suffix = "geqB" + juce::String (b);
            geqBands[(size_t) b] = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIdx, suffix.toRawUTF8()));
        }
        geqPropQ = get ("geqPropQ");
        geqHpf = get ("geqHpf");
        geqLpf = get ("geqLpf");
        geqOut = get ("geqOut");

        gateStyle = get ("gateStyle"); gateThresh = get ("gateThresh"); gateRatio = get ("gateRatio");
        gateRange = get ("gateRange"); gateKnee = get ("gateKnee"); gateAttack = get ("gateAttack");
        gateHold = get ("gateHold"); gateRelease = get ("gateRelease"); gateLaOn = get ("gateLaOn");
        gateLookahead = get ("gateLookahead"); gateScHpf = get ("gateScHpf"); gateScLpf = get ("gateScLpf");
        gateAudition = get ("gateAudition");

        tonesModel = get ("tonesModel"); tonesLow = get ("tonesLow"); tonesMid = get ("tonesMid");
        tonesHigh = get ("tonesHigh"); tonesPresence = get ("tonesPresence"); tonesVolume = get ("tonesVolume");

        rfGain = get ("rfGain"); rfLowFreq = get ("rfLowFreq"); rfLowGain = get ("rfLowGain");
        rfMidFreq = get ("rfMidFreq"); rfMidGain = get ("rfMidGain"); rfHighGain = get ("rfHighGain");
        rfHpfOn = get ("rfHpfOn"); rfHpfFreq = get ("rfHpfFreq");

        weftGain = get ("weftGain"); weftHpf = get ("weftHpf"); weftLpf = get ("weftLpf");
        weftLowFreq = get ("weftLowFreq"); weftLow = get ("weftLow");
        weftLmfFreq = get ("weftLmfFreq"); weftLmf = get ("weftLmf");
        weftHmfFreq = get ("weftHmfFreq"); weftHmf = get ("weftHmf");
        weftHighFreq = get ("weftHighFreq"); weftHigh = get ("weftHigh");

        deskAmount = get ("deskAmount"); deskStyle = get ("deskStyle");

        tapeDrive = get ("tapeDrive"); tapeComp = get ("tapeComp"); tapeTone = get ("tapeTone");
        tapeAge = get ("tapeAge"); tapeMix = get ("tapeMix"); tapeVolume = get ("tapeVolume");
        tapeType = get ("tapeType"); tapeOption = get ("tapeOption");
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
        lookaheadHostSamples = (int) std::round (NoiseGateModule::lookaheadLatencySeconds * spec.sampleRate / (double) oversampleFactor);
        // Sized for the 4x worst case once, so oversampling switches (on the audio thread) never allocate.
        lookaheadRing.setSize (2, NoiseGateModule::maxDelayRing, false, false, true);
        lookaheadRing.clear();
        lookaheadMask = NoiseGateModule::maxDelayRing - 1;
        lookaheadWrite = 0;
        lookaheadDelay = 0;
        lookaheadSidechain.setSize (2, (int) spec.maximumBlockSize / oversampleFactor * 4, false, false, true);
        visualEq.prepare (spec);
        toneShaper.prepare (spec);
        deEsser.prepare (spec);
        platComp.prepare (spec);
        redVca.prepare (spec);
        classic160.prepare (spec);
        busVca.prepare (spec);
        blackFet.prepare (spec);
        silverFet.prepare (spec);
        opto2A.prepare (spec);
        opto3A.prepare (spec);
        saturation.prepare (spec);
        graphicEq.prepare (spec);
        noiseGate.prepare (spec);
        tones.prepare (spec);
        redface.prepare (spec);
        weftline.prepare (spec);
        desk.prepare (spec);
        tape.prepare (spec);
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
        toneShaper.reset();
        deEsser.reset();
        platComp.reset();
        redVca.reset();
        classic160.reset();
        busVca.reset();
        blackFet.reset();
        silverFet.reset();
        opto2A.reset();
        opto3A.reset();
        saturation.reset();
        graphicEq.reset();
        noiseGate.reset();
        tones.reset();
        redface.reset();
        weftline.reset();
        desk.reset();
        tape.reset();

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

        const bool wantsRta = (activeType == VoxalistRack::ModuleType::visualEq
                            || activeType == VoxalistRack::ModuleType::graphicEq);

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

    // Curve EQ band solo, set from the editor (monitoring only: not a parameter).
    std::atomic<int> curveEqSolo { -1 };

    // Gate Lookahead = a fixed 10 ms audio delay (Pro-G). The engine applies it while the rack
    // is faded out, so the latency it reports always matches the audio.
    int desiredLookaheadHost() const noexcept
    {
        return readRequestedType() == VoxalistRack::ModuleType::noiseGate && load (params.gateLaOn) >= 0.5f
             ? lookaheadHostSamples : 0;
    }

    int lookaheadHost() const noexcept { return lookaheadDelay / oversampleFactor; }

    void setLookaheadHost (int hostSamples)
    {
        lookaheadDelay = juce::jlimit (0, lookaheadMask, hostSamples * oversampleFactor);
        lookaheadRing.clear();
        lookaheadWrite = 0;
        noiseGate.setLookaheadDelay (lookaheadDelay);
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
            case MT::toneShaper: toneShaper.reset(); break;
            case MT::deEsser:    deEsser.reset(); break;
            case MT::platComp:   platComp.reset(); break;
            case MT::redVca:     redVca.reset(); break;
            case MT::classic160: classic160.reset(); break;
            case MT::busVca:     busVca.reset(); break;
            case MT::blackFet:   blackFet.reset(); break;
            case MT::silverFet:  silverFet.reset(); break;
            case MT::opto2A:     opto2A.reset(); break;
            case MT::opto3A:     opto3A.reset(); break;
            case MT::saturation: saturation.reset(); break;
            case MT::graphicEq:  graphicEq.reset(); break;
            case MT::noiseGate:  noiseGate.reset(); break;
            case MT::tones:      tones.reset(); break;
            case MT::redface:    redface.reset(); break;
            case MT::weftline:   weftline.reset(); break;
            case MT::desk:       desk.reset(); break;
            case MT::tape:       tape.reset(); break;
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

            case MT::toneShaper:
                toneShaper.setParameters (glide (params.tsWeight), glide (params.tsBody),
                                          glide (params.tsPresence), glide (params.tsAir),
                                          juce::roundToInt (load (params.tsAirFreq, 2.0f)),
                                          glide (params.tsOut));
                break;

            case MT::deEsser:
                deEsser.setParameters (glide (params.dsFreq, 6500.0f), glide (params.dsSens, 50.0f),
                                       glide (params.dsRange, 8.0f), load (params.dsBell) >= 0.5f,
                                       load (params.dsListen) >= 0.5f);
                break;

            case MT::platComp:
                platComp.setParameters (glide (params.platThresh, -20.0f), glide (params.platRatio, 3.0f),
                                        glide (params.platKnee, 0.5f), glide (params.platAtk, 10.0f),
                                        glide (params.platRel, 120.0f), load (params.platAuto, 1.0f) >= 0.5f,
                                        glide (params.platMakeup, 0.0f));
                platComp.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::redVca:
                redVca.setParameters (glide (params.redThresh, -20.0f), glide (params.redRatio, 3.0f),
                                      glide (params.redAtk, 6.0f), glide (params.redRel, 0.35f),
                                      glide (params.redMakeup, 2.0f));
                redVca.setSidechainHighPass (glide (params.compScHpf, 20.0f));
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
                blackFet.setParameters (glide (params.fetIn), glide (params.fetOut),
                                        glide (params.fetAtk, 4.5f), glide (params.fetRel, 5.5f),
                                        juce::roundToInt (load (params.fetRatio)));
                blackFet.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::silverFet:
                silverFet.setParameters (glide (params.fetIn), glide (params.fetOut),
                                         glide (params.fetAtk, 4.5f), glide (params.fetRel, 5.5f),
                                         juce::roundToInt (load (params.fetRatio)));
                silverFet.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::opto2A:
                opto2A.setParameters (glide (params.optoGain, 35.0f), glide (params.optoPeak, 34.0f),
                                      load (params.optoLimit) >= 0.5f, glide (params.optoEmph, 35.0f));
                opto2A.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::opto3A:
                opto3A.setParameters (glide (params.optoGain, 35.0f), glide (params.optoPeak, 34.0f),
                                      load (params.optoLimit) >= 0.5f, glide (params.optoEmph, 35.0f));
                opto3A.setSidechainHighPass (glide (params.compScHpf, 20.0f));
                break;

            case MT::saturation:
                saturation.setParameters (juce::roundToInt (load (params.satType)),
                                          glide (params.satDrive, 25.0f), glide (params.satTone),
                                          glide (params.satSibSafe, 65.0f), glide (params.satMix, 50.0f),
                                          glide (params.satOut));
                break;

            case MT::graphicEq:
            {
                std::array<float, 10> gains {};
                for (int b = 0; b < 10; ++b)
                {
                    gains[(size_t) b] = glide (params.geqBands[(size_t) b]);
                }
                graphicEq.setParameters (gains, load (params.geqPropQ, 1.0f) >= 0.5f,
                                         glide (params.geqHpf, 60.0f), glide (params.geqLpf, 20000.0f),
                                         glide (params.geqOut));
                break;
            }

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

            case MT::tones:
                tones.setParameters (glide (params.tonesLow), glide (params.tonesMid), glide (params.tonesHigh),
                                     glide (params.tonesPresence), glide (params.tonesVolume),
                                     juce::roundToInt (load (params.tonesModel)));
                break;

            case MT::redface:
                redface.setParameters (glide (params.rfGain), juce::roundToInt (load (params.rfLowFreq, 1.0f)),
                                       glide (params.rfLowGain), juce::roundToInt (load (params.rfMidFreq, 2.0f)),
                                       glide (params.rfMidGain), glide (params.rfHighGain),
                                       juce::roundToInt (load (params.rfHpfFreq)), load (params.rfHpfOn) >= 0.5f);
                break;

            case MT::weftline:
                weftline.setParameters (glide (params.weftGain), glide (params.weftHpf, 20.0f), glide (params.weftLpf, 20000.0f),
                                        glide (params.weftLowFreq, 134.0f), glide (params.weftLow),
                                        glide (params.weftLmfFreq, 632.0f), glide (params.weftLmf),
                                        glide (params.weftHmfFreq, 2000.0f), glide (params.weftHmf),
                                        glide (params.weftHighFreq, 5745.0f), glide (params.weftHigh));
                break;

            case MT::desk:
                // Threadline's DeskNode: three stops, exponent 1.5 / 2.25 / 3.0.
                desk.setParameters (glide (params.deskAmount, 35.0f), 1.5f + 0.75f * load (params.deskStyle, 1.0f));
                break;

            case MT::tape:
                tape.setParameters (glide (params.tapeDrive, 50.0f), glide (params.tapeComp), glide (params.tapeTone, 60.0f),
                                    glide (params.tapeAge), glide (params.tapeMix, 100.0f), glide (params.tapeVolume, 100.0f),
                                    juce::roundToInt (load (params.tapeType)), load (params.tapeOption) >= 0.5f);
                break;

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
            case MT::toneShaper: toneShaper.process (buffer); break;
            case MT::deEsser:    deEsser.process (buffer); break;
            case MT::platComp:   platComp.process (buffer, currentKey, chunkStart); break;
            case MT::redVca:     redVca.process (buffer, currentKey, chunkStart); break;
            case MT::classic160: classic160.process (buffer, currentKey, chunkStart); break;
            case MT::busVca:     busVca.process (buffer, currentKey, chunkStart); break;
            case MT::blackFet:   blackFet.process (buffer, currentKey, chunkStart); break;
            case MT::silverFet:  silverFet.process (buffer, currentKey, chunkStart); break;
            case MT::opto2A:     opto2A.process (buffer, currentKey, chunkStart); break;
            case MT::opto3A:     opto3A.process (buffer, currentKey, chunkStart); break;
            case MT::saturation: saturation.process (buffer); break;
            case MT::graphicEq:  graphicEq.process (buffer); break;
            case MT::noiseGate:
                noiseGate.process (buffer, currentKey != nullptr ? currentKey
                                         : lookaheadDelay > 0 ? lookaheadSidechain.getArrayOfReadPointers() : nullptr, chunkStart);
                break;
            case MT::tones:      tones.process (buffer); break;
            case MT::redface:    redface.process (buffer); break;
            case MT::weftline:   weftline.process (buffer); break;
            case MT::desk:       desk.process (buffer); break;
            case MT::tape:       tape.process (buffer); break;
            case MT::empty:
            case MT::count:      break;
        }
    }

    float readActiveMeterDb() const noexcept
    {
        using MT = VoxalistRack::ModuleType;
        switch (activeType)
        {
            case MT::visualEq:   return 0.0f;
            case MT::toneShaper: return 0.0f;
            case MT::deEsser:    return deEsser.getGainReductionDb();
            case MT::platComp:   return platComp.getGainReductionDb();
            case MT::redVca:     return redVca.getGainReductionDb();
            case MT::classic160: return classic160.getGainReductionDb();
            case MT::busVca:     return busVca.getGainReductionDb();
            case MT::blackFet:   return blackFet.getGainReductionDb();
            case MT::silverFet:  return silverFet.getGainReductionDb();
            case MT::opto2A:     return opto2A.getGainReductionDb();
            case MT::opto3A:     return opto3A.getGainReductionDb();
            case MT::saturation: return 0.0f;
            case MT::graphicEq:  return 0.0f;
            case MT::noiseGate:  return noiseGate.getGainReductionDb();
            case MT::tones:
            case MT::redface:
            case MT::weftline:
            case MT::desk:
            case MT::tape:       return 0.0f;
            case MT::empty:
            case MT::count:      break;
        }
        return 0.0f;
    }

    SlotParamPointers params;
    VisualEQModule visualEq;
    ToneShaperModule toneShaper;
    DeEsserModule deEsser;
    PlatinumCompModule platComp;
    StudioVcaModule redVca;
    ClassicVcaModule classic160;
    VintageBusVcaModule busVca;
    FetCompressorModule blackFet { FetCompressorModule::Variant::blackfaceRevE };
    FetCompressorModule silverFet { FetCompressorModule::Variant::silverfaceRevF };
    OptoCompressorModule opto2A { OptoCompressorModule::Variant::tube2A };
    OptoCompressorModule opto3A { OptoCompressorModule::Variant::solid3A };
    SaturationModule saturation;
    GraphicEQModule graphicEq;
    NoiseGateModule noiseGate;
    TonesModule tones;
    ChannelEQModule redface;
    WeftlineModule weftline;
    DeskModule desk;
    TapeModule tape;
    PrePostSpectrumFifo slotSpectrumFifo;
    int fifoSubsample = 0;

    VoxalistRack::ModuleType activeType = VoxalistRack::ModuleType::empty;
    int oversampleFactor = 1;
    bool swapFadingOut = false, wasRunningActive = false;
    juce::SmoothedValue<float> bypassBlend { 0.0f }, swapBlend { 1.0f }, mixBlend { 1.0f };
    std::atomic<float> meterValueDb { 0.0f };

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
            // silence, which stereo-linked detectors (160, Bus VCA) and Weftline's crosstalk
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
            const auto masterGain = outGainSmoothed.getNextValue() * qualityFadeSmoothed.getNextValue();

            // Safety ceiling: zero-latency stereo-linked peak limiter (instant attack, 50 ms
            // release, as Threadline's output stage). Exact unity below the ceiling and
            // |y| <= ceiling guaranteed, with no waveshaper harmonics to alias. Switching it
            // off (or bypassing) releases any held reduction over the same 50 ms.
            float needed = 1.0f;
            if (ceilingEnabled)
            {
                float framePeak = 0.0f;
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    framePeak = juce::jmax (framePeak, std::abs (buffer.getSample (ch, i) * masterGain));
                }
                needed = framePeak > ceilingLinear ? ceilingLinear / framePeak : 1.0f;
            }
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

    // Curve EQ band solo per slot (-1 = off). Monitoring state: never saved or automated.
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

    const NoiseGateModule::History* getSlotGateHistory (int slotIndex) const noexcept
    {
        return slotIndex >= 0 && slotIndex < VoxalistRack::numSlots ? &slots[(size_t) slotIndex].getGateHistory() : nullptr;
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

    int readOversamplingMode() const noexcept
    {
        if (oversamplingParam == nullptr)
        {
            return 1;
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

    int activeOversamplingMode = 1, pendingOversamplingMode = 1;
    bool qualitySwitching = false;
    float lufsCoeff = 0.001f, inMeanSquare = 1.0e-10f, lufsMeanSquare = 1.0e-10f;
    float inEnvL = 0.0f, inEnvR = 0.0f, outEnvL = 0.0f, outEnvR = 0.0f;
    static constexpr float ceilingLinear = 0.98855f; // -0.1 dBFS sample peak
    float ceilingGain = 1.0f, ceilingRelease = 0.0005f;

    juce::SmoothedValue<float> inGainSmoothed { 1.0f }, outGainSmoothed { 1.0f };
    juce::SmoothedValue<float> qualityFadeSmoothed { 1.0f };

    std::atomic<float> inPeakL { 0.0f }, inPeakR { 0.0f }, outPeakL { 0.0f }, outPeakR { 0.0f };
    std::atomic<float> inputRmsDb { -90.0f }, outputRmsDb { -90.0f };
    std::atomic<int> reportedLatencySamples { 0 };
};
