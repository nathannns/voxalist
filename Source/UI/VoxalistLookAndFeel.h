#pragma once

#include <JuceHeader.h>
#include "../DSP/RackChainEngine.h"

namespace VoxalistColours
{
    // Signature Voxalist Cobalt (#0f3473), Warm Studio Ivory (#f6f4f1), and
    // Chalky Matte Pastel channel-strip palette (editorial studio hardware look).
    static const juce::Colour cobaltBrand    { 0xff0f3473 };
    static const juce::Colour background     { 0xff102242 };
    static const juce::Colour headerBar      { 0xff0f3473 };
    static const juce::Colour chainWell      { 0xff0d1d38 };
    static const juce::Colour inspectorCard  { 0xff142c57 };
    static const juce::Colour oledScreen     { 0xff0c1729 };
    static const juce::Colour inkDark        { 0xff142542 }; // Silkscreen cobalt-ink for pastel strips
    static const juce::Colour borderSubtle   { 0xff294a7d };
    static const juce::Colour borderBright   { 0xff466fa8 };
    static const juce::Colour wireIdle       { 0xff2a5196 };
    static const juce::Colour wireActive     { 0xff8ec4f2 };
    static const juce::Colour textCream      { 0xfff6f4f1 };
    static const juce::Colour textMuted      { 0xffbccbe3 };
    static const juce::Colour textDim        { 0xff7590b8 };

    static const juce::Colour eqCyan         { 0xff9ec8f0 };
    static const juce::Colour toneTeal       { 0xff95d9ce };
    static const juce::Colour compAmber      { 0xfff0c98d };
    static const juce::Colour optoGold       { 0xffebd998 };
    static const juce::Colour vcaCoral       { 0xffeba896 };
    static const juce::Colour deEssGreen     { 0xff9ed9b5 };
    static const juce::Colour satViolet      { 0xffcfb2e6 };
    static const juce::Colour dangerRed      { 0xffe87d7d };

    inline juce::Colour accentFor (VoxalistRack::ModuleType type)
    {
        using MT = VoxalistRack::ModuleType;
        switch (type)
        {
            // Soft pastel accents for OLED traces / meter arcs inside dark inset screens.
            case MT::visualEq:   return juce::Colour (0xff9ec4f2);
            case MT::graphicEq:  return juce::Colour (0xff9cd4e8);
            case MT::toneShaper: return juce::Colour (0xff99dbd1);
            case MT::deEsser:    return juce::Colour (0xffa0dbb6);
            case MT::platComp:   return juce::Colour (0xffc5cbe6);
            case MT::redVca:     return juce::Colour (0xffebb0b0);
            case MT::classic160: return juce::Colour (0xffefc2a8);
            case MT::busVca:     return juce::Colour (0xffb0c4de);
            case MT::blackFet:   return juce::Colour (0xffe8c794);
            case MT::silverFet:  return juce::Colour (0xffd6e0ed);
            case MT::opto2A:     return juce::Colour (0xffebd99e);
            case MT::opto3A:     return juce::Colour (0xffedc69d);
            case MT::saturation: return juce::Colour (0xffd6b8e8);
            case MT::noiseGate:  return juce::Colour (0xffb5cde0);
            case MT::empty:
            case MT::count:      break;
        }
        return textDim;
    }

    inline std::pair<juce::Colour, juce::Colour> cardGradientFor (VoxalistRack::ModuleType type)
    {
        using MT = VoxalistRack::ModuleType;
        switch (type)
        {
            // 14 distinct flat-matte dusty pastel channel strip colors (soft chalky finish, no AI glow).
            case MT::visualEq:   return { juce::Colour (0xff9cb6db), juce::Colour (0xff93add3) }; // 1. Pastel Cornflower
            case MT::graphicEq:  return { juce::Colour (0xff9ac6d9), juce::Colour (0xff91bdd0) }; // 2. Pastel Sky
            case MT::toneShaper: return { juce::Colour (0xff99cfc6), juce::Colour (0xff90c6bd) }; // 3. Pastel Seafoam
            case MT::deEsser:    return { juce::Colour (0xffa2cfb4), juce::Colour (0xff99c6ab) }; // 4. Pastel Sage Mint
            case MT::platComp:   return { juce::Colour (0xffb5bad4), juce::Colour (0xffacb1cb) }; // 5. Pastel Periwinkle
            case MT::redVca:     return { juce::Colour (0xffdea8a8), juce::Colour (0xffd59f9f) }; // 6. Pastel Blush Rose
            case MT::classic160: return { juce::Colour (0xffe3bba3), juce::Colour (0xffdab29a) }; // 7. Pastel Peach Clay
            case MT::busVca:     return { juce::Colour (0xffa4b8cf), juce::Colour (0xff9bafc6) }; // 8. Pastel Slate Blue
            case MT::blackFet:   return { juce::Colour (0xffa7adbd), juce::Colour (0xff9ea4b4) }; // 9. Pastel Pebble Grey
            case MT::silverFet:  return { juce::Colour (0xffc7d0de), juce::Colour (0xffbec7d5) }; // 10. Pastel Cool Ice
            case MT::opto2A:     return { juce::Colour (0xffdfd0a3), juce::Colour (0xffd6c79a) }; // 11. Pastel Buttercream
            case MT::opto3A:     return { juce::Colour (0xffe3c19b), juce::Colour (0xffdab892) }; // 12. Pastel Apricot Sand
            case MT::saturation: return { juce::Colour (0xffc9b0d9), juce::Colour (0xffc0a7d0) }; // 13. Pastel Soft Lilac
            case MT::noiseGate:  return { juce::Colour (0xffaec2d1), juce::Colour (0xffa5b9c8) }; // 14. Pastel Mist Blue
            case MT::empty:
            case MT::count:      break;
        }
        return { juce::Colour (0xff12284d), juce::Colour (0xff0f2242) };
    }
}

inline std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
    attachControlWithReset (juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId, juce::Slider& slider)
{
    auto attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, slider);
    if (auto* param = apvts.getParameter (paramId))
    {
        const auto defPlain = apvts.getParameterRange (paramId).convertFrom0to1 (param->getDefaultValue());
        slider.setDoubleClickReturnValue (true, defPlain);
    }
    return attachment;
}

// AGENTS.md button rule: mouse clicks must NEVER acquire or retain keyboard
// focus or leave a persistent focus outline after release, while preserving
// visible focus feedback when reached via keyboard Tab navigation.
class RackToggleButton : public juce::ToggleButton
{
public:
    explicit RackToggleButton (const juce::String& text = {}, juce::Colour activeCol = VoxalistColours::eqCyan)
        : juce::ToggleButton (text), onColour (activeCol)
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);
    }

    void setActiveColour (juce::Colour col)
    {
        onColour = col;
        repaint();
    }

    void setHeaderStyle (bool isHeader)
    {
        headerStyle = isHeader;
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::ToggleButton::mouseUp (e);
        giveAwayKeyboardFocus();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto b = getLocalBounds().reduced (1).toFloat();
        if (down)
        {
            b.translate (0.0f, 0.6f);
        }

        const auto on = getToggleState();
        if (headerStyle)
        {
            auto fill = on ? VoxalistColours::textCream : juce::Colour (0xff09224d);
            if (highlighted && isEnabled())
            {
                fill = on ? juce::Colours::white : juce::Colour (0xff143673);
            }
            g.setColour (fill);
            g.fillRect (b);
            g.setColour (on ? VoxalistColours::textCream : VoxalistColours::borderSubtle);
            g.drawRect (b, 1.0f);
            g.setColour (on ? VoxalistColours::cobaltBrand : VoxalistColours::textCream);
        }
        else
        {
            auto fill = on ? VoxalistColours::cobaltBrand : VoxalistColours::inkDark.withAlpha (0.11f);
            if (highlighted && isEnabled())
            {
                fill = on ? VoxalistColours::cobaltBrand.brighter (0.15f) : VoxalistColours::inkDark.withAlpha (0.20f);
            }
            g.setColour (fill);
            g.fillRect (b);
            g.setColour (VoxalistColours::inkDark.withAlpha (on ? 0.85f : 0.30f));
            g.drawRect (b, 1.0f);
            g.setColour (on ? VoxalistColours::textCream : VoxalistColours::inkDark);
        }

        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (getButtonText(), b.toNearestInt(), juce::Justification::centred, false);

        if (hasKeyboardFocus (false))
        {
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawRect (b.expanded (1.0f), 1.4f);
        }
    }

private:
    juce::Colour onColour;
    bool headerStyle = false;
};

class RackActionButton : public juce::TextButton
{
public:
    explicit RackActionButton (const juce::String& text = {}, juce::Colour accentCol = VoxalistColours::eqCyan)
        : juce::TextButton (text), accent (accentCol)
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);
    }

    void setAccentColour (juce::Colour col)
    {
        accent = col;
        repaint();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::TextButton::mouseUp (e);
        giveAwayKeyboardFocus();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto b = getLocalBounds().reduced (1).toFloat();
        if (down)
        {
            b.translate (0.0f, 0.6f);
        }

        auto fill = juce::Colour (0xff0a224d);
        if (highlighted && isEnabled())
        {
            fill = juce::Colour (0xff15397a);
        }

        g.setColour (fill);
        g.fillRect (b);

        g.setColour (highlighted ? VoxalistColours::textCream.withAlpha (0.85f) : VoxalistColours::borderSubtle);
        g.drawRect (b, 1.0f);

        g.setColour (highlighted ? VoxalistColours::textCream : VoxalistColours::textCream.withAlpha (0.90f));
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (getButtonText(), b.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centred, false);

        if (hasKeyboardFocus (false))
        {
            g.setColour (juce::Colours::white.withAlpha (0.80f));
            g.drawRect (b.expanded (1.0f), 1.4f);
        }
    }

private:
    juce::Colour accent;
};

// Threadline-style tidy categorized submenu helper: clean category folders,
// screen-aligned downward anchoring inside the plugin window, single column,
// and toggle-dismiss when clicking the same trigger twice.
// Preset bar chrome, ported from Threadline's top bar in Voxalist colours.
namespace VoxalistBar
{
    static const juce::Colour card    { 0xff0d1d38 };
    static const juce::Colour well    { 0xff07101f };
    static const juce::Colour divider { 0xff294a7d };
    static const juce::Colour hover   { 0xff8ec4f2 };
}

// Threadline's (and Rockalizer's) preset-bar vector icons: crisp at every scale, no emoji.
class PresetIconButton final : public juce::Button
{
public:
    enum class Icon { add, save, remove, previous, next, list };

    PresetIconButton (const juce::String& name, Icon iconToDraw)
        : juce::Button (name), icon (iconToDraw)
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);
        setTitle (name);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::Button::mouseUp (e);
        giveAwayKeyboardFocus();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto colour = isEnabled() ? VoxalistColours::textCream : VoxalistColours::textDim.withAlpha (0.42f);
        if (highlighted && isEnabled()) colour = VoxalistBar::hover;
        if (down) colour = colour.darker (0.18f);
        const auto b = getLocalBounds().toFloat().reduced (10.0f, 7.0f);
        g.setColour (colour);
        if (icon == Icon::previous || icon == Icon::next || icon == Icon::list)
        {
            const auto c = b.getCentre();
            const auto r = juce::jmin (b.getWidth(), b.getHeight()) * 0.30f;
            juce::Path chevron;
            if (icon == Icon::list)
            {
                chevron.startNewSubPath (c.x - r, c.y - r * 0.5f);
                chevron.lineTo (c.x, c.y + r * 0.5f);
                chevron.lineTo (c.x + r, c.y - r * 0.5f);
            }
            else
            {
                const auto d = icon == Icon::next ? 1.0f : -1.0f;
                chevron.startNewSubPath (c.x - d * r * 0.5f, c.y - r);
                chevron.lineTo (c.x + d * r * 0.5f, c.y);
                chevron.lineTo (c.x - d * r * 0.5f, c.y + r);
            }
            g.strokePath (chevron, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else if (icon == Icon::add)
        {
            g.drawLine (b.getCentreX(), b.getY(), b.getCentreX(), b.getBottom(), 2.4f);
            g.drawLine (b.getX(), b.getCentreY(), b.getRight(), b.getCentreY(), 2.4f);
        }
        else if (icon == Icon::save)
        {
            g.drawRoundedRectangle (b, 2.0f, 2.0f);
            g.fillRect (b.getX() + b.getWidth() * 0.20f, b.getY(), b.getWidth() * 0.52f, b.getHeight() * 0.34f);
            g.setColour (VoxalistBar::card);
            g.fillRect (b.getX() + b.getWidth() * 0.30f, b.getY() + 2.0f, b.getWidth() * 0.28f, b.getHeight() * 0.19f);
            g.setColour (colour);
            g.drawRoundedRectangle (b.reduced (b.getWidth() * 0.20f, b.getHeight() * 0.16f)
                                       .withTrimmedTop (b.getHeight() * 0.28f), 1.5f, 1.7f);
        }
        else
        {
            auto can = b.reduced (b.getWidth() * 0.18f, b.getHeight() * 0.12f);
            g.drawRoundedRectangle (can.withTrimmedTop (can.getHeight() * 0.22f), 1.5f, 2.0f);
            g.drawLine (can.getX() - 2.0f, can.getY() + can.getHeight() * 0.18f,
                        can.getRight() + 2.0f, can.getY() + can.getHeight() * 0.18f, 2.0f);
            g.drawLine (can.getCentreX() - 4.0f, can.getY(), can.getCentreX() + 4.0f, can.getY(), 2.0f);
        }
        if (hasKeyboardFocus (true))
        {
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2.5f), 7.5f, 1.6f);
        }
    }

private:
    Icon icon;
};

// Threadline's circular master power ring: lit while ACTIVE, dim when bypassed.
class PowerRingButton final : public juce::ToggleButton
{
public:
    PowerRingButton()
    {
        setClickingTogglesState (true);
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);
        setTitle ("Active");
        setTooltip ("Active: turn off to bypass every module (latency-matched dry signal)");
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::ToggleButton::mouseUp (e);
        giveAwayKeyboardFocus();
    }

    void paint (juce::Graphics& g) override
    {
        const auto diameter = (float) juce::jmin (getWidth(), getHeight()) - 4.0f;
        auto bounds = getLocalBounds().toFloat().withSizeKeepingCentre (diameter, diameter);
        if (isDown()) bounds.translate (0.0f, 1.0f);

        const auto active = getToggleState();
        const auto hovered = isMouseOver() && isEnabled();
        const auto ringColour = active ? VoxalistBar::hover : VoxalistColours::textDim;

        g.setColour (VoxalistBar::well.brighter (hovered ? 0.08f : 0.0f));
        g.fillEllipse (bounds);
        if (hovered)
        {
            g.setColour (VoxalistBar::hover);
            g.drawEllipse (bounds, 1.5f);
        }

        auto powerRing = bounds.reduced (7.0f);
        g.setColour (ringColour.withAlpha (active ? 0.20f : 0.72f));
        g.fillEllipse (powerRing);
        g.setColour (ringColour);
        g.drawEllipse (powerRing, 2.5f);
        auto glyphBounds = powerRing.reduced (powerRing.getWidth() * 0.22f);
        juce::Path glyph;
        glyph.addCentredArc (glyphBounds.getCentreX(), glyphBounds.getCentreY(),
                             glyphBounds.getWidth() * 0.5f, glyphBounds.getHeight() * 0.5f, 0.0f,
                             juce::degreesToRadians (35.0f), juce::degreesToRadians (325.0f), true);
        g.strokePath (glyph, juce::PathStrokeType (2.4f));
        g.drawLine (glyphBounds.getCentreX(), glyphBounds.getY() - 1.5f,
                    glyphBounds.getCentreX(), glyphBounds.getCentreY(), 2.4f);
        if (hasKeyboardFocus (true))
        {
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.drawEllipse (bounds.reduced (1.5f), 1.5f);
        }
    }
};

namespace VoxalistMenus
{
    inline juce::Component* activeAnchor = nullptr;

    inline juce::PopupMenu::Options anchoredOptions (juce::Component& anchor, int minWidth = 176)
    {
        const auto below = anchor.localPointToGlobal (juce::Point<int> { 0, anchor.getHeight() + 2 });
        const auto target = juce::Rectangle<int> { below.x, below.y, anchor.getWidth(), 1 };
        return juce::PopupMenu::Options()
            .withTargetScreenArea (target)
            .withMinimumWidth (juce::jmax (minWidth, anchor.getWidth()))
            .withMaximumNumColumns (1)
            .withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::downwards)
            .withParentComponent (anchor.getTopLevelComponent());
    }

    inline void showCategorisedModuleMenu (juce::Component& anchor,
                                           VoxalistRack::ModuleType currentType,
                                           bool includeSlotActions,
                                           std::function<void (int)> callback)
    {
        if (activeAnchor == &anchor)
        {
            juce::PopupMenu::dismissAllActiveMenus();
            activeAnchor = nullptr;
            return;
        }
        juce::PopupMenu::dismissAllActiveMenus();
        activeAnchor = &anchor;

        using MT = VoxalistRack::ModuleType;
        juce::PopupMenu root;

        {
            juce::PopupMenu eqSub;
            eqSub.addItem (10 + (int) MT::visualEq,   "Curve EQ", true, currentType == MT::visualEq);
            eqSub.addItem (10 + (int) MT::graphicEq,  "10-Band",  true, currentType == MT::graphicEq);
            eqSub.addItem (10 + (int) MT::toneShaper, "Air Tone", true, currentType == MT::toneShaper);
            root.addSubMenu ("EQ & Tone", eqSub);
        }
        {
            juce::PopupMenu fltSub;
            fltSub.addItem (10 + (int) MT::noiseGate, "Noise Gate", true, currentType == MT::noiseGate);
            fltSub.addItem (10 + (int) MT::deEsser,   "Silk DS",    true, currentType == MT::deEsser);
            root.addSubMenu ("Filter", fltSub);
        }
        {
            juce::PopupMenu dynSub;
            dynSub.addItem (10 + (int) MT::platComp,   "Plat Comp",  true, currentType == MT::platComp);
            dynSub.addSeparator();
            dynSub.addItem (10 + (int) MT::redVca,     "Red VCA",    true, currentType == MT::redVca);
            dynSub.addItem (10 + (int) MT::classic160, "160 VCA",    true, currentType == MT::classic160);
            dynSub.addItem (10 + (int) MT::busVca,     "Bus VCA",    true, currentType == MT::busVca);
            dynSub.addSeparator();
            dynSub.addItem (10 + (int) MT::blackFet,   "Black FET",  true, currentType == MT::blackFet);
            dynSub.addItem (10 + (int) MT::silverFet,  "Silver FET", true, currentType == MT::silverFet);
            dynSub.addSeparator();
            dynSub.addItem (10 + (int) MT::opto2A,     "2A Opto",    true, currentType == MT::opto2A);
            dynSub.addItem (10 + (int) MT::opto3A,     "3A Opto",    true, currentType == MT::opto3A);
            root.addSubMenu ("Compressors", dynSub);
        }
        {
            juce::PopupMenu satSub;
            satSub.addItem (10 + (int) MT::saturation, "Glow Sat",   true, currentType == MT::saturation);
            root.addSubMenu ("Saturation", satSub);
        }

        if (includeSlotActions && currentType != MT::empty)
        {
            root.addSeparator();
            root.addItem (100, "Duplicate");
            root.addItem (101, "Reset");
            root.addItem (102, "Remove");
        }

        root.showMenuAsync (anchoredOptions (anchor, 184),
            [anchorPtr = &anchor, cb = std::move (callback)] (int result)
            {
                if (activeAnchor == anchorPtr)
                {
                    activeAnchor = nullptr;
                }
                if (cb)
                {
                    cb (result);
                }
            });
    }
}

class VoxalistLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    VoxalistLookAndFeel()
    {
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0a2352));
        setColour (juce::PopupMenu::textColourId, VoxalistColours::textCream);
        setColour (juce::PopupMenu::headerTextColourId, VoxalistColours::textMuted);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, VoxalistColours::textCream);
        setColour (juce::PopupMenu::highlightedTextColourId, VoxalistColours::cobaltBrand);
    }

    juce::Font getPopupMenuFont() override
    {
        return juce::Font (juce::FontOptions (13.0f));
    }

    // The preset name field (Threadline's NoArrowComboBoxLookAndFeel): a flat well and no
    // arrow, since the bar's own list button opens the preset menu.
    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const auto r = juce::Rectangle<int> (0, 0, width, height).toFloat();
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (box.findColour (juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (1, 1, box.getWidth() - 2, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override
    {
        return juce::Font (juce::FontOptions (15.0f, juce::Font::bold));
    }

    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu (juce::ComboBox& box, juce::Label& label) override
    {
        return juce::LookAndFeel_V4::getOptionsForComboBoxPopupMenu (box, label)
                   .withItemThatMustBeVisible (0)
                   .withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::downwards)
                   .withParentComponent (box.getTopLevelComponent());
    }

    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator,
                                    int standardMenuItemHeight, int& idealWidth, int& idealHeight) override
    {
        juce::LookAndFeel_V4::getIdealPopupMenuItemSize (text, isSeparator, standardMenuItemHeight, idealWidth, idealHeight);
        idealHeight = isSeparator ? 7 : 26;
        idealWidth = juce::jmax (164, idealWidth + 14);
    }

    void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
    {
        const auto bounds = juce::Rectangle<int> (0, 0, width, height);
        g.setColour (juce::Colour (0xff0a2352));
        g.fillRect (bounds);
        g.setColour (VoxalistColours::borderBright.withAlpha (0.90f));
        g.drawRect (bounds, 1);
    }

    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu, const juce::String& text,
                            const juce::String&, const juce::Drawable*, const juce::Colour*) override
    {
        if (isSeparator)
        {
            g.setColour (VoxalistColours::borderSubtle);
            g.drawHorizontalLine (area.getCentreY(), (float) area.getX() + 8.0f, (float) area.getRight() - 8.0f);
            return;
        }

        auto row = area.reduced (4, 1);
        if (isHighlighted && isActive)
        {
            g.setColour (VoxalistColours::textCream);
            g.fillRect (row);
        }

        if (isTicked)
        {
            g.setColour (isHighlighted ? VoxalistColours::cobaltBrand : VoxalistColours::textCream);
            g.fillRect ((float) row.getX() + 7.0f, (float) row.getCentreY() - 2.5f, 5.0f, 5.0f);
        }

        g.setColour (! isActive ? VoxalistColours::textDim
                                : (isHighlighted ? VoxalistColours::cobaltBrand : VoxalistColours::textCream));
        g.setFont (getPopupMenuFont());
        g.drawText (text, row.withTrimmedLeft (18).withTrimmedRight (16), juce::Justification::centredLeft, true);

        if (hasSubMenu)
        {
            const float ax = (float) row.getRight() - 10.0f;
            const float ay = (float) row.getCentreY();
            juce::Path arrow;
            arrow.startNewSubPath (ax - 2.0f, ay - 3.5f);
            arrow.lineTo (ax + 2.0f, ay);
            arrow.lineTo (ax - 2.0f, ay + 3.5f);
            g.setColour (isHighlighted ? VoxalistColours::cobaltBrand : VoxalistColours::textMuted);
            g.strokePath (arrow, juce::PathStrokeType (1.4f));
        }
    }

    static float computeRotaryDiameter (float width, float height) noexcept
    {
        return juce::jmin (56.0f, juce::jmin (width, height) - 14.0f);
    }

    juce::Label* createSliderTextBox (juce::Slider& slider) override
    {
        auto* l = juce::LookAndFeel_V4::createSliderTextBox (slider);
        l->setFont (juce::FontOptions (10.5f, juce::Font::bold));
        l->setJustificationType (juce::Justification::centred);
        l->setMinimumHorizontalScale (0.80f);
        l->setBorderSize (juce::BorderSize<int> (0, 2, 0, 2));
        return l;
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const auto diameter = computeRotaryDiameter (bounds.getWidth(), bounds.getHeight());
        if (diameter <= 10.0f)
        {
            return;
        }

        const auto cx = bounds.getCentreX();
        const auto cy = bounds.getCentreY();
        const auto radius = diameter * 0.5f;
        const auto angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
        const bool darkSurface = slider.isColourSpecified (juce::Slider::rotarySliderOutlineColourId);

        // Clean matte studio track + crisp value arc (sharp butt end-caps, zero neon glow).
        const auto arcR = radius + 3.0f;
        juce::Path bgArc;
        bgArc.addCentredArc (cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour (darkSurface ? slider.findColour (juce::Slider::rotarySliderOutlineColourId)
                                 : VoxalistColours::inkDark.withAlpha (0.22f));
        g.strokePath (bgArc, juce::PathStrokeType (2.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

        const auto bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0
                          && std::abs (slider.getMinimum() + slider.getMaximum()) < 0.01;
        const auto anchor = bipolar ? (rotaryStartAngle + rotaryEndAngle) * 0.5f : rotaryStartAngle;

        // Subtle hardware 12-o'clock center detent tick on bipolar pots.
        const auto tickCol = darkSurface ? VoxalistColours::textCream.withAlpha (0.38f)
                                         : VoxalistColours::inkDark.withAlpha (0.34f);
        g.setColour (tickCol);
        if (bipolar)
        {
            const float mx = cx + std::sin (anchor) * (arcR + 3.0f);
            const float my = cy - std::cos (anchor) * (arcR + 3.0f);
            g.fillRect (mx - 1.0f, my - 2.0f, 2.0f, 3.5f);
        }

        if (std::abs (angle - anchor) > 0.01f)
        {
            juce::Path valArc;
            valArc.addCentredArc (cx, cy, arcR, arcR, 0.0f, anchor, angle, true);
            g.setColour (darkSurface ? slider.findColour (juce::Slider::rotarySliderFillColourId)
                                     : VoxalistColours::cobaltBrand);
            g.strokePath (valArc, juce::PathStrokeType (2.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        }

        // Tactile Warm Studio Ivory (#f6f4f1) machined hardware cap with sharp Cobalt notch.
        g.setColour (darkSurface ? juce::Colours::black.withAlpha (0.40f)
                                 : VoxalistColours::inkDark.withAlpha (0.22f));
        g.fillEllipse (cx - radius + 0.5f, cy - radius + 2.0f, diameter, diameter);

        const auto outerR = radius - 0.8f;
        juce::ColourGradient skirtGrad (juce::Colour (0xfff6f4ee), cx, cy - outerR,
                                        juce::Colour (0xffddd8ce), cx, cy + outerR, false);
        g.setGradientFill (skirtGrad);
        g.fillEllipse (cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f);

        const auto faceR = outerR * 0.84f;
        juce::ColourGradient faceGrad (juce::Colour (0xfffcfbf9), cx, cy - faceR,
                                       juce::Colour (0xffe9e5dc), cx, cy + faceR, false);
        g.setGradientFill (faceGrad);
        g.fillEllipse (cx - faceR, cy - faceR, faceR * 2.0f, faceR * 2.0f);

        g.setColour (VoxalistColours::inkDark.withAlpha (0.14f));
        g.drawEllipse (cx - faceR, cy - faceR, faceR * 2.0f, faceR * 2.0f, 0.8f);

        g.setColour (VoxalistColours::inkDark.withAlpha (darkSurface ? 0.60f : 0.48f));
        g.drawEllipse (cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f, 1.1f);

        const float ptrW = juce::jmax (2.4f, outerR * 0.105f);
        juce::Path pointer;
        pointer.addRectangle (-ptrW * 0.5f, -outerR + 2.2f, ptrW, outerR * 0.54f);
        g.setColour (VoxalistColours::cobaltBrand);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (cx, cy));
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float, float,
                           const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearVertical)
        {
            juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
            return;
        }

        const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const auto cx = b.getCentreX();
        const auto topY = b.getY() + 8.0f;
        const auto botY = b.getBottom() - 8.0f;
        const auto midY = (topY + botY) * 0.5f;

        g.setColour (VoxalistColours::inkDark.withAlpha (0.28f));
        g.drawHorizontalLine (juce::roundToInt (midY), cx - 8.0f, cx + 8.0f);

        g.setColour (VoxalistColours::inkDark.withAlpha (0.35f));
        g.fillRect (cx - 2.0f, topY, 4.0f, botY - topY);

        const auto pos = juce::jlimit (topY, botY, sliderPos);
        const auto fillTop = juce::jmin (midY, pos);
        const auto fillH = std::abs (pos - midY);
        if (fillH > 0.8f)
        {
            g.setColour (VoxalistColours::cobaltBrand);
            g.fillRect (cx - 2.0f, fillTop, 4.0f, fillH);
        }

        juce::Rectangle<float> cap (cx - 8.5f, pos - 5.0f, 17.0f, 10.0f);
        g.setColour (VoxalistColours::inkDark.withAlpha (0.22f));
        g.fillRect (cap.translated (0.0f, 1.4f));

        juce::ColourGradient cg (juce::Colour (0xfffaf9f6), cap.getX(), cap.getY(),
                                 juce::Colour (0xffe2ded5), cap.getX(), cap.getBottom(), false);
        g.setGradientFill (cg);
        g.fillRect (cap);
        g.setColour (VoxalistColours::inkDark.withAlpha (0.50f));
        g.drawRect (cap, 1.0f);
        g.setColour (VoxalistColours::cobaltBrand);
        g.drawLine (cap.getX() + 3.0f, pos, cap.getRight() - 3.0f, pos, 1.5f);
    }
};

// Dark inset OLED analog needle-arc GR meter (20..10..7..5..3..1..0) matching
// modern dark vocal strip & Helix Native meter bays.
class OledArcGrMeter final : public juce::Component
{
public:
    void setGainReductionDb (float grDb, juce::Colour accentCol)
    {
        smoothedGr = 0.72f * smoothedGr + 0.28f * juce::jlimit (0.0f, 20.0f, grDb);
        accent = accentCol;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (b);
        g.setColour (VoxalistColours::borderSubtle);
        g.drawRect (b, 1.0f);

        g.setColour (accent);
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText ("-" + juce::String (smoothedGr, 1) + " dB",
                    getWidth() - 82, 7, 72, 14, juce::Justification::centredRight, false);

        const float pivotX = b.getCentreX();
        const float pivotY = b.getBottom() - 14.0f;
        const float arcR = juce::jmin (b.getWidth() * 0.40f, b.getHeight() - 36.0f);
        if (arcR < 24.0f)
        {
            return;
        }

        constexpr float startAng = -0.92f; // -20 dB (left)
        constexpr float zeroAng  =  0.65f; //   0 dB (right-rest)
        constexpr float endAng   =  0.92f; //  +3 zone

        juce::Path scaleArc;
        scaleArc.addCentredArc (pivotX, pivotY, arcR, arcR, 0.0f, startAng, endAng, true);
        g.setColour (juce::Colour (0xff153166));
        g.strokePath (scaleArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

        const float normGr = std::pow (juce::jlimit (0.0f, 1.0f, smoothedGr / 20.0f), 0.72f);
        const float needleAng = zeroAng - normGr * (zeroAng - startAng);

        if (smoothedGr > 0.05f)
        {
            juce::Path activeArc;
            activeArc.addCentredArc (pivotX, pivotY, arcR, arcR, 0.0f, needleAng, zeroAng, true);
            g.setColour (accent.withAlpha (0.88f));
            g.strokePath (activeArc, juce::PathStrokeType (3.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        }

        // Scale ticks: 20, 10, 7, 5, 3, 1, 0.
        static constexpr std::array<float, 7> marks { 20.0f, 10.0f, 7.0f, 5.0f, 3.0f, 1.0f, 0.0f };
        g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
        for (float m : marks)
        {
            const float t = std::pow (m / 20.0f, 0.72f);
            const float a = zeroAng - t * (zeroAng - startAng);
            const float x1 = pivotX + std::sin (a) * (arcR - 4.0f);
            const float y1 = pivotY - std::cos (a) * (arcR - 4.0f);
            const float x2 = pivotX + std::sin (a) * (arcR + 3.0f);
            const float y2 = pivotY - std::cos (a) * (arcR + 3.0f);
            g.setColour (std::abs (m) < 0.01f ? accent : VoxalistColours::textDim.brighter (0.25f));
            g.drawLine (x1, y1, x2, y2, 1.2f);

            const float lx = pivotX + std::sin (a) * (arcR - 14.0f);
            const float ly = pivotY - std::cos (a) * (arcR - 14.0f);
            g.drawText (juce::String ((int) m), juce::roundToInt (lx - 10.0f), juce::roundToInt (ly - 6.0f),
                        20, 12, juce::Justification::centred, false);
        }

        // Illuminated needle + sharp square pivot cap.
        const float tipX = pivotX + std::sin (needleAng) * (arcR + 5.0f);
        const float tipY = pivotY - std::cos (needleAng) * (arcR + 5.0f);
        g.setColour (VoxalistColours::textCream);
        g.drawLine (pivotX, pivotY, tipX, tipY, 1.9f);
        g.setColour (VoxalistColours::cobaltBrand);
        g.fillRect (pivotX - 4.5f, pivotY - 4.5f, 9.0f, 9.0f);
    }

private:
    float smoothedGr = 0.0f;
    juce::Colour accent = VoxalistColours::compAmber;
};

// Shared calibrated vocal RTA analyzer engine (Pre-EQ, Post-EQ, and Peak-Hold)
// with Hann coherent-gain compensation, +4.5 dB/oct vocal pink-tilt, and
// per-pixel log-frequency bin pooling so resonances and dips are immediately visible.
class RtaAnalyzerEngine
{
public:
    static constexpr int halfBins = PrePostSpectrumFifo::fftSize / 2;

    RtaAnalyzerEngine()
        : fft (PrePostSpectrumFifo::fftOrder),
          hannWindow ((size_t) PrePostSpectrumFifo::fftSize, juce::dsp::WindowingFunction<float>::hann)
    {
        preDb.fill (-90.0f);
        postDb.fill (-90.0f);
        peakDb.fill (-90.0f);
    }

    void updateFromFifo (const PrePostSpectrumFifo* fifo, double hostSr)
    {
        if (fifo == nullptr)
        {
            return;
        }

        std::array<float, PrePostSpectrumFifo::fftSize> preRaw {}, postRaw {};
        fifo->copyLatestWindow (preRaw, postRaw);
        const double sr = juce::jmax (44100.0, hostSr);

        computeBins (preRaw, preDb, sr, false);
        computeBins (postRaw, postDb, sr, true);
    }

    float pooledPostDb (double hostSr, float hzLow, float hzHigh) const noexcept
    {
        return poolRange (postDb, hostSr, hzLow, hzHigh);
    }

    float pooledPeakDb (double hostSr, float hzLow, float hzHigh) const noexcept
    {
        return poolRange (peakDb, hostSr, hzLow, hzHigh);
    }

    // Maps [-72 dB .. 0 dB] tilted vocal RTA onto [bottom .. top] of plot.
    static float rtaDbToNorm (float db) noexcept
    {
        return juce::jlimit (0.0f, 1.0f, (db + 72.0f) / 70.0f);
    }

    void drawSpectrum (juce::Graphics& g, juce::Rectangle<float> r, double hostSr) const
    {
        const double sr = juce::jmax (44100.0, hostSr);
        const float stepPx = 2.5f;

        juce::Path prePath, postFill, postStroke, peakPath;
        bool started = false;

        for (float x = r.getX(); x <= r.getRight(); x += stepPx)
        {
            const float n0 = juce::jlimit (0.0f, 1.0f, (x - stepPx * 0.5f - r.getX()) / juce::jmax (1.0f, r.getWidth()));
            const float n1 = juce::jlimit (0.0f, 1.0f, (x + stepPx * 0.5f - r.getX()) / juce::jmax (1.0f, r.getWidth()));
            const float hz0 = 20.0f * std::pow (1000.0f, n0);
            const float hz1 = 20.0f * std::pow (1000.0f, n1);

            const float yPre  = r.getBottom() - rtaDbToNorm (poolRange (preDb,  sr, hz0, hz1)) * (r.getHeight() * 0.92f);
            const float yPost = r.getBottom() - rtaDbToNorm (poolRange (postDb, sr, hz0, hz1)) * (r.getHeight() * 0.92f);
            const float yPeak = r.getBottom() - rtaDbToNorm (poolRange (peakDb, sr, hz0, hz1)) * (r.getHeight() * 0.92f);

            if (! started)
            {
                prePath.startNewSubPath (x, yPre);
                postStroke.startNewSubPath (x, yPost);
                peakPath.startNewSubPath (x, yPeak);
                postFill.startNewSubPath (r.getX(), r.getBottom());
                postFill.lineTo (x, yPost);
                started = true;
            }
            else
            {
                prePath.lineTo (x, yPre);
                postStroke.lineTo (x, yPost);
                peakPath.lineTo (x, yPeak);
                postFill.lineTo (x, yPost);
            }
        }

        if (! started)
        {
            return;
        }

        postFill.lineTo (r.getRight(), r.getBottom());
        postFill.closeSubPath();

        // 1. Live Post-EQ RTA gradient fill.
        juce::ColourGradient fillGrad (juce::Colour (0xff9ecbff).withAlpha (0.44f), r.getX(), r.getY() + 10.0f,
                                       juce::Colour (0xff9ecbff).withAlpha (0.06f), r.getX(), r.getBottom(), false);
        g.setGradientFill (fillGrad);
        g.fillPath (postFill);

        // 2. Subtle Pre-EQ input trace.
        g.setColour (VoxalistColours::textCream.withAlpha (0.22f));
        g.strokePath (prePath, juce::PathStrokeType (1.0f));

        // 3. Slow-decaying Peak-Hold trace so resonant spikes stay clearly visible.
        g.setColour (juce::Colour (0xffffdf99).withAlpha (0.48f));
        g.strokePath (peakPath, juce::PathStrokeType (1.0f));

        // 4. Crisp high-visibility Post-EQ live RTA contour.
        g.setColour (juce::Colour (0xffdceeff).withAlpha (0.90f));
        g.strokePath (postStroke, juce::PathStrokeType (1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

private:
    void computeBins (const std::array<float, PrePostSpectrumFifo::fftSize>& raw,
                      std::array<float, halfBins>& smoothed,
                      double sr,
                      bool updatePeakHold)
    {
        std::array<float, PrePostSpectrumFifo::fftSize * 2> fftData {};
        std::copy (raw.begin(), raw.end(), fftData.begin());
        hannWindow.multiplyWithWindowingTable (fftData.data(), PrePostSpectrumFifo::fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        // 4.0 / N compensates both single-sided FFT (2x) and Hann coherent gain (2x).
        const float scale = 4.0f / (float) PrePostSpectrumFifo::fftSize;
        for (int bin = 1; bin < halfBins; ++bin)
        {
            const double binHz = (double) bin * sr / (double) PrePostSpectrumFifo::fftSize;
            const float tiltDb = 4.5f * std::log2 ((float) juce::jmax (20.0, binHz) / 1000.0f);
            const float db = juce::jlimit (-90.0f, 6.0f,
                juce::Decibels::gainToDecibels (fftData[(size_t) bin] * scale, -96.0f) + tiltDb);

            const float coeff = db > smoothed[(size_t) bin] ? 0.62f : 0.22f;
            smoothed[(size_t) bin] += coeff * (db - smoothed[(size_t) bin]);

            if (updatePeakHold)
            {
                if (smoothed[(size_t) bin] >= peakDb[(size_t) bin])
                {
                    peakDb[(size_t) bin] = smoothed[(size_t) bin];
                }
                else
                {
                    peakDb[(size_t) bin] = juce::jmax (-90.0f, peakDb[(size_t) bin] - 0.35f);
                }
            }
        }
    }

    static float poolRange (const std::array<float, halfBins>& bins, double sr, float hz0, float hz1) noexcept
    {
        const float scale = (float) PrePostSpectrumFifo::fftSize / (float) juce::jmax (44100.0, sr);
        const int b0 = juce::jlimit (1, halfBins - 2, (int) std::floor (hz0 * scale));
        const int b1 = juce::jlimit (b0, halfBins - 1, (int) std::ceil (hz1 * scale));

        if (b0 == b1)
        {
            const float exact = juce::jlimit (1.0f, (float) (halfBins - 2), 0.5f * (hz0 + hz1) * scale);
            const int idx = (int) exact;
            const float frac = exact - (float) idx;
            return bins[(size_t) idx] + frac * (bins[(size_t) (idx + 1)] - bins[(size_t) idx]);
        }

        float best = -96.0f;
        for (int b = b0; b <= b1; ++b)
        {
            best = juce::jmax (best, bins[(size_t) b]);
        }
        return best;
    }

    juce::dsp::FFT fft;
    juce::dsp::WindowingFunction<float> hannWindow;
    std::array<float, halfBins> preDb {}, postDb {}, peakDb {};
};
