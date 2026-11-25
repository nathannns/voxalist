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
        g.setColour (highlighted ? VoxalistColours::cobaltBrand : VoxalistColours::inkDark.withAlpha (0.60f));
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
            g.setColour (VoxalistColours::cobaltBrand);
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
                  juce::Colour accent)
        : title (label)
    {
        setInterceptsMouseClicks (false, true);
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 68, 14);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                                    juce::MathConstants<float>::pi * 2.8f, true);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setColour (juce::Slider::textBoxTextColourId, VoxalistColours::inkDark.withAlpha (0.92f));
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        attachment = attachControlWithReset (apvts, paramId, slider);
    }

    const juce::Slider& getSlider() const noexcept { return slider; }

    void paint (juce::Graphics& g) override
    {
        g.setColour (VoxalistColours::inkDark);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.drawText (title, 0, titleY, getWidth(), 12, juce::Justification::centred, false);
    }

    void resized() override
    {
        const auto b = getLocalBounds().reduced (1, 1);
        const int rotaryBox = juce::jmin (70, b.getWidth());
        const int sliderH = juce::jmax (28, juce::jmin (b.getHeight() - 13, rotaryBox + 14));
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

// RAII fader wrapper: attachment is declared AFTER slider so C++ reverse member
// destruction guarantees ~SliderParameterAttachment NEVER touches a dead Slider.
struct AttachedFader
{
    juce::Slider slider { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    AttachedFader (juce::AudioProcessorValueTreeState& apvts,
                   const juce::String& paramId,
                   juce::Colour accent)
    {
        slider.setColour (juce::Slider::trackColourId, accent);
        attachment = attachControlWithReset (apvts, paramId, slider);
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

// Interactive mini Pro-Q 2 / Renaissance Curve EQ display embedded right inside
// the vertical Curve EQ rack module card (with draggable L/1/2/3/4/R nodes,
// scroll-wheel Q, live FFT spectrum, and top-left expand button to open the
// full-size Curve EQ overlay when desired).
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
        selectedNode = juce::jlimit (0, 5, idx);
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

        static constexpr std::array<const char*, 6> fSuf { "veqHpf", "veqB1F", "veqB2F", "veqB3F", "veqB4F", "veqLpf" };
        static constexpr std::array<const char*, 6> gSuf { "veqHpf", "veqB1G", "veqB2G", "veqB3G", "veqB4G", "veqLpf" };
        VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, fSuf[(size_t) draggingNode]), hz);
        if (draggingNode >= 1 && draggingNode <= 4)
        {
            VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, gSuf[(size_t) draggingNode]), db);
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
        static constexpr std::array<const char*, 6> gSuf { "veqHpf", "veqB1G", "veqB2G", "veqB3G", "veqB4G", "veqLpf" };
        if (hit >= 1 && hit <= 4)
        {
            VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, gSuf[(size_t) hit]), 0.0f);
        }
        else if (hit == 0)
        {
            VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, "veqHpf"), 20.0f);
        }
        else if (hit == 5)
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
        if (selectedNode < 1 || selectedNode > 4)
        {
            return;
        }
        static constexpr std::array<const char*, 6> qSuf { "", "veqB1Q", "veqB2Q", "veqB3Q", "veqB4Q", "" };
        if (auto* qp = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, qSuf[(size_t) selectedNode])))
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
            const double b1F = rd ("veqB1F"), b1G = rd ("veqB1G"), b1Q = rd ("veqB1Q"); const bool b1S = rd ("veqB1Shelf") >= 0.5;
            const double b2F = rd ("veqB2F"), b2G = rd ("veqB2G"), b2Q = rd ("veqB2Q");
            const double b3F = rd ("veqB3F"), b3G = rd ("veqB3G"), b3Q = rd ("veqB3Q");
            const double b4F = rd ("veqB4F"), b4G = rd ("veqB4G"), b4Q = rd ("veqB4Q"); const bool b4S = rd ("veqB4Shelf") >= 0.5;
            const double lpfF = rd ("veqLpf"); const bool lpf24 = rd ("veqLpf24") >= 0.5;

            // Pro-Q 2 shaded individual band fills + glowing composite curve.
            static constexpr std::array<juce::uint32, 6> cols { 0xff9fb0c7, 0xfff07868, 0xfff0be5b, 0xff5cd69a, 0xff5ec4f5, 0xff9fb0c7 };
            std::array<juce::Path, 4> bandFills;
            juce::Path curve;
            const int pts = juce::jmax (64, (int) r.getWidth() / 2);
            for (int i = 0; i <= pts; ++i)
            {
                const float x = r.getX() + (float) i * (r.getWidth() / (float) pts);
                const double hz = xToHz (x, r);
                double dH = 0.0, dL = 0.0;
                if (hpfF > 20.5)
                {
                    dH += TptSvf::magnitudeDb (TptSvf::Mode::highPass, sr, hpfF, hpf24 ? 0.5412 : 0.7071, 0.0, hz);
                    if (hpf24) dH += TptSvf::magnitudeDb (TptSvf::Mode::highPass, sr, hpfF, 1.3066, 0.0, hz);
                }
                const double d1 = std::abs (b1G) > 0.02 ? TptSvf::magnitudeDb (b1S ? TptSvf::Mode::lowShelf : TptSvf::Mode::bell, sr, b1F, b1Q, b1G, hz) : 0.0;
                const double d2 = std::abs (b2G) > 0.02 ? TptSvf::magnitudeDb (TptSvf::Mode::bell, sr, b2F, b2Q, b2G, hz) : 0.0;
                const double d3 = std::abs (b3G) > 0.02 ? TptSvf::magnitudeDb (TptSvf::Mode::bell, sr, b3F, b3Q, b3G, hz) : 0.0;
                const double d4 = std::abs (b4G) > 0.02 ? TptSvf::magnitudeDb (b4S ? TptSvf::Mode::highShelf : TptSvf::Mode::bell, sr, b4F, b4Q, b4G, hz) : 0.0;
                if (lpfF < 19900.0)
                {
                    dL += TptSvf::magnitudeDb (TptSvf::Mode::lowPass, sr, lpfF, lpf24 ? 0.5412 : 0.7071, 0.0, hz);
                    if (lpf24) dL += TptSvf::magnitudeDb (TptSvf::Mode::lowPass, sr, lpfF, 1.3066, 0.0, hz);
                }

                const std::array<double, 4> bv { d1, d2, d3, d4 };
                for (size_t bi = 0; bi < 4; ++bi)
                {
                    const float by = dbToY ((float) bv[bi], r);
                    if (i == 0) { bandFills[bi].startNewSubPath (x, zeroY); bandFills[bi].lineTo (x, by); }
                    else        { bandFills[bi].lineTo (x, by); }
                }

                const float y = dbToY ((float) (dH + d1 + d2 + d3 + d4 + dL), r);
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
            for (int bi = 0; bi < 4; ++bi)
            {
                bandFills[(size_t) bi].lineTo (r.getRight(), zeroY);
                bandFills[(size_t) bi].closeSubPath();
                g.setColour (juce::Colour (cols[(size_t) (bi + 1)]).withAlpha (selectedNode == bi + 1 ? 0.22f : 0.09f));
                g.fillPath (bandFills[(size_t) bi]);
            }
            g.setColour (juce::Colour (0xfff5d57a).withAlpha (0.28f));
            g.strokePath (curve, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (juce::Colour (0xffffde82));
            g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Draggable sharp-edged square band handles (L, 1, 2, 3, 4, R).
            static constexpr std::array<const char*, 6> nodeNames { "L", "1", "2", "3", "4", "R" };
            g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
            for (int i = 0; i < 6; ++i)
            {
                const auto p = nodePos (i, r);
                const float half = (i == selectedNode) ? 6.8f : 5.6f;
                const juce::Rectangle<float> box (p.x - half, p.y - half, half * 2.0f, half * 2.0f);
                const juce::Colour c (cols[(size_t) i]);
                if (i == selectedNode)
                {
                    g.setColour (c.withAlpha (0.32f));
                    g.fillRect (box.expanded (3.0f));
                }
                g.setColour (c);
                g.fillRect (box);
                g.setColour (juce::Colour (0xff0a0c10));
                g.drawRect (box, 1.0f);
                g.drawText (nodeNames[(size_t) i], box.toNearestInt(), juce::Justification::centred, false);
            }

            // Sharp-edged expand button icon in top-left corner.
            const auto ex = expandRect();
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

        g.setColour (VoxalistColours::borderSubtle);
        g.drawRect (b, 1.0f);
    }

private:
    juce::Rectangle<float> plotArea() const noexcept { return getLocalBounds().toFloat().reduced (6.0f, 8.0f); }
    juce::Rectangle<float> expandRect() const noexcept { return { 6.0f, 6.0f, 15.0f, 15.0f }; }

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
        static constexpr std::array<const char*, 6> fSuf { "veqHpf", "veqB1F", "veqB2F", "veqB3F", "veqB4F", "veqLpf" };
        static constexpr std::array<const char*, 6> gSuf { "veqHpf", "veqB1G", "veqB2G", "veqB3G", "veqB4G", "veqLpf" };
        const float f = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, fSuf[(size_t) idx]))->load();
        float db = 0.0f;
        if (idx >= 1 && idx <= 4)
            db = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, gSuf[(size_t) idx]))->load();
        else if (idx == 0 && f > 20.5f)
            db = -3.0f;
        else if (idx == 5 && f < 19900.0f)
            db = -3.0f;
        return { hzToX (f, r), dbToY (db, r) };
    }

    int hitNode (juce::Point<float> pt) const noexcept
    {
        const auto r = plotArea();
        int best = -1;
        float bestD = 11.0f;
        for (int i = 0; i < 6; ++i)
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

// Live 10-band RTA bar + peak-hold screen aligned directly above the 10-Band GEQ faders!
class InCardGeqRtaScreen final : public juce::Component
{
public:
    InCardGeqRtaScreen (VoxalistAudioProcessor& proc, int slotIdx)
        : processor (proc), slotIndex (slotIdx)
    {
        setInterceptsMouseClicks (false, false);
    }

    void tickSpectrum()
    {
        rtaEngine.updateFromFifo (processor.getRackEngine().getSlotSpectrumFifo (slotIndex),
                                  processor.getRackEngine().getHostSampleRate());
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (b);

        const double sr = juce::jmax (44100.0, processor.getRackEngine().getHostSampleRate());
        static constexpr std::array<float, 10> centers {
            50.0f, 100.0f, 200.0f, 350.0f, 700.0f, 1400.0f, 2800.0f, 5000.0f, 8000.0f, 14000.0f
        };

        const auto area = b.reduced (6.0f, 7.0f);
        const float colW = area.getWidth() / 10.0f;

        for (size_t i = 0; i < 10; ++i)
        {
            const float fc = centers[i];
            const float db = rtaEngine.pooledPostDb (sr, fc * 0.72f, fc * 1.38f);
            const float pk = rtaEngine.pooledPeakDb (sr, fc * 0.72f, fc * 1.38f);
            const float norm = RtaAnalyzerEngine::rtaDbToNorm (db);
            const float pkNorm = RtaAnalyzerEngine::rtaDbToNorm (pk);

            const float bx = area.getX() + (float) i * colW + 3.0f;
            const float bw = juce::jmax (4.0f, colW - 6.0f);
            const float bh = norm * area.getHeight();

            g.setColour (juce::Colour (0xff152642));
            g.fillRect (bx, area.getY(), bw, area.getHeight());

            if (bh > 1.0f)
            {
                const juce::Colour barCol = norm > 0.85f ? VoxalistColours::compAmber : juce::Colour (0xff9ad0f5);
                g.setColour (barCol.withAlpha (0.88f));
                g.fillRect (bx, area.getBottom() - bh, bw, bh);
            }

            if (pkNorm > 0.03f)
            {
                const float py = area.getBottom() - pkNorm * area.getHeight();
                g.setColour (VoxalistColours::textCream.withAlpha (0.85f));
                g.drawHorizontalLine (juce::roundToInt (py), bx, bx + bw);
            }
        }

        g.setColour (VoxalistColours::inkDark.withAlpha (0.50f));
        g.drawRect (b, 1.0f);
    }

private:
    VoxalistAudioProcessor& processor;
    int slotIndex = 0;
    RtaAnalyzerEngine rtaEngine;
};

// Dark OLED screen for Air Tone, Silk DS, and Glow Sat inside vertical rack cards.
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
        else if (type == VoxalistRack::ModuleType::deEsser)
        {
            g.drawText ("-" + juce::String (meterDb, 1) + " dB", getWidth() - 68, 4, 60, 13, juce::Justification::centredRight, false);
            const double fc = rd ("dsFreq");
            const bool bell = rd ("dsBell") >= 0.5f;
            const double depth = -juce::jmax (1.5f, meterDb);
            for (int i = 0; i <= 56; ++i)
            {
                const float t = (float) i / 56.0f;
                const double hz = 200.0 * std::pow (100.0, (double) t);
                const double db = bell ? TptSvf::magnitudeDb (TptSvf::Mode::bell, 48000.0, fc, 2.4, depth, hz)
                                       : TptSvf::magnitudeDb (TptSvf::Mode::highShelf, 48000.0, fc, 0.707, depth, hz);
                const float x = plot.getX() + t * plot.getWidth();
                const float y = plot.getY() + 8.0f - juce::jlimit (-18.0f, 2.0f, (float) db) / 18.0f * (plot.getHeight() - 12.0f);
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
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

// One tall vertical Slate VMR / IK MixBox-style rack module card, equipped with
// a Rockalizer-style 6-dot draggable grip handle for live horizontal card sliding.
class RackModuleCard final : public juce::Component
{
public:
    class GripHandle final : public juce::Button
    {
    public:
        GripHandle() : juce::Button ("Move module")
        {
            setWantsKeyboardFocus (true);
            setMouseClickGrabsKeyboardFocus (false);
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            setTooltip ("Drag to reorder module in rack. Left/Right arrows move when focused.");
        }

        std::function<void (int)> onStart, onDrag, onStepMove;
        std::function<void()> onFinish;

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (hasKeyboardFocus (false))
            {
                giveAwayKeyboardFocus();
            }
            juce::Button::mouseDown (e);
            dragging = false;
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! dragging && e.getDistanceFromDragStart() > 4)
            {
                dragging = true;
                if (onStart)
                {
                    onStart (e.getMouseDownScreenPosition().x);
                }
            }
            if (dragging && onDrag)
            {
                onDrag (e.getScreenX());
            }
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            juce::Button::mouseUp (e);
            giveAwayKeyboardFocus();
            if (dragging && onFinish)
            {
                onFinish();
            }
            dragging = false;
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
            {
                if (onStepMove)
                {
                    onStepMove (key == juce::KeyPress::leftKey ? -1 : 1);
                }
                return true;
            }
            return juce::Button::keyPressed (key);
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto b = getLocalBounds().reduced (2, 2).toFloat();
            if (over || down)
            {
                g.setColour (VoxalistColours::inkDark.withAlpha (down ? 0.16f : 0.09f));
                g.fillRect (b);
            }

            g.setColour (VoxalistColours::inkDark.withAlpha (over || down ? 0.88f : 0.44f));
            const float cx = (float) getWidth() * 0.5f;
            const float cy = (float) getHeight() * 0.5f;
            for (int x = -1; x <= 1; ++x)
            {
                for (int y : { -1, 1 })
                {
                    g.fillRect (cx + (float) x * 7.0f - 1.5f,
                                cy + (float) y * 2.8f - 1.5f,
                                3.0f, 3.0f);
                }
            }

            if (hasKeyboardFocus (false))
            {
                g.setColour (VoxalistColours::cobaltBrand);
                g.drawRect (b, 1.4f);
            }
        }

    private:
        bool dragging = false;
    };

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
                g.setColour (VoxalistColours::inkDark.withAlpha (0.09f));
                g.fillRect (b);
            }

            g.setColour (VoxalistColours::inkDark);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (getButtonText(), getLocalBounds().withTrimmedLeft (4).withTrimmedRight (14),
                        juce::Justification::centredLeft, true);

            // Clean sharp downward chevron directly beside the effect name.
            const float cx = b.getRight() - 8.0f;
            const float cy = b.getCentreY() + 0.5f;
            juce::Path chev;
            chev.startNewSubPath (cx - 3.2f, cy - 1.6f);
            chev.lineTo (cx, cy + 2.0f);
            chev.lineTo (cx + 3.2f, cy - 1.6f);
            g.strokePath (chev, juce::PathStrokeType (1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

            if (hasKeyboardFocus (false))
            {
                g.setColour (VoxalistColours::cobaltBrand);
                g.drawRect (b, 1.4f);
            }
        }
    };

    GripHandle gripHandle;

    RackModuleCard (VoxalistAudioProcessor& proc,
                    int index,
                    std::function<void()> onRackMutatedCallback,
                    std::function<void (int)> onExpandCurveEqCallback)
        : processor (proc), apvts (proc.getApvts()), slotIndex (index),
          onRackMutated (std::move (onRackMutatedCallback)),
          onExpandCurveEq (std::move (onExpandCurveEqCallback))
    {
        grArcMeter.setInterceptsMouseClicks (false, false);
        signalScreen.setInterceptsMouseClicks (false, false);

        addChildComponent (gripHandle);
        addChildComponent (powerLed);
        titleDropdownButton.onClick = [this] { openModuleDropdown (titleDropdownButton); };
        addChildComponent (titleDropdownButton);
        addChildComponent (grArcMeter);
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
        geqFaders.clear();
        choicePills.reset();
        geqRtaScreen.reset();
        curveEqScreen.reset();
    }

    void refreshFromState (bool forceRebuild = false)
    {
        rebuildModule (forceRebuild);
        repaint();
    }

    void tickCard()
    {
        if (processor.getSlotType (slotIndex) != displayedType)
        {
            rebuildModule (true);
        }

        if (curveEqScreen != nullptr)
        {
            curveEqScreen->tickSpectrum();
        }
        else if (geqRtaScreen != nullptr)
        {
            geqRtaScreen->tickSpectrum();
        }
        else if (grArcMeter.isVisible())
        {
            grArcMeter.setGainReductionDb (processor.getRackEngine().getSlotMeterDb (slotIndex),
                                           VoxalistColours::accentFor (displayedType));
        }
        else if (signalScreen.isVisible())
        {
            signalScreen.tickMeter (processor.getRackEngine().getSlotMeterDb (slotIndex));
        }
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint (0, 0, getWidth(), 50); }
    void mouseExit (const juce::MouseEvent&) override  { repaint (0, 0, getWidth(), 50); }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (displayedType == VoxalistRack::ModuleType::empty)
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            return;
        }
        const juce::Rectangle<int> clearHit (getWidth() - 26, 22, 22, 24);
        setMouseCursor (clearHit.contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor
                                                            : juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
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
        const juce::Rectangle<int> clearHit (getWidth() - 26, 22, 22, 24);
        if (clearHit.contains (e.getPosition()))
        {
            processor.clearSlot (slotIndex);
            if (onRackMutated) onRackMutated();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        const auto [topCol, botCol] = VoxalistColours::cardGradientFor (displayedType);

        if (displayedType == VoxalistRack::ModuleType::empty)
        {
            g.setColour (juce::Colour (0xff0c1c38));
            g.fillRect (b);
            g.setColour (VoxalistColours::borderSubtle.withAlpha (0.70f));
            g.drawRect (b, 1.0f);
            return;
        }

        // Sharp-edged matte pastel channel-strip faceplate.
        juce::ColourGradient grad (topCol, 0.0f, 0.0f, botCol, 0.0f, b.getHeight(), false);
        g.setGradientFill (grad);
        g.fillRect (b);

        // Subtle matte header divider (0..48 px).
        auto header = b.withHeight (48.0f);
        g.setColour (VoxalistColours::inkDark.withAlpha (0.06f));
        g.fillRect (header);
        g.setColour (VoxalistColours::inkDark.withAlpha (0.16f));
        g.drawHorizontalLine (48, b.getX() + 1.0f, b.getRight() - 1.0f);

        g.setColour (VoxalistColours::inkDark.withAlpha (0.45f));
        g.drawRect (b, 1.0f);

        // Subtle hover 'x' on top-right of header.
        if (isMouseOver (true))
        {
            const float cx = b.getRight() - 15.0f, cy = 33.0f;
            g.setColour (VoxalistColours::inkDark.withAlpha (0.65f));
            g.drawLine (cx - 3.5f, cy - 3.5f, cx + 3.5f, cy + 3.5f, 1.3f);
            g.drawLine (cx + 3.5f, cy - 3.5f, cx - 3.5f, cy + 3.5f, 1.3f);
        }

        // 10-Band GEQ 0 dB center detent line + frequency labels across the 2x-wide 10-fader bank.
        if (displayedType == VoxalistRack::ModuleType::graphicEq && geqFaders.size() == 10)
        {
            const auto firstB = geqFaders.front()->slider.getBounds();
            const auto lastB = geqFaders.back()->slider.getBounds();
            g.setColour (VoxalistColours::inkDark.withAlpha (0.20f));
            g.drawHorizontalLine (firstB.getCentreY(), (float) firstB.getX() + 4.0f, (float) lastB.getRight() - 4.0f);

            static constexpr std::array<const char*, 10> labels {{
                "50", "100", "200", "350", "700", "1.4k", "2.8k", "5k", "8k", "14k"
            }};
            g.setColour (VoxalistColours::inkDark);
            g.setFont (juce::FontOptions (8.8f, juce::Font::bold));
            for (size_t i = 0; i < 10; ++i)
            {
                const auto sb = geqFaders[i]->slider.getBounds();
                g.drawText (labels[i], sb.getX() - 2, sb.getY() - 13, sb.getWidth() + 4, 12,
                            juce::Justification::centred, false);
            }
        }

        // Curve EQ selected-band knob labels.
        if (displayedType == VoxalistRack::ModuleType::visualEq)
        {
            g.setColour (VoxalistColours::inkDark);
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

        if (! powerLed.getToggleState())
        {
            g.setColour (juce::Colour (0x400b172e));
            g.fillRect (b.withTop (49.0f));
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

        // Dedicated Rockalizer-style 6-dot draggable cursor strip at top of card.
        gripHandle.setBounds (10, 2, b.getWidth() - 20, 18);
        powerLed.setBounds (8, 23, 20, 20);
        titleDropdownButton.setBounds (30, 22, b.getWidth() - 56, 22);

        auto content = b.withTrimmedTop (52).reduced (5, 7);

        // --- Curve EQ 2x-wide vertical rack card layout ---
        if (displayedType == VoxalistRack::ModuleType::visualEq && curveEqScreen != nullptr)
        {
            const int screenH = juce::jlimit (170, juce::jmax (170, content.getHeight() - 196),
                                              juce::roundToInt ((float) content.getHeight() * 0.50f));
            curveEqScreen->setBounds (content.removeFromTop (screenH).reduced (3, 0));
            content.removeFromTop (9);

            auto tabRow = content.removeFromTop (24).reduced (3, 0);
            const int gap = 4;
            const int tw = (tabRow.getWidth() - gap * 5) / 6;
            for (int i = 0; i < 6; ++i)
            {
                veqBandTabs[(size_t) i]->setBounds (tabRow.getX() + i * (tw + gap), tabRow.getY(), tw, 22);
            }
            content.removeFromTop (7);

            if (veqShapeToggle.isVisible())
            {
                auto shapeRow = content.removeFromTop (23);
                veqShapeToggle.setBounds (shapeRow.withSizeKeepingCentre (juce::jmin (148, shapeRow.getWidth()), 21));
                content.removeFromTop (7);
            }

            content.removeFromTop (14); // room for FREQ / GAIN / Q / OUT titles
            const int kw = veqGainKnob.isVisible() ? (content.getWidth() / 4)
                                                   : juce::jmin (96, content.getWidth() / 2);
            const int knobH = juce::jmin (juce::jmin (70, kw) + 14, content.getHeight());
            const int knobY = content.getY() + juce::jmax (0, (content.getHeight() - knobH) / 2);

            if (veqGainKnob.isVisible())
            {
                veqFreqKnob.setBounds (content.getX(), knobY, kw, knobH);
                veqGainKnob.setBounds (content.getX() + kw, knobY, kw, knobH);
                veqQKnob.setBounds (content.getX() + kw * 2, knobY, kw, knobH);
                veqOutKnob.setBounds (content.getX() + kw * 3, knobY, content.getRight() - (content.getX() + kw * 3), knobH);
            }
            else
            {
                veqFreqKnob.setBounds (content.getCentreX() - kw - 8, knobY, kw, knobH);
                veqOutKnob.setBounds (content.getCentreX() + 8, knobY, kw, knobH);
            }
            return;
        }

        // --- 10-Band GEQ 2x-wide vertical rack card layout (with live 10-band RTA screen!) ---
        if (displayedType == VoxalistRack::ModuleType::graphicEq)
        {
            if (geqRtaScreen != nullptr)
            {
                geqRtaScreen->setBounds (content.removeFromTop (68).reduced (3, 0));
                content.removeFromTop (8);
            }
            if (! toggles.empty())
            {
                auto topBar = content.removeFromTop (22);
                toggles[0]->button.setBounds (topBar.withSizeKeepingCentre (juce::jmin (116, topBar.getWidth()), 20));
                content.removeFromTop (15);
            }
            auto bottomKnobs = content.removeFromBottom (104);
            content.removeFromBottom (6);

            if (geqFaders.size() == 10)
            {
                const int fw = content.getWidth() / 10;
                const int startX = content.getCentreX() - (fw * 10) / 2;
                for (int i = 0; i < 10; ++i)
                {
                    geqFaders[(size_t) i]->slider.setBounds (startX + i * fw, content.getY(), fw, content.getHeight());
                }
            }
            if (knobs.size() == 3)
            {
                const int kw = bottomKnobs.getWidth() / 3;
                for (int i = 0; i < 3; ++i)
                {
                    knobs[(size_t) i]->setBounds (bottomKnobs.getX() + i * kw, bottomKnobs.getY(), kw, bottomKnobs.getHeight());
                }
            }
            return;
        }

        // --- Standard Vertical Rack Card: Top OLED Meter/Curve Screen + Switches + Generous 2-Col Knobs ---
        if (grArcMeter.isVisible())
        {
            grArcMeter.setBounds (content.removeFromTop (108).reduced (3, 0));
            content.removeFromTop (10);
        }
        else if (signalScreen.isVisible())
        {
            signalScreen.setBounds (content.removeFromTop (108).reduced (3, 0));
            content.removeFromTop (10);
        }

        if (choicePills != nullptr)
        {
            choicePills->setBounds (content.removeFromTop (21).reduced (3, 0));
            content.removeFromTop (8);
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
            const int rows = (n + 1) / 2;
            const int rowH = juce::jmin (114, content.getHeight() / juce::jmax (1, rows));
            const int totalKnobsH = rows * rowH;
            const int startY = content.getY() + juce::jmax (0, (content.getHeight() - totalKnobsH) / 3);
            const int colW = content.getWidth() / 2;

            for (int k = 0; k < n; ++k)
            {
                const int r = k / 2;
                const int c = k % 2;
                const bool oddLast = (k == n - 1) && (n % 2 == 1);
                if (oddLast)
                {
                    knobs[(size_t) k]->setBounds (content.getCentreX() - colW / 2, startY + r * rowH, colW, rowH);
                }
                else
                {
                    knobs[(size_t) k]->setBounds (content.getX() + c * colW, startY + r * rowH, colW, rowH);
                }
            }
        }
    }

    const std::vector<std::unique_ptr<RackKnobCell>>& getKnobs() const noexcept { return knobs; }

private:
    void openModuleDropdown (juce::Component& anchor)
    {
        VoxalistMenus::showCategorisedModuleMenu (anchor, displayedType, true,
            [safe = juce::Component::SafePointer<RackModuleCard> (this)] (int res)
            {
                if (safe == nullptr || res <= 0) return;
                if (res >= 10 && res < 30)
                {
                    safe->processor.setSlotModuleType (safe->slotIndex, static_cast<VoxalistRack::ModuleType> (res - 10));
                    safe->rebuildModule (true);
                }
                else if (res == 100)
                {
                    safe->processor.duplicateSlot (safe->slotIndex);
                }
                else if (res == 101)
                {
                    safe->processor.resetSlotParameters (safe->slotIndex);
                }
                else if (res == 102)
                {
                    safe->processor.clearSlot (safe->slotIndex);
                    safe->rebuildModule (true);
                }
                if (safe->onRackMutated) safe->onRackMutated();
            });
    }

    void setupVeqKnob (juce::Slider& s, juce::Colour col)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 68, 14);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                               juce::MathConstants<float>::pi * 2.8f, true);
        s.setColour (juce::Slider::rotarySliderFillColourId, col);
        s.setColour (juce::Slider::textBoxTextColourId, VoxalistColours::inkDark.withAlpha (0.92f));
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (s);
    }

    void selectCurveEqBand (int nodeIdx)
    {
        selectedVeqBand = juce::jlimit (0, 5, nodeIdx);
        if (curveEqScreen != nullptr) curveEqScreen->setSelectedNode (selectedVeqBand);

        static constexpr std::array<juce::uint32, 6> cols { 0xff9fb0c7, 0xfff07868, 0xfff0be5b, 0xff5cd69a, 0xff5ec4f5, 0xff9fb0c7 };
        const juce::Colour col (cols[(size_t) selectedVeqBand]);

        for (int i = 0; i < 6; ++i)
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

        const auto id = [this] (const char* s) { return VoxalistRack::slotParamId (slotIndex, s); };
        switch (selectedVeqBand)
        {
            case 0:
                veqFreqAttach = attachControlWithReset (apvts, id ("veqHpf"), veqFreqKnob);
                veqGainKnob.setVisible (false); veqQKnob.setVisible (false);
                veqShapeToggle.setVisible (true); veqShapeToggle.setButtonText ("24 dB/OCT");
                veqShapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id ("veqHpf24"), veqShapeToggle);
                break;
            case 1:
                veqFreqAttach = attachControlWithReset (apvts, id ("veqB1F"), veqFreqKnob);
                veqGainAttach = attachControlWithReset (apvts, id ("veqB1G"), veqGainKnob);
                veqQAttach    = attachControlWithReset (apvts, id ("veqB1Q"), veqQKnob);
                veqGainKnob.setVisible (true); veqQKnob.setVisible (true);
                veqShapeToggle.setVisible (true); veqShapeToggle.setButtonText ("LOW SHELF");
                veqShapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id ("veqB1Shelf"), veqShapeToggle);
                break;
            case 2:
                veqFreqAttach = attachControlWithReset (apvts, id ("veqB2F"), veqFreqKnob);
                veqGainAttach = attachControlWithReset (apvts, id ("veqB2G"), veqGainKnob);
                veqQAttach    = attachControlWithReset (apvts, id ("veqB2Q"), veqQKnob);
                veqGainKnob.setVisible (true); veqQKnob.setVisible (true);
                veqShapeToggle.setVisible (false);
                break;
            case 3:
                veqFreqAttach = attachControlWithReset (apvts, id ("veqB3F"), veqFreqKnob);
                veqGainAttach = attachControlWithReset (apvts, id ("veqB3G"), veqGainKnob);
                veqQAttach    = attachControlWithReset (apvts, id ("veqB3Q"), veqQKnob);
                veqGainKnob.setVisible (true); veqQKnob.setVisible (true);
                veqShapeToggle.setVisible (false);
                break;
            case 4:
                veqFreqAttach = attachControlWithReset (apvts, id ("veqB4F"), veqFreqKnob);
                veqGainAttach = attachControlWithReset (apvts, id ("veqB4G"), veqGainKnob);
                veqQAttach    = attachControlWithReset (apvts, id ("veqB4Q"), veqQKnob);
                veqGainKnob.setVisible (true); veqQKnob.setVisible (true);
                veqShapeToggle.setVisible (true); veqShapeToggle.setButtonText ("HIGH SHELF");
                veqShapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id ("veqB4Shelf"), veqShapeToggle);
                break;
            case 5:
                veqFreqAttach = attachControlWithReset (apvts, id ("veqLpf"), veqFreqKnob);
                veqGainKnob.setVisible (false); veqQKnob.setVisible (false);
                veqShapeToggle.setVisible (true); veqShapeToggle.setButtonText ("24 dB/OCT");
                veqShapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id ("veqLpf24"), veqShapeToggle);
                break;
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
        geqRtaScreen.reset();
        choicePills.reset();
        knobs.clear();
        toggles.clear();
        geqFaders.clear();
        for (auto& t : veqBandTabs) t.reset();
        veqFreqAttach.reset(); veqGainAttach.reset(); veqQAttach.reset(); veqOutAttach.reset(); veqShapeAttach.reset();
        veqFreqKnob.setVisible (false); veqGainKnob.setVisible (false);
        veqQKnob.setVisible (false); veqOutKnob.setVisible (false); veqShapeToggle.setVisible (false);

        grArcMeter.setVisible (false);
        signalScreen.setVisible (false);

        const bool isEmpty = (displayedType == VoxalistRack::ModuleType::empty);
        emptyPlusButton.setVisible (isEmpty);
        gripHandle.setVisible (! isEmpty);
        gripHandle.setName ("Move " + VoxalistRack::displayNameFor (displayedType));
        titleDropdownButton.setVisible (! isEmpty);
        titleDropdownButton.setButtonText (VoxalistRack::displayNameFor (displayedType));
        powerLed.setVisible (! isEmpty);

        const auto accent = VoxalistColours::accentFor (displayedType);
        if (! isEmpty)
        {
            powerAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
                apvts, VoxalistRack::slotParamId (slotIndex, "on"), powerLed);
        }

        const auto addKnob = [&] (const char* suffix, const char* label)
        {
            auto k = std::make_unique<RackKnobCell> (apvts, VoxalistRack::slotParamId (slotIndex, suffix), label, accent);
            addAndMakeVisible (*k);
            knobs.push_back (std::move (k));
        };

        const auto addToggle = [&] (const char* suffix, const char* label, juce::Colour col)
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
                    [this] { if (onExpandCurveEq) onExpandCurveEq (slotIndex); });
                addAndMakeVisible (*curveEqScreen);

                static constexpr std::array<const char*, 6> tabLabels { "L", "1", "2", "3", "4", "R" };
                static constexpr std::array<juce::uint32, 6> tabCols { 0xff9fb0c7, 0xfff07868, 0xfff0be5b, 0xff5cd69a, 0xff5ec4f5, 0xff9fb0c7 };
                for (int i = 0; i < 6; ++i)
                {
                    auto tb = std::make_unique<RackToggleButton> (tabLabels[(size_t) i], juce::Colour (tabCols[(size_t) i]));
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
                veqOutAttach = attachControlWithReset (apvts, VoxalistRack::slotParamId (slotIndex, "veqOut"), veqOutKnob);
                selectCurveEqBand (selectedVeqBand);
                break;
            }

            case MT::graphicEq:
                geqRtaScreen = std::make_unique<InCardGeqRtaScreen> (processor, slotIndex);
                addAndMakeVisible (*geqRtaScreen);
                addToggle ("geqPropQ", "PROP Q", accent);
                for (int b = 0; b < 10; ++b)
                {
                    const auto suffix = "geqB" + juce::String (b);
                    auto f = std::make_unique<AttachedFader> (apvts, VoxalistRack::slotParamId (slotIndex, suffix.toRawUTF8()), accent);
                    addAndMakeVisible (f->slider);
                    geqFaders.push_back (std::move (f));
                }
                addKnob ("geqHpf", "HPF");
                addKnob ("geqLpf", "LPF");
                addKnob ("geqOut", "OUT");
                break;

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
                addToggle ("dsBell", "BELL", accent);
                addToggle ("dsListen", "LISTEN", VoxalistColours::compAmber);
                addKnob ("dsFreq", "FREQ");
                addKnob ("dsSens", "SENS");
                addKnob ("dsRange", "RANGE");
                break;

            case MT::platComp:
                grArcMeter.setVisible (true);
                addToggle ("platAuto", "AUTO", accent);
                addKnob ("platThresh", "THRESH");
                addKnob ("platRatio", "RATIO");
                addKnob ("platKnee", "KNEE");
                addKnob ("platAtk", "ATTACK");
                addKnob ("platRel", "RELEASE");
                addKnob ("platMakeup", "MAKE UP");
                break;

            case MT::redVca:
                grArcMeter.setVisible (true);
                addKnob ("redThresh", "THRESH");
                addKnob ("redRatio", "RATIO");
                addKnob ("redAtk", "ATTACK");
                addKnob ("redRel", "RELEASE");
                addKnob ("redMakeup", "MAKE-UP");
                break;

            case MT::classic160:
                grArcMeter.setVisible (true);
                addToggle ("c160OverEasy", "OVEREASY", accent);
                addKnob ("c160Thresh", "THRESH");
                addKnob ("c160Ratio", "COMP");
                addKnob ("c160Out", "OUTPUT");
                break;

            case MT::busVca:
                grArcMeter.setVisible (true);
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
            case MT::silverFet:
                grArcMeter.setVisible (true);
                choicePills = std::make_unique<SegmentedChoicePills> (
                    apvts, VoxalistRack::slotParamId (slotIndex, "fetRatio"),
                    juce::StringArray { "4", "8", "12", "20", "ALL" }, accent);
                addAndMakeVisible (*choicePills);
                addKnob ("fetIn", "INPUT");
                addKnob ("fetOut", "OUTPUT");
                addKnob ("fetAtk", "ATTACK");
                addKnob ("fetRel", "RELEASE");
                break;

            case MT::opto2A:
                grArcMeter.setVisible (true);
                addToggle ("optoLimit", "LIMIT", accent);
                addKnob ("optoGain", "GAIN");
                addKnob ("optoPeak", "PEAK RED");
                addKnob ("optoEmph", "R37");
                break;

            case MT::opto3A:
                grArcMeter.setVisible (true);
                addToggle ("optoLimit", "LIMIT", accent);
                addKnob ("optoGain", "GAIN");
                addKnob ("optoPeak", "PEAK RED");
                addKnob ("optoEmph", "HF CONT");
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

            case MT::noiseGate:
                grArcMeter.setVisible (true);
                addKnob ("gateAmount", "AMOUNT");
                addKnob ("gateHold", "HOLD");
                addKnob ("gateDecay", "DECAY");
                break;

            case MT::count:
                break;
        }

        // Rack extras shared by all 8 compressors, after the hardware panel's own controls.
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
    std::function<void()> onRackMutated;
    std::function<void (int)> onExpandCurveEq;

    VoxalistRack::ModuleType displayedType = VoxalistRack::ModuleType::count;

    LedPowerButton powerLed;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttach;
    TitleDropdownButton titleDropdownButton;
    RackActionButton emptyPlusButton;

    OledArcGrMeter grArcMeter;
    InCardSignalScreen signalScreen;
    std::unique_ptr<InCardCurveEqScreen> curveEqScreen;
    std::unique_ptr<InCardGeqRtaScreen> geqRtaScreen;

    std::array<std::unique_ptr<RackToggleButton>, 6> veqBandTabs;
    juce::Slider veqFreqKnob, veqGainKnob, veqQKnob, veqOutKnob;
    RackToggleButton veqShapeToggle { "SHELF", VoxalistColours::eqCyan };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> veqFreqAttach, veqGainAttach, veqQAttach, veqOutAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> veqShapeAttach;

    std::unique_ptr<SegmentedChoicePills> choicePills;
    std::vector<std::unique_ptr<RackKnobCell>> knobs;
    std::vector<std::unique_ptr<AttachedToggle>> toggles;
    std::vector<std::unique_ptr<AttachedFader>> geqFaders;
};
