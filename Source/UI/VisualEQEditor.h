#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "../PluginProcessor.h"
#include "VoxalistLookAndFeel.h"

// FabFilter Pro-Q 2 / Waves Renaissance Channel-inspired interactive 6-band
// Graphical Parametric EQ & Pre/Post Real-Time Spectrum Analyzer.
class VisualEQEditor final : public juce::Component
{
public:
    enum BandIndex : int
    {
        lowCut = 0,
        band1  = 1,
        band2  = 2,
        band3  = 3,
        band4  = 4,
        highCut = 5
    };

    VisualEQEditor (VoxalistAudioProcessor& proc, int slotIdx)
        : processor (proc), apvts (proc.getApvts()), slotIndex (slotIdx)
    {
        static constexpr std::array<const char*, 6> tabNames {{
            "LC", "1", "2", "3", "4", "HC"
        }};

        for (int i = 0; i < 6; ++i)
        {
            auto tab = std::make_unique<RackToggleButton> (tabNames[(size_t) i], colourForNode (i));
            tab->setClickingTogglesState (false);
            tab->onClick = [this, i] { selectBand (i); };
            addAndMakeVisible (*tab);
            bandTabs[(size_t) i] = std::move (tab);
        }

        configureKnob (freqSlider, VoxalistColours::eqCyan);
        configureKnob (gainSlider, VoxalistColours::eqCyan);
        configureKnob (qSlider,    VoxalistColours::eqCyan);
        configureKnob (outSlider,  VoxalistColours::textCream);

        outAttach = attachControlWithReset (apvts, VoxalistRack::slotParamId (slotIndex, "veqOut"), outSlider);

        addAndMakeVisible (shapeToggle);
        selectBand (BandIndex::band3);
    }

    ~VisualEQEditor() override
    {
        freqAttach.reset();
        gainAttach.reset();
        qAttach.reset();
        outAttach.reset();
        shapeAttach.reset();
    }

    void tickSpectrum()
    {
        rtaEngine.updateFromFifo (processor.getRackEngine().getSlotSpectrumFifo (slotIndex),
                                  processor.getRackEngine().getHostSampleRate());
        repaint (graphBounds.expanded (2));
    }

    void selectBand (int nodeIdx)
    {
        selectedNode = juce::jlimit (0, 5, nodeIdx);
        for (int i = 0; i < 6; ++i)
        {
            bandTabs[(size_t) i]->setToggleState (i == selectedNode, juce::dontSendNotification);
        }

        freqAttach.reset();
        gainAttach.reset();
        qAttach.reset();
        shapeAttach.reset();

        const auto col = colourForNode (selectedNode);
        freqSlider.setColour (juce::Slider::rotarySliderFillColourId, col);
        gainSlider.setColour (juce::Slider::rotarySliderFillColourId, col);
        qSlider.setColour (juce::Slider::rotarySliderFillColourId, col);
        shapeToggle.setActiveColour (col);

        const auto id = [this] (const char* s) { return VoxalistRack::slotParamId (slotIndex, s); };

        switch (selectedNode)
        {
            case lowCut:
                freqAttach = attachControlWithReset (apvts, id ("veqHpf"), freqSlider);
                gainSlider.setVisible (false);
                qSlider.setVisible (false);
                shapeToggle.setVisible (true);
                shapeToggle.setButtonText ("24 dB/OCT");
                shapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id ("veqHpf24"), shapeToggle);
                break;

            case band1:
                freqAttach = attachControlWithReset (apvts, id ("veqB1F"), freqSlider);
                gainAttach = attachControlWithReset (apvts, id ("veqB1G"), gainSlider);
                qAttach    = attachControlWithReset (apvts, id ("veqB1Q"), qSlider);
                gainSlider.setVisible (true);
                qSlider.setVisible (true);
                shapeToggle.setVisible (true);
                shapeToggle.setButtonText ("LOW SHELF");
                shapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id ("veqB1Shelf"), shapeToggle);
                break;

            case band2:
                freqAttach = attachControlWithReset (apvts, id ("veqB2F"), freqSlider);
                gainAttach = attachControlWithReset (apvts, id ("veqB2G"), gainSlider);
                qAttach    = attachControlWithReset (apvts, id ("veqB2Q"), qSlider);
                gainSlider.setVisible (true);
                qSlider.setVisible (true);
                shapeToggle.setVisible (false);
                break;

            case band3:
                freqAttach = attachControlWithReset (apvts, id ("veqB3F"), freqSlider);
                gainAttach = attachControlWithReset (apvts, id ("veqB3G"), gainSlider);
                qAttach    = attachControlWithReset (apvts, id ("veqB3Q"), qSlider);
                gainSlider.setVisible (true);
                qSlider.setVisible (true);
                shapeToggle.setVisible (false);
                break;

            case band4:
                freqAttach = attachControlWithReset (apvts, id ("veqB4F"), freqSlider);
                gainAttach = attachControlWithReset (apvts, id ("veqB4G"), gainSlider);
                qAttach    = attachControlWithReset (apvts, id ("veqB4Q"), qSlider);
                gainSlider.setVisible (true);
                qSlider.setVisible (true);
                shapeToggle.setVisible (true);
                shapeToggle.setButtonText ("HIGH SHELF");
                shapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id ("veqB4Shelf"), shapeToggle);
                break;

            case highCut:
                freqAttach = attachControlWithReset (apvts, id ("veqLpf"), freqSlider);
                gainSlider.setVisible (false);
                qSlider.setVisible (false);
                shapeToggle.setVisible (true);
                shapeToggle.setButtonText ("24 dB/OCT");
                shapeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id ("veqLpf24"), shapeToggle);
                break;
        }

        resized();
        repaint();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int hit = hitTestNode (e.position);
        const bool inGraph = graphBounds.toFloat().contains (e.position);
        cursorHz = inGraph ? xToHz (e.position.x, graphBounds.toFloat()) : -1.0f;
        if (hit != hoveredNode)
        {
            hoveredNode = hit;
            setMouseCursor (hit >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }
        repaint (graphBounds);
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hoveredNode = -1;
        cursorHz = -1.0f;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint (graphBounds);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! graphBounds.toFloat().contains (e.position))
        {
            return;
        }

        const int hit = hitTestNode (e.position);
        if (hit >= 0)
        {
            draggingNode = hit;
            selectBand (hit);
            beginNodeGesture (draggingNode);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (draggingNode < 0)
        {
            return;
        }

        const auto gf = graphBounds.toFloat();
        const float hz = xToHz (juce::jlimit (gf.getX(), gf.getRight(), e.position.x), gf);
        const float db = yToDb (juce::jlimit (gf.getY(), gf.getBottom(), e.position.y), gf);

        if (e.mods.isAltDown() && draggingNode >= band1 && draggingNode <= band4)
        {
            // Alt-drag adjusts Q vertically just like Pro-Q 2.
            const float normQ = juce::jlimit (0.0f, 1.0f, 1.0f - (e.position.y - gf.getY()) / gf.getHeight());
            if (auto* qp = qParamFor (draggingNode))
            {
                qp->setValueNotifyingHost (normQ);
            }
        }
        else
        {
            setPlain (freqSuffixFor (draggingNode), hz);
            if (draggingNode >= band1 && draggingNode <= band4)
            {
                setPlain (gainSuffixFor (draggingNode), db);
            }
            else if (draggingNode == lowCut)
            {
                setPlain ("veqHpf24", db < -3.0f ? 1.0f : 0.0f);
            }
            else if (draggingNode == highCut)
            {
                setPlain ("veqLpf24", db < -3.0f ? 1.0f : 0.0f);
            }
        }
        repaint (graphBounds);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (draggingNode >= 0)
        {
            endNodeGesture (draggingNode);
            draggingNode = -1;
            repaint (graphBounds);
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! graphBounds.toFloat().contains (e.position))
        {
            return;
        }

        const int hit = hitTestNode (e.position);
        if (hit >= band1 && hit <= band4)
        {
            setPlain (gainSuffixFor (hit), 0.0f);
        }
        else if (hit == lowCut)
        {
            setPlain ("veqHpf", 20.0f);
        }
        else if (hit == highCut)
        {
            setPlain ("veqLpf", 20000.0f);
        }
        repaint (graphBounds);
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        int target = hoveredNode >= 0 ? hoveredNode : selectedNode;
        if (! graphBounds.toFloat().contains (e.position) || target < band1 || target > band4)
        {
            return;
        }

        if (auto* qp = qParamFor (target))
        {
            const float next = juce::jlimit (0.0f, 1.0f, qp->getValue() + wheel.deltaY * 0.14f);
            qp->beginChangeGesture();
            qp->setValueNotifyingHost (next);
            qp->endChangeGesture();
            repaint (graphBounds);
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        const auto [topCol, botCol] = VoxalistColours::cardGradientFor (VoxalistRack::ModuleType::visualEq);
        juce::ColourGradient bgGrad (topCol, 0.0f, 0.0f, botCol, 0.0f, frame.getHeight(), false);
        g.setGradientFill (bgGrad);
        g.fillRect (frame);
        g.setColour (VoxalistColours::inkDark.withAlpha (0.50f));
        g.drawRect (frame, 1.2f);

        g.setColour (VoxalistColours::inkDark);
        g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        g.drawText ("Curve EQ", 18, 8, 160, 24, juce::Justification::centredLeft, false);

        const auto gf = graphBounds.toFloat();
        if (gf.getWidth() <= 20.0f || gf.getHeight() <= 20.0f)
        {
            return;
        }

        // 1. Sharp recessed OLED RTA & EQ analyzer screen.
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (gf);

        {
            juce::Graphics::ScopedSaveState clipState (g);
            g.reduceClipRegion (graphBounds);

            drawGrid (g, gf);
            drawSpectrum (g, gf);
            drawEqCurvesAndHandles (g, gf);
        }

        g.setColour (VoxalistColours::inkDark.withAlpha (0.60f));
        g.drawRect (gf, 1.1f);

        // Control labels in bottom precision strip.
        g.setColour (VoxalistColours::inkDark);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        drawLabelAbove (g, freqSlider, "FREQUENCY");
        if (gainSlider.isVisible()) drawLabelAbove (g, gainSlider, "GAIN");
        if (qSlider.isVisible())    drawLabelAbove (g, qSlider, "Q / WIDTH");
        drawLabelAbove (g, outSlider, "OUTPUT");
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (16, 12);
        b.removeFromTop (26); // top header bar for title + CLOSE button
        auto bottomBar = b.removeFromBottom (126);
        b.removeFromBottom (8);
        graphBounds = b;

        auto tabStrip = bottomBar.removeFromTop (24);
        bottomBar.removeFromTop (14); // room for knob titles

        const int tabGap = 4;
        const int tabW = juce::jmin (98, (tabStrip.getWidth() - tabGap * 5) / 6);
        for (int i = 0; i < 6; ++i)
        {
            bandTabs[(size_t) i]->setBounds (tabStrip.getX() + i * (tabW + tabGap), tabStrip.getY(), tabW, 22);
        }

        // Right-aligned global Output knob; left/center focused band controls.
        const int knobW = 88;
        const int knobH = bottomBar.getHeight();
        outSlider.setBounds (bottomBar.getRight() - knobW, bottomBar.getY(), knobW, knobH);

        int cx = bottomBar.getX() + 6;
        freqSlider.setBounds (cx, bottomBar.getY(), knobW, knobH);
        cx += knobW + 14;

        if (gainSlider.isVisible())
        {
            gainSlider.setBounds (cx, bottomBar.getY(), knobW, knobH);
            cx += knobW + 14;
        }
        if (qSlider.isVisible())
        {
            qSlider.setBounds (cx, bottomBar.getY(), knobW, knobH);
            cx += knobW + 16;
        }
        if (shapeToggle.isVisible())
        {
            shapeToggle.setBounds (cx, bottomBar.getY() + 26, 98, 26);
        }
    }

private:
    static constexpr float minHz = 20.0f, maxHz = 20000.0f, maxDisplayDb = 18.0f;

    static juce::Colour colourForNode (int idx) noexcept
    {
        switch (idx)
        {
            case lowCut:  return juce::Colour (0xff9fb0c7);
            case band1:   return juce::Colour (0xfff07868);
            case band2:   return juce::Colour (0xfff0be5b);
            case band3:   return juce::Colour (0xff5cd69a);
            case band4:   return juce::Colour (0xff5ec4f5);
            case highCut: return juce::Colour (0xff9fb0c7);
            default:      return VoxalistColours::eqCyan;
        }
    }

    static float hzToX (float hz, juce::Rectangle<float> r) noexcept
    {
        const float norm = std::log10 (juce::jlimit (minHz, maxHz, hz) / minHz) / std::log10 (maxHz / minHz);
        return r.getX() + norm * r.getWidth();
    }

    static float xToHz (float x, juce::Rectangle<float> r) noexcept
    {
        const float norm = juce::jlimit (0.0f, 1.0f, (x - r.getX()) / juce::jmax (1.0f, r.getWidth()));
        return minHz * std::pow (maxHz / minHz, norm);
    }

    static float dbToY (float db, juce::Rectangle<float> r) noexcept
    {
        const float norm = (juce::jlimit (-maxDisplayDb, maxDisplayDb, db) + maxDisplayDb) / (2.0f * maxDisplayDb);
        return r.getBottom() - norm * r.getHeight();
    }

    static float yToDb (float y, juce::Rectangle<float> r) noexcept
    {
        const float norm = juce::jlimit (0.0f, 1.0f, (r.getBottom() - y) / juce::jmax (1.0f, r.getHeight()));
        return norm * (2.0f * maxDisplayDb) - maxDisplayDb;
    }

    void configureKnob (juce::Slider& s, juce::Colour col)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 15);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                               juce::MathConstants<float>::pi * 2.8f, true);
        s.setColour (juce::Slider::rotarySliderFillColourId, col);
        s.setColour (juce::Slider::textBoxTextColourId, VoxalistColours::inkDark);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (s);
    }

    static void drawLabelAbove (juce::Graphics& g, const juce::Component& c, const char* text)
    {
        const auto b = c.getBounds();
        g.drawText (text, b.getX() - 4, b.getY() - 13, b.getWidth() + 8, 12, juce::Justification::centred, false);
    }

    float readPlain (const char* suffix) const noexcept
    {
        if (const auto* p = apvts.getRawParameterValue (VoxalistRack::slotParamId (slotIndex, suffix)))
        {
            return p->load (std::memory_order_relaxed);
        }
        return 0.0f;
    }

    void setPlain (const char* suffix, float plainVal)
    {
        VoxalistPresets::setPlainValue (apvts, VoxalistRack::slotParamId (slotIndex, suffix), plainVal);
    }

    static const char* freqSuffixFor (int node) noexcept
    {
        static constexpr std::array<const char*, 6> s { "veqHpf", "veqB1F", "veqB2F", "veqB3F", "veqB4F", "veqLpf" };
        return s[(size_t) juce::jlimit (0, 5, node)];
    }

    static const char* gainSuffixFor (int node) noexcept
    {
        static constexpr std::array<const char*, 6> s { "veqHpf", "veqB1G", "veqB2G", "veqB3G", "veqB4G", "veqLpf" };
        return s[(size_t) juce::jlimit (0, 5, node)];
    }

    juce::RangedAudioParameter* qParamFor (int node) const
    {
        static constexpr std::array<const char*, 6> s { "", "veqB1Q", "veqB2Q", "veqB3Q", "veqB4Q", "" };
        if (node < band1 || node > band4)
        {
            return nullptr;
        }
        return apvts.getParameter (VoxalistRack::slotParamId (slotIndex, s[(size_t) node]));
    }

    void beginNodeGesture (int node)
    {
        if (auto* fp = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, freqSuffixFor (node))))
            fp->beginChangeGesture();
        if (node >= band1 && node <= band4)
        {
            if (auto* gp = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, gainSuffixFor (node))))
                gp->beginChangeGesture();
        }
    }

    void endNodeGesture (int node)
    {
        if (auto* fp = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, freqSuffixFor (node))))
            fp->endChangeGesture();
        if (node >= band1 && node <= band4)
        {
            if (auto* gp = apvts.getParameter (VoxalistRack::slotParamId (slotIndex, gainSuffixFor (node))))
                gp->endChangeGesture();
        }
    }

    juce::Point<float> nodeScreenPos (int node, juce::Rectangle<float> r) const noexcept
    {
        const float f = readPlain (freqSuffixFor (node));
        if (node == lowCut)
        {
            const bool is24 = readPlain ("veqHpf24") >= 0.5f;
            return { hzToX (f, r), dbToY (f > 20.5f ? (is24 ? -4.5f : -1.5f) : 0.0f, r) };
        }
        if (node == highCut)
        {
            const bool is24 = readPlain ("veqLpf24") >= 0.5f;
            return { hzToX (f, r), dbToY (f < 19900.0f ? (is24 ? -4.5f : -1.5f) : 0.0f, r) };
        }
        return { hzToX (f, r), dbToY (readPlain (gainSuffixFor (node)), r) };
    }

    int hitTestNode (juce::Point<float> pt) const noexcept
    {
        const auto r = graphBounds.toFloat();
        int best = -1;
        float bestDist = 13.5f;
        for (int i = 0; i < 6; ++i)
        {
            const auto d = pt.getDistanceFrom (nodeScreenPos (i, r));
            if (d <= bestDist)
            {
                bestDist = d;
                best = i;
            }
        }
        return best;
    }

    void drawGrid (juce::Graphics& g, juce::Rectangle<float> r) const
    {
        static constexpr std::array<float, 9> freqLines { 30.0f, 60.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
        static constexpr std::array<const char*, 9> freqText { "30", "60", "100", "200", "500", "1k", "2k", "5k", "10k" };

        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        for (size_t i = 0; i < freqLines.size(); ++i)
        {
            const float x = hzToX (freqLines[i], r);
            const bool major = (freqLines[i] == 100.0f || freqLines[i] == 1000.0f || freqLines[i] == 10000.0f);
            g.setColour (juce::Colours::white.withAlpha (major ? 0.11f : 0.05f));
            g.drawVerticalLine (juce::roundToInt (x), r.getY(), r.getBottom());

            g.setColour (VoxalistColours::textDim.brighter (0.20f));
            g.drawText (freqText[i], juce::roundToInt (x - 14.0f), juce::roundToInt (r.getBottom() - 14.0f),
                        28, 12, juce::Justification::centred, false);
        }

        for (float db : { 12.0f, 6.0f, 0.0f, -6.0f, -12.0f })
        {
            const float y = dbToY (db, r);
            g.setColour (juce::Colours::white.withAlpha (db == 0.0f ? 0.22f : 0.06f));
            g.drawHorizontalLine (juce::roundToInt (y), r.getX(), r.getRight());

            if (db != 0.0f)
            {
                g.setColour (VoxalistColours::textDim.brighter (0.15f));
                const auto label = (db > 0.0f ? "+" : "") + juce::String ((int) db);
                g.drawText (label, juce::roundToInt (r.getRight() - 28.0f), juce::roundToInt (y - 6.0f),
                            24, 12, juce::Justification::centredRight, false);
            }
        }
    }

    void drawSpectrum (juce::Graphics& g, juce::Rectangle<float> r) const
    {
        const double sr = juce::jmax (44100.0, processor.getRackEngine().getHostSampleRate());
        rtaEngine.drawSpectrum (g, r, sr);

        if (cursorHz >= 20.0f && draggingNode < 0 && hoveredNode < 0)
        {
            const float rtaDb = rtaEngine.pooledPostDb (sr, cursorHz * 0.94f, cursorHz * 1.06f);
            const auto fTxt = cursorHz >= 1000.0f ? (juce::String (cursorHz * 0.001f, 2) + " kHz")
                                                  : (juce::String (juce::roundToInt (cursorHz)) + " Hz");
            const auto readout = fTxt + (rtaDb > -85.0f ? ("   " + juce::String (rtaDb, 1) + " dB") : juce::String());
            g.setColour (VoxalistColours::textCream.withAlpha (0.85f));
            g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
            g.drawText (readout, juce::roundToInt (r.getRight() - 156.0f), juce::roundToInt (r.getY() + 6.0f),
                        148, 14, juce::Justification::centredRight, false);
        }
    }

    void drawEqCurvesAndHandles (juce::Graphics& g, juce::Rectangle<float> r) const
    {
        const double sr = juce::jmax (44100.0, processor.getRackEngine().getHostSampleRate());

        const double hpfF = readPlain ("veqHpf");
        const bool hpf24 = readPlain ("veqHpf24") >= 0.5f;
        const bool hpfOn = hpfF > 20.5;

        const double b1F = readPlain ("veqB1F"), b1G = readPlain ("veqB1G"), b1Q = readPlain ("veqB1Q");
        const bool b1Shelf = readPlain ("veqB1Shelf") >= 0.5f;
        const double b2F = readPlain ("veqB2F"), b2G = readPlain ("veqB2G"), b2Q = readPlain ("veqB2Q");
        const double b3F = readPlain ("veqB3F"), b3G = readPlain ("veqB3G"), b3Q = readPlain ("veqB3Q");
        const double b4F = readPlain ("veqB4F"), b4G = readPlain ("veqB4G"), b4Q = readPlain ("veqB4Q");
        const bool b4Shelf = readPlain ("veqB4Shelf") >= 0.5f;

        const double lpfF = readPlain ("veqLpf");
        const bool lpf24 = readPlain ("veqLpf24") >= 0.5f;
        const bool lpfOn = lpfF < 19900.0;

        const float zeroY = dbToY (0.0f, r);
        const int numPts = juce::jmax (64, (int) r.getWidth() / 2);

        std::array<juce::Path, 4> bandFillPaths;
        juce::Path compositeCurve;
        juce::Path compositeFill;

        for (int p = 0; p <= numPts; ++p)
        {
            const float x = r.getX() + (float) p * (r.getWidth() / (float) numPts);
            const double hz = (double) xToHz (x, r);

            double dB1 = std::abs (b1G) > 0.02
                ? TptSvf::magnitudeDb (b1Shelf ? TptSvf::Mode::lowShelf : TptSvf::Mode::bell, sr, b1F, b1Q, b1G, hz)
                : 0.0;
            double dB2 = std::abs (b2G) > 0.02
                ? TptSvf::magnitudeDb (TptSvf::Mode::bell, sr, b2F, b2Q, b2G, hz)
                : 0.0;
            double dB3 = std::abs (b3G) > 0.02
                ? TptSvf::magnitudeDb (TptSvf::Mode::bell, sr, b3F, b3Q, b3G, hz)
                : 0.0;
            double dB4 = std::abs (b4G) > 0.02
                ? TptSvf::magnitudeDb (b4Shelf ? TptSvf::Mode::highShelf : TptSvf::Mode::bell, sr, b4F, b4Q, b4G, hz)
                : 0.0;

            double dHpf = 0.0;
            if (hpfOn)
            {
                dHpf = TptSvf::magnitudeDb (TptSvf::Mode::highPass, sr, hpfF, hpf24 ? 0.5411961 : 0.70710678, 0.0, hz);
                if (hpf24)
                {
                    dHpf += TptSvf::magnitudeDb (TptSvf::Mode::highPass, sr, hpfF, 1.3065630, 0.0, hz);
                }
            }

            double dLpf = 0.0;
            if (lpfOn)
            {
                dLpf = TptSvf::magnitudeDb (TptSvf::Mode::lowPass, sr, lpfF, lpf24 ? 0.5411961 : 0.70710678, 0.0, hz);
                if (lpf24)
                {
                    dLpf += TptSvf::magnitudeDb (TptSvf::Mode::lowPass, sr, lpfF, 1.3065630, 0.0, hz);
                }
            }

            const std::array<double, 4> bVals { dB1, dB2, dB3, dB4 };
            for (size_t b = 0; b < 4; ++b)
            {
                const float by = dbToY ((float) bVals[b], r);
                if (p == 0)
                {
                    bandFillPaths[b].startNewSubPath (x, zeroY);
                    bandFillPaths[b].lineTo (x, by);
                }
                else
                {
                    bandFillPaths[b].lineTo (x, by);
                }
            }

            const float totalY = dbToY ((float) (dHpf + dB1 + dB2 + dB3 + dB4 + dLpf), r);
            if (p == 0)
            {
                compositeCurve.startNewSubPath (x, totalY);
                compositeFill.startNewSubPath (x, zeroY);
                compositeFill.lineTo (x, totalY);
            }
            else
            {
                compositeCurve.lineTo (x, totalY);
                compositeFill.lineTo (x, totalY);
            }
        }

        // Shade individual active bands softly, highlighting the selected band.
        for (int b = 0; b < 4; ++b)
        {
            bandFillPaths[(size_t) b].lineTo (r.getRight(), zeroY);
            bandFillPaths[(size_t) b].closeSubPath();
            const bool isSel = (selectedNode == b + 1);
            g.setColour (colourForNode (b + 1).withAlpha (isSel ? 0.22f : 0.09f));
            g.fillPath (bandFillPaths[(size_t) b]);
        }

        compositeFill.lineTo (r.getRight(), zeroY);
        compositeFill.closeSubPath();
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillPath (compositeFill);

        // Glowing Pro-Q 2 master yellow/gold/white composite response curve.
        g.setColour (juce::Colour (0xfff5d57a).withAlpha (0.30f));
        g.strokePath (compositeCurve, juce::PathStrokeType (4.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (juce::Colour (0xffffe28a));
        g.strokePath (compositeCurve, juce::PathStrokeType (2.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // 6 interactive sharp-edged square handles: L, 1, 2, 3, 4, R.
        static constexpr std::array<const char*, 6> nodeLabels { "L", "1", "2", "3", "4", "R" };
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));

        for (int i = 0; i < 6; ++i)
        {
            const auto pos = nodeScreenPos (i, r);
            const auto col = colourForNode (i);
            const bool isSel = (i == selectedNode);
            const bool isHov = (i == hoveredNode || i == draggingNode);
            const float half = isSel ? 8.0f : 6.8f;
            const juce::Rectangle<float> box (pos.x - half, pos.y - half, half * 2.0f, half * 2.0f);

            if (isSel || isHov)
            {
                g.setColour (col.withAlpha (0.30f));
                g.fillRect (box.expanded (3.5f));
            }

            g.setColour (col);
            g.fillRect (box);
            g.setColour (juce::Colour (0xff0a0c10));
            g.drawRect (box, 1.2f);
            g.drawText (nodeLabels[(size_t) i], box.toNearestInt(), juce::Justification::centred, false);
        }

        // Sharp-edged floating readout box when hovering or dragging a node.
        const int activeOverlay = draggingNode >= 0 ? draggingNode : hoveredNode;
        if (activeOverlay >= 0)
        {
            const auto pos = nodeScreenPos (activeOverlay, r);
            const float fVal = readPlain (freqSuffixFor (activeOverlay));
            const auto fStr = fVal >= 1000.0f ? (juce::String (fVal * 0.001f, 2) + " kHz")
                                              : (juce::String (juce::roundToInt (fVal)) + " Hz");
            juce::String info = fStr;
            if (activeOverlay >= band1 && activeOverlay <= band4)
            {
                const float gVal = readPlain (gainSuffixFor (activeOverlay));
                const float qVal = qParamFor (activeOverlay) != nullptr
                    ? apvts.getParameterRange (qParamFor (activeOverlay)->getParameterID()).convertFrom0to1 (qParamFor (activeOverlay)->getValue())
                    : 1.0f;
                info << "   " << (gVal >= 0.0f ? "+" : "") << juce::String (gVal, 1) << " dB   Q " << juce::String (qVal, 2);
            }
            else if (activeOverlay == lowCut)
            {
                info = fVal <= 20.5f ? "Low Cut: OFF" : ("Low Cut: " + fStr + (hpf24 ? " (24 dB)" : " (12 dB)"));
            }
            else
            {
                info = fVal >= 19900.0f ? "High Cut: OFF" : ("High Cut: " + fStr + (lpf24 ? " (24 dB)" : " (12 dB)"));
            }

            const float pillW = 192.0f, pillH = 22.0f;
            const float px = juce::jlimit (r.getX() + 6.0f, r.getRight() - pillW - 6.0f, pos.x - pillW * 0.5f);
            const float py = (pos.y - 34.0f > r.getY() + 4.0f) ? (pos.y - 32.0f) : (pos.y + 14.0f);
            juce::Rectangle<float> pill (px, py, pillW, pillH);

            g.setColour (juce::Colour (0xee10131a));
            g.fillRect (pill);
            g.setColour (colourForNode (activeOverlay).withAlpha (0.85f));
            g.drawRect (pill, 1.0f);
            g.setColour (VoxalistColours::textCream);
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (info, pill.toNearestInt(), juce::Justification::centred, false);
        }
    }

    VoxalistAudioProcessor& processor;
    juce::AudioProcessorValueTreeState& apvts;
    int slotIndex = 0;

    int selectedNode = band3;
    int hoveredNode = -1;
    int draggingNode = -1;
    float cursorHz = -1.0f;
    juce::Rectangle<int> graphBounds;

    RtaAnalyzerEngine rtaEngine;

    std::array<std::unique_ptr<RackToggleButton>, 6> bandTabs;
    juce::Slider freqSlider, gainSlider, qSlider, outSlider;
    RackToggleButton shapeToggle { "SHELF", VoxalistColours::eqCyan };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> freqAttach, gainAttach, qAttach, outAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> shapeAttach;
};
