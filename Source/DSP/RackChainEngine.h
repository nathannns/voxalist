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
        noiseGate  = 14, // Threadline 3-band hysteresis + hold Noise Gate
        count      = 15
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
            "Noise Gate"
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

    static constexpr size_t numSlotSuffixes = 87;

    inline const std::array<const char*, numSlotSuffixes>& allSlotSuffixes()
    {
        static const std::array<const char*, numSlotSuffixes> suffixes {{
            "type", "on",
            "veqHpf", "veqHpf24",
            "veqB1F", "veqB1G", "veqB1Q", "veqB1Shelf",
            "veqB2F", "veqB2G", "veqB2Q",
            "veqB3F", "veqB3G", "veqB3Q",
            "veqB4F", "veqB4G", "veqB4Q", "veqB4Shelf",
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
            "gateAmount", "gateHold", "gateDecay"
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
    std::atomic<float>* veqB1F = nullptr;
    std::atomic<float>* veqB1G = nullptr;
    std::atomic<float>* veqB1Q = nullptr;
    std::atomic<float>* veqB1Shelf = nullptr;
    std::atomic<float>* veqB2F = nullptr;
    std::atomic<float>* veqB2G = nullptr;
    std::atomic<float>* veqB2Q = nullptr;
    std::atomic<float>* veqB3F = nullptr;
    std::atomic<float>* veqB3G = nullptr;
    std::atomic<float>* veqB3Q = nullptr;
    std::atomic<float>* veqB4F = nullptr;
    std::atomic<float>* veqB4G = nullptr;
    std::atomic<float>* veqB4Q = nullptr;
    std::atomic<float>* veqB4Shelf = nullptr;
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

    std::atomic<float>* gateAmount = nullptr;
    std::atomic<float>* gateHold = nullptr;
    std::atomic<float>* gateDecay = nullptr;

    void bind (juce::AudioProcessorValueTreeState& apvts, int slotIdx)
    {
        const auto get = [&] (const char* suffix)
        {
            return apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIdx, suffix));
        };

        type = get ("type");
        on = get ("on");

        veqHpf = get ("veqHpf"); veqHpf24 = get ("veqHpf24");
        veqB1F = get ("veqB1F"); veqB1G = get ("veqB1G"); veqB1Q = get ("veqB1Q"); veqB1Shelf = get ("veqB1Shelf");
        veqB2F = get ("veqB2F"); veqB2G = get ("veqB2G"); veqB2Q = get ("veqB2Q");
        veqB3F = get ("veqB3F"); veqB3G = get ("veqB3G"); veqB3Q = get ("veqB3Q");
        veqB4F = get ("veqB4F"); veqB4G = get ("veqB4G"); veqB4Q = get ("veqB4Q"); veqB4Shelf = get ("veqB4Shelf");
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

        gateAmount = get ("gateAmount");
        gateHold = get ("gateHold");
        gateDecay = get ("gateDecay");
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
        slotSpectrumFifo.clear();
        fifoSubsample = 0;

        bypassBlend.reset (spec.sampleRate, 0.015);
        swapBlend.reset (spec.sampleRate, 0.010);
        mixBlend.reset (spec.sampleRate, 0.020);
        reset();
    }

    void reset()
    {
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

        const auto reqType = readRequestedType();
        const auto enabled = params.on != nullptr && params.on->load (std::memory_order_relaxed) >= 0.5f;
        activeType = reqType;
        swapFadingOut = false;
        bypassBlend.setCurrentAndTargetValue ((enabled && activeType != VoxalistRack::ModuleType::empty) ? 1.0f : 0.0f);
        swapBlend.setCurrentAndTargetValue (1.0f);
        mixBlend.setCurrentAndTargetValue (readMixTarget());
        meterValueDb.store (0.0f, std::memory_order_relaxed);
    }

    void process (juce::AudioBuffer<float>& buffer, juce::AudioBuffer<float>& dryScratch, bool forceBypass)
    {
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

        runActiveModule (buffer);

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

    void resetActiveModule()
    {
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
            case MT::empty:
            case MT::count:      break;
        }
    }

    void updateActiveModuleParameters()
    {
        using MT = VoxalistRack::ModuleType;
        switch (activeType)
        {
            case MT::visualEq:
            {
                VisualEQModule::Parameters vp;
                vp.hpfHz = load (params.veqHpf, 75.0f);
                vp.hpf24dB = load (params.veqHpf24, 1.0f) >= 0.5f;
                vp.b1Freq = load (params.veqB1F, 110.0f);
                vp.b1GainDb = load (params.veqB1G, 0.0f);
                vp.b1Q = load (params.veqB1Q, 0.75f);
                vp.b1Shelf = load (params.veqB1Shelf, 1.0f) >= 0.5f;
                vp.b2Freq = load (params.veqB2F, 320.0f);
                vp.b2GainDb = load (params.veqB2G, 0.0f);
                vp.b2Q = load (params.veqB2Q, 1.40f);
                vp.b3Freq = load (params.veqB3F, 2800.0f);
                vp.b3GainDb = load (params.veqB3G, 0.0f);
                vp.b3Q = load (params.veqB3Q, 1.20f);
                vp.b4Freq = load (params.veqB4F, 10000.0f);
                vp.b4GainDb = load (params.veqB4G, 0.0f);
                vp.b4Q = load (params.veqB4Q, 0.75f);
                vp.b4Shelf = load (params.veqB4Shelf, 1.0f) >= 0.5f;
                vp.lpfHz = load (params.veqLpf, 20000.0f);
                vp.lpf24dB = load (params.veqLpf24, 0.0f) >= 0.5f;
                vp.outputDb = load (params.veqOut, 0.0f);
                visualEq.setParameters (vp);
                break;
            }

            case MT::toneShaper:
                toneShaper.setParameters (load (params.tsWeight), load (params.tsBody),
                                          load (params.tsPresence), load (params.tsAir),
                                          juce::roundToInt (load (params.tsAirFreq, 2.0f)),
                                          load (params.tsOut));
                break;

            case MT::deEsser:
                deEsser.setParameters (load (params.dsFreq, 6500.0f), load (params.dsSens, 50.0f),
                                       load (params.dsRange, 8.0f), load (params.dsBell) >= 0.5f,
                                       load (params.dsListen) >= 0.5f);
                break;

            case MT::platComp:
                platComp.setParameters (load (params.platThresh, -20.0f), load (params.platRatio, 3.0f),
                                        load (params.platKnee, 0.5f), load (params.platAtk, 10.0f),
                                        load (params.platRel, 120.0f), load (params.platAuto, 1.0f) >= 0.5f,
                                        load (params.platMakeup, 0.0f));
                platComp.setSidechainHighPass (load (params.compScHpf, 20.0f));
                break;

            case MT::redVca:
                redVca.setParameters (load (params.redThresh, -20.0f), load (params.redRatio, 3.0f),
                                      load (params.redAtk, 6.0f), load (params.redRel, 0.35f),
                                      load (params.redMakeup, 2.0f));
                redVca.setSidechainHighPass (load (params.compScHpf, 20.0f));
                break;

            case MT::classic160:
                classic160.setParameters (load (params.c160Thresh, -20.0f), load (params.c160Ratio, 4.0f),
                                          load (params.c160Out, 2.0f), load (params.c160OverEasy, 1.0f) >= 0.5f);
                classic160.setSidechainHighPass (load (params.compScHpf, 20.0f));
                break;

            case MT::busVca:
                busVca.setParameters (load (params.busThresh, -18.0f),
                                      juce::roundToInt (load (params.busAtk, 3.0f)),
                                      juce::roundToInt (load (params.busRel, 4.0f)),
                                      juce::roundToInt (load (params.busRatio, 1.0f)),
                                      load (params.busMakeup, 2.0f));
                busVca.setSidechainHighPass (load (params.compScHpf, 20.0f));
                break;

            case MT::blackFet:
                blackFet.setParameters (load (params.fetIn), load (params.fetOut),
                                        load (params.fetAtk, 4.5f), load (params.fetRel, 5.5f),
                                        juce::roundToInt (load (params.fetRatio)));
                blackFet.setSidechainHighPass (load (params.compScHpf, 20.0f));
                break;

            case MT::silverFet:
                silverFet.setParameters (load (params.fetIn), load (params.fetOut),
                                         load (params.fetAtk, 4.5f), load (params.fetRel, 5.5f),
                                         juce::roundToInt (load (params.fetRatio)));
                silverFet.setSidechainHighPass (load (params.compScHpf, 20.0f));
                break;

            case MT::opto2A:
                opto2A.setParameters (load (params.optoGain, 35.0f), load (params.optoPeak, 34.0f),
                                      load (params.optoLimit) >= 0.5f, load (params.optoEmph, 35.0f));
                opto2A.setSidechainHighPass (load (params.compScHpf, 20.0f));
                break;

            case MT::opto3A:
                opto3A.setParameters (load (params.optoGain, 35.0f), load (params.optoPeak, 34.0f),
                                      load (params.optoLimit) >= 0.5f, load (params.optoEmph, 35.0f));
                opto3A.setSidechainHighPass (load (params.compScHpf, 20.0f));
                break;

            case MT::saturation:
                saturation.setParameters (juce::roundToInt (load (params.satType)),
                                          load (params.satDrive, 25.0f), load (params.satTone),
                                          load (params.satSibSafe, 65.0f), load (params.satMix, 50.0f),
                                          load (params.satOut));
                break;

            case MT::graphicEq:
            {
                std::array<float, 10> gains {};
                for (int b = 0; b < 10; ++b)
                {
                    gains[(size_t) b] = load (params.geqBands[(size_t) b]);
                }
                graphicEq.setParameters (gains, load (params.geqPropQ, 1.0f) >= 0.5f,
                                         load (params.geqHpf, 60.0f), load (params.geqLpf, 20000.0f),
                                         load (params.geqOut));
                break;
            }

            case MT::noiseGate:
                noiseGate.setParameters (load (params.gateAmount, 35.0f),
                                         load (params.gateHold, 45.0f),
                                         load (params.gateDecay, 420.0f));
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
            case MT::platComp:   platComp.process (buffer); break;
            case MT::redVca:     redVca.process (buffer); break;
            case MT::classic160: classic160.process (buffer); break;
            case MT::busVca:     busVca.process (buffer); break;
            case MT::blackFet:   blackFet.process (buffer); break;
            case MT::silverFet:  silverFet.process (buffer); break;
            case MT::opto2A:     opto2A.process (buffer); break;
            case MT::opto3A:     opto3A.process (buffer); break;
            case MT::saturation: saturation.process (buffer); break;
            case MT::graphicEq:  graphicEq.process (buffer); break;
            case MT::noiseGate:  noiseGate.process (buffer); break;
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
    PrePostSpectrumFifo slotSpectrumFifo;
    int fifoSubsample = 0;

    VoxalistRack::ModuleType activeType = VoxalistRack::ModuleType::empty;
    int oversampleFactor = 1;
    bool swapFadingOut = false, wasRunningActive = false;
    juce::SmoothedValue<float> bypassBlend { 0.0f }, swapBlend { 1.0f }, mixBlend { 1.0f };
    std::atomic<float> meterValueDb { 0.0f };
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
    void process (juce::AudioBuffer<float>& buffer, bool bypassed)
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
        if (requestedOs != activeOversamplingMode && ! qualitySwitching)
        {
            pendingOversamplingMode = requestedOs;
            qualitySwitching = true;
            qualityFadeSmoothed.setTargetValue (0.0f);
        }

        if (qualitySwitching && ! qualityFadeSmoothed.isSmoothing() && qualityFadeSmoothed.getCurrentValue() <= 0.0001f)
        {
            activeOversamplingMode = pendingOversamplingMode;
            if (oversampler2x != nullptr) oversampler2x->reset();
            if (oversampler4x != nullptr) oversampler4x->reset();
            prepareSlotsForMode (activeOversamplingMode);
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

        if (activeOs != nullptr)
        {
            juce::dsp::AudioBlock<float> baseBlock (buffer);
            auto upBlock = activeOs->processSamplesUp (baseBlock);
            const auto upChannels = (int) upBlock.getNumChannels();
            const auto upSamples = (int) upBlock.getNumSamples();

            std::array<float*, 8> channelPtrs {};
            for (int ch = 0; ch < juce::jmin (upChannels, 8); ++ch)
            {
                channelPtrs[(size_t) ch] = upBlock.getChannelPointer ((size_t) ch);
            }
            juce::AudioBuffer<float> upBuffer (channelPtrs.data(), juce::jmin (upChannels, 8), upSamples);

            for (auto& slot : slots)
            {
                slot.process (upBuffer, dryScratch, ! active);
            }

            activeOs->processSamplesDown (baseBlock);
        }
        else
        {
            for (auto& slot : slots)
            {
                slot.process (buffer, dryScratch, ! active);
            }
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
        const auto lat = os != nullptr ? juce::roundToInt (os->getLatencyInSamples()) : 0;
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
