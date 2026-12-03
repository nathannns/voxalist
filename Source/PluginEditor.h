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
    bool keyPressed (const juce::KeyPress&) override;

    void refreshAllRackCards (bool forceRebuild = false);
    // EQ and Gate open a full-size view over the rack.
    void openExpanded (int slotIndex);
    void closeExpanded();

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

    // Bar control in the preset-card style: knob on the left, title and live value on the right.
    class BarKnob final : public juce::Component
    {
    public:
        BarKnob (juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId, juce::String titleText, juce::Colour arc)
            : title (std::move (titleText)), param (apvts.getParameter (paramId))
        {
            slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            slider.setScrollWheelEnabled (false);
            slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            slider.setColour (juce::Slider::rotarySliderOutlineColourId, VoxalistColours::textCream.withAlpha (0.18f));
            slider.setColour (juce::Slider::rotarySliderFillColourId, arc);
            slider.onValueChange = [this] { repaint(); };
            addAndMakeVisible (slider);
            attachment = attachControlWithReset (apvts, paramId, slider);
        }

        void resized() override { slider.setBounds (getLocalBounds().removeFromLeft (getHeight())); }

        void paint (juce::Graphics& g) override
        {
            auto text = getLocalBounds().withTrimmedLeft (getHeight() + 8);
            g.setColour (VoxalistColours::textMuted);
            g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
            g.drawText (title, text.removeFromTop (getHeight() / 2), juce::Justification::bottomLeft, false);
            g.setColour (VoxalistColours::textCream);
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            g.drawText (param != nullptr ? param->getCurrentValueAsText() : juce::String(), text, juce::Justification::topLeft, false);
        }

    private:
        juce::String title;
        juce::RangedAudioParameter* param = nullptr;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    // Header Mix: a bare white knob with "MIX" under it; the label shows the value while the
    // knob is hovered or dragged.
    class MixKnob final : public juce::Component
    {
    public:
        MixKnob (juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId)
            : param (apvts.getParameter (paramId))
        {
            slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            slider.setScrollWheelEnabled (false);
            slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
            slider.setColour (juce::Slider::rotarySliderOutlineColourId, VoxalistColours::textCream.withAlpha (0.18f));
            slider.setColour (juce::Slider::rotarySliderFillColourId, VoxalistColours::textCream);
            slider.onValueChange = slider.onDragStart = slider.onDragEnd = [this] { repaint(); };
            slider.addMouseListener (this, false);
            addAndMakeVisible (slider);
            attachment = attachControlWithReset (apvts, paramId, slider);
        }

        ~MixKnob() override { slider.removeMouseListener (this); }

        void resized() override { slider.setBounds (getLocalBounds().withTrimmedBottom (labelHeight)); }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }

        void paint (juce::Graphics& g) override
        {
            const bool showValue = slider.isMouseOverOrDragging() && param != nullptr;
            g.setColour (showValue ? VoxalistColours::textCream : VoxalistColours::textMuted);
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText (showValue ? param->getCurrentValueAsText() : juce::String ("MIX"),
                        getLocalBounds().removeFromBottom (labelHeight), juce::Justification::centred, false);
        }

    private:
        static constexpr int labelHeight = 13;
        juce::RangedAudioParameter* param = nullptr;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    // Threadline-style "+" on the seam between two cards: invisible until hovered (or reached
    // by keyboard); inserts an effect at that point of the chain.
    class InsertModuleButton final : public juce::Button
    {
    public:
        InsertModuleButton() : juce::Button ("Insert effect here")
        {
            setTooltip ("Insert an effect here");
            setWantsKeyboardFocus (true);
            setMouseClickGrabsKeyboardFocus (false);
            setAlwaysOnTop (true); // straddles the seam, above both neighbours
        }

        void mouseEnter (const juce::MouseEvent& e) override { juce::Button::mouseEnter (e); hovering = true; repaint(); }
        void mouseExit (const juce::MouseEvent& e) override  { juce::Button::mouseExit (e); hovering = false; repaint(); }

        void paintButton (juce::Graphics& g, bool, bool down) override
        {
            const bool focused = hasKeyboardFocus (false);
            if (! hovering && ! down && ! focused && VoxalistMenus::activeAnchor != this)
                return;
            const auto c = getLocalBounds().toFloat().getCentre();
            const auto dot = juce::Rectangle<float> (20.0f, 20.0f).withCentre (c);
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillEllipse (dot.translated (0.0f, 1.5f));
            g.setColour (down ? VoxalistColours::textMuted : VoxalistColours::textCream);
            g.fillEllipse (dot);
            g.setColour (VoxalistColours::cobaltBrand);
            constexpr float r = 5.5f;
            g.drawLine (c.x - r, c.y, c.x + r, c.y, 2.2f);
            g.drawLine (c.x, c.y - r, c.x, c.y + r, 2.2f);
            if (focused)
            {
                g.setColour (VoxalistColours::textCream.withAlpha (0.82f));
                g.drawEllipse (dot.expanded (2.5f), 1.4f);
            }
        }

    private:
        bool hovering = false;
    };

    void timerCallback() override;
    void paintSidechainStatus (juce::Graphics& g);
    void showPresetMenu();
    void refreshPresetList();
    void afterPresetLoad();
    void exportCurrentPreset();
    void importPresetFromFile();
    void showPresetFolder();
    void layoutRackCards();
    std::vector<int> filledSlots() const; // slots holding an effect, in chain order
    void reorderRack (const std::vector<int>& chain); // chain = filled slots in their new order
    juce::Rectangle<int> getRackArea() const noexcept;
    juce::Rectangle<int> getMasterIoArea() const noexcept;

    VoxalistAudioProcessor& audioProcessor;
    VoxalistLookAndFeel lookAndFeel;
    LogoButton logoButton;
    AboutPanel aboutPanel;

    // --- Preset bar, ported from Threadline: Prev/Next | editable name + list |
    //     Add (new) / Save (overwrite current) / Delete | power. Oversampling lives in the bottom bar. ---
    static constexpr int headerHeight = 60;
    juce::Rectangle<int> presetCardBounds;
    std::array<int, 5> presetCardDividerXs {};
    juce::ComboBox presetBox;
    PresetIconButton prevPresetButton { "Previous preset", PresetIconButton::Icon::previous };
    PresetIconButton nextPresetButton { "Next preset", PresetIconButton::Icon::next };
    PresetIconButton presetDropdownButton { "Preset list", PresetIconButton::Icon::list };
    PresetIconButton addPresetButton { "New preset", PresetIconButton::Icon::add };
    PresetIconButton savePresetButton { "Save preset", PresetIconButton::Icon::save };
    PresetIconButton deletePresetButton { "Delete preset", PresetIconButton::Icon::remove };

    // Undo/Redo and A/B compare cells of the preset card.
    PresetIconButton undoButton { "Undo", PresetIconButton::Icon::undo };
    PresetIconButton redoButton { "Redo", PresetIconButton::Icon::redo };
    RackToggleButton sideAButton { "A", VoxalistColours::textCream }, sideBButton { "B", VoxalistColours::textCream };
    PresetIconButton copySideButton { "Copy A to B", PresetIconButton::Icon::copy };
    void afterEditRestore();

    // Every mouse press/release anywhere in the editor closes one undo step.
    struct GestureCommitter final : public juce::MouseListener
    {
        explicit GestureCommitter (EditSession& s) : session (s) {}
        void mouseDown (const juce::MouseEvent&) override { session.commit(); }
        void mouseUp (const juce::MouseEvent&) override { session.commit(); }
        EditSession& session;
    };
    GestureCommitter gestureCommitter;
    // Kept alive as a member: FileChooser::launchAsync() needs it to outlive the call.
    std::unique_ptr<juce::FileChooser> presetFileChooser;
    juce::String shownPresetName; // what the bar last showed, to follow host program changes

    std::unique_ptr<SegmentedChoicePills> oversamplingPills;

    // Global dry/wet, between the logo and the preset card.
    MixKnob mixKnob;

    // Bottom bar (Threadline-style settings bar): global sidechain source, key gain, key meter.
    static constexpr int bottomBarHeight = 48;
    juce::Rectangle<int> bottomCardBounds, scMeterBounds, scStatusBounds, sidechainLabelBounds, oversamplingLabelBounds;
    std::array<int, 4> bottomCardDividerXs {};
    std::unique_ptr<SegmentedChoicePills> scSourcePills;
    BarKnob scGainKnob;
    PowerRingButton masterPowerButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> masterPowerAttach;
    MuteButton masterMuteButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> masterMuteAttach;

    MasterIoSection masterIoSection;

    // The chain scrolls sideways once it is wider than nine 1x cards. Only filled slots show,
    // followed by one empty "add" card while the rack has room.
    static constexpr int rackSeam = 0, rackLeadIn = 12; // cards sit flush (no gap); room for the first "+"
    juce::Viewport rackViewport;
    juce::Component rackContent;
    std::array<std::unique_ptr<RackModuleCard>, VoxalistRack::numSlots> rackCards;
    std::array<InsertModuleButton, VoxalistRack::numSlots> insertButtons; // [k] inserts before chain position k
    std::array<int, VoxalistRack::numSlots> cachedSlotWeights {};

    // Rockalizer-style live horizontal card-sliding state.
    int draggedSlot = -1;
    int dragGrabOffset = 0;
    int dragCurrentX = 0;
    std::vector<int> dragOrder; // filled slots in their order on screen while dragging

    int expandedSlot = -1;
    std::unique_ptr<VisualEQEditor> expandedCurveEq;
    std::unique_ptr<GateExpandedPanel> expandedGate;
    VoxalistRack::ModuleType expandedType = VoxalistRack::ModuleType::empty;
    RackActionButton closeExpandedEqButton { "CLOSE", VoxalistColours::textCream };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoxalistAudioProcessorEditor)
};
