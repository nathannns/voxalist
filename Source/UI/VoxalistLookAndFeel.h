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
    static const juce::Colour compAmber      { 0xfff0c98d };
    static const juce::Colour deEssGreen     { 0xff9ed9b5 };
    static const juce::Colour dangerRed      { 0xffe87d7d };

    // Bold flat strips (user reference, 11-25): a solid faceplate and a solid knob colour
    // per module on the cobalt rack. Text, arcs and outlines use the ink that reads best
    // on the face (ivory or cobalt ink, >= 4.5:1 on every strip).
    struct StripStyle { juce::Colour face, knob; };

    // fetBlue: FET 76 on its Blue revision wears a blue face (Black revision stays black).
    inline StripStyle stripStyleFor (VoxalistRack::ModuleType type, bool fetBlue = false)
    {
        using MT = VoxalistRack::ModuleType;
        const juce::Colour ivory { 0xfff6f4f1 }, navy { 0xff1f3760 }, red { 0xffd63a3f }, orange { 0xfff26b2c },
                           cream { 0xffefe3c8 }, deepTeal { 0xff1e6b6b }, blush { 0xfff4b6c6 }, black { 0xff1d1e23 }, fetBlueFace { 0xff1a6bb8 };
        switch (type)
        {
            case MT::visualEq:   return { juce::Colour (0xff2f5fb4), ivory };                    // cobalt
            case MT::dynamicEq:  return { juce::Colour (0xff9cc8ee), navy };                     // sky
            case MT::toneShaper: return { juce::Colour (0xff2aa596), navy };                     // teal
            case MT::deEsser:    return { blush, juce::Colour (0xffd4509a) };                    // blush
            case MT::platComp:   return { juce::Colour (0xffb9a6e3), navy };                     // lilac
            case MT::classic160: return { juce::Colour (0xffedbb30), juce::Colour (0xff2e8c45) }; // yellow
            case MT::busVca:     return { navy, orange };                                        // navy
            case MT::blackFet:   return { fetBlue ? fetBlueFace : black, red };                  // black / Blue revision blue
            case MT::opto2A:     return { deepTeal, cream };                                     // deep teal
            case MT::opto3A:     return { juce::Colour (0xffc3c7ce), red };                      // brushed silver
            case MT::dynamix:    return { juce::Colour (0xfff0b882), navy };                     // warm apricot (Threadline Dynamix)
            case MT::vocalRider: return { juce::Colour (0xff8fd3c1), juce::Colour (0xff1d1e23) };  // mint, black knobs
            case MT::renVox:     return { juce::Colour (0xff6e2338), juce::Colour (0xffe8b858) }; // Renaissance burgundy + gold
            case MT::saturation: return { orange, navy };                                        // orange
            case MT::noiseGate:  return { juce::Colour (0xff6a45a8), blush };                    // purple
            case MT::pultec:     return { juce::Colour (0xff7f97ad), black };                    // EQP-1A steel blue, black knobs
            case MT::neve73:     return { juce::Colour (0xff3f5770), red };                      // 1073 slate blue, red (the gain switch)
            case MT::empty:
            case MT::count:      break;
        }
        return { chainWell, textCream };
    }

    inline float relativeLuminance (juce::Colour c)
    {
        const auto lin = [] (juce::uint8 v)
        {
            const auto x = (float) v / 255.0f;
            return x <= 0.04045f ? x / 12.92f : std::pow ((x + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * lin (c.getRed()) + 0.7152f * lin (c.getGreen()) + 0.0722f * lin (c.getBlue());
    }

    inline float contrastRatio (juce::Colour a, juce::Colour b)
    {
        const auto la = relativeLuminance (a), lb = relativeLuminance (b);
        return (juce::jmax (la, lb) + 0.05f) / (juce::jmin (la, lb) + 0.05f);
    }

    // Ivory or cobalt ink, whichever reads better on `face`.
    inline juce::Colour inkOn (juce::Colour face)
    {
        return contrastRatio (face, textCream) > contrastRatio (face, inkDark) ? textCream : inkDark;
    }

    // OLED traces: the strip's knob colour, or its face when the knob is too dark for the screen.
    inline juce::Colour accentFor (VoxalistRack::ModuleType type)
    {
        const auto s = stripStyleFor (type);
        return relativeLuminance (s.knob) > 0.12f ? s.knob : s.face;
    }

    // A card publishes its style through these colour ids; child controls inherit them
    // with findColour (id, true). The look-and-feel holds the defaults for anything outside a card.
    enum StripColourIds
    {
        stripFaceColourId = 0x7a1f0001,
        stripKnobColourId = 0x7a1f0002,
        stripInkColourId  = 0x7a1f0003
    };

    inline juce::Colour inkOf (const juce::Component& c)  { return c.findColour (stripInkColourId, true); }
    inline juce::Colour faceOf (const juce::Component& c) { return c.findColour (stripFaceColourId, true); }

    inline void applyStripStyle (juce::Component& c, VoxalistRack::ModuleType type, bool fetBlue = false)
    {
        const auto s = stripStyleFor (type, fetBlue);
        c.setColour (stripFaceColourId, s.face);
        c.setColour (stripKnobColourId, s.knob);
        c.setColour (stripInkColourId, inkOn (s.face));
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
            const auto ink = VoxalistColours::inkOf (*this);
            const auto face = VoxalistColours::faceOf (*this);
            auto fill = on ? ink : ink.withAlpha (0.11f);
            if (highlighted && isEnabled())
            {
                fill = on ? ink.interpolatedWith (face, 0.18f) : ink.withAlpha (0.20f);
            }
            g.setColour (fill);
            g.fillRect (b);
            g.setColour (ink.withAlpha (on ? 0.85f : 0.30f));
            g.drawRect (b, 1.0f);
            g.setColour (on ? face : ink);
        }

        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (getButtonText(), b.toNearestInt(), juce::Justification::centred, false);

        if (hasKeyboardFocus (false))
        {
            g.setColour (headerStyle ? juce::Colours::white.withAlpha (0.85f) : VoxalistColours::inkOf (*this));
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

// Headphone toggle for band solo. A mouse click never takes keyboard focus; Tab focus still
// shows its outline.
class HeadphoneSoloButton final : public juce::ToggleButton
{
public:
    explicit HeadphoneSoloButton (juce::Colour activeCol = VoxalistColours::eqCyan) : onColour (activeCol)
    {
        setClickingTogglesState (true);
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);
        setTitle ("Solo band");
        setTooltip ("Solo: hear only the selected band");
    }

    void setActiveColour (juce::Colour col) { onColour = col; repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::ToggleButton::mouseUp (e);
        giveAwayKeyboardFocus();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto on = getToggleState();
        auto b = getLocalBounds().reduced (1).toFloat();
        if (down) b.translate (0.0f, 0.6f);
        g.setColour (on ? onColour : juce::Colour (0xff09224d).withAlpha (highlighted ? 0.95f : 0.75f));
        g.fillRoundedRectangle (b, 3.0f);
        g.setColour (on ? onColour.darker (0.35f) : VoxalistColours::borderSubtle);
        g.drawRoundedRectangle (b, 3.0f, 1.0f);

        // Headband arc over two ear cups.
        const auto ink = on ? VoxalistColours::inkOn (onColour)
                            : (highlighted ? VoxalistBar::hover : VoxalistColours::textCream.withAlpha (0.85f));
        const auto side = juce::jmin (b.getWidth(), b.getHeight()) * 0.80f;
        const auto icon = b.withSizeKeepingCentre (side, side);
        const auto r = icon.getWidth() * 0.5f;
        const auto arcR = r * 0.78f, cx = icon.getCentreX(), arcY = icon.getCentreY() + r * 0.05f;
        juce::Path band;
        band.addCentredArc (cx, arcY, arcR, arcR, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.setColour (ink);
        g.strokePath (band, juce::PathStrokeType (juce::jmax (1.5f, side * 0.11f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const auto cupW = r * 0.50f, cupH = r * 0.92f, cupY = arcY - r * 0.05f;
        g.fillRoundedRectangle (cx - arcR - cupW * 0.5f, cupY, cupW, cupH, cupW * 0.4f);
        g.fillRoundedRectangle (cx + arcR - cupW * 0.5f, cupY, cupW, cupH, cupW * 0.4f);

        if (hasKeyboardFocus (false))
        {
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 3.5f, 1.4f);
        }
    }

private:
    juce::Colour onColour;
};

// Threadline's (and Rockalizer's) preset-bar vector icons: crisp at every scale, no emoji.
class PresetIconButton final : public juce::Button
{
public:
    enum class Icon { add, save, remove, previous, next, list, undo, redo, copy };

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
        else if (icon == Icon::undo || icon == Icon::redo)
        {
            // A hooked arrow pointing back (undo); redo is its exact mirror.
            const auto side = juce::jmin (b.getWidth(), b.getHeight());
            const auto a = b.withSizeKeepingCentre (side, side * 0.80f);
            const auto tipX = a.getX() + a.getWidth() * 0.10f, top = a.getY() + a.getHeight() * 0.32f;
            const auto r = (a.getBottom() - top) * 0.5f, turnX = a.getRight() - a.getWidth() * 0.12f - r;
            juce::Path hook;
            hook.startNewSubPath (a.getX() + a.getWidth() * 0.22f, a.getBottom());
            hook.lineTo (turnX, a.getBottom());
            hook.addCentredArc (turnX, top + r, r, r, 0.0f, juce::MathConstants<float>::pi, 0.0f, false);
            hook.lineTo (tipX + side * 0.16f, top);
            juce::Path head;
            const auto h = side * 0.20f;
            head.addTriangle (tipX, top, tipX + h * 1.2f, top - h, tipX + h * 1.2f, top + h);
            if (icon == Icon::redo)
            {
                const auto flip = juce::AffineTransform::scale (-1.0f, 1.0f, a.getCentreX(), a.getCentreY());
                hook.applyTransform (flip);
                head.applyTransform (flip);
            }
            g.strokePath (hook, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillPath (head);
        }
        else if (icon == Icon::copy)
        {
            // Two overlapping sheets.
            const auto side = juce::jmin (b.getWidth(), b.getHeight());
            const auto sheet = juce::Rectangle<float> (side * 0.62f, side * 0.72f);
            const auto back = sheet.withPosition (b.getCentreX() - side * 0.42f, b.getCentreY() - side * 0.46f);
            const auto front = sheet.withPosition (b.getCentreX() - side * 0.20f, b.getCentreY() - side * 0.26f);
            g.drawRoundedRectangle (back, 1.5f, 1.8f);
            g.setColour (VoxalistBar::card);
            g.fillRoundedRectangle (front, 1.5f);
            g.setColour (colour);
            g.drawRoundedRectangle (front, 1.5f, 1.8f);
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

// MUTE beside the power ring: same well, a speaker; muted = red ring + a cross over the speaker.
class MuteButton final : public juce::ToggleButton
{
public:
    MuteButton()
    {
        setClickingTogglesState (true);
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);
        setTitle ("Mute");
        setTooltip ("Mute: silences the whole output (modules keep running)");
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

        const auto muted = getToggleState();
        const auto hovered = isMouseOver() && isEnabled();
        const auto ink = muted ? juce::Colour (0xffe0533f) : VoxalistBar::hover;

        g.setColour (VoxalistBar::well.brighter (hovered ? 0.08f : 0.0f));
        g.fillEllipse (bounds);
        if (hovered)
        {
            g.setColour (VoxalistBar::hover);
            g.drawEllipse (bounds, 1.5f);
        }
        auto ring = bounds.reduced (7.0f);
        g.setColour (ink.withAlpha (muted ? 0.28f : 0.10f));
        g.fillEllipse (ring);
        g.setColour (ink);
        g.drawEllipse (ring, 2.5f);

        // speaker: box + cone, then waves (live) or a cross (muted)
        const auto r = ring.reduced (ring.getWidth() * 0.24f);
        const auto u = r.getWidth() / 10.0f;
        juce::Path speaker;
        speaker.startNewSubPath (r.getX() + 0.5f * u, r.getCentreY() - 1.6f * u);
        speaker.lineTo (r.getX() + 2.4f * u, r.getCentreY() - 1.6f * u);
        speaker.lineTo (r.getX() + 5.0f * u, r.getCentreY() - 4.2f * u);
        speaker.lineTo (r.getX() + 5.0f * u, r.getCentreY() + 4.2f * u);
        speaker.lineTo (r.getX() + 2.4f * u, r.getCentreY() + 1.6f * u);
        speaker.lineTo (r.getX() + 0.5f * u, r.getCentreY() + 1.6f * u);
        speaker.closeSubPath();
        g.fillPath (speaker);
        const auto x0 = r.getX() + 6.6f * u, cy = r.getCentreY();
        if (muted)
        {
            g.drawLine (x0, cy - 2.2f * u, x0 + 3.4f * u, cy + 2.2f * u, 2.2f);
            g.drawLine (x0, cy + 2.2f * u, x0 + 3.4f * u, cy - 2.2f * u, 2.2f);
        }
        else
        {
            juce::Path waves;
            waves.addCentredArc (r.getX() + 5.0f * u, cy, 2.6f * u, 2.6f * u, 0.0f, juce::degreesToRadians (50.0f), juce::degreesToRadians (130.0f), true);
            waves.addCentredArc (r.getX() + 5.0f * u, cy, 4.6f * u, 4.6f * u, 0.0f, juce::degreesToRadians (50.0f), juce::degreesToRadians (130.0f), true);
            g.strokePath (waves, juce::PathStrokeType (1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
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
            eqSub.addItem (10 + (int) MT::visualEq,   "EQ",   true, currentType == MT::visualEq);
            eqSub.addItem (10 + (int) MT::dynamicEq,  "Dynamic EQ", true, currentType == MT::dynamicEq);
            eqSub.addItem (10 + (int) MT::toneShaper, "Tone",   true, currentType == MT::toneShaper);
            eqSub.addItem (10 + (int) MT::pultec,     "EQ 1A",  true, currentType == MT::pultec);
            eqSub.addItem (10 + (int) MT::neve73,     "EQ 73",  true, currentType == MT::neve73);
            root.addSubMenu ("EQ & Tone", eqSub);
        }
        {
            juce::PopupMenu fltSub;
            fltSub.addItem (10 + (int) MT::noiseGate, "Gate", true, currentType == MT::noiseGate);
            fltSub.addItem (10 + (int) MT::deEsser,   "De-Esser",    true, currentType == MT::deEsser);
            root.addSubMenu ("Filter", fltSub);
        }
        {
            juce::PopupMenu dynSub;
            dynSub.addItem (10 + (int) MT::platComp,   "Comp", true, currentType == MT::platComp);
            dynSub.addItem (10 + (int) MT::classic160, "VCA 160",   true, currentType == MT::classic160);
            dynSub.addItem (10 + (int) MT::busVca,     "Bus Comp",   true, currentType == MT::busVca);
            dynSub.addItem (10 + (int) MT::blackFet,   "FET 76", true, currentType == MT::blackFet);
            dynSub.addItem (10 + (int) MT::opto2A,     "Opto 2A",   true, currentType == MT::opto2A);
            dynSub.addItem (10 + (int) MT::opto3A,     "Opto 3A",   true, currentType == MT::opto3A);
            dynSub.addItem (10 + (int) MT::dynamix,    "Dynamix",   true, currentType == MT::dynamix);
            dynSub.addItem (10 + (int) MT::vocalRider, "Rider",       true, currentType == MT::vocalRider);
            dynSub.addItem (10 + (int) MT::renVox,     "Rebirth",   true, currentType == MT::renVox);
            root.addSubMenu ("Compressors", dynSub);
        }
        root.addItem (10 + (int) MT::saturation, "Saturation", true, currentType == MT::saturation);

        if (currentType != MT::empty)
        {
            root.addSeparator();
            root.addItem (101, "Reset");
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

// Reference-look faders (Dynamix = MV2, Rebirth = RVox, Rider = Vocal Rider): the slot can be a level meter,
// the cap is the reference's. Shared by FaderSlider and Rider's live RIDER display.
namespace VoxalistFaders
{
    enum class Cap { valueBox, ring, badge, ribbed, ribbedLarge, ribbedTab };

    inline const juce::Colour well { 0xff15192a }, cream { 0xfff3f1ec }, yellow { 0xffe6d34a }, red { 0xffd63a3f },
                              orange { 0xfff39a2b }, ribbedLight { 0xffe8e6e1 }, ribbedDark = well.brighter (0.3f);

    // Plain slot colour: near-black on light faces, pale on dark ones.
    inline juce::Colour slotFor (juce::Colour face)
    {
        return VoxalistColours::relativeLuminance (face) > 0.18f ? juce::Colour (0xff1d1e23) : juce::Colour (0xffe9e6df).withAlpha (0.80f);
    }

    inline void softShadow (juce::Graphics& g, const juce::Path& p, float radius, float dy, float alpha = 0.35f)
    {
        juce::DropShadow (juce::Colours::black.withAlpha (alpha), juce::roundToInt (radius), { 0, juce::roundToInt (dy) }).drawForPath (g, p);
    }

    inline juce::Point<float> capSize (Cap cap) noexcept // along, across the travel
    {
        switch (cap)
        {
            case Cap::valueBox:    return { 15.0f, 32.0f };
            case Cap::ring:        return { 17.0f, 17.0f };
            case Cap::badge:       return { 18.0f, 42.0f };
            case Cap::ribbed:      return { 10.0f, 22.0f };
            case Cap::ribbedLarge: return { 22.0f, 28.0f };
            case Cap::ribbedTab:   return { 9.0f, 17.0f };
        }
        return { 10.0f, 22.0f };
    }

    // label: the value a valueBox / badge cap carries.
    inline void drawCap (juce::Graphics& g, juce::Point<float> centre, bool vertical, Cap cap, juce::Colour accent, const juce::String& label = {})
    {
        const auto size = capSize (cap);
        const auto r = juce::Rectangle<float> (vertical ? size.y : size.x, vertical ? size.x : size.y).withCentre (centre);
        const auto drawLabel = [&] (float fontSize)
        {
            g.setColour (cream);
            g.setFont (juce::FontOptions (fontSize, juce::Font::bold));
            g.drawText (label, r, juce::Justification::centred, false);
        };
        juce::Path p;
        switch (cap)
        {
            case Cap::valueBox: // MV2: a dark box carrying the value
                p.addRoundedRectangle (r, 3.0f);
                softShadow (g, p, 4.0f, 1.5f);
                g.setColour (well); g.fillPath (p);
                g.setColour (juce::Colours::white.withAlpha (0.14f));
                g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + 2.0f, r.getRight() - 2.0f);
                drawLabel (8.5f);
                break;
            case Cap::ring: // RVox: an open ring with a bar across
                p.addEllipse (r.reduced (1.1f));
                softShadow (g, p, 3.0f, 1.0f, 0.25f);
                g.setColour (accent); g.strokePath (p, juce::PathStrokeType (2.2f));
                g.setColour (cream); g.fillRect (juce::Rectangle<float> (r.getWidth() * 0.5f, 1.5f).withCentre (centre));
                break;
            case Cap::badge: // RVox Comp: an oval badge carrying the value
                p.addRoundedRectangle (r, juce::jmin (r.getWidth(), r.getHeight()) * 0.5f);
                softShadow (g, p, 4.0f, 1.5f);
                g.setColour (well.brighter (0.25f)); g.fillPath (p);
                g.setColour (accent); g.strokePath (p, juce::PathStrokeType (2.0f));
                drawLabel (9.0f);
                break;
            case Cap::ribbed:
            case Cap::ribbedLarge:
            case Cap::ribbedTab: // Vocal Rider: a ribbed block with a red index line
            {
                p.addRoundedRectangle (r, 2.5f);
                softShadow (g, p, 4.0f, 1.5f);
                g.setColour (accent); g.fillPath (p);
                g.setColour (accent.darker (0.35f)); g.strokePath (p, juce::PathStrokeType (1.0f));
                g.setColour (VoxalistColours::relativeLuminance (accent) > 0.4f ? juce::Colours::black.withAlpha (0.18f) : juce::Colours::white.withAlpha (0.18f));
                const int ribs = r.getHeight() > 16.0f ? 6 : 4;
                for (int k = 1; k < ribs; ++k)
                    g.drawHorizontalLine (juce::roundToInt (r.getY() + r.getHeight() * (float) k / (float) ribs), r.getX() + 2.0f, r.getRight() - 2.0f);
                g.setColour (red);
                g.fillRect (r.getX() + 2.0f, centre.y - 0.6f, r.getWidth() - 4.0f, 1.2f);
                break;
            }
        }
    }

    // A level meter in the slot: a dark well, filled fill01 of the way from the bottom / left (or the top).
    inline void drawMeter (juce::Graphics& g, juce::Rectangle<float> r, float fill01, bool fromTop, juce::Colour c)
    {
        const float radius = juce::jmin (r.getWidth(), r.getHeight()) * 0.4f;
        g.setColour (well); g.fillRoundedRectangle (r, radius);
        const auto in = r.reduced (1.5f);
        const bool vertical = r.getHeight() > r.getWidth();
        const float f = juce::jlimit (0.0f, 1.0f, fill01);
        const auto filled = vertical ? (fromTop ? in.withHeight (in.getHeight() * f) : in.withTrimmedTop (in.getHeight() * (1.0f - f)))
                                     : in.withWidth (in.getWidth() * f);
        g.setColour (c); g.fillRoundedRectangle (filled, radius);
    }

    // RVox's Comp well: the reduction in red from the top, over a line and a number every 6 dB (36 dB full).
    inline void drawReductionWell (juce::Graphics& g, juce::Rectangle<float> r, float fill01)
    {
        g.setColour (well); g.fillRoundedRectangle (r, 8.0f);
        const auto in = r.reduced (3.0f);
        g.setColour (juce::Colour (0xff23324a)); g.fillRoundedRectangle (in, 6.0f);
        g.setColour (juce::Colour (0xff7b1f26)); g.fillRoundedRectangle (in.withHeight (in.getHeight() * juce::jlimit (0.0f, 1.0f, fill01)), 6.0f);
        g.setFont (juce::FontOptions (7.0f, juce::Font::bold));
        for (int k = 1; k < 6; ++k)
        {
            const float y = in.getY() + in.getHeight() * (float) k / 6.0f;
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.drawHorizontalLine (juce::roundToInt (y), in.getX(), in.getRight());
            g.setColour (cream.withAlpha (0.5f));
            g.drawText (juce::String (k * 6), juce::Rectangle<float> (in.getX() + 3.0f, y - 9.0f, 16.0f, 9.0f), juce::Justification::centredLeft, false);
        }
    }

    // Faint scale marks (no numbers) at x, from y0 to y1, on one side (-1 left, +1 right); a stronger one at the middle.
    inline void drawMarks (juce::Graphics& g, float x, float y0, float y1, int side, juce::Colour ink, bool centreMark)
    {
        const float x0 = side < 0 ? x - 4.0f : x;
        g.setColour (ink.withAlpha (0.28f));
        for (int k = 0; k < 9; ++k)
            g.fillRect (x0, y0 + (y1 - y0) * (float) k / 8.0f - 0.5f, 4.0f, 1.0f);
        if (centreMark)
        {
            g.setColour (ink.withAlpha (0.6f));
            g.fillRect (side < 0 ? x - 7.0f : x, 0.5f * (y0 + y1) - 0.75f, 7.0f, 1.5f);
        }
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
        setColour (VoxalistColours::stripFaceColourId, VoxalistColours::textCream);
        setColour (VoxalistColours::stripKnobColourId, VoxalistColours::textCream);
        setColour (VoxalistColours::stripInkColourId, VoxalistColours::inkDark);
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
        const auto ink = VoxalistColours::inkOf (slider);

        // Thin rounded track + value arc in the strip's ink (from 12 o'clock on bipolar pots).
        const auto arcR = radius + 3.0f;
        const auto bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0
                          && std::abs (slider.getMinimum() + slider.getMaximum()) < 0.01;
        const auto anchor = bipolar ? (rotaryStartAngle + rotaryEndAngle) * 0.5f : rotaryStartAngle;
        const juce::PathStrokeType arcStroke (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        juce::Path track;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour (darkSurface ? slider.findColour (juce::Slider::rotarySliderOutlineColourId) : ink.withAlpha (0.18f));
        g.strokePath (track, arcStroke);
        if (std::abs (angle - anchor) > 0.01f)
        {
            juce::Path value;
            value.addCentredArc (cx, cy, arcR, arcR, 0.0f, anchor, angle, true);
            g.setColour (darkSurface ? slider.findColour (juce::Slider::rotarySliderFillColourId) : ink.withAlpha (0.75f));
            g.strokePath (value, arcStroke);
        }

        // Solid disc on a soft drop shadow, a faint darker edge, and a small dot pointer near the rim
        // (white on coloured / dark knobs, near-black on light ones). Knob colour: the strip's, or the
        // slider's own fill (e.g. EQ band colours); cream on dark surfaces.
        const auto knobCol = darkSurface ? VoxalistColours::textCream
                           : slider.isColourSpecified (juce::Slider::rotarySliderFillColourId)
                               ? slider.findColour (juce::Slider::rotarySliderFillColourId)
                               : slider.findColour (VoxalistColours::stripKnobColourId, true);
        const auto r = radius - 1.0f;
        juce::Path disc;
        disc.addEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f);
        juce::DropShadow (juce::Colours::black.withAlpha (0.36f), juce::roundToInt (r * 0.18f + 2.0f),
                          { 0, juce::roundToInt (r * 0.05f + 1.0f) }).drawForPath (g, disc);
        g.setColour (knobCol);
        g.fillPath (disc);
        g.setColour (knobCol.darker (0.30f).withAlpha (0.8f));
        g.strokePath (disc, juce::PathStrokeType (1.0f));

        const auto dotR = juce::jmax (1.8f, r * 0.075f), d = r * 0.74f;
        g.setColour (VoxalistColours::relativeLuminance (knobCol) > 0.55f ? juce::Colour (0xff1d1e23) : juce::Colour (0xfff6f4f1));
        g.fillEllipse (cx + std::sin (angle) * d - dotR, cy - std::cos (angle) * d - dotR, dotR * 2.0f, dotR * 2.0f);
    }
};

// Height of the effect-name header shared by rack cards and the Master I/O strip.
inline constexpr int stripHeaderHeight = 32;

// Analog VU gain-reduction meter: backlit ivory face under glass, a true VU scale
// (needle travel proportional to voltage, -20..+3 with 0 VU at ~69% of the arc and a
// red zone above it), the needle resting at 0 and swinging left as gain reduction
// rises, and its pivot under a dark hood that carries the exact dB readout.
class VuGrMeter final : public juce::Component
{
public:
    void setGainReductionDb (float grDb)
    {
        smoothedGr = 0.72f * smoothedGr + 0.28f * juce::jlimit (0.0f, 22.0f, grDb);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        static const juce::Colour ink { 0xff1e1b16 }, red { 0xffc4302b };
        const auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff111317)); // bezel
        g.fillRect (b);

        const auto face = b.reduced (3.0f);
        const auto hood = face.withTop (face.getBottom() - 19.0f);
        const auto dial = face.withBottom (hood.getY());

        // Warm backlight, brightest low and centre like a lamp behind the scale.
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffbf3dd), dial.getCentreX(), dial.getBottom(),
                                                 juce::Colour (0xffe0cc9c), dial.getX(), dial.getY(), true));
        g.fillRect (dial);

        // Flat arc like a real VU: pivot well below the window, widest radius whose end
        // labels (12 px out) still clear the bezel, labels 10 px under the top edge.
        constexpr float halfArc = 0.62f; // radians either side of vertical
        const float r = juce::jmax (20.0f, (face.getWidth() * 0.5f - 12.0f) / std::sin (halfArc) - 12.0f);
        const float cx = dial.getCentreX();
        const float pivotY = dial.getY() + 22.0f + r;
        const auto toLin = [] (float db) { return std::pow (10.0f, db / 20.0f); };
        const auto angleFor = [&] (float db) // VU law: -20 at the left end, +3 at the right
        {
            const float t = (toLin (db) - toLin (-20.0f)) / (toLin (3.0f) - toLin (-20.0f));
            return -halfArc + 2.0f * halfArc * t;
        };
        const auto at = [&] (float ang, float radius) { return juce::Point<float> (cx + std::sin (ang) * radius, pivotY - std::cos (ang) * radius); };

        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (dial.toNearestInt());

            juce::Path scale;
            scale.addCentredArc (cx, pivotY, r, r, 0.0f, -halfArc, angleFor (0.0f), true);
            g.setColour (ink);
            g.strokePath (scale, juce::PathStrokeType (1.1f));
            juce::Path redZone;
            redZone.addCentredArc (cx, pivotY, r + 2.5f, r + 2.5f, 0.0f, angleFor (0.0f), halfArc, true);
            g.setColour (red);
            g.strokePath (redZone, juce::PathStrokeType (4.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

            g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
            for (float db : { -20.0f, -10.0f, -7.0f, -5.0f, -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f })
            {
                const float ang = angleFor (db);
                g.setColour (db > 0.0f ? red : ink);
                g.drawLine ({ at (ang, r), at (ang, r + (db == 0.0f ? 7.0f : 5.0f)) }, db == 0.0f ? 1.6f : 1.1f);
                const auto lp = at (ang, r + 12.0f);
                g.drawText (juce::String ((int) std::abs (db)), juce::Rectangle<float> (lp.x - 9.0f, lp.y - 5.5f, 18.0f, 11.0f),
                            juce::Justification::centred, false);
            }
            for (float db : { -15.0f, -8.5f, -6.0f, -4.0f, -2.5f, -1.5f, -0.5f, 0.5f, 1.5f, 2.5f }) // minor ticks
            {
                const float ang = angleFor (db);
                g.setColour ((db > 0.0f ? red : ink).withAlpha (0.75f));
                g.drawLine ({ at (ang, r), at (ang, r + 3.0f) }, 0.9f);
            }

            g.setColour (ink.withAlpha (0.78f));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText ("GR", juce::Rectangle<float> (cx - 20.0f, dial.getBottom() - 22.0f, 40.0f, 13.0f),
                        juce::Justification::centred, false);

            // Needle with a soft shadow on the face.
            const float ang = angleFor (-juce::jmin (smoothedGr, 21.0f));
            const auto tip = at (ang, r + 6.0f);
            g.setColour (juce::Colours::black.withAlpha (0.16f));
            g.drawLine ({ juce::Point<float> (cx + 1.5f, pivotY + 1.5f), tip.translated (1.5f, 1.5f) }, 2.0f);
            g.setColour (ink);
            g.drawLine ({ juce::Point<float> (cx, pivotY), tip }, 1.4f);

            // Glass: a faint sheen across the top, a shadow under the bezel lip.
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.20f), cx, dial.getY(),
                                                     juce::Colours::white.withAlpha (0.0f), cx, dial.getY() + dial.getHeight() * 0.45f, false));
            g.fillRect (dial);
            g.setColour (juce::Colours::black.withAlpha (0.22f));
            g.fillRect (dial.withHeight (2.0f));
        }

        g.setColour (juce::Colour (0xff17191e));
        g.fillRect (hood);
        g.setColour (juce::Colour (0xff2c3038));
        g.fillRect (hood.withHeight (1.0f));
        g.setColour (juce::Colour (0xffe9e1cd));
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText ((smoothedGr >= 0.05f ? "-" : "") + juce::String (smoothedGr, 1) + " dB", hood.withTrimmedTop (1.0f),
                    juce::Justification::centred, false);
    }

private:
    float smoothedGr = 0.0f;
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
