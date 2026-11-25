#pragma once

#include <JuceHeader.h>
#include <BinaryData.h>
#include "PluginProcessor.h"
#include "UI/VoxalistLookAndFeel.h"
#include "UI/MasterIoSection.h"
#include "UI/RackModuleCard.h"
#include "UI/VisualEQEditor.h"

class VoxalistAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                           private juce::Timer
{
public:
    explicit VoxalistAudioProcessorEditor (VoxalistAudioProcessor&);
    ~VoxalistAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    void refreshAllRackCards (bool forceRebuild = false);
    void openExpandedCurveEq (int slotIndex);
    void closeExpandedCurveEq();

    MasterIoSection& getMasterIoSection() noexcept { return masterIoSection; }
    const MasterIoSection& getMasterIoSection() const noexcept { return masterIoSection; }

private:
    class LogoButton final : public juce::Button
    {
    public:
        LogoButton() : juce::Button ("About Voxalist")
        {
            setWantsKeyboardFocus (true);
            setMouseClickGrabsKeyboardFocus (false);
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            setTooltip ("About Voxalist");
        }

        void setLogo (juce::Image img) { logo = std::move (img); repaint(); }

        void mouseUp (const juce::MouseEvent& e) override
        {
            juce::Button::mouseUp (e);
            giveAwayKeyboardFocus();
        }

        void paintButton (juce::Graphics& g, bool highlighted, bool down) override
        {
            auto b = getLocalBounds().toFloat().reduced (2.0f, 4.0f);
            if (down)
            {
                b.translate (0.0f, 0.8f);
            }
            if (logo.isValid())
            {
                juce::Graphics::ScopedSaveState state (g);
                g.setOpacity (highlighted ? 1.0f : 0.94f);
                g.drawImage (logo, b, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid, false);
            }
            if (hasKeyboardFocus (false))
            {
                g.setColour (VoxalistColours::textCream.withAlpha (0.80f));
                g.drawRect (getLocalBounds().reduced (1), 1);
            }
        }

    private:
        juce::Image logo;
    };

    class AboutPanel final : public juce::Component
    {
    public:
        AboutPanel()
        {
            closeBtn.onClick = [this] { setVisible (false); };
            addAndMakeVisible (closeBtn);
        }

        void setLogo (juce::Image img) { logo = std::move (img); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (! cardRect().contains (e.position))
            {
                setVisible (false);
            }
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (juce::Colour (0xb8040c1c));
            g.fillAll();

            const auto card = cardRect();
            g.setColour (VoxalistColours::cobaltBrand);
            g.fillRect (card);
            g.setColour (VoxalistColours::textCream.withAlpha (0.45f));
            g.drawRect (card, 1.2f);

            if (logo.isValid())
            {
                g.drawImage (logo,
                             card.reduced (78.0f, 28.0f).removeFromTop (104.0f),
                             juce::RectanglePlacement::centred,
                             false);
            }

            g.setColour (VoxalistColours::textCream);
            g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawText ("VOCAL CHAIN FX",
                        juce::Rectangle<float> (card.getX(), card.getY() + 140.0f, card.getWidth(), 18.0f),
                        juce::Justification::centred, false);

            g.setColour (VoxalistColours::textMuted);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("Version " + juce::String (ProjectInfo::versionString) + "   \xc2\xb7   Signal Foundry",
                        juce::Rectangle<float> (card.getX(), card.getY() + 162.0f, card.getWidth(), 20.0f),
                        juce::Justification::centred, false);
        }

        void resized() override
        {
            const auto card = cardRect();
            closeBtn.setBounds (juce::roundToInt (card.getRight() - 68.0f),
                                juce::roundToInt (card.getY() + 12.0f), 54, 24);
        }

    private:
        juce::Rectangle<float> cardRect() const noexcept
        {
            return getLocalBounds().toFloat().withSizeKeepingCentre (420.0f, 206.0f);
        }

        RackActionButton closeBtn { "CLOSE", VoxalistColours::textCream };
        juce::Image logo;
    };

    void timerCallback() override;
    void showPresetMenu();
    void refreshPresetList();
    void afterPresetLoad();
    void exportCurrentPreset();
    void importPresetFromFile();
    void showPresetFolder();
    void layoutRackCards();
    juce::Rectangle<int> getRackArea() const noexcept;
    juce::Rectangle<int> getMasterIoArea() const noexcept;

    VoxalistAudioProcessor& audioProcessor;
    VoxalistLookAndFeel lookAndFeel;
    LogoButton logoButton;
    AboutPanel aboutPanel;

    // --- Preset bar, ported from Threadline: Prev/Next | editable name + list |
    //     Add (new) / Save (overwrite current) / Delete | oversampling | power. ---
    static constexpr int headerHeight = 72;
    juce::Rectangle<int> presetCardBounds;
    std::array<int, 4> presetCardDividerXs {};
    juce::ComboBox presetBox;
    PresetIconButton prevPresetButton { "Previous preset", PresetIconButton::Icon::previous };
    PresetIconButton nextPresetButton { "Next preset", PresetIconButton::Icon::next };
    PresetIconButton presetDropdownButton { "Preset list", PresetIconButton::Icon::list };
    PresetIconButton addPresetButton { "New preset", PresetIconButton::Icon::add };
    PresetIconButton savePresetButton { "Save preset", PresetIconButton::Icon::save };
    PresetIconButton deletePresetButton { "Delete preset", PresetIconButton::Icon::remove };
    // Kept alive as a member: FileChooser::launchAsync() needs it to outlive the call.
    std::unique_ptr<juce::FileChooser> presetFileChooser;
    juce::String shownPresetName; // what the bar last showed, to follow host program changes

    std::unique_ptr<SegmentedChoicePills> oversamplingPills;
    PowerRingButton masterPowerButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> masterPowerAttach;

    MasterIoSection masterIoSection;

    std::array<std::unique_ptr<RackModuleCard>, VoxalistRack::numSlots> rackCards;
    std::array<int, VoxalistRack::numSlots> cachedSlotWeights {};

    // Rockalizer-style live horizontal card-sliding state.
    int draggedSlot = -1;
    int dragGrabOffset = 0;
    int dragCurrentX = 0;
    std::array<int, VoxalistRack::numSlots> visualOrder { 0, 1, 2, 3, 4, 5, 6, 7 };

    int expandedEqSlot = -1;
    std::unique_ptr<VisualEQEditor> expandedCurveEq;
    RackActionButton closeExpandedEqButton { "CLOSE", VoxalistColours::textCream };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoxalistAudioProcessorEditor)
};
