#pragma once

#include <JuceHeader.h>
#include "DSP/RackChainEngine.h"
#include "PresetBank.h"

class VoxalistAudioProcessor final : public juce::AudioProcessor
{
public:
    VoxalistAudioProcessor();
    ~VoxalistAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Voxalist"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.25; }

    int getNumPrograms() override;
    // Host programs are the factory presets; a user preset reports the first one.
    int getCurrentProgram() override { return juce::jmax (0, presetManager.getFactoryIndex()); }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts; }
    const RackChainEngine& getRackEngine() const noexcept { return rackEngine; }
    PresetManager& getPresetManager() noexcept { return presetManager; }
    EditSession& getEditSession() noexcept { return editSession; }

    VoxalistRack::ModuleType getSlotType (int slotIndex) const noexcept;
    void setSlotModuleType (int slotIndex, VoxalistRack::ModuleType newType);
    // Slot dst takes over what slot order[dst] held (every parameter of the slot).
    using SlotOrder = std::array<int, VoxalistRack::numSlots>;
    void applySlotOrder (const SlotOrder& order);
    // Filled slots in rack order, then the empty ones; returns how many are filled.
    int compactOrder (SlotOrder& order) const;
    void moveSlotInRack (int fromSlot, int toSlot);
    // Closes up the rack and puts a fresh module at `position` (0 = first); false when the rack is full.
    bool insertSlot (int position, VoxalistRack::ModuleType type);
    void removeSlot (int slotIndex); // clear, then close the gap
    void clearSlot (int slotIndex);
    void resetSlotParameters (int slotIndex);

    // Curve EQ band solo (headphone button): -1 = off. Cleared whenever the rack changes shape.
    void setCurveEqSolo (int slotIndex, int node) noexcept { rackEngine.setCurveEqSolo (slotIndex, node); }
    int getCurveEqSolo (int slotIndex) const noexcept { return rackEngine.getCurveEqSolo (slotIndex); }
    void clearCurveEqSolos() noexcept { rackEngine.clearCurveEqSolos(); }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    void runRack (juce::AudioBuffer<float>& buffer, bool bypassed);

    juce::AudioProcessorValueTreeState apvts;
    RackChainEngine rackEngine;
    juce::AudioBuffer<float> keyScratch { 2, 0 }; // sidechain copy, sized in prepareToPlay
    juce::AudioBuffer<float> keyView;
    PresetManager presetManager { apvts };
    EditSession editSession { presetManager };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoxalistAudioProcessor)
};
