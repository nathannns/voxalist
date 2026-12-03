#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "VoxalistLookAndFeel.h"

// Single-color Pure White (#ffffff) round LED power jewel inside a dark recessed
// circular bezel so on/off state is 100% unmistakable across all pastel channel strips.
class LedPowerButton final : public juce::ToggleButton
{
public:
    LedPowerButton()
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::ToggleButton::mouseUp (e);
        giveAwayKeyboardFocus();
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const auto b = getLocalBounds().toFloat().reduced (2.5f);
        const auto r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const auto cx = b.getCentreX(), cy = b.getCentreY();
        const bool on = getToggleState();

        g.setColour (juce::Colour (0xff121d30));
        g.fillEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour (highlighted ? VoxalistColours::inkOf (*this) : VoxalistColours::inkOf (*this).withAlpha (0.60f));
        g.drawEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f, 1.0f);

        const float inner = r * 0.56f;
        if (on)
        {
            g.setColour (juce::Colours::white.withAlpha (0.38f));
            g.fillEllipse (cx - inner - 2.0f, cy - inner - 2.0f, (inner + 2.0f) * 2.0f, (inner + 2.0f) * 2.0f);
        }
        g.setColour (on ? juce::Colours::white : juce::Colour (0xff2b3547));
        g.fillEllipse (cx - inner, cy - inner, inner * 2.0f, inner * 2.0f);

        if (hasKeyboardFocus (false))
        {
            g.setColour (VoxalistColours::inkOf (*this));
            g.drawEllipse (cx - r - 1.5f, cy - r - 1.5f, (r + 1.5f) * 2.0f, (r + 1.5f) * 2.0f, 1.4f);
        }
    }
};

class RackKnobCell final : public juce::Component
{
public:
    RackKnobCell (juce::AudioProcessorValueTreeState& apvts,
                  const juce::String& paramId,
                  const juce::String& label,
                  juce::Colour ink)
        : title (label)
    {
        setInterceptsMouseClicks (false, true);
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setScrollWheelEnabled (false); // a swipe over the rack must not move knobs
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 68, 14);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                                    juce::MathConstants<float>::pi * 2.8f, true);
        slider.setColour (juce::Slider::textBoxTextColourId, ink.withAlpha (0.92f));
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        attachment = attachControlWithReset (apvts, paramId, slider);
    }

    const juce::Slider& getSlider() const noexcept { return slider; }
    juce::Slider& getSliderForGestures() noexcept { return slider; } // for gesture hooks (EQ 73 Link I/O)

    void paint (juce::Graphics& g) override
    {
        g.setColour (VoxalistColours::inkOf (*this));
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText (title, 0, titleY, getWidth(), 12, juce::Justification::centred, false);
    }

    void resized() override
    {
        const auto b = getLocalBounds().reduced (1, 1);
        const int rotaryBox = juce::jmin (70, b.getWidth());
        // 13 px title + 10 px kept free, so a short row shrinks the knob instead of
        // pushing its value box against the next row's title.
        const int sliderH = juce::jmax (28, juce::jmin (b.getHeight() - 23, rotaryBox + 14));
        const int groupH = 13 + sliderH;
        titleY = b.getY() + juce::jmax (0, (b.getHeight() - groupH) / 2);
        slider.setBounds (b.getX(), titleY + 13, b.getWidth(), sliderH);
    }

private:
    juce::String title;
    int titleY = 1;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// A fader in its reference's look (VoxalistFaders): the slot can be a live level meter, and a valueBox /
// badge cap carries the value. Paints itself; the travel is JUCE's, so the cap sits where the mouse puts it.
class FaderSlider final : public juce::Slider
{
public:
    struct Style
    {
        VoxalistFaders::Cap cap = VoxalistFaders::Cap::ribbed;
        juce::Colour capColour = VoxalistFaders::ribbedDark;  // ring / badge accent, ribbed face
        juce::Colour meterColour {};                          // the meter's fill, when wellWidth > 0
        float wellWidth = 0.0f;                               // > 0: the slot is a level meter this wide
        bool reduction = false;                               // the meter shows reduction, from the top
        int marks = 0;                                        // faint scale marks: -1 left, +1 right
        bool centreMark = false;                              // a stronger mark at the middle (0 dB of +-12)
        bool reductionWell = false;                           // RVox Comp: a wide well with a 6 dB scale
    };

    FaderSlider (const Style& s, bool vertical) : style (s)
    {
        setSliderStyle (vertical ? juce::Slider::LinearVertical : juce::Slider::LinearHorizontal);
        setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        setScrollWheelEnabled (false); // a swipe over the rack must not move faders
    }

    // The meter, in dB on the fader's own scale (a reduction meter takes dB of reduction). Instant rise, eased fall.
    void setMeterDb (float db)
    {
        const auto at = [this] (double v) { return (float) valueToProportionOfLength (juce::jlimit (getMinimum(), getMaximum(), v)); };
        const float target = style.reduction ? 1.0f - at (-db) : at (db);
        const float next = target >= fill ? target : fill + 0.3f * (target - fill);
        if (std::abs (next - fill) < 0.002f) return;
        fill = next;
        repaint();
    }

    std::function<void()> onDoubleClick; // set: replaces the default double-click reset (two-value faders)

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (onDoubleClick) onDoubleClick();
        else juce::Slider::mouseDoubleClick (e);
    }

    void paint (juce::Graphics& g) override
    {
        namespace VF = VoxalistFaders;
        const bool vertical = isVertical();
        const auto c = getLocalBounds().toFloat().getCentre();
        const auto pos = [this] (double v) { return getPositionOfValue (v); };
        const float lo = juce::jmin (pos (getMinimum()), pos (getMaximum())), hi = juce::jmax (pos (getMinimum()), pos (getMaximum()));
        const auto slotRect = [&] (float w) { return vertical ? juce::Rectangle<float> (c.x - w * 0.5f, lo - 4.0f, w, hi - lo + 8.0f)
                                                              : juce::Rectangle<float> (lo - 4.0f, c.y - w * 0.5f, hi - lo + 8.0f, w); };
        const auto point = [&] (double v) { return vertical ? juce::Point<float> (c.x, pos (v)) : juce::Point<float> (pos (v), c.y); };

        if (style.marks != 0 && vertical)
        {
            const float offset = style.wellWidth > 0.0f ? style.wellWidth * 0.5f + 3.5f : VF::capSize (style.cap).y * 0.5f + 3.0f;
            VF::drawMarks (g, c.x + (float) style.marks * offset, lo, hi, style.marks, VoxalistColours::inkOf (*this), style.centreMark);
        }

        if (style.reductionWell)
        {
            const auto wellR = slotRect ((float) getWidth() - 18.0f);
            VF::drawReductionWell (g, wellR, fill);
            g.setColour (style.capColour); // the badge rides a line across the well
            g.fillRect (wellR.getX(), point (getValue()).y - 1.0f, wellR.getWidth(), 2.0f);
        }
        else if (style.wellWidth > 0.0f)
        {
            VF::drawMeter (g, slotRect (style.wellWidth), fill, style.reduction, style.meterColour);
        }
        else
        {
            g.setColour (VF::slotFor (VoxalistColours::faceOf (*this)));
            g.fillRoundedRectangle (slotRect (3.0f).reduced (vertical ? 0.0f : 2.5f, vertical ? 2.5f : 0.0f), 1.5f);
        }

        if (getSliderStyle() == juce::Slider::TwoValueVertical)
        {
            VF::drawCap (g, point (getMinValue()), true, style.cap, style.capColour);
            VF::drawCap (g, point (getMaxValue()), true, style.cap, style.capColour);
            return;
        }
        const bool labelled = style.cap == VF::Cap::valueBox || style.cap == VF::Cap::badge;
        VF::drawCap (g, point (getValue()), vertical, style.cap, style.capColour, labelled ? juce::String (getValue(), 1) : juce::String());
    }

private:
    Style style;
    float fill = 0.0f;
};

// A fader cell: title above, the value below (a horizontal fader: right of the title) unless the cap carries it.
// meterIndex: which of the slot's fader meters (RackChainEngine::getSlotFaderMeterDb) its slot shows, -1 = none.
// Rebirth's Comp sits in a lighter housing.
class RackFaderCell final : public juce::Component
{
public:
    RackFaderCell (juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId, const juce::String& label,
                   const FaderSlider::Style& style, bool vertical, int meterIdx)
        : meterIndex (meterIdx), title (label), slider (style, vertical), isVertical (vertical), housing (style.reductionWell),
          valueInCap (style.cap == VoxalistFaders::Cap::valueBox || style.cap == VoxalistFaders::Cap::badge)
    {
        setInterceptsMouseClicks (false, true);
        slider.onValueChange = [this] { if (! valueInCap) repaint(); };
        addAndMakeVisible (slider);
        attachment = attachControlWithReset (apvts, paramId, slider);
    }

    void setMeterDb (float db) { slider.setMeterDb (db); }

    void paint (juce::Graphics& g) override
    {
        const auto ink = VoxalistColours::inkOf (*this);
        if (housing)
        {
            g.setColour (VoxalistColours::faceOf (*this).brighter (0.18f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f, 0.0f), 12.0f);
        }
        g.setColour (ink);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        if (isVertical) g.drawText (title, 0, 5, getWidth(), 12, juce::Justification::centred, false);
        else            g.drawText (title, 3, 0, getWidth() - 6, 12, juce::Justification::centredLeft, false);
        if (valueInCap) return;
        const auto value = slider.getTextFromValue (slider.getValue());
        g.setColour (ink.withAlpha (0.92f));
        if (isVertical)
        {
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawFittedText (value, 0, getHeight() - 15, getWidth(), 14, juce::Justification::centred, 1, 0.7f); // narrow Rebirth columns
        }
        else
        {
            g.drawText (value, 3, 0, getWidth() - 6, 12, juce::Justification::centredRight, false);
        }
    }

    void resized() override
    {
        if (isVertical) slider.setBounds (getLocalBounds().withTrimmedTop (housing ? 22 : 18).withTrimmedBottom (valueInCap ? (housing ? 8 : 0) : 18));
        else            slider.setBounds (getLocalBounds().withTrimmedTop (12));
    }

    const int meterIndex;

private:
    juce::String title;
    FaderSlider slider;
    const bool isVertical, housing, valueInCap;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// Rider's RANGE (Min and Max caps on one slot) and RIDER (the live ride, display only) side by side, the
// range window shaded across both like Vocal Rider's fader. +-12 dB.
class RideRangeCell final : public juce::Component
{
public:
    RideRangeCell (juce::AudioProcessorValueTreeState& apvts, int slotIndex)
        : range ({ VoxalistFaders::Cap::ribbed, VoxalistFaders::ribbedDark }, true)
    {
        setInterceptsMouseClicks (false, true);
        range.setSliderStyle (juce::Slider::TwoValueVertical);
        range.setRange (-12.0, 12.0, 0.1);
        range.setMinAndMaxValues (-12.0, 12.0, juce::dontSendNotification);
        auto& pMin = *apvts.getParameter (VoxalistRack::slotParamId (slotIndex, "vrMin"));
        auto& pMax = *apvts.getParameter (VoxalistRack::slotParamId (slotIndex, "vrMax"));
        minAttach = std::make_unique<juce::ParameterAttachment> (pMin, [this] (float v) { range.setMinValue (v, juce::dontSendNotification, true); repaint(); }, apvts.undoManager);
        maxAttach = std::make_unique<juce::ParameterAttachment> (pMax, [this] (float v) { range.setMaxValue (v, juce::dontSendNotification, true); repaint(); }, apvts.undoManager);
        range.onDragStart = [this] { dragged = range.getThumbBeingDragged(); if (auto* a = attachFor (dragged)) a->beginGesture(); };
        range.onValueChange = [this]
        {
            if (dragged == 1) minAttach->setValueAsPartOfGesture ((float) range.getMinValue());
            if (dragged == 2) maxAttach->setValueAsPartOfGesture ((float) range.getMaxValue());
            repaint();
        };
        range.onDragEnd = [this] { if (auto* a = attachFor (dragged)) a->endGesture(); dragged = -1; };
        range.onDoubleClick = [this, &pMin, &pMax]
        {
            minAttach->setValueAsCompleteGesture (pMin.convertFrom0to1 (pMin.getDefaultValue()));
            maxAttach->setValueAsCompleteGesture (pMax.convertFrom0to1 (pMax.getDefaultValue()));
        };
        minAttach->sendInitialUpdate();
        maxAttach->sendInitialUpdate();
        addAndMakeVisible (range);
    }

    void setRide (float db)
    {
        if (std::abs (db - rideDb) < 0.02f) return;
        rideDb = db;
        repaint (riderColumn());
    }

    void paint (juce::Graphics& g) override
    {
        namespace VF = VoxalistFaders;
        const auto ink = VoxalistColours::inkOf (*this);
        const auto col = riderColumn();
        const float rx = (float) col.getCentreX();
        const auto yOf = [this] (double db) { return (float) range.getY() + range.getPositionOfValue (juce::jlimit (-12.0, 12.0, db)); };
        g.setColour (ink);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText ("RANGE", range.getX(), 5, range.getWidth(), 12, juce::Justification::centred, false);
        g.drawText ("RIDER", col.getX(), 5, col.getWidth(), 12, juce::Justification::centred, false);

        const float yMax = yOf (range.getMaxValue()), yMin = yOf (range.getMinValue()), rangeX = (float) range.getBounds().getCentreX();
        g.setColour (ink.withAlpha (0.08f));
        g.fillRoundedRectangle (rangeX - 12.0f, yMax, rx - rangeX + 24.0f, yMin - yMax, 4.0f);

        const float top = yOf (12.0), bottom = yOf (-12.0);
        g.setColour (VF::slotFor (VoxalistColours::faceOf (*this)));
        g.fillRoundedRectangle (rx - 2.0f, top - 1.5f, 4.0f, bottom - top + 3.0f, 2.0f);
        VF::drawMarks (g, rx + VF::capSize (VF::Cap::ribbedLarge).y * 0.5f + 3.0f, top, bottom, 1, ink, true);
        VF::drawCap (g, { rx, yOf (rideDb) }, true, VF::Cap::ribbedLarge, VF::ribbedLight);

        const auto signedDb = [] (double v)
        {
            const auto s = std::abs (v - std::round (v)) < 0.05 ? juce::String (juce::roundToInt (v)) : juce::String (v, 1);
            return v > 0.04 ? "+" + s : s;
        };
        g.setColour (ink.withAlpha (0.92f));
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText (signedDb (range.getMinValue()) + " / " + signedDb (range.getMaxValue()), range.getX() - 4, getHeight() - 15, range.getWidth() + 8, 14,
                    juce::Justification::centred, false);
        g.drawText ((rideDb >= 0.05f ? "+" : "") + juce::String (rideDb, 1) + " dB", col.getX(), getHeight() - 15, col.getWidth(), 14,
                    juce::Justification::centred, false);
    }

    void resized() override
    {
        range.setBounds (0, 18, juce::roundToInt ((float) getWidth() * 0.45f), getHeight() - 36);
    }

private:
    juce::Rectangle<int> riderColumn() const { return getLocalBounds().withTrimmedLeft (range.getRight()); }
    juce::ParameterAttachment* attachFor (int thumb) const { return thumb == 1 ? minAttach.get() : thumb == 2 ? maxAttach.get() : nullptr; }

    FaderSlider range;
    std::unique_ptr<juce::ParameterAttachment> minAttach, maxAttach;
    int dragged = -1;
    float rideDb = 0.0f;
};

// RAII toggle wrapper: attachment is declared AFTER button so C++ reverse member
// destruction guarantees ~ButtonParameterAttachment runs while button is alive.
struct AttachedToggle
{
    RackToggleButton button;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;

    AttachedToggle (juce::AudioProcessorValueTreeState& apvts,
                    const juce::String& paramId,
                    const juce::String& label,
                    juce::Colour col)
        : button (label, col),
          attachment (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, paramId, button))
    {
    }
};

class SegmentedChoicePills final : public juce::Component,
                                   private juce::AudioProcessorParameter::Listener
{
public:
    SegmentedChoicePills (juce::AudioProcessorValueTreeState& state,
                          const juce::String& paramId,
                          const juce::StringArray& labels,
                          juce::Colour accentCol,
                          bool headerBarStyle = false)
        : apvts (state), parameterId (paramId), accent (accentCol)
    {
        param = apvts.getParameter (parameterId);
        numChoices = labels.size();

        for (int i = 0; i < numChoices; ++i)
        {
            auto btn = std::make_unique<RackToggleButton> (labels[i], accent);
            btn->setHeaderStyle (headerBarStyle);
            btn->setClickingTogglesState (false);
            btn->onClick = [this, i]
            {
                if (param != nullptr && numChoices > 1)
                {
                    param->setValueNotifyingHost ((float) i / (float) (numChoices - 1));
                }
            };
            addAndMakeVisible (*btn);
            buttons.push_back (std::move (btn));
        }

        if (param != nullptr)
        {
            param->addListener (this);
        }
        syncFromParam();
    }

    ~SegmentedChoicePills() override
    {
        if (param != nullptr)
        {
            param->removeListener (this);
        }
    }

    void resized() override
    {
        if (buttons.empty())
        {
            return;
        }
        auto b = getLocalBounds();
        const int gap = 2;
        const int w = (b.getWidth() - gap * ((int) buttons.size() - 1)) / (int) buttons.size();
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const int x = b.getX() + (int) i * (w + gap);
            buttons[i]->setBounds (x, b.getY(), i + 1 == buttons.size() ? b.getRight() - x : w, b.getHeight());
        }
    }

private:
    void syncFromParam()
    {
        if (param == nullptr || numChoices <= 0)
        {
            return;
        }
        const int idx = juce::jlimit (0, numChoices - 1, juce::roundToInt (param->getValue() * (float) (numChoices - 1)));
        for (int i = 0; i < (int) buttons.size(); ++i)
        {
            buttons[(size_t) i]->setToggleState (i == idx, juce::dontSendNotification);
        }
    }

    void parameterValueChanged (int, float) override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SegmentedChoicePills> (this)]
        {
            if (safe != nullptr)
            {
                safe->syncFromParam();
            }
        });
    }

    void parameterGestureChanged (int, bool) override {}

    juce::AudioProcessorValueTreeState& apvts;
    juce::String parameterId;
    juce::RangedAudioParameter* param = nullptr;
    juce::Colour accent;
    int numChoices = 0;
    std::vector<std::unique_ptr<RackToggleButton>> buttons;
};

// Interactive mini Pro-Q 2 / Renaissance EQ display embedded right inside
// the vertical EQ rack module card (with draggable L/1/2/3/4/R nodes,
// scroll-wheel Q, live FFT spectrum, and top-left expand button to open the
// full-size EQ overlay when desired).
// The small "open full controls" icon in a screen's top-left corner (EQ, Gate).
inline juce::Rectangle<float> expandIconRect() noexcept { return { 6.0f, 6.0f, 15.0f, 15.0f }; }

inline void drawExpandIcon (juce::Graphics& g)
{
    const auto ex = expandIconRect();
    g.setColour (juce::Colour (0xcc141820));
    g.fillRect (ex);
    g.setColour (VoxalistColours::textMuted.brighter (0.2f));
    g.drawRect (ex, 1.0f);
    const float x1 = ex.getX() + 3.5f, y1 = ex.getBottom() - 3.5f;
    const float x2 = ex.getRight() - 3.5f, y2 = ex.getY() + 3.5f;
    g.drawLine (x1, y1, x2, y2, 1.15f);
    g.drawLine (x2 - 3.2f, y2, x2, y2, 1.15f);
    g.drawLine (x2, y2, x2, y2 + 3.2f, 1.15f);
    g.drawLine (x1, y1 - 3.2f, x1, y1, 1.15f);
    g.drawLine (x1, y1, x1 + 3.2f, y1, 1.15f);
}

class InCardCurveEqScreen final : public juce::Component
{
public:
    InCardCurveEqScreen (VoxalistAudioProcessor& proc, int slotIdx,
                         std::function<void (int)> onBandSelectedCallback,
                         std::function<void()> onExpandClickedCallback)
        : processor (proc), apvts (proc.getApvts()), slotIndex (slotIdx),
          onBandSelected (std::move (onBandSelectedCallback)),
          onExpandClicked (std::move (onExpandClickedCallback))
    {
    }

    void setSelectedNode (int idx)
    {
        selectedNode = juce::jlimit (0, CurveEq::highCut, idx);
        repaint();
    }

    void tickSpectrum()
    {
        rtaEngine.updateFromFifo (processor.getRackEngine().getSlotSpectrumFifo (slotIndex),
                                  processor.getRackEngine().getHostSampleRate());
        repaint();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto r = plotArea();
        cursorHz = r.contains (e.position) ? xToHz (e.position.x, r) : -1.0f;
        const bool overInteractive = expandRect().contains (e.position) || hitNode (e.position) >= 0;
        setMouseCursor (overInteractive ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        cursorHz = -1.0f;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (expandRect().contains (e.position))
        {
            if (onExpandClicked) onExpandClicked();
            return;
        }
        const int hit = hitNode (e.position);
        if (hit >= 0)
        {
            draggingNode = hit;
            selectedNode = hit;
            if (onBandSelected) onBandSelected (hit);
            repaint();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (draggingNode < 0)
        {
            return;
        }
        const auto r = plotArea();
        const float hz = xToHz (juce::jlimit (r.getX(), r.getRight(), e.position.x), r);
        const float db = yToDb (juce::jlimit (r.getY(), r.getBottom(), e.position.y), r);

        VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, CurveEq::freqIds[(size_t) draggingNode]), hz);
        if (CurveEq::isBand (draggingNode))
        {
            VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, CurveEq::gainIds[(size_t) draggingNode]), db);
        }
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        draggingNode = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int hit = hitNode (e.position);
        if (CurveEq::isBand (hit))
        {
            VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, CurveEq::gainIds[(size_t) hit]), 0.0f);
        }
        else if (hit == CurveEq::lowCut)
        {
            VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, "veqHpf"), 20.0f);
        }
        else if (hit == CurveEq::highCut)
        {
            VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, "veqLpf"), 20000.0f);
        }
        else if (onExpandClicked)
        {
            onExpandClicked();
        }
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (! CurveEq::isBand (selectedNode))
        {
            return;
        }
        if (auto* qp = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, CurveEq::qIds[(size_t) selectedNode])))
        {
            qp->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, qp->getValue() + wheel.deltaY * 0.14f));
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (b);

        const auto r = plotArea();
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (getLocalBounds());

            // Frequency grid lines + labels across the 2x-wide OLED EQ display.
            g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
            static constexpr std::array<float, 8> gridFreqs { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
            static constexpr std::array<const char*, 8> gridLabels { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
            for (size_t gi = 0; gi < gridFreqs.size(); ++gi)
            {
                const float gx = hzToX (gridFreqs[gi], r);
                const bool major = (gridFreqs[gi] == 100.0f || gridFreqs[gi] == 1000.0f || gridFreqs[gi] == 10000.0f);
                g.setColour (juce::Colours::white.withAlpha (major ? 0.10f : 0.045f));
                g.drawVerticalLine (juce::roundToInt (gx), b.getY(), b.getBottom());
                g.setColour (VoxalistColours::textDim.brighter (0.15f));
                g.drawText (gridLabels[gi], juce::roundToInt (gx - 13.0f), juce::roundToInt (b.getBottom() - 13.0f),
                            26, 11, juce::Justification::centred, false);
            }
            for (float dbLine : { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f })
            {
                const float gy = dbToY (dbLine, r);
                g.setColour (juce::Colours::white.withAlpha (dbLine == 0.0f ? 0.20f : 0.05f));
                g.drawHorizontalLine (juce::roundToInt (gy), r.getX(), r.getRight());
            }
            const float zeroY = dbToY (0.0f, r);

            // Calibrated Pre/Post RTA + Peak-Hold spectrum movement.
            const double sr = juce::jmax (44100.0, processor.getRackEngine().getHostSampleRate());
            rtaEngine.drawSpectrum (g, r, sr);

            if (cursorHz >= 20.0f && draggingNode < 0)
            {
                const float rtaDb = rtaEngine.pooledPostDb (sr, cursorHz * 0.94f, cursorHz * 1.06f);
                const auto fStr = cursorHz >= 1000.0f ? (juce::String (cursorHz * 0.001f, 2) + "k")
                                                      : (juce::String (juce::roundToInt (cursorHz)) + "Hz");
                const auto txt = fStr + (rtaDb > -85.0f ? ("  " + juce::String (rtaDb, 0) + "dB") : juce::String());
                g.setColour (VoxalistColours::textCream.withAlpha (0.85f));
                g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
                g.drawText (txt, juce::roundToInt (r.getRight() - 118.0f), 5, 112, 13, juce::Justification::centredRight, false);
            }

            // Composite EQ curve.
            const auto rd = [&] (const char* s) -> double
            {
                if (const auto* p = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, s)))
                    return p->load (std::memory_order_relaxed);
                return 0.0;
            };
            const double hpfF = rd ("veqHpf"); const bool hpf24 = rd ("veqHpf24") >= 0.5;
            const double lpfF = rd ("veqLpf"); const bool lpf24 = rd ("veqLpf24") >= 0.5;
            constexpr int nb = CurveEq::numBands;
            std::array<double, nb> bF {}, bG {}, bQ {};
            std::array<TptSvf::Mode, nb> bMode {};
            for (int bi = 0; bi < nb; ++bi)
            {
                bF[(size_t) bi] = rd (CurveEq::freqIds[(size_t) bi + 1]);
                bG[(size_t) bi] = rd (CurveEq::gainIds[(size_t) bi + 1]);
                bQ[(size_t) bi] = rd (CurveEq::qIds[(size_t) bi + 1]);
                const auto* shelfId = CurveEq::shelfIdFor (bi);
                bMode[(size_t) bi] = CurveEq::modeFor (bi, shelfId != nullptr && rd (shelfId) >= 0.5);
            }

            // The DSP's own designs (bands + low-pass matched to analog), built once per paint.
            std::array<TptSvf, nb> bandFilters;
            for (size_t bi = 0; bi < (size_t) nb; ++bi)
                bandFilters[bi].setMatched (bMode[bi], sr, bF[bi], CurveEq::designQ (bMode[bi] != TptSvf::Mode::bell, bQ[bi]), bG[bi]);
            TptSvf lpfA, lpfB;
            lpfA.setMatched (TptSvf::Mode::lowPass, sr, lpfF, lpf24 ? 0.5412 : 0.7071);
            lpfB.setMatched (TptSvf::Mode::lowPass, sr, lpfF, 1.3066);

            // Pro-Q 2 shaded individual band fills + glowing composite curve.
            std::array<juce::Path, nb> bandFills;
            juce::Path curve;
            const int pts = juce::jmax (64, (int) r.getWidth() / 2);
            for (int i = 0; i <= pts; ++i)
            {
                const float x = r.getX() + (float) i * (r.getWidth() / (float) pts);
                const double hz = xToHz (x, r);
                double total = 0.0;
                if (hpfF > 20.5)
                {
                    total += TptSvf::magnitudeDb (TptSvf::Mode::highPass, sr, hpfF, hpf24 ? 0.5412 : 0.7071, 0.0, hz);
                    if (hpf24) total += TptSvf::magnitudeDb (TptSvf::Mode::highPass, sr, hpfF, 1.3066, 0.0, hz);
                }
                if (lpfF < 19900.0)
                {
                    total += lpfA.responseDb (sr, hz);
                    if (lpf24) total += lpfB.responseDb (sr, hz);
                }

                for (size_t bi = 0; bi < (size_t) nb; ++bi)
                {
                    const double d = std::abs (bG[bi]) > 0.02 ? bandFilters[bi].responseDb (sr, hz) : 0.0;
                    total += d;
                    const float by = dbToY ((float) d, r);
                    if (i == 0) { bandFills[bi].startNewSubPath (x, zeroY); bandFills[bi].lineTo (x, by); }
                    else        { bandFills[bi].lineTo (x, by); }
                }

                const float y = dbToY ((float) total, r);
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
            for (int bi = 0; bi < nb; ++bi)
            {
                bandFills[(size_t) bi].lineTo (r.getRight(), zeroY);
                bandFills[(size_t) bi].closeSubPath();
                g.setColour (juce::Colour (CurveEq::colours[(size_t) (bi + 1)]).withAlpha (selectedNode == bi + 1 ? 0.22f : 0.09f));
                g.fillPath (bandFills[(size_t) bi]);
            }
            g.setColour (juce::Colour (0xfff5d57a).withAlpha (0.28f));
            g.strokePath (curve, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (juce::Colour (0xffffde82));
            g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Draggable sharp-edged square band handles (L, 1-5, R).
            g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
            for (int i = 0; i < CurveEq::numNodes; ++i)
            {
                const auto p = nodePos (i, r);
                const float half = (i == selectedNode) ? 6.8f : 5.6f;
                const juce::Rectangle<float> box (p.x - half, p.y - half, half * 2.0f, half * 2.0f);
                const juce::Colour c (CurveEq::colours[(size_t) i]);
                if (i == selectedNode)
                {
                    g.setColour (c.withAlpha (0.32f));
                    g.fillRect (box.expanded (3.0f));
                }
                g.setColour (c);
                g.fillRect (box);
                g.setColour (juce::Colour (0xff0a0c10));
                g.drawRect (box, 1.0f);
                g.drawText (CurveEq::labels[(size_t) i], box.toNearestInt(), juce::Justification::centred, false);
            }

            drawExpandIcon (g);
        }

        g.setColour (VoxalistColours::borderSubtle);
        g.drawRect (b, 1.0f);
    }

private:
    juce::Rectangle<float> plotArea() const noexcept { return getLocalBounds().toFloat().reduced (6.0f, 8.0f); }
    juce::Rectangle<float> expandRect() const noexcept { return expandIconRect(); }

    static float hzToX (float hz, juce::Rectangle<float> r) noexcept
    {
        return r.getX() + (std::log10 (juce::jlimit (20.0f, 20000.0f, hz) / 20.0f) / 3.0f) * r.getWidth();
    }
    static float xToHz (float x, juce::Rectangle<float> r) noexcept
    {
        return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / juce::jmax (1.0f, r.getWidth())));
    }
    static float dbToY (float db, juce::Rectangle<float> r) noexcept
    {
        return r.getBottom() - ((juce::jlimit (-18.0f, 18.0f, db) + 18.0f) / 36.0f) * r.getHeight();
    }
    static float yToDb (float y, juce::Rectangle<float> r) noexcept
    {
        return juce::jlimit (0.0f, 1.0f, (r.getBottom() - y) / juce::jmax (1.0f, r.getHeight())) * 36.0f - 18.0f;
    }

    juce::Point<float> nodePos (int idx, juce::Rectangle<float> r) const noexcept
    {
        const float f = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, CurveEq::freqIds[(size_t) idx]))->load();
        float db = 0.0f;
        if (CurveEq::isBand (idx))
            db = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, CurveEq::gainIds[(size_t) idx]))->load();
        else if (idx == CurveEq::lowCut && f > 20.5f)
            db = -3.0f;
        else if (idx == CurveEq::highCut && f < 19900.0f)
            db = -3.0f;
        return { hzToX (f, r), dbToY (db, r) };
    }

    int hitNode (juce::Point<float> pt) const noexcept
    {
        const auto r = plotArea();
        int best = -1;
        float bestD = 11.0f;
        for (int i = 0; i < CurveEq::numNodes; ++i)
        {
            const float d = pt.getDistanceFrom (nodePos (i, r));
            if (d <= bestD) { bestD = d; best = i; }
        }
        return best;
    }

    VoxalistAudioProcessor& processor;
    juce::AudioProcessorValueTreeState& apvts;
    int slotIndex = 0, selectedNode = 3, draggingNode = -1;
    float cursorHz = -1.0f;
    std::function<void (int)> onBandSelected;
    std::function<void()> onExpandClicked;
    RtaAnalyzerEngine rtaEngine;
};

// Dynamic EQ screen, styled like EQ's: grid, live spectrum, each band's full-Range bell
// (shaded), the live curve (bright), and a numbered handle per band at its Freq / Range.
// Drag a handle for Freq (x) and Range (y), double-click turns the band off, the wheel sets Q.
class InCardDynamicEqScreen final : public juce::Component
{
public:
    static constexpr std::array<juce::uint32, 3> bandColours { 0xfff0be5b, 0xff5cd69a, 0xffb48cf0 };

    InCardDynamicEqScreen (VoxalistAudioProcessor& proc, int slotIdx, std::function<void (int)> onBandSelectedCallback)
        : processor (proc), apvts (proc.getApvts()), slotIndex (slotIdx), onBandSelected (std::move (onBandSelectedCallback))
    {
    }

    void setSelectedBand (int b) { selectedBand = juce::jlimit (0, 2, b); repaint(); }

    void tick()
    {
        rtaEngine.updateFromFifo (processor.getRackEngine().getSlotSpectrumFifo (slotIndex),
                                  processor.getRackEngine().getHostSampleRate());
        repaint();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (hitBand (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        draggingBand = hitBand (e.position);
        if (draggingBand >= 0)
        {
            selectedBand = draggingBand;
            if (onBandSelected) onBandSelected (draggingBand);
            repaint();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (draggingBand < 0) return;
        const auto r = plotArea();
        set (draggingBand, "F", xToHz (juce::jlimit (r.getX(), r.getRight(), e.position.x), r));
        set (draggingBand, "R", yToDb (juce::jlimit (r.getY(), r.getBottom(), e.position.y), r));
    }

    void mouseUp (const juce::MouseEvent&) override { draggingBand = -1; }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int hit = hitBand (e.position); hit >= 0)
            set (hit, "R", 0.0f);
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (auto* qp = apvts.getParameter (id (selectedBand, "Q")))
            qp->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, qp->getValue() + wheel.deltaY * 0.14f));
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (b);
        const auto r = plotArea();
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (getLocalBounds());

            g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
            static constexpr std::array<float, 8> gridFreqs { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
            static constexpr std::array<const char*, 8> gridLabels { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
            for (size_t gi = 0; gi < gridFreqs.size(); ++gi)
            {
                const float gx = hzToX (gridFreqs[gi], r);
                g.setColour (juce::Colours::white.withAlpha (gi % 3 == 1 ? 0.10f : 0.045f));
                g.drawVerticalLine (juce::roundToInt (gx), b.getY(), b.getBottom());
                g.setColour (VoxalistColours::textDim.brighter (0.15f));
                g.drawText (gridLabels[gi], juce::roundToInt (gx - 13.0f), juce::roundToInt (b.getBottom() - 13.0f), 26, 11,
                            juce::Justification::centred, false);
            }
            for (float dbLine : { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f })
            {
                g.setColour (juce::Colours::white.withAlpha (dbLine == 0.0f ? 0.20f : 0.05f));
                g.drawHorizontalLine (juce::roundToInt (dbToY (dbLine, r)), r.getX(), r.getRight());
            }

            const double sr = juce::jmax (44100.0, processor.getRackEngine().getHostSampleRate());
            rtaEngine.drawSpectrum (g, r, sr);

            const float zeroY = dbToY (0.0f, r);
            const int pts = juce::jmax (64, (int) r.getWidth() / 2);
            juce::Path live;
            std::array<juce::Path, 3> fills, moving; // full Range (static) and the band's live gain (animated)
            std::array<TptSvf, 3> fullBell, liveBell; // the DSP's matched bells, designed once per paint
            std::array<float, 3> now {};
            for (int band = 0; band < 3; ++band)
            {
                now[(size_t) band] = processor.getRackEngine().getSlotDynamicEqGain (slotIndex, band);
                fullBell[(size_t) band].setMatched (TptSvf::Mode::bell, sr, value (band, "F"), CurveEq::designQ (false, value (band, "Q")), value (band, "R"));
                liveBell[(size_t) band].setMatched (TptSvf::Mode::bell, sr, value (band, "F"), CurveEq::designQ (false, value (band, "Q")), now[(size_t) band]);
            }
            for (int i = 0; i <= pts; ++i)
            {
                const float x = r.getX() + (float) i * (r.getWidth() / (float) pts);
                const double hz = xToHz (x, r);
                double total = 0.0;
                for (int band = 0; band < 3; ++band)
                {
                    const double range = value (band, "R");
                    const double full = std::abs (range) > 0.01 ? fullBell[(size_t) band].responseDb (sr, hz) : 0.0;
                    const double nowDb = std::abs (now[(size_t) band]) > 0.01f ? liveBell[(size_t) band].responseDb (sr, hz) : 0.0;
                    total += nowDb;
                    const float fy = dbToY ((float) full, r), my = dbToY ((float) nowDb, r);
                    if (i == 0)
                    {
                        fills[(size_t) band].startNewSubPath (x, zeroY);
                        moving[(size_t) band].startNewSubPath (x, zeroY);
                    }
                    fills[(size_t) band].lineTo (x, fy);
                    moving[(size_t) band].lineTo (x, my);
                }
                const float y = dbToY ((float) total, r);
                if (i == 0) live.startNewSubPath (x, y); else live.lineTo (x, y);
            }
            for (int band = 0; band < 3; ++band)
            {
                const juce::Colour c (bandColours[(size_t) band]);
                const bool sel = band == selectedBand;
                g.setColour (c.withAlpha (sel ? 0.45f : 0.28f)); // outline of how far the band may go (still open)
                g.strokePath (fills[(size_t) band], juce::PathStrokeType (1.0f));
                for (auto* p : { &fills[(size_t) band], &moving[(size_t) band] })
                {
                    p->lineTo (r.getRight(), zeroY);
                    p->closeSubPath();
                }
                g.setColour (c.withAlpha (sel ? 0.10f : 0.05f));
                g.fillPath (fills[(size_t) band]);
                if (std::abs (now[(size_t) band]) > 0.01f) // what it is doing right now
                {
                    g.setColour (c.withAlpha (sel ? 0.62f : 0.46f));
                    g.fillPath (moving[(size_t) band]);
                }
            }
            g.setColour (juce::Colour (0xfff5d57a).withAlpha (0.28f));
            g.strokePath (live, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (juce::Colour (0xffffde82));
            g.strokePath (live, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            for (int band = 0; band < 3; ++band)
            {
                const auto p = handlePos (band, r);
                const float rad = band == selectedBand ? 7.5f : 6.5f;
                const juce::Colour c (bandColours[(size_t) band]);
                const bool active = std::abs (value (band, "R")) > 0.01;
                if (band == selectedBand)
                {
                    g.setColour (c.withAlpha (0.30f));
                    g.fillEllipse (p.x - rad - 3.0f, p.y - rad - 3.0f, (rad + 3.0f) * 2.0f, (rad + 3.0f) * 2.0f);
                }
                g.setColour (active ? c : c.withAlpha (0.45f));
                g.fillEllipse (p.x - rad, p.y - rad, rad * 2.0f, rad * 2.0f);
                g.setColour (juce::Colour (0xff0a0c10));
                g.drawText (juce::String (band + 1), juce::Rectangle<float> (p.x - rad, p.y - rad, rad * 2.0f, rad * 2.0f),
                            juce::Justification::centred, false);
            }
        }
        g.setColour (VoxalistColours::borderSubtle);
        g.drawRect (b, 1.0f);
    }

private:
    juce::String id (int band, const char* what) const { return VoxalistRack::slotParamId (slotIndex, ("deqB" + juce::String (band + 1) + what).toRawUTF8()); }
    double value (int band, const char* what) const { auto* p = apvts.getRawParameterValue (id (band, what)); return p != nullptr ? p->load() : 0.0; }
    void set (int band, const char* what, float v) { VoxalistPresets::setPlainValue (apvts, id (band, what), v); }

    juce::Rectangle<float> plotArea() const noexcept { return getLocalBounds().toFloat().reduced (6.0f, 8.0f); }
    static float hzToX (float hz, juce::Rectangle<float> r) noexcept
    {
        return r.getX() + (std::log10 (juce::jlimit (20.0f, 20000.0f, hz) / 20.0f) / 3.0f) * r.getWidth();
    }
    static float xToHz (float x, juce::Rectangle<float> r) noexcept
    {
        return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / juce::jmax (1.0f, r.getWidth())));
    }
    static float dbToY (float db, juce::Rectangle<float> r) noexcept
    {
        return r.getBottom() - ((juce::jlimit (-18.0f, 18.0f, db) + 18.0f) / 36.0f) * r.getHeight();
    }
    static float yToDb (float y, juce::Rectangle<float> r) noexcept
    {
        return juce::jlimit (0.0f, 1.0f, (r.getBottom() - y) / juce::jmax (1.0f, r.getHeight())) * 36.0f - 18.0f;
    }
    juce::Point<float> handlePos (int band, juce::Rectangle<float> r) const
    {
        return { hzToX ((float) value (band, "F"), r), dbToY ((float) value (band, "R"), r) };
    }
    int hitBand (juce::Point<float> pt) const
    {
        const auto r = plotArea();
        int best = -1;
        float bestD = 11.0f;
        for (int band = 0; band < 3; ++band)
            if (const float d = pt.getDistanceFrom (handlePos (band, r)); d <= bestD) { bestD = d; best = band; }
        return best;
    }

    VoxalistAudioProcessor& processor;
    juce::AudioProcessorValueTreeState& apvts;
    int slotIndex = 0, selectedBand = 1, draggingBand = -1;
    std::function<void (int)> onBandSelected;
    RtaAnalyzerEngine rtaEngine;
};

// Dark OLED screen for Tone, De-Esser, and Saturation inside vertical rack cards.
class InCardSignalScreen final : public juce::Component
{
public:
    void configure (VoxalistAudioProcessor& proc, int slotIdx, VoxalistRack::ModuleType t)
    {
        processor = &proc;
        slotIndex = slotIdx;
        type = t;
    }

    void tickMeter (float db)
    {
        meterDb = 0.72f * meterDb + 0.28f * db;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (b);
        g.setColour (VoxalistColours::borderSubtle);
        g.drawRect (b, 1.0f);

        if (processor == nullptr) return;
        const auto accent = VoxalistColours::accentFor (type);
        const auto plot = b.reduced (10.0f, 18.0f);

        g.setColour (juce::Colours::white.withAlpha (0.09f));
        g.drawHorizontalLine (juce::roundToInt (plot.getCentreY()), plot.getX(), plot.getRight());

        const auto rd = [&] (const char* s) -> float
        {
            if (const auto* p = processor->getApvts().getRawParameterValue (VoxalistRack::slotParamId (slotIndex, s)))
                return p->load (std::memory_order_relaxed);
            return 0.0f;
        };

        g.setColour (accent);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));

        juce::Path curve;
        if (type == VoxalistRack::ModuleType::toneShaper)
        {
            const double w = rd ("tsWeight"), bd = rd ("tsBody"), pr = rd ("tsPresence"), air = rd ("tsAir");
            static constexpr std::array<double, 3> corners { 10000.0, 20000.0, 40000.0 };
            const double fcAir = corners[(size_t) juce::jlimit (0, 2, juce::roundToInt (rd ("tsAirFreq")))];
            for (int i = 0; i <= 56; ++i)
            {
                const float t = (float) i / 56.0f;
                const double hz = 20.0 * std::pow (1000.0, (double) t);
                double db = TptSvf::magnitudeDb (TptSvf::Mode::lowShelf, 48000.0, 92.0, 0.68, w, hz)
                          + TptSvf::magnitudeDb (TptSvf::Mode::bell, 48000.0, 320.0, ToneShaperModule::bodyQFor (bd), bd, hz)
                          + TptSvf::magnitudeDb (TptSvf::Mode::bell, 48000.0, 3200.0, ToneShaperModule::presenceQFor (pr), pr, hz);
                if (w > 0.0) db += TptSvf::magnitudeDb (TptSvf::Mode::bell, 48000.0, 240.0, 1.15, -0.18 * w, hz);
                const double gAir = std::pow (10.0, air / 20.0), rSq = (hz / fcAir) * (hz / fcAir);
                db += 10.0 * std::log10 ((1.0 + gAir * gAir * rSq) / (1.0 + rSq));
                const float x = plot.getX() + t * plot.getWidth();
                const float y = plot.getCentreY() - juce::jlimit (-14.0f, 14.0f, (float) db) / 14.0f * (plot.getHeight() * 0.45f);
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
        }
        else if (type == VoxalistRack::ModuleType::pultec)
        {
            // The analog response of the panel settings, 20 Hz..20 kHz, +-20 dB.
            PultecModule::Settings s;
            s.voice = juce::roundToInt (rd ("eqpVoice"));
            s.lowFreq = juce::roundToInt (rd ("eqpLf")); s.lowBoost = rd ("eqpLb"); s.lowAtten = rd ("eqpLa");
            s.highFreq = juce::roundToInt (rd ("eqpHf")); s.highBoost = rd ("eqpHb"); s.bandwidth = rd ("eqpBw");
            s.attenSel = juce::roundToInt (rd ("eqpAs")); s.highAtten = rd ("eqpHa");
            const double outDb = rd ("eqpOut");
            for (int i = 0; i <= 96; ++i)
            {
                const float t = (float) i / 96.0f;
                const double hz = 20.0 * std::pow (1000.0, (double) t);
                const double db = PultecModule::responseDb (s, hz) + outDb;
                const float x = plot.getX() + t * plot.getWidth();
                const float y = plot.getCentreY() - juce::jlimit (-20.0f, 20.0f, (float) db) / 20.0f * (plot.getHeight() * 0.45f);
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
        }
        else if (type == VoxalistRack::ModuleType::neve73)
        {
            // The EQ's analog response + Input + Output, 20 Hz..20 kHz, +-20 dB.
            Neve73Module::Settings s;
            s.voice = rd ("n73Voice") >= 0.5f ? Neve73Module::btq : Neve73Module::vntg;
            s.hpf = juce::roundToInt (rd ("n73Hpf"));
            s.lowFreq = juce::roundToInt (rd ("n73Lf")); s.lowGain = rd ("n73Lg");
            s.midFreq = juce::roundToInt (rd ("n73Mf")); s.midGain = rd ("n73Mg");
            s.highOn = rd ("n73Hon") >= 0.5f ? 1 : 0; s.highGain = rd ("n73Hg");
            s.eqIn = rd ("n73Eq") >= 0.5f ? 1 : 0;
            const double ioDb = rd ("n73In") + rd ("n73Out");
            for (int i = 0; i <= 96; ++i)
            {
                const float t = (float) i / 96.0f;
                const double hz = 20.0 * std::pow (1000.0, (double) t);
                const double db = Neve73Module::responseDb (s, hz) + ioDb;
                const float x = plot.getX() + t * plot.getWidth();
                const float y = plot.getCentreY() - juce::jlimit (-20.0f, 20.0f, (float) db) / 20.0f * (plot.getHeight() * 0.45f);
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
        }
        else if (type == VoxalistRack::ModuleType::deEsser)
        {
            g.drawText ("-" + juce::String (meterDb, 1) + " dB", getWidth() - 68, 4, 60, 13, juce::Justification::centredRight, false);
            const int dsBand = juce::jlimit (0, 2, juce::roundToInt (rd ("dsBand")));
            const auto& dsv = DeEsserModule::proDsVoicing;
            const double shelfHz = juce::jmin (0.45 * 48000.0, (double) (dsv.shelfRatio * rd ("dsHp")));
            const double bellHz = juce::jmin (0.45 * 48000.0, (double) rd ("dsHp"));
            const auto xFor = [&] (double hz) { return plot.getX() + (float) (std::log (hz / 1000.0) / std::log (20.0)) * plot.getWidth(); };
            // The detection band (High-Pass .. Low-Pass), shaded.
            const float bx0 = xFor (juce::jlimit (1000.0, 20000.0, (double) rd ("dsHp"))), bx1 = xFor (juce::jlimit (1000.0, 20000.0, (double) rd ("dsLp")));
            g.setColour (accent.withAlpha (0.08f));
            g.fillRect (juce::jmin (bx0, bx1), plot.getY(), std::abs (bx1 - bx0), plot.getHeight());
            const auto pathFor = [&] (double cutDb)
            {
                // 1-20 kHz; 0..-24 dB = full RANGE. Wide ducks everything, Shelf / Bell cut only their band.
                juce::Path p;
                for (int i = 0; i <= 56; ++i)
                {
                    const float t = (float) i / 56.0f;
                    const double hz = 1000.0 * std::pow (20.0, (double) t);
                    const double db = dsBand == 1 ? TptSvf::magnitudeDb (TptSvf::Mode::highShelf, 48000.0, shelfHz, dsv.shelfQ, -cutDb, hz)
                                    : dsBand == 2 ? TptSvf::magnitudeDb (TptSvf::Mode::bell, 96000.0, bellHz, dsv.bellQ, -cutDb, hz) : -cutDb;
                    const float x = plot.getX() + t * plot.getWidth();
                    const float y = plot.getY() + 8.0f - juce::jlimit (-24.0f, 2.0f, (float) db) / 24.0f * (plot.getHeight() - 12.0f);
                    if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
                }
                return p;
            };

            // Dim: the most RANGE can cut. Bright (below): what is cut right now.
            auto maxCut = pathFor (rd ("dsRange"));
            g.setColour (accent.withAlpha (0.6f));
            g.strokePath (maxCut, juce::PathStrokeType (1.5f));
            maxCut.lineTo (plot.getRight(), plot.getY() + 8.0f);
            maxCut.lineTo (plot.getX(), plot.getY() + 8.0f);
            maxCut.closeSubPath();
            g.setColour (accent.withAlpha (0.12f));
            g.fillPath (maxCut);
            g.setColour (accent);
            curve = pathFor (juce::jmax (0.0f, meterDb));
        }
        else
        {
            // The DSP's own static curve over -1..+1 (0 dBFS), at the current Drive.
            const float drive01 = rd ("satDrive") * 0.01f;
            const int satType = juce::jlimit (0, 2, juce::roundToInt (rd ("satType")));
            for (int i = 0; i <= 56; ++i)
            {
                const float t = (float) i / 56.0f;
                const auto yVal = (float) SaturationModule::transferCurve (satType, (double) (t * 2.0f - 1.0f), drive01);
                const float x = plot.getX() + t * plot.getWidth();
                const float y = plot.getCentreY() - juce::jlimit (-1.0f, 1.0f, yVal) * (plot.getHeight() * 0.45f);
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
        }
        g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

private:
    VoxalistAudioProcessor* processor = nullptr;
    int slotIndex = 0;
    VoxalistRack::ModuleType type = VoxalistRack::ModuleType::empty;
    float meterDb = 0.0f;
};

// Gate screen, like Pro-G's level display: the last few seconds of input (dim) and output
// (bright) peak level on a 72 dB scale, the Threshold (dashed) and close (dotted) levels, and
// the live gain reduction. Display only.
class InCardGateScope final : public juce::Component
{
public:
    InCardGateScope (VoxalistAudioProcessor& proc, int slotIdx, std::function<void()> onExpandClicked = {})
        : processor (proc), slotIndex (slotIdx), onExpand (std::move (onExpandClicked))
    {
        setInterceptsMouseClicks (onExpand != nullptr, false);
    }

    void tick() { repaint(); }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (expandIconRect().contains (e.position) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onExpand && expandIconRect().contains (e.position))
            onExpand();
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (b);
        g.setColour (VoxalistColours::borderSubtle);
        g.drawRect (b, 1.0f);

        const auto* h = processor.getRackEngine().getSlotGateHistory (slotIndex);
        if (h == nullptr) return;

        constexpr float floorDb = -72.0f;
        auto plot = b.reduced (6.0f, 6.0f);
        const auto meter = plot.removeFromRight (14.0f);
        plot.removeFromRight (6.0f);
        const auto yFor = [&] (float db) { return plot.getY() + juce::jlimit (0.0f, 1.0f, db / floorDb) * plot.getHeight(); };

        const auto written = h->written.load (std::memory_order_acquire);
        const int points = juce::jmin ((int) plot.getWidth(), NoiseGateModule::historySize - 1, written);
        const auto area = [&] (const std::array<float, NoiseGateModule::historySize>& src)
        {
            juce::Path p;
            p.startNewSubPath (plot.getRight(), plot.getBottom());
            for (int k = 0; k < points; ++k)
            {
                const auto v = src[(size_t) ((written - 1 - k) % NoiseGateModule::historySize)];
                p.lineTo (plot.getRight() - (float) k, yFor (v));
            }
            p.lineTo (plot.getRight() - (float) points, plot.getBottom());
            p.closeSubPath();
            return p;
        };
        const auto accent = VoxalistColours::accentFor (VoxalistRack::ModuleType::noiseGate);
        g.setColour (juce::Colour (0xff2b4a78));
        g.fillPath (area (h->inDb));
        g.setColour (juce::Colour (0xff9ad0f5).withAlpha (0.85f));
        g.fillPath (area (h->outDb));

        // What the gate hears (side-chain filters + style weighting, peak detector): the line the
        // Threshold is compared with. In Vocal style hiss sits well above the input it came from.
        juce::Path heard;
        for (int k = 0; k < points; ++k)
        {
            const auto v = h->detectorDb[(size_t) ((written - 1 - k) % NoiseGateModule::historySize)];
            const auto pt = juce::Point<float> (plot.getRight() - (float) k, yFor (v));
            if (k == 0) heard.startNewSubPath (pt); else heard.lineTo (pt);
        }
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.strokePath (heard, juce::PathStrokeType (1.0f));

        g.setFont (juce::FontOptions (9.0f));
        for (float db = -12.0f; db > floorDb; db -= 12.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawHorizontalLine (juce::roundToInt (yFor (db)), plot.getX(), plot.getRight());
            g.setColour (juce::Colours::white.withAlpha (0.45f));
            g.drawText (juce::String ((int) db), juce::Rectangle<float> (plot.getX() + (onExpand ? 20.0f : 2.0f), yFor (db) - 11.0f, 30.0f, 10.0f),
                        juce::Justification::centredLeft, false);
        }

        const auto thr = h->thresholdDb.load (std::memory_order_relaxed);
        const auto close = h->closeDb.load (std::memory_order_relaxed);
        const float dashes[] = { 5.0f, 4.0f }, dots[] = { 1.5f, 3.0f };
        g.setColour (VoxalistColours::compAmber);
        g.drawDashedLine (juce::Line<float> (plot.getX(), yFor (thr), plot.getRight(), yFor (thr)), dashes, 2, 1.2f);
        g.setColour (VoxalistColours::compAmber.withAlpha (0.55f));
        g.drawDashedLine (juce::Line<float> (plot.getX(), yFor (close), plot.getRight(), yFor (close)), dots, 2, 1.0f);

        // Right: output level bar over the input's, and the gain reduction readout.
        const auto last = [&] (const std::array<float, NoiseGateModule::historySize>& src)
        { return written > 0 ? src[(size_t) ((written - 1) % NoiseGateModule::historySize)] : floorDb; };
        g.setColour (juce::Colour (0xff152642));
        g.fillRect (meter);
        g.setColour (juce::Colour (0xff2b4a78));
        g.fillRect (meter.withTop (yFor (last (h->inDb))));
        g.setColour (juce::Colour (0xff9ad0f5));
        g.fillRect (meter.reduced (3.0f, 0.0f).withTop (yFor (last (h->outDb))));

        const auto gr = h->gainDb.load (std::memory_order_relaxed);
        g.setColour (accent.brighter (0.4f));
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        g.drawText (juce::String (gr, 1) + " dB", juce::Rectangle<float> (plot.getRight() - 64.0f, plot.getY(), 62.0f, 12.0f),
                    juce::Justification::centredRight, false);
        if (onExpand)
            drawExpandIcon (g);
    }

private:
    VoxalistAudioProcessor& processor;
    int slotIndex = 0;
    std::function<void()> onExpand;
};

// One tall vertical Slate VMR / IK MixBox-style rack module card, equipped with
// a Rockalizer-style 6-dot draggable grip handle for live horizontal card sliding.
class RackModuleCard final : public juce::Component
{
public:
    // Dedicated clickable effect-name dropdown trigger so the module chooser
    // menu anchors directly below the effect name in the header.
    class TitleDropdownButton final : public juce::Button
    {
    public:
        TitleDropdownButton() : juce::Button ("Choose effect")
        {
            setWantsKeyboardFocus (true);
            setMouseClickGrabsKeyboardFocus (false);
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            juce::Button::mouseUp (e);
            giveAwayKeyboardFocus();
        }

        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto b = getLocalBounds().toFloat();
            if (over)
            {
                g.setColour (VoxalistColours::inkOf (*this).withAlpha (0.09f));
                g.fillRect (b);
            }

            g.setColour (VoxalistColours::inkOf (*this));
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (getButtonText(), getLocalBounds().withTrimmedLeft (4).withTrimmedRight (4),
                        juce::Justification::centredLeft, true);

            if (hasKeyboardFocus (false))
            {
                g.setColour (VoxalistColours::inkOf (*this));
                g.drawRect (b, 1.4f);
            }
        }
    };

    RackModuleCard (VoxalistAudioProcessor& proc,
                    int index,
                    std::function<void()> onRackMutatedCallback,
                    std::function<void (int)> onExpandCallback)
        : processor (proc), apvts (proc.getApvts()), slotIndex (index),
          onRackMutated (std::move (onRackMutatedCallback)),
          onExpand (std::move (onExpandCallback))
    {
        grMeter.setInterceptsMouseClicks (false, false);
        signalScreen.setInterceptsMouseClicks (false, false);

        addChildComponent (powerLed);
        titleDropdownButton.onClick = [this] { if (! dragging) openModuleDropdown (titleDropdownButton); };
        titleDropdownButton.addMouseListener (this, false);
        setMouseClickGrabsKeyboardFocus (false);
        addChildComponent (titleDropdownButton);
        addChildComponent (grMeter);
        addChildComponent (signalScreen);

        emptyPlusButton.setButtonText ("+");
        emptyPlusButton.onClick = [this] { openModuleDropdown (emptyPlusButton); };
        addChildComponent (emptyPlusButton);

        rebuildModule (true);
    }

    ~RackModuleCard() override
    {
        powerAttach.reset();
        veqFreqAttach.reset();
        veqGainAttach.reset();
        veqQAttach.reset();
        veqOutAttach.reset();
        veqShapeAttach.reset();
        knobs.clear();
        toggles.clear();
        choicePills.reset();
        secondPills.reset();
        curveEqScreen.reset();
    }

    void refreshFromState (bool forceRebuild = false)
    {
        rebuildModule (forceRebuild);
        repaint();
    }

    void tickCard()
    {
        if (processor.getSlotType (slotIndex) != displayedType
            || (displayedType == VoxalistRack::ModuleType::neve73 && neve73Voice() != n73Voice)) // EQ 73: each voicing has its own panel
        {
            rebuildModule (true);
        }
        else if (fetBlueRevision() != fetBlue) // FET 76 face follows its revision, no rebuild
        {
            fetBlue = ! fetBlue;
            VoxalistColours::applyStripStyle (*this, displayedType, fetBlue);
            repaint();
        }

        if (curveEqScreen != nullptr)
        {
            curveEqScreen->tickSpectrum();
            veqSoloButton.setToggleState (processor.getCurveEqSolo (slotIndex) >= 0, juce::dontSendNotification);
        }
        else if (deqScreen != nullptr)
        {
            deqScreen->tick();
        }
        else if (gateScope != nullptr)
        {
            gateScope->tick();
        }
        else if (grMeter.isVisible())
        {
            grMeter.setGainReductionDb (processor.getRackEngine().getSlotMeterDb (slotIndex));
        }
        else if (signalScreen.isVisible())
        {
            signalScreen.tickMeter (processor.getRackEngine().getSlotMeterDb (slotIndex));
        }
        for (auto& f : faders)
            if (f->meterIndex >= 0)
                f->setMeterDb (processor.getRackEngine().getSlotFaderMeterDb (slotIndex, f->meterIndex));
        if (targetFader != nullptr)
            targetFader->setMeterDb (processor.getRackEngine().getSlotFaderMeterDb (slotIndex, targetFader->meterIndex));
        if (rideRange != nullptr)
            rideRange->setRide (processor.getRackEngine().getSlotFaderMeterDb (slotIndex, 1));
    }


    void mouseEnter (const juce::MouseEvent&) override { repaint (0, 0, getWidth(), stripHeaderHeight + 2); }
    void mouseExit (const juce::MouseEvent&) override  { repaint (0, 0, getWidth(), stripHeaderHeight + 2); }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (displayedType == VoxalistRack::ModuleType::empty)
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            return;
        }
        setMouseCursor (clearHitArea().contains (e.getEventRelativeTo (this).getPosition())
                            ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::DraggingHandCursor);
    }

    // The whole card is the drag handle: its own background, the screens and knob titles
    // (they pass clicks through), plus the effect name. Knobs, switches and the EQ screen keep theirs.
    std::function<void (int)> onDragStart, onDragMove, onStepMove;
    std::function<void()> onDragEnd;

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (displayedType == VoxalistRack::ModuleType::empty || e.mods.isPopupMenu())
        {
            return;
        }
        if (! dragging && e.getDistanceFromDragStart() > 4)
        {
            dragging = true;
            beginDragAutoRepeat (30); // keeps the rack scrolling while the card is held at its edge
            if (onDragStart) onDragStart (e.getMouseDownScreenPosition().x);
        }
        if (dragging && onDragMove)
        {
            onDragMove (e.getScreenX());
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging && onDragEnd) onDragEnd();
        dragging = false;
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (hasKeyboardFocus (false) && onStepMove
            && (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey))
        {
            onStepMove (key == juce::KeyPress::leftKey ? -1 : 1);
            return true;
        }
        return false;
    }

    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override   { repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.eventComponent != this)
        {
            return; // effect-name button events reach the card only so it can be dragged
        }
        if (e.mods.isPopupMenu())
        {
            openModuleDropdown (displayedType == VoxalistRack::ModuleType::empty
                                ? static_cast<juce::Component&> (emptyPlusButton)
                                : static_cast<juce::Component&> (titleDropdownButton));
            return;
        }
        if (displayedType == VoxalistRack::ModuleType::empty)
        {
            return;
        }

        // Hover 'x' in top-right of module header removes module.
        if (clearHitArea().contains (e.getPosition()))
        {
            processor.removeSlot (slotIndex);
            if (onRackMutated) onRackMutated();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();

        if (displayedType == VoxalistRack::ModuleType::empty)
        {
            g.setColour (juce::Colour (0xff0c1c38));
            g.fillRect (b);
            g.setColour (VoxalistColours::borderSubtle.withAlpha (0.70f));
            g.drawRect (b, 1.0f);
            return;
        }

        // Bold flat faceplate.
        g.setColour (VoxalistColours::faceOf (*this));
        g.fillRect (b);

        // Subtle matte header divider.
        g.setColour (VoxalistColours::inkOf (*this).withAlpha (0.06f));
        g.fillRect (b.withHeight ((float) stripHeaderHeight));
        g.setColour (VoxalistColours::inkOf (*this).withAlpha (0.16f));
        g.drawHorizontalLine (stripHeaderHeight, b.getX() + 1.0f, b.getRight() - 1.0f);

        g.setColour (VoxalistColours::inkOf (*this).withAlpha (0.45f));
        g.drawRect (b, 1.0f);

        if (hasKeyboardFocus (false)) // reached by keyboard only: clicks never grab card focus
        {
            g.setColour (VoxalistColours::inkOf (*this));
            g.drawRect (b, 2.0f);
        }

        // Subtle hover 'x' on top-right of header.
        if (isMouseOver (true))
        {
            const float cx = b.getRight() - 15.0f, cy = 0.5f * (float) stripHeaderHeight;
            g.setColour (VoxalistColours::inkOf (*this).withAlpha (0.65f));
            g.drawLine (cx - 3.5f, cy - 3.5f, cx + 3.5f, cy + 3.5f, 1.3f);
            g.drawLine (cx + 3.5f, cy - 3.5f, cx - 3.5f, cy + 3.5f, 1.3f);
        }

        // EQ selected-band knob labels.
        if (displayedType == VoxalistRack::ModuleType::visualEq)
        {
            g.setColour (VoxalistColours::inkOf (*this));
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            auto drawAbove = [&] (const juce::Component& c, const char* txt)
            {
                if (c.isVisible())
                    g.drawText (txt, c.getX(), c.getY() - 12, c.getWidth(), 12, juce::Justification::centred, false);
            };
            drawAbove (veqFreqKnob, "FREQ");
            drawAbove (veqGainKnob, "GAIN");
            drawAbove (veqQKnob, "Q");
            drawAbove (veqOutKnob, "OUT");
        }
        else if (displayedType == VoxalistRack::ModuleType::dynamicEq)
        {
            g.setColour (VoxalistColours::inkOf (*this));
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            static constexpr std::array<const char*, 4> titles { "FREQ", "Q", "THRESH", "RANGE" };
            for (size_t k = 0; k < deqKnobs.size(); ++k)
                if (deqKnobs[k].isVisible())
                    g.drawText (titles[k], deqKnobs[k].getX(), deqKnobs[k].getY() - 12, deqKnobs[k].getWidth(), 12,
                                juce::Justification::centred, false);
        }

        if (! powerLed.getToggleState())
        {
            g.setColour (juce::Colour (0x400b172e));
            g.fillRect (b.withTop ((float) stripHeaderHeight + 1.0f));
        }
    }

    void resized() override
    {
        const auto b = getLocalBounds();
        if (displayedType == VoxalistRack::ModuleType::empty)
        {
            emptyPlusButton.setBounds (b.withSizeKeepingCentre (34, 34));
            return;
        }

        powerLed.setBounds (8, (stripHeaderHeight - 20) / 2, 20, 20);
        titleDropdownButton.setBounds (30, (stripHeaderHeight - 22) / 2, b.getWidth() - 56, 22);

        auto content = b.withTrimmedTop (stripHeaderHeight + 4).reduced (5, 7);

        // --- EQ 2x-wide vertical rack card layout ---
        if (displayedType == VoxalistRack::ModuleType::visualEq && curveEqScreen != nullptr)
        {
            const int screenH = juce::jlimit (170, juce::jmax (170, content.getHeight() - 196),
                                              juce::roundToInt ((float) content.getHeight() * 0.50f));
            curveEqScreen->setBounds (content.removeFromTop (screenH).reduced (3, 0));
            content.removeFromTop (9);

            auto tabRow = content.removeFromTop (24).reduced (3, 0);
            const int gap = 4;
            const int tw = (tabRow.getWidth() - gap * (CurveEq::numNodes - 1)) / CurveEq::numNodes;
            for (int i = 0; i < CurveEq::numNodes; ++i)
            {
                veqBandTabs[(size_t) i]->setBounds (tabRow.getX() + i * (tw + gap), tabRow.getY(), tw, 22);
            }
            content.removeFromTop (7);

            // Fixed slots, whichever node is selected: the switch row is kept even when the
            // node has no switch, and FREQ / GAIN / Q / OUT keep their columns (cuts just hide GAIN and Q).
            auto shapeRow = content.removeFromTop (23);
            veqShapeToggle.setBounds (shapeRow.withSizeKeepingCentre (juce::jmin (148, shapeRow.getWidth()), 21));
            veqSoloButton.setBounds (shapeRow.removeFromRight (30).withSizeKeepingCentre (30, 21).translated (-3, 0));
            content.removeFromTop (7);

            content.removeFromTop (14); // room for FREQ / GAIN / Q / OUT titles
            const int kw = content.getWidth() / 4;
            const int knobH = juce::jmin (juce::jmin (70, kw) + 14, content.getHeight());
            const int knobY = content.getY() + juce::jmax (0, (content.getHeight() - knobH) / 2);
            veqFreqKnob.setBounds (content.getX(), knobY, kw, knobH);
            veqGainKnob.setBounds (content.getX() + kw, knobY, kw, knobH);
            veqQKnob.setBounds (content.getX() + kw * 2, knobY, kw, knobH);
            veqOutKnob.setBounds (content.getX() + kw * 3, knobY, content.getRight() - (content.getX() + kw * 3), knobH);
            return;
        }

        // --- Dynamic EQ: EQ-style screen, band tabs, the selected band's four knobs ---
        if (displayedType == VoxalistRack::ModuleType::dynamicEq && deqScreen != nullptr)
        {
            const int screenH = juce::jlimit (150, juce::jmax (150, content.getHeight() - 150),
                                              juce::roundToInt ((float) content.getHeight() * 0.55f));
            deqScreen->setBounds (content.removeFromTop (screenH).reduced (3, 0));
            content.removeFromTop (9);
            auto tabRow = content.removeFromTop (24).reduced (3, 0);
            const int tw = (tabRow.getWidth() - 8) / 3;
            for (int i = 0; i < 3; ++i)
                deqBandTabs[(size_t) i]->setBounds (tabRow.getX() + i * (tw + 4), tabRow.getY(), tw, 22);
            content.removeFromTop (21); // room for the knob titles
            const int kw = content.getWidth() / 4;
            const int knobH = juce::jmin (juce::jmin (70, kw) + 14, content.getHeight());
            const int knobY = content.getY() + juce::jmax (0, (content.getHeight() - knobH) / 2);
            for (int k = 0; k < 4; ++k)
                deqKnobs[(size_t) k].setBounds (content.getX() + k * kw, knobY, k == 3 ? content.getRight() - (content.getX() + kw * 3) : kw, knobH);
            return;
        }

        if (! faderRow.empty()) // fader cards (Dynamix, Rebirth, Rider): Target, Slow / Fast, the knobs, then the faders
        {
            if (targetFader != nullptr)
            {
                targetFader->setBounds (content.removeFromTop (30).reduced (3, 0));
                content.removeFromTop (6);
            }
            if (choicePills != nullptr)
            {
                choicePills->setBounds (content.removeFromTop (21).reduced (3, 0));
                content.removeFromTop (8);
            }
            if (! knobs.empty())
            {
                auto kRow = content.removeFromTop (72);
                const int kw = kRow.getWidth() / (int) knobs.size();
                for (size_t k = 0; k < knobs.size(); ++k)
                    knobs[k]->setBounds (kRow.getX() + (int) k * kw, kRow.getY(), kw, kRow.getHeight());
                content.removeFromTop (3);
            }
            float total = 0.0f;
            for (const auto& c : faderRow) total += c.weight;
            float x = (float) content.getX();
            for (const auto& c : faderRow)
            {
                const float w = (float) content.getWidth() * c.weight / total;
                c.cell->setBounds (juce::roundToInt (x), content.getY(), juce::roundToInt (x + w) - juce::roundToInt (x), content.getHeight());
                x += w;
            }
            return;
        }

        // --- Standard Vertical Rack Card: Top OLED Meter/Curve Screen + Switches + Generous 2-Col Knobs ---
        // The top screen gives up height (down to 64 px) before the knobs shrink: full-size
        // knobs (>= 48 px) need 87 px rows, so a short window keeps every knob usable.
        {
            const int knobCols = content.getWidth() >= 250 ? 4 : 2;
            const int knobRows = ((int) knobs.size() + knobCols - 1) / knobCols;
            const int below = (choicePills != nullptr ? 29 : 0) + (secondPills != nullptr ? 31 : 0) + (toggles.empty() ? 0 : 31) + knobRows * 87 + 10;
            const auto screenHeight = [&] (int preferred) { return juce::jlimit (64, preferred, content.getHeight() - below); };
            if (gateScope != nullptr)
            {
                gateScope->setBounds (content.removeFromTop (screenHeight (180)).reduced (3, 0));
                content.removeFromTop (10);
            }
            else if (grMeter.isVisible())
            {
                grMeter.setBounds (content.removeFromTop (screenHeight (108)).reduced (3, 0));
                content.removeFromTop (10);
            }
            else if (signalScreen.isVisible())
            {
                signalScreen.setBounds (content.removeFromTop (screenHeight (108)).reduced (3, 0));
                content.removeFromTop (10);
            }
        }

        if (choicePills != nullptr)
        {
            choicePills->setBounds (content.removeFromTop (21).reduced (3, 0));
            content.removeFromTop (8);
        }

        if (secondPills != nullptr)
        {
            secondPills->setBounds (content.removeFromTop (21).reduced (3, 0));
            content.removeFromTop (10);
        }

        if (! toggles.empty())
        {
            auto tRow = content.removeFromTop (21).reduced (3, 0);
            const int gap = 6;
            const int tw = (tRow.getWidth() - gap * ((int) toggles.size() - 1)) / (int) toggles.size();
            for (size_t i = 0; i < toggles.size(); ++i)
            {
                toggles[i]->button.setBounds (tRow.getX() + (int) i * (tw + gap), tRow.getY(), tw, 21);
            }
            content.removeFromTop (10);
        }

        const int n = (int) knobs.size();
        if (n > 0)
        {
            // Two columns on a 1x card, four on a 2x card; a short last row is centred.
            const int cols = content.getWidth() >= 250 ? 4 : 2;
            const int rows = (n + cols - 1) / cols;
            const int rowH = juce::jmin (114, content.getHeight() / juce::jmax (1, rows));
            const int totalKnobsH = rows * rowH;
            const int startY = content.getY() + juce::jmax (0, (content.getHeight() - totalKnobsH) / 3);
            const int colW = content.getWidth() / cols;

            for (int k = 0; k < n; ++k)
            {
                const int r = k / cols;
                const int c = k % cols;
                const int inRow = juce::jmin (cols, n - r * cols);
                const int rowX = content.getX() + (content.getWidth() - inRow * colW) / 2;
                knobs[(size_t) k]->setBounds (rowX + c * colW, startY + r * rowH, colW, rowH);
            }
        }
    }

    const std::vector<std::unique_ptr<RackKnobCell>>& getKnobs() const noexcept { return knobs; }

private:
    void openModuleDropdown (juce::Component& anchor)
    {
        VoxalistMenus::showCategorisedModuleMenu (anchor, displayedType,
            [safe = juce::Component::SafePointer<RackModuleCard> (this)] (int res)
            {
                if (safe == nullptr || res <= 0) return;
                if (res >= 10 && res < 30)
                {
                    const auto type = static_cast<VoxalistRack::ModuleType> (res - 10);
                    if (safe->displayedType == VoxalistRack::ModuleType::empty)
                        safe->processor.insertSlot (VoxalistRack::numSlots, type); // the add card appends to the chain
                    else
                        safe->processor.setSlotModuleType (safe->slotIndex, type);
                    safe->rebuildModule (true);
                }
                else if (res == 101)
                {
                    safe->processor.resetSlotParameters (safe->slotIndex);
                }
                if (safe->onRackMutated) safe->onRackMutated();
            });
    }

    void setupVeqKnob (juce::Slider& s, juce::Colour col)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setScrollWheelEnabled (false);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 68, 14);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                               juce::MathConstants<float>::pi * 2.8f, true);
        s.setColour (juce::Slider::rotarySliderFillColourId, col);
        s.setColour (juce::Slider::textBoxTextColourId, VoxalistColours::inkOf (*this).withAlpha (0.92f));
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (s);
    }

    void selectDynamicEqBand (int band)
    {
        selectedDeqBand = juce::jlimit (0, 2, band);
        const juce::Colour col (InCardDynamicEqScreen::bandColours[(size_t) selectedDeqBand]);
        if (deqScreen != nullptr) deqScreen->setSelectedBand (selectedDeqBand);
        for (int i = 0; i < 3; ++i)
            if (deqBandTabs[(size_t) i] != nullptr)
                deqBandTabs[(size_t) i]->setToggleState (i == selectedDeqBand, juce::dontSendNotification);
        static constexpr std::array<const char*, 4> suffixes { "F", "Q", "T", "R" };
        for (size_t k = 0; k < deqKnobs.size(); ++k)
        {
            deqAttach[k].reset();
            deqKnobs[k].setColour (juce::Slider::rotarySliderFillColourId, k == 2 ? VoxalistColours::textCream : col);
            deqAttach[k] = attachControlWithReset (apvts, VoxalistRack::slotParamId (slotIndex,
                               ("deqB" + juce::String (selectedDeqBand + 1) + suffixes[k]).toRawUTF8()), deqKnobs[k]);
        }
        resized();
        repaint();
    }

    void selectCurveEqBand (int nodeIdx)
    {
        selectedVeqBand = juce::jlimit (0, CurveEq::highCut, nodeIdx);
        if (curveEqScreen != nullptr) curveEqScreen->setSelectedNode (selectedVeqBand);

        const juce::Colour col (CurveEq::colours[(size_t) selectedVeqBand]);

        for (int i = 0; i < CurveEq::numNodes; ++i)
        {
            if (veqBandTabs[(size_t) i] != nullptr)
                veqBandTabs[(size_t) i]->setToggleState (i == selectedVeqBand, juce::dontSendNotification);
        }

        veqFreqAttach.reset();
        veqGainAttach.reset();
        veqQAttach.reset();
        veqShapeAttach.reset();

        veqFreqKnob.setColour (juce::Slider::rotarySliderFillColourId, col);
        veqGainKnob.setColour (juce::Slider::rotarySliderFillColourId, col);
        veqQKnob.setColour (juce::Slider::rotarySliderFillColourId, col);
        veqShapeToggle.setActiveColour (col);
        veqSoloButton.setActiveColour (col);
        if (processor.getCurveEqSolo (slotIndex) >= 0) // solo follows the selected band
            processor.setCurveEqSolo (slotIndex, selectedVeqBand);

        const auto id = [this] (const char* s) { return VoxalistRack::slotParamId (slotIndex, s); };
        const bool isBand = CurveEq::isBand (selectedVeqBand);
        veqFreqAttach = attachControlWithReset (apvts, id (CurveEq::freqIds[(size_t) selectedVeqBand]), veqFreqKnob);
        if (isBand)
        {
            veqGainAttach = attachControlWithReset (apvts, id (CurveEq::gainIds[(size_t) selectedVeqBand]), veqGainKnob);
            veqQAttach    = attachControlWithReset (apvts, id (CurveEq::qIds[(size_t) selectedVeqBand]), veqQKnob);
        }
        veqGainKnob.setVisible (isBand);
        veqQKnob.setVisible (isBand);

        // Cuts switch slope, bands 1 and 5 switch to shelves, bands 2-4 have no switch.
        const char* switchId = selectedVeqBand == CurveEq::lowCut  ? "veqHpf24"
                             : selectedVeqBand == CurveEq::highCut ? "veqLpf24"
                             : CurveEq::shelfIdFor (selectedVeqBand - 1);
        veqShapeToggle.setVisible (switchId != nullptr);
        if (switchId != nullptr)
        {
            veqShapeToggle.setButtonText (! isBand ? "24 dB/OCT" : selectedVeqBand == 1 ? "LOW SHELF" : "HIGH SHELF");
            veqShapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id (switchId), veqShapeToggle);
        }
        resized();
        repaint();
    }

    void rebuildModule (bool force)
    {
        const auto newType = processor.getSlotType (slotIndex);
        if (! force && newType == displayedType)
        {
            return;
        }

        displayedType = newType;
        powerAttach.reset();
        curveEqScreen.reset();
        gateScope.reset();
        choicePills.reset();
        secondPills.reset();
        knobs.clear();
        faderRow.clear();
        faders.clear();
        targetFader.reset();
        rideRange.reset();
        toggles.clear();
        for (auto& t : veqBandTabs) t.reset();
        veqFreqAttach.reset(); veqGainAttach.reset(); veqQAttach.reset(); veqOutAttach.reset(); veqShapeAttach.reset();
        veqFreqKnob.setVisible (false); veqGainKnob.setVisible (false);
        veqQKnob.setVisible (false); veqOutKnob.setVisible (false); veqShapeToggle.setVisible (false);
        veqSoloButton.setVisible (false);
        deqScreen.reset();
        for (auto& t : deqBandTabs) t.reset();
        for (auto& a : deqAttach) a.reset();
        for (auto& k : deqKnobs) k.setVisible (false);

        grMeter.setVisible (false);
        signalScreen.setVisible (false);

        const bool isEmpty = (displayedType == VoxalistRack::ModuleType::empty);
        emptyPlusButton.setVisible (isEmpty);
        titleDropdownButton.setVisible (! isEmpty);
        titleDropdownButton.setButtonText (VoxalistRack::displayNameFor (displayedType));
        powerLed.setVisible (! isEmpty);
        setWantsKeyboardFocus (! isEmpty); // Left/Right arrows move a focused card

        fetBlue = fetBlueRevision();
        VoxalistColours::applyStripStyle (*this, displayedType, fetBlue);
        const auto accent = VoxalistColours::accentFor (displayedType);
        if (! isEmpty)
        {
            powerAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
                apvts, VoxalistRack::slotParamId (slotIndex, "on"), powerLed);
        }

        const auto addKnob = [&] (const juce::String& suffix, const juce::String& label)
        {
            auto k = std::make_unique<RackKnobCell> (apvts, VoxalistRack::slotParamId (slotIndex, suffix.toRawUTF8()), label,
                                                    VoxalistColours::inkOf (*this));
            addAndMakeVisible (*k);
            knobs.push_back (std::move (k));
        };

        // A fader column; meterIndex = the slot meter its slot shows (-1 none), weight = its share of the row.
        const auto addFader = [&] (const char* suffix, const char* label, const FaderSlider::Style& style, int meterIndex, float weight = 1.0f)
        {
            auto f = std::make_unique<RackFaderCell> (apvts, VoxalistRack::slotParamId (slotIndex, suffix), label, style, true, meterIndex);
            addAndMakeVisible (*f);
            faderRow.push_back ({ f.get(), weight });
            faders.push_back (std::move (f));
        };
        namespace VF = VoxalistFaders;

        const auto addToggle = [&] (const char* suffix, const juce::String& label, juce::Colour col)
        {
            auto t = std::make_unique<AttachedToggle> (apvts, VoxalistRack::slotParamId (slotIndex, suffix), label, col);
            addAndMakeVisible (t->button);
            toggles.push_back (std::move (t));
        };

        using MT = VoxalistRack::ModuleType;
        switch (displayedType)
        {
            case MT::empty:
                break;

            case MT::visualEq:
            {
                curveEqScreen = std::make_unique<InCardCurveEqScreen> (
                    processor, slotIndex,
                    [this] (int bIdx) { selectCurveEqBand (bIdx); },
                    [this] { if (onExpand) onExpand (slotIndex); });
                addAndMakeVisible (*curveEqScreen);

                for (int i = 0; i < CurveEq::numNodes; ++i)
                {
                    auto tb = std::make_unique<RackToggleButton> (CurveEq::labels[(size_t) i], juce::Colour (CurveEq::colours[(size_t) i]));
                    tb->setClickingTogglesState (false);
                    tb->onClick = [this, i] { selectCurveEqBand (i); };
                    addAndMakeVisible (*tb);
                    veqBandTabs[(size_t) i] = std::move (tb);
                }

                setupVeqKnob (veqFreqKnob, accent);
                setupVeqKnob (veqGainKnob, accent);
                setupVeqKnob (veqQKnob, accent);
                setupVeqKnob (veqOutKnob, VoxalistColours::textCream);
                addAndMakeVisible (veqShapeToggle);
                addAndMakeVisible (veqSoloButton);
                veqSoloButton.onClick = [this]
                {
                    processor.setCurveEqSolo (slotIndex, veqSoloButton.getToggleState() ? selectedVeqBand : -1);
                };
                veqOutAttach = attachControlWithReset (apvts, VoxalistRack::slotParamId (slotIndex, "veqOut"), veqOutKnob);
                selectCurveEqBand (selectedVeqBand);
                break;
            }

            case MT::dynamicEq:
            {
                deqScreen = std::make_unique<InCardDynamicEqScreen> (processor, slotIndex, [this] (int b) { selectDynamicEqBand (b); });
                addAndMakeVisible (*deqScreen);
                for (int i = 0; i < 3; ++i)
                {
                    auto tab = std::make_unique<RackToggleButton> (juce::String (i + 1), juce::Colour (InCardDynamicEqScreen::bandColours[(size_t) i]));
                    tab->setClickingTogglesState (false);
                    tab->onClick = [this, i] { selectDynamicEqBand (i); };
                    addAndMakeVisible (*tab);
                    deqBandTabs[(size_t) i] = std::move (tab);
                }
                for (auto& k : deqKnobs)
                    setupVeqKnob (k, accent);
                selectDynamicEqBand (selectedDeqBand);
                break;
            }

            case MT::toneShaper:
                signalScreen.configure (processor, slotIndex, displayedType);
                signalScreen.setVisible (true);
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "tsAirFreq"),
                    juce::StringArray { "10k", "20k", "40k" }, accent);
                addAndMakeVisible (*choicePills);
                addKnob ("tsWeight", "WEIGHT");
                addKnob ("tsBody", "BODY");
                addKnob ("tsPresence", "PRESENCE");
                addKnob ("tsAir", "AIR");
                addKnob ("tsOut", "OUTPUT");
                break;

            case MT::deEsser:
                signalScreen.configure (processor, slotIndex, displayedType);
                signalScreen.setVisible (true);
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "dsMode"),
                    juce::StringArray { "VOCAL", "ALLROUND" }, accent);
                addAndMakeVisible (*choicePills);
                secondPills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "dsBand"), juce::StringArray { "WIDE", "SHELF", "BELL" }, accent);
                addAndMakeVisible (*secondPills);
                addToggle ("dsListen", "LISTEN", VoxalistColours::compAmber);
                addToggle ("dsLaOn", "AHEAD", accent);
                toggles.back()->button.setTooltip ("Lookahead: 10 ms of latency so the reduction is in place as each \"s\" starts");
                addKnob ("dsThresh", "THRESH");
                addKnob ("dsRange", "RANGE");
                addKnob ("dsHp", "HIGH-PASS");
                addKnob ("dsLp", "LOW-PASS");
                break;

            case MT::platComp:
                grMeter.setVisible (true);
                addToggle ("platAuto", "AUTO", accent);
                addKnob ("platThresh", "THRESH");
                addKnob ("platRatio", "RATIO");
                addKnob ("platKnee", "KNEE");
                addKnob ("platAtk", "ATTACK");
                addKnob ("platRel", "RELEASE");
                addKnob ("platMakeup", "MAKE UP");
                break;

            case MT::classic160:
                grMeter.setVisible (true);
                addToggle ("c160OverEasy", "OVEREASY", accent);
                addKnob ("c160Thresh", "THRESH");
                addKnob ("c160Ratio", "COMP");
                addKnob ("c160Out", "OUTPUT");
                break;

            case MT::busVca:
                grMeter.setVisible (true);
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "busRatio"),
                    juce::StringArray { "2:1", "4:1", "10:1" }, accent);
                addAndMakeVisible (*choicePills);
                addKnob ("busThresh", "THRESH");
                addKnob ("busAtk", "ATTACK");
                addKnob ("busRel", "RELEASE");
                addKnob ("busMakeup", "MAKE-UP");
                break;

            case MT::blackFet:
                grMeter.setVisible (true);
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "fetRatio"),
                    juce::StringArray { "4", "8", "12", "20", "ALL" }, accent);
                addAndMakeVisible (*choicePills);
                secondPills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "fetRev"), juce::StringArray { "BLUE", "BLACK" }, accent);
                addAndMakeVisible (*secondPills);
                addKnob ("fetIn", "INPUT");
                addKnob ("fetOut", "OUTPUT");
                addKnob ("fetAtk", "ATTACK");
                addKnob ("fetRel", "RELEASE");
                break;

            case MT::opto2A:
                grMeter.setVisible (true);
                addToggle ("optoLimit", "LIMIT", accent);
                addKnob ("optoGain", "GAIN");
                addKnob ("optoPeak", "PEAK RED");
                addKnob ("optoEmph", "HI FREQ");
                break;

            case MT::opto3A:
                grMeter.setVisible (true);
                addToggle ("optoLimit", "LIMIT", accent);
                addKnob ("o3Gain", "GAIN");
                addKnob ("o3Peak", "PEAK RED");
                addKnob ("optoEmph", "HI FREQ");
                break;

            case MT::dynamix: // Waves MV2: each slot meters its path (Low lift, High reduction, output), the cap carries the value
                addFader ("dynLow", "LOW", { VF::Cap::valueBox, {}, VF::yellow, 7.0f, false, -1 }, 0);
                addFader ("dynHigh", "HIGH", { VF::Cap::valueBox, {}, VF::red, 7.0f, true, 1 }, 1);
                addFader ("dynOut", "OUT", { VF::Cap::valueBox, {}, VF::orange, 7.0f, false, 1 }, 2);
                break;

            case MT::renVox: // Waves RVox: Gate over the input level, Comp's reduction well, Gain over the output level
                addFader ("rvGate", "GATE", { VF::Cap::ring, VF::orange, VF::orange, 8.0f }, 0);
                addFader ("rvComp", "COMP", { VF::Cap::badge, VF::orange, {}, 0.0f, true, 0, false, true }, 1, 1.75f);
                addFader ("rvGain", "GAIN", { VF::Cap::ring, VF::orange, VF::orange, 8.0f }, 2);
                break;

            case MT::vocalRider: // Waves Vocal Rider: Target over the level it rides, Range + the live Rider, Output
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "vrAttack"),
                    juce::StringArray { "SLOW", "FAST" }, accent);
                addAndMakeVisible (*choicePills);
                targetFader = std::make_unique<RackFaderCell> (apvts, VoxalistRack::slotParamId (slotIndex, "vrTarget"), "TARGET",
                                                               FaderSlider::Style { VF::Cap::ribbedTab, VF::ribbedLight, VF::yellow, 9.0f }, false, 0);
                addAndMakeVisible (*targetFader);
                addKnob ("vrSens", "SENS");
                addKnob ("vrIdle", "IDLE");
                addKnob ("vrMusic", "MUSIC");
                rideRange = std::make_unique<RideRangeCell> (apvts, slotIndex);
                addAndMakeVisible (*rideRange);
                faderRow.push_back ({ rideRange.get(), 2.23f });
                addFader ("vrOut", "OUT", { VF::Cap::ribbed, VF::ribbedDark, {}, 0.0f, false, 1, true }, -1);
                break;

            case MT::saturation:
                signalScreen.configure (processor, slotIndex, displayedType);
                signalScreen.setVisible (true);
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "satType"),
                    juce::StringArray { "Tube", "Iron", "Tape" }, accent);
                addAndMakeVisible (*choicePills);
                addKnob ("satDrive", "DRIVE");
                addKnob ("satTone", "TONE");
                addKnob ("satSibSafe", "SIB SAFE");
                addKnob ("satMix", "MIX");
                addKnob ("satOut", "OUTPUT");
                break;

            case MT::pultec: // the EQP-1A panel: dials on top, the frequency switches below them
                signalScreen.configure (processor, slotIndex, displayedType);
                signalScreen.setVisible (true);
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "eqpVoice"), juce::StringArray { "VINTAGE", "MODERN" }, accent);
                addAndMakeVisible (*choicePills);
                addKnob ("eqpLb", "LO BOOST");
                addKnob ("eqpLa", "LO ATTEN");
                addKnob ("eqpHb", "HI BOOST");
                addKnob ("eqpHa", "HI ATTEN");
                addKnob ("eqpLf", "LO FREQ");
                addKnob ("eqpBw", "BANDWIDTH");
                addKnob ("eqpHf", "HI FREQ");
                addKnob ("eqpAs", "ATTEN SEL");
                addKnob ("eqpOut", "OUTPUT");
                break;

            case MT::neve73: // VNTG = IK EQ-73's panel, BTQ = Scheps 73's; the EQ knobs (second row) are shared
            {
                signalScreen.configure (processor, slotIndex, displayedType);
                signalScreen.setVisible (true);
                n73Voice = neve73Voice();
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "n73Voice"), juce::StringArray { "VNTG", "BTQ" }, accent);
                addAndMakeVisible (*choicePills);
                const bool vntg = n73Voice == Neve73Module::vntg;
                size_t inKnob = 0;
                if (vntg)
                {
                    addToggle ("n73Mic", "MIC", VoxalistColours::compAmber);
                    addToggle ("n73Eq", "EQ", accent);
                    addToggle ("n73Phase", juce::String::fromUTF8 ("\xc3\x98"), accent);
                    addToggle ("n73Link", "LINK", accent);
                    toggles[0]->button.setTooltip ("Mic: the mic input (+3 dB, saturates from much lower levels); off = Line");
                    toggles[3]->button.setTooltip ("Link I/O: moving Input moves Output the other way");
                    addKnob ("n73Hpf", "HPF");
                    inKnob = knobs.size();
                    addKnob ("n73In", "INPUT");
                    addKnob ("n73Out", "OUTPUT");
                    addKnob ("n73Hg", "HIGH 12K");
                }
                else
                {
                    addToggle ("n73PreOn", "PRE", accent);
                    addToggle ("n73Drive", "DRIVE", VoxalistColours::compAmber);
                    addToggle ("n73Hon", "12K", accent);
                    addToggle ("n73Eq", "EQ", accent);
                    addToggle ("n73Phase", juce::String::fromUTF8 ("\xc3\x98"), accent);
                    addToggle ("n73Link", "LINK", accent);
                    toggles[1]->button.setTooltip ("Drive: line level into the mic amp (mic positions only), heavy distortion");
                    toggles[5]->button.setTooltip ("Link I/O: moving Input moves Output the other way");
                    addKnob ("n73Pre", "PREAMP");
                    addKnob ("n73Hpf", "HPF");
                    inKnob = knobs.size();
                    addKnob ("n73In", "INPUT");
                    addKnob ("n73Out", "OUTPUT");
                }
                addKnob ("n73Lf", "LO FREQ");
                addKnob ("n73Lg", "LO GAIN");
                addKnob ("n73Mf", vntg ? "PRES FREQ" : "MID FREQ");
                addKnob ("n73Mg", vntg ? "PRESENCE" : "MID GAIN");
                if (vntg)
                {
                    // IK's presence stops at 7.2 kHz: the knob does too (a 10 kHz setting from BTQ comes back as 7.2).
                    auto& mf = knobs[knobs.size() - 2]->getSliderForGestures();
                    mf.setRange (0.0, (double) (Neve73Module::numVntgMids - 1), 1.0);
                    if (auto* p = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, "n73Mf"));
                        p != nullptr && p->convertFrom0to1 (p->getValue()) > (float) Neve73Module::numVntgMids - 1.5f)
                        p->setValueNotifyingHost (p->convertTo0to1 ((float) Neve73Module::numVntgMids - 1));
                }
                else
                {
                    addKnob ("n73Hg", "HIGH 12K");
                    // Scheps' gains stop at +-15 (VNTG reaches IK's +-16): so do these knobs; a +-16 from VNTG comes back as +-15.
                    constexpr auto r = Neve73Module::btqGainRange;
                    for (auto k : { knobs.size() - 4, knobs.size() - 2, knobs.size() - 1 })
                        knobs[k]->getSliderForGestures().setRange (-r, r, 0.1);
                    for (const auto* id : { "n73Lg", "n73Mg", "n73Hg" })
                        if (auto* p = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, id));
                            p != nullptr && std::abs (p->convertFrom0to1 (p->getValue())) > (float) r)
                            p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit ((float) -r, (float) r, p->convertFrom0to1 (p->getValue()))));
                    // Drive works on the mic positions only: switching it on moves a line position to -20 M (as Scheps does).
                    toggles[1]->button.onClick = [this]
                    {
                        auto* pre = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, "n73Pre"));
                        auto* drv = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, "n73Drive"));
                        if (pre != nullptr && drv != nullptr && drv->load() >= 0.5f
                            && pre->convertFrom0to1 (pre->getValue()) < (float) Neve73Module::firstMicStep - 0.5f)
                            pre->setValueNotifyingHost (pre->convertTo0to1 ((float) Neve73Module::firstMicStep));
                    };
                }
                // Link I/O: a hand on Input moves Output by the opposite amount (Output stops at its range ends).
                auto& in = knobs[inKnob]->getSliderForGestures();
                in.onDragStart = [this, &in] { linkLastInput = in.getValue(); linkGesture = isLinked(); if (linkGesture) outParam()->beginChangeGesture(); };
                in.onValueChange = [this, &in]
                {
                    if (! linkGesture || ! in.isMouseButtonDown()) return;
                    auto* out = outParam();
                    const auto now = in.getValue();
                    const auto outDb = out->convertFrom0to1 (out->getValue()) - (float) (now - linkLastInput);
                    out->setValueNotifyingHost (out->convertTo0to1 (juce::jlimit (-24.0f, 12.0f, outDb)));
                    linkLastInput = now;
                };
                in.onDragEnd = [this] { if (linkGesture) outParam()->endChangeGesture(); linkGesture = false; };
                break;
            }

            case MT::noiseGate:
                // The everyday four; the expand icon opens every Pro-G control.
                gateScope = std::make_unique<InCardGateScope> (processor, slotIndex, [this] { if (onExpand) onExpand (slotIndex); });
                addAndMakeVisible (*gateScope);
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "gateStyle"),
                    juce::StringArray { "Classic", "Clean", "Vocal" }, accent);
                addAndMakeVisible (*choicePills);
                addKnob ("gateThresh", "THRESH");
                addKnob ("gateRange", "RANGE");
                addKnob ("gateHold", "HOLD");
                addKnob ("gateRelease", "RELEASE");
                break;

            case MT::count:
                break;
        }

        // Rack extras shared by every compressor, after the hardware panel's own controls.
        if (VoxalistRack::isCompressor (displayedType))
        {
            addKnob ("compMix", "MIX");
            addKnob ("compScHpf", "SC HPF");
        }

        resized();
        repaint();
    }

    VoxalistAudioProcessor& processor;
    juce::AudioProcessorValueTreeState& apvts;
    int slotIndex = 0, selectedVeqBand = 3;
    bool dragging = false;
    juce::Rectangle<int> clearHitArea() const { return { getWidth() - 26, (stripHeaderHeight - 24) / 2, 22, 24 }; } // hover 'x'
    std::function<void()> onRackMutated;
    std::function<void (int)> onExpand;

    VoxalistRack::ModuleType displayedType = VoxalistRack::ModuleType::count;
    bool fetBlue = false; // FET 76 face shown for the Blue revision
    int n73Voice = -1;    // EQ 73 voicing the panel was built for

    int neve73Voice() const
    {
        const auto* p = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, "n73Voice"));
        return p != nullptr && p->load() >= 0.5f ? Neve73Module::btq : Neve73Module::vntg;
    }

    bool fetBlueRevision() const
    {
        if (displayedType != VoxalistRack::ModuleType::blackFet)
            return false;
        const auto* p = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, "fetRev"));
        return p != nullptr && p->load() < 0.5f; // choice 0 = Blue, 1 = Black
    }

    LedPowerButton powerLed;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttach;
    TitleDropdownButton titleDropdownButton;
    RackActionButton emptyPlusButton;

    VuGrMeter grMeter;
    InCardSignalScreen signalScreen;
    std::unique_ptr<InCardCurveEqScreen> curveEqScreen;
    std::unique_ptr<InCardGateScope> gateScope;
    std::unique_ptr<InCardDynamicEqScreen> deqScreen;
    std::array<std::unique_ptr<RackToggleButton>, 3> deqBandTabs;
    std::array<juce::Slider, 4> deqKnobs;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 4> deqAttach;
    int selectedDeqBand = 1;

    std::array<std::unique_ptr<RackToggleButton>, CurveEq::numNodes> veqBandTabs;
    juce::Slider veqFreqKnob, veqGainKnob, veqQKnob, veqOutKnob;
    RackToggleButton veqShapeToggle { "SHELF", VoxalistColours::eqCyan };
    HeadphoneSoloButton veqSoloButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> veqFreqAttach, veqGainAttach, veqQAttach, veqOutAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> veqShapeAttach;

    std::unique_ptr<SegmentedChoicePills> choicePills, secondPills; // second row: FET 76 revision
    // EQ 73 Link I/O.
    double linkLastInput = 0.0;
    bool linkGesture = false;
    bool isLinked() const { const auto* p = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, "n73Link")); return p != nullptr && p->load() >= 0.5f; }
    juce::RangedAudioParameter* outParam() const { return apvts.getParameter (VoxalistRack::slotParamId (slotIndex, "n73Out")); }
    std::vector<std::unique_ptr<RackKnobCell>> knobs;
    struct FaderColumn { juce::Component* cell; float weight; };
    std::vector<std::unique_ptr<RackFaderCell>> faders;  // a row of faders (Dynamix, Rebirth, Rider)
    std::vector<FaderColumn> faderRow;                   // their left-to-right order and widths (incl. Rider's Range + Rider)
    std::unique_ptr<RackFaderCell> targetFader;          // Rider's horizontal Target
    std::unique_ptr<RideRangeCell> rideRange;
    std::vector<std::unique_ptr<AttachedToggle>> toggles;
};

// Gate full controls, opened from the card's expand icon (like the expanded EQ):
// big level display, style, Lookahead / Audition, and all ten Pro-G knobs.
class GateExpandedPanel final : public juce::Component
{
public:
    GateExpandedPanel (VoxalistAudioProcessor& proc, int slotIdx)
        : processor (proc), slotIndex (slotIdx), scope (proc, slotIdx)
    {
        VoxalistColours::applyStripStyle (*this, VoxalistRack::ModuleType::noiseGate);
        auto& apvts = processor.getApvts();
        const auto accent = VoxalistColours::accentFor (VoxalistRack::ModuleType::noiseGate);
        const auto id = [this] (const char* suffix) { return VoxalistRack::slotParamId (slotIndex, suffix); };

        addAndMakeVisible (scope);
        style = std::make_unique<SegmentedChoicePills> (apvts, id ("gateStyle"), juce::StringArray { "Classic", "Clean", "Vocal" }, accent);
        addAndMakeVisible (*style);
        for (auto [suffix, label, col] : { std::tuple<const char*, const char*, juce::Colour> { "gateLaOn", "LOOKAHEAD", accent },
                                           { "gateAudition", "AUDITION", VoxalistColours::compAmber } })
        {
            toggles.push_back (std::make_unique<AttachedToggle> (apvts, id (suffix), label, col));
            addAndMakeVisible (toggles.back()->button);
        }
        // Knob order matters: tick() dims index 7 (PRE-OPEN) while LOOKAHEAD is off.
        for (auto [suffix, label] : { std::pair<const char*, const char*> { "gateThresh", "THRESH" }, { "gateRatio", "RATIO" },
                                      { "gateRange", "RANGE" }, { "gateKnee", "KNEE" }, { "gateScHpf", "SC HPF" },
                                      { "gateAttack", "ATTACK" }, { "gateHold", "HOLD" }, { "gateLookahead", "PRE-OPEN" },
                                      { "gateRelease", "RELEASE" }, { "gateScLpf", "SC LPF" } })
        {
            knobs.push_back (std::make_unique<RackKnobCell> (apvts, id (suffix), label, VoxalistColours::inkOf (*this)));
            addAndMakeVisible (*knobs.back());
        }
    }

    void tick()
    {
        scope.tick();
        const auto* la = processor.getApvts().getRawParameterValue (VoxalistRack::slotParamId (slotIndex, "gateLaOn"));
        const bool laOn = la != nullptr && la->load (std::memory_order_relaxed) >= 0.5f;
        knobs[7]->setEnabled (laOn);
        knobs[7]->setAlpha (laOn ? 1.0f : 0.35f);
    }

    void paint (juce::Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        g.setColour (VoxalistColours::faceOf (*this));
        g.fillRect (frame);
        g.setColour (VoxalistColours::inkOf (*this).withAlpha (0.50f));
        g.drawRect (frame, 1.2f);
        g.setColour (VoxalistColours::inkOf (*this));
        g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        g.drawText ("Gate", 18, 8, 200, 24, juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (16, 12);
        b.removeFromTop (30);
        auto knobArea = b.removeFromBottom (juce::jmin (230, b.getHeight() / 2));
        auto controls = b.removeFromBottom (30);
        b.removeFromBottom (10);
        scope.setBounds (b);

        style->setBounds (controls.removeFromLeft (juce::jmin (330, controls.getWidth() / 2)).withSizeKeepingCentre (juce::jmin (330, controls.getWidth() / 2), 24));
        for (auto it = toggles.rbegin(); it != toggles.rend(); ++it)
        {
            (*it)->button.setBounds (controls.removeFromRight (120).withSizeKeepingCentre (112, 24));
            controls.removeFromRight (8);
        }

        const int cols = 5, rows = 2;
        const int colW = knobArea.getWidth() / cols, rowH = knobArea.getHeight() / rows;
        for (size_t k = 0; k < knobs.size(); ++k)
            knobs[k]->setBounds (knobArea.getX() + (int) (k % cols) * colW, knobArea.getY() + (int) (k / cols) * rowH, colW, rowH);
    }

private:
    VoxalistAudioProcessor& processor;
    int slotIndex = 0;
    InCardGateScope scope;
    std::unique_ptr<SegmentedChoicePills> style;
    std::vector<std::unique_ptr<AttachedToggle>> toggles;
    std::vector<std::unique_ptr<RackKnobCell>> knobs;
};
