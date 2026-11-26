#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include "../PluginProcessor.h"
#include "VoxalistLookAndFeel.h"

// Dedicated right-side Master I/O Meter & Gain strip:
// - Side-by-side vertical stereo IN & OUT peak/RMS/peak-hold meters with a
//   shared center dB scale + live Output-minus-Input dB delta readout.
// - Full-size tactile INPUT & OUTPUT rotary knobs positioned directly below
//   each own vertical meter column.
class MasterIoSection final : public juce::Component
{
public:
    explicit MasterIoSection (VoxalistAudioProcessor& proc)
        : processor (proc)
    {
        auto& apvts = processor.getApvts();

        configureKnob (inputKnob, VoxalistColours::eqCyan);
        configureKnob (outputKnob, VoxalistColours::deEssGreen);

        inAttach = attachControlWithReset (apvts, "masterInGain", inputKnob);
        outAttach = attachControlWithReset (apvts, "masterOutGain", outputKnob);

        // Input polarity (Ø) and gain match (click the Δ box: Output takes up the difference).
        phaseButton.setTooltip ("Invert input polarity");
        phaseButton.setHeaderStyle (true);
        phaseAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, "masterPhase", phaseButton);
        addAndMakeVisible (phaseButton);
        matchButton.onClick = [this] { autoGainState == AutoGain::listening ? cancelAutoGain() : startAutoGain(); };
        addAndMakeVisible (matchButton);
    }

    ~MasterIoSection() override
    {
        inAttach.reset();
        outAttach.reset();
        phaseAttach.reset();
    }

    // Auto Gain: listens to ~3 s of signal (input above -45 dBFS; silence doesn't count), then
    // sets Output so the averaged output level equals the input. Progress counts meter ticks
    // (30 per second), so a stalled UI just listens longer.
    enum class AutoGain { idle, listening, done };
    static constexpr int autoGainListenTicks = 90, autoGainDoneTicks = 60;

    void startAutoGain()
    {
        autoGainState = AutoGain::listening;
        autoGainTicks = 0;
        autoGainInPower = autoGainOutPower = 0.0;
        repaint();
    }

    void cancelAutoGain() { autoGainState = AutoGain::idle; repaint(); }

    AutoGain getAutoGainState() const noexcept { return autoGainState; }

    void tickAutoGain (float inRms, float outRms)
    {
        if (autoGainState == AutoGain::done && --autoGainTicks <= 0)
            autoGainState = AutoGain::idle;
        if (autoGainState != AutoGain::listening || inRms < -45.0f)
            return;
        autoGainInPower += std::pow (10.0, (double) inRms / 10.0);
        autoGainOutPower += std::pow (10.0, (double) outRms / 10.0);
        if (++autoGainTicks < autoGainListenTicks)
            return;

        autoGainChangeDb = -(float) (10.0 * std::log10 (autoGainOutPower / autoGainInPower));
        if (auto* out = processor.getApvts().getParameter ("masterOutGain"))
        {
            const auto now = processor.getApvts().getRawParameterValue ("masterOutGain")->load();
            const auto target = juce::jlimit (-24.0f, 24.0f, now + autoGainChangeDb);
            autoGainChangeDb = target - now;
            out->beginChangeGesture();
            out->setValueNotifyingHost (out->convertTo0to1 (target));
            out->endChangeGesture();
        }
        autoGainState = AutoGain::done;
        autoGainTicks = autoGainDoneTicks;
    }

    const juce::Slider& getInputKnob() const noexcept { return inputKnob; }
    const juce::Slider& getOutputKnob() const noexcept { return outputKnob; }
    juce::Rectangle<int> getInMeterBounds() const noexcept { return inMeterTrack.toNearestInt(); }
    juce::Rectangle<int> getOutMeterBounds() const noexcept { return outMeterTrack.toNearestInt(); }
    float getDisplayedDiffDb() const noexcept { return displayedDiffDb; }

    void resetHeldPeaks() noexcept
    {
        inHoldDbL = inHoldDbR = -90.0f;
        outHoldDbL = outHoldDbR = -90.0f;
        inNumericHoldDb = outNumericHoldDb = -90.0f;
        inHoldFramesL = inHoldFramesR = 0;
        outHoldFramesL = outHoldFramesR = 0;
        inNumericHoldFrames = outNumericHoldFrames = 0;
        inClipped = outClipped = false;
        repaint (oledBounds.toNearestInt());
    }

    void tickMeters()
    {
        const auto& engine = processor.getRackEngine();

        const float rawInL  = engine.getInputPeakLeft();
        const float rawInR  = engine.getInputPeakRight();
        const float rawOutL = engine.getOutputPeakLeft();
        const float rawOutR = engine.getOutputPeakRight();

        const float inDbL  = juce::Decibels::gainToDecibels (rawInL, -90.0f);
        const float inDbR  = juce::Decibels::gainToDecibels (rawInR, -90.0f);
        const float outDbL = juce::Decibels::gainToDecibels (rawOutL, -90.0f);
        const float outDbR = juce::Decibels::gainToDecibels (rawOutR, -90.0f);

        smoothBar (dispInDbL, inDbL);
        smoothBar (dispInDbR, inDbR);
        smoothBar (dispOutDbL, outDbL);
        smoothBar (dispOutDbR, outDbR);

        updatePeakHold (inHoldDbL, inHoldFramesL, inDbL, 36, 0.45f);
        updatePeakHold (inHoldDbR, inHoldFramesR, inDbR, 36, 0.45f);
        updatePeakHold (outHoldDbL, outHoldFramesL, outDbL, 36, 0.45f);
        updatePeakHold (outHoldDbR, outHoldFramesR, outDbR, 36, 0.45f);

        const float maxInDb  = juce::jmax (inDbL, inDbR);
        const float maxOutDb = juce::jmax (outDbL, outDbR);
        updatePeakHold (inNumericHoldDb, inNumericHoldFrames, maxInDb, 50, 0.35f);
        updatePeakHold (outNumericHoldDb, outNumericHoldFrames, maxOutDb, 50, 0.35f);

        if (maxInDb >= -0.05f)  inClipped = true;
        if (maxOutDb >= -0.05f) outClipped = true;

        const float inRms  = engine.getInputRmsDb();
        const float outRms = engine.getOutputRmsDb();
        dispInRmsDb  = inRms > dispInRmsDb   ? (0.50f * dispInRmsDb  + 0.50f * inRms)  : (0.82f * dispInRmsDb  + 0.18f * inRms);
        dispOutRmsDb = outRms > dispOutRmsDb ? (0.50f * dispOutRmsDb + 0.50f * outRms) : (0.82f * dispOutRmsDb + 0.18f * outRms);

        if (inRms > -58.0f || outRms > -58.0f)
        {
            hasSignalForDiff = true;
            const float targetDiff = juce::jlimit (-36.0f, 36.0f, outRms - juce::jmax (-60.0f, inRms));
            displayedDiffDb += 0.25f * (targetDiff - displayedDiffDb);
        }
        else if (! hasSignalForDiff)
        {
            const float inTrim = processor.getApvts().getRawParameterValue ("masterInGain")->load (std::memory_order_relaxed);
            const float outTrim = processor.getApvts().getRawParameterValue ("masterOutGain")->load (std::memory_order_relaxed);
            displayedDiffDb = outTrim - inTrim;
        }

        tickAutoGain (inRms, outRms);
        const auto signed1 = [] (float db) { return (db > 0.05f ? "+" : "") + juce::String (db, 1) + " dB"; };
        const auto tip = autoGainState == AutoGain::listening ? juce::String ("Listening to the singing... click to cancel.")
                       : autoGainState == AutoGain::done ? "Done: Output changed " + signed1 (autoGainChangeDb) + "."
                       : "Output " + signed1 (displayedDiffDb) + " vs input. Click: listen ~3 s, then match Output to Input.";
        if (matchButton.getTooltip() != tip)
            matchButton.setTooltip (tip);

        repaint (0, 0, getWidth(), juce::jmax (52, juce::roundToInt (oledBounds.getBottom()) + 4));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (oledBounds.contains (e.position))
        {
            resetHeldPeaks();
        }
    }

    void resized() override
    {
        const auto b = getLocalBounds();
        const int padX = 5;
        const int colW = (b.getWidth() - padX * 2 - 2) / 2;
        const int sliderH = juce::jmin (70, colW) + 15;
        const int knobRowH = 13 + sliderH;
        const int knobTop = b.getHeight() - knobRowH - 6;

        const int inColX = padX;
        const int outColX = b.getWidth() - padX - colW;

        inKnobLabelBounds  = { inColX, knobTop, colW, 13 };
        outKnobLabelBounds = { outColX, knobTop, colW, 13 };

        inputKnob.setBounds  (inColX,  knobTop + 13, colW, sliderH);
        outputKnob.setBounds (outColX, knobTop + 13, colW, sliderH);

        phaseButton.setBounds (40, (stripHeaderHeight - 20) / 2, 22, 20);
        matchButton.setBounds (diffBoxBounds().toNearestInt());

        const int oledTop = stripHeaderHeight + 8;
        const int oledBot = juce::jmax (oledTop + 80, knobTop - 8);
        oledBounds = juce::Rectangle<float> (8.0f, (float) oledTop, (float) (b.getWidth() - 16), (float) (oledBot - oledTop));

        const float cxIn  = (float) inputKnob.getBounds().getCentreX();
        const float cxOut = (float) outputKnob.getBounds().getCentreX();
        const float barTop = oledBounds.getY() + 38.0f;
        const float barBot = juce::jmax (barTop + 40.0f, oledBounds.getBottom() - 10.0f);
        constexpr float pairW = 26.0f;

        inMeterTrack  = { cxIn  - pairW * 0.5f, barTop, pairW, barBot - barTop };
        outMeterTrack = { cxOut - pairW * 0.5f, barTop, pairW, barBot - barTop };
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();

        // Sharp-edged dark studio cobalt master-section faceplate.
        juce::ColourGradient bgGrad (juce::Colour (0xff15305e), 0.0f, 0.0f,
                                     juce::Colour (0xff0d1f3e), 0.0f, b.getHeight(), false);
        g.setGradientFill (bgGrad);
        g.fillRect (b);

        // Header bar matching the rack cards' effect-name bar.
        g.setColour (juce::Colour (0x26061024));
        g.fillRect (b.withHeight ((float) stripHeaderHeight));
        g.setColour (VoxalistColours::borderSubtle.withAlpha (0.85f));
        g.drawHorizontalLine (stripHeaderHeight, b.getX() + 1.0f, b.getRight() - 1.0f);

        g.setColour (VoxalistColours::borderBright.withAlpha (0.60f));
        g.drawRect (b, 1.0f);

        // Header title + sharp-edged live Output-vs-Input dB difference readout box.
        g.setColour (VoxalistColours::textCream);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText ("I/O", 12, 0, 26, stripHeaderHeight, juce::Justification::centredLeft, false);

        const auto diffBox = diffBoxBounds();
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (diffBox);
        g.setColour (matchButton.isOver() ? VoxalistBar::hover : VoxalistColours::borderSubtle);
        g.drawRect (diffBox, 1.0f);

        const float absDiff = std::abs (displayedDiffDb);
        const juce::Colour diffCol = absDiff <= 0.6f
            ? (hasSignalForDiff ? VoxalistColours::deEssGreen : VoxalistColours::textMuted)
            : (displayedDiffDb > 0.0f ? VoxalistColours::compAmber : VoxalistColours::eqCyan);
        // Idle: "AUTO / GAIN" coloured by how far output is from input (green = matched).
        // Listening: amber fill growing with the singing heard. Done: green "DONE" + the change.
        juce::String line1 = "AUTO", line2 = "GAIN";
        auto textCol = diffCol;
        if (autoGainState == AutoGain::listening)
        {
            const auto progress = (float) autoGainTicks / (float) autoGainListenTicks;
            g.setColour (VoxalistColours::compAmber.withAlpha (0.35f));
            g.fillRect (diffBox.reduced (1.0f).withWidth ((diffBox.getWidth() - 2.0f) * progress));
            line1 = "LISTEN";
            line2 = juce::String (juce::roundToInt (progress * 100.0f)) + "%";
            textCol = VoxalistColours::compAmber;
        }
        else if (autoGainState == AutoGain::done)
        {
            g.setColour (VoxalistColours::deEssGreen.withAlpha (0.30f));
            g.fillRect (diffBox.reduced (1.0f));
            line1 = "DONE";
            line2 = (autoGainChangeDb > 0.05f ? "+" : "") + juce::String (autoGainChangeDb, 1) + " dB";
            textCol = VoxalistColours::deEssGreen;
        }
        g.setColour (textCol);
        g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
        auto label = diffBox.reduced (0.0f, 2.0f);
        g.drawText (line1, label.removeFromTop (label.getHeight() * 0.5f), juce::Justification::centredBottom, false);
        g.drawText (line2, label, juce::Justification::centredTop, false);

        // Sharp recessed OLED vertical IN / OUT meter bay.
        g.setColour (VoxalistColours::oledScreen);
        g.fillRect (oledBounds);

        const float cxIn  = inMeterTrack.getCentreX();
        const float cxOut = outMeterTrack.getCentreX();
        const float cxMid = 0.5f * (cxIn + cxOut);

        // Column headers + peak numeric readouts inside OLED bay.
        const int hdrY = juce::roundToInt (oledBounds.getY() + 5.0f);
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
        g.setColour (VoxalistColours::eqCyan);
        g.drawText ("IN", juce::roundToInt (cxIn - 22.0f), hdrY, 44, 12, juce::Justification::centred, false);
        g.setColour (VoxalistColours::deEssGreen);
        g.drawText ("OUT", juce::roundToInt (cxOut - 22.0f), hdrY, 44, 12, juce::Justification::centred, false);
        g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
        g.setColour (VoxalistColours::textDim);
        g.drawText ("dB", juce::roundToInt (cxMid - 14.0f), hdrY, 28, 12, juce::Justification::centred, false);

        drawPeakReadout (g, cxIn,  oledBounds.getY() + 18.5f, inNumericHoldDb,  inClipped);
        drawPeakReadout (g, cxOut, oledBounds.getY() + 18.5f, outNumericHoldDb, outClipped);

        // Shared dB scale gridlines & center ticks between IN and OUT vertical meters.
        static constexpr std::array<float, 8> scaleMarks { 0.0f, -3.0f, -6.0f, -12.0f, -18.0f, -24.0f, -36.0f, -48.0f };
        static constexpr std::array<const char*, 8> scaleText { "0", "3", "6", "12", "18", "24", "36", "48" };
        g.setFont (juce::FontOptions (8.5f, juce::Font::bold));

        for (size_t i = 0; i < scaleMarks.size(); ++i)
        {
            const float y = dbToY (scaleMarks[i], inMeterTrack);
            const bool major = (i != 1 && i < 6);
            g.setColour (juce::Colours::white.withAlpha (major ? 0.11f : 0.05f));
            g.drawHorizontalLine (juce::roundToInt (y), inMeterTrack.getX() - 3.0f, outMeterTrack.getRight() + 3.0f);

            g.setColour (VoxalistColours::textDim.brighter (major ? 0.28f : 0.10f));
            g.drawLine (inMeterTrack.getRight() + 2.0f, y, inMeterTrack.getRight() + 5.5f, y, 1.0f);
            g.drawLine (outMeterTrack.getX() - 5.5f, y, outMeterTrack.getX() - 2.0f, y, 1.0f);
            g.drawText (scaleText[i], juce::roundToInt (cxMid - 12.0f), juce::roundToInt (y - 5.5f),
                        24, 11, juce::Justification::centred, false);
        }

        // Stereo vertical meter bars (L & R) for IN and OUT.
        drawStereoPair (g, inMeterTrack,  dispInDbL,  dispInDbR,  inHoldDbL,  inHoldDbR,  dispInRmsDb,  true);
        drawStereoPair (g, outMeterTrack, dispOutDbL, dispOutDbR, outHoldDbL, outHoldDbR, dispOutRmsDb, false);

        g.setColour (VoxalistColours::borderSubtle);
        g.drawRect (oledBounds, 1.0f);

        // Labels directly above the INPUT and OUTPUT knobs (each under its own meter).
        g.setFont (juce::FontOptions (9.8f, juce::Font::bold));
        g.setColour (VoxalistColours::eqCyan);
        g.drawText ("INPUT", inKnobLabelBounds, juce::Justification::centred, false);
        g.setColour (VoxalistColours::deEssGreen);
        g.drawText ("OUTPUT", outKnobLabelBounds, juce::Justification::centred, false);
    }

private:
    juce::Rectangle<float> diffBoxBounds() const noexcept
    {
        return { (float) getWidth() - 72.0f, 0.5f * (float) (stripHeaderHeight - 22), 64.0f, 22.0f };
    }

    // Invisible button over the Δ box: the box itself is painted by the section.
    class GainMatchButton final : public juce::Button
    {
    public:
        GainMatchButton() : juce::Button ("Auto gain")
        {
            setWantsKeyboardFocus (true);
            setMouseClickGrabsKeyboardFocus (false);
            setTitle ("Auto gain");
        }
        void mouseUp (const juce::MouseEvent& e) override { juce::Button::mouseUp (e); giveAwayKeyboardFocus(); }
        void buttonStateChanged() override { if (auto* p = getParentComponent()) p->repaint (getBounds()); }
        void paintButton (juce::Graphics& g, bool, bool) override
        {
            if (hasKeyboardFocus (false))
            {
                g.setColour (juce::Colours::white.withAlpha (0.75f));
                g.drawRect (getLocalBounds().toFloat().reduced (0.5f), 1.4f);
            }
        }
    };

    void configureKnob (juce::Slider& s, juce::Colour arcCol)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setScrollWheelEnabled (false);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 15);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                               juce::MathConstants<float>::pi * 2.8f, true);
        s.setColour (juce::Slider::rotarySliderOutlineColourId, VoxalistColours::textCream.withAlpha (0.18f));
        s.setColour (juce::Slider::rotarySliderFillColourId, arcCol);
        s.setColour (juce::Slider::textBoxTextColourId, VoxalistColours::textCream);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (s);
    }

    static void smoothBar (float& state, float targetDb) noexcept
    {
        if (targetDb >= state)
        {
            state = targetDb;
        }
        else
        {
            state = juce::jmax (-90.0f, state - 1.15f);
        }
    }

    static void updatePeakHold (float& holdDb, int& holdFrames, float currentDb,
                                int holdCount, float fallPerTick) noexcept
    {
        if (currentDb >= holdDb)
        {
            holdDb = currentDb;
            holdFrames = holdCount;
        }
        else if (holdFrames > 0)
        {
            --holdFrames;
        }
        else
        {
            holdDb = juce::jmax (-90.0f, holdDb - fallPerTick);
        }
    }

    // Expanded resolution in the [-24 .. 0 dB] vocal sweet spot (55% of meter height)
    // so 0.5 dB Input vs Output differences are unmistakably visible.
    static float dbToNorm (float db) noexcept
    {
        const float clamped = juce::jlimit (-60.0f, 0.0f, db);
        if (clamped >= -24.0f)
        {
            return 0.45f + 0.55f * ((clamped + 24.0f) / 24.0f);
        }
        return 0.45f * ((clamped + 60.0f) / 36.0f);
    }

    static float dbToY (float db, juce::Rectangle<float> track) noexcept
    {
        return track.getBottom() - dbToNorm (db) * track.getHeight();
    }

    static void drawPeakReadout (juce::Graphics& g, float cx, float y, float heldDb, bool clipped)
    {
        const juce::Rectangle<float> box (cx - 23.0f, y, 46.0f, 14.0f);
        if (clipped)
        {
            g.setColour (VoxalistColours::dangerRed.withAlpha (0.28f));
            g.fillRect (box);
            g.setColour (VoxalistColours::dangerRed);
        }
        else
        {
            g.setColour (heldDb > -59.5f ? VoxalistColours::textCream.withAlpha (0.90f)
                                         : VoxalistColours::textDim);
        }

        const juce::String txt = clipped ? "CLIP"
                               : (heldDb <= -59.5f ? "-inf" : juce::String (heldDb, 1));
        g.setFont (juce::FontOptions (8.8f, juce::Font::bold));
        g.drawText (txt, box.toNearestInt(), juce::Justification::centred, false);
    }

    static void drawSingleBar (juce::Graphics& g, juce::Rectangle<float> bar,
                               float peakDb, float holdDb, float rmsDb)
    {
        g.setColour (juce::Colour (0xff122444));
        g.fillRect (bar);

        const float peakNorm = dbToNorm (peakDb);
        const float rmsNorm  = dbToNorm (rmsDb);

        if (peakNorm > 0.004f)
        {
            juce::Graphics::ScopedSaveState clip (g);
            const float peakY = bar.getBottom() - peakNorm * bar.getHeight();
            const float rmsY  = bar.getBottom() - rmsNorm * bar.getHeight();

            // Shared calibrated green -> amber -> red studio meter gradient so
            // equal IN and OUT levels match in both height AND color.
            juce::ColourGradient meterGrad (VoxalistColours::dangerRed, bar.getX(), bar.getY(),
                                            juce::Colour (0xff5ec7a8), bar.getX(), bar.getBottom(), false);
            meterGrad.addColour (0.04, VoxalistColours::dangerRed);
            meterGrad.addColour (0.14, VoxalistColours::compAmber);
            meterGrad.addColour (0.35, VoxalistColours::deEssGreen);
            meterGrad.addColour (0.72, juce::Colour (0xff78cfb4));

            // Transient peak zone above RMS (slightly translucent crest).
            if (peakY < rmsY)
            {
                juce::Graphics::ScopedSaveState crestState (g);
                g.reduceClipRegion (juce::Rectangle<float> (bar.getX(), peakY, bar.getWidth(), rmsY - peakY).toNearestInt());
                g.setGradientFill (meterGrad);
                g.setOpacity (0.68f);
                g.fillRect (bar);
            }

            // Solid RMS vocal body fill.
            if (rmsNorm > 0.004f)
            {
                juce::Graphics::ScopedSaveState rmsState (g);
                g.reduceClipRegion (juce::Rectangle<float> (bar.getX(), rmsY, bar.getWidth(), bar.getBottom() - rmsY).toNearestInt());
                g.setGradientFill (meterGrad);
                g.fillRect (bar);
            }
        }

        // Precision 4px studio LED segment dividers across the bar.
        g.setColour (VoxalistColours::oledScreen.withAlpha (0.58f));
        for (float sy = bar.getBottom() - 4.0f; sy > bar.getY() + 1.0f; sy -= 4.0f)
        {
            g.fillRect (bar.getX(), sy, bar.getWidth(), 1.0f);
        }

        // Crisp peak-hold cap.
        if (holdDb > -59.0f)
        {
            const float hy = juce::jlimit (bar.getY(), bar.getBottom() - 2.0f, dbToY (holdDb, bar));
            g.setColour (holdDb >= -0.2f ? VoxalistColours::dangerRed : VoxalistColours::textCream);
            g.fillRect (bar.getX(), hy, bar.getWidth(), 2.0f);
        }
    }

    static void drawStereoPair (juce::Graphics& g, juce::Rectangle<float> pair,
                                float dbL, float dbR, float holdL, float holdR,
                                float rmsDb, bool isLeftColumn)
    {
        constexpr float gap = 3.0f;
        const float bw = (pair.getWidth() - gap) * 0.5f;
        const juce::Rectangle<float> leftBar  (pair.getX(), pair.getY(), bw, pair.getHeight());
        const juce::Rectangle<float> rightBar (pair.getX() + bw + gap, pair.getY(), bw, pair.getHeight());

        drawSingleBar (g, leftBar,  dbL, holdL, rmsDb);
        drawSingleBar (g, rightBar, dbR, holdR, rmsDb);

        // Inward RMS pointer tick facing the shared center scale for instant loudness comparison.
        if (rmsDb > -58.5f)
        {
            const float ry = dbToY (rmsDb, pair);
            g.setColour (isLeftColumn ? VoxalistColours::eqCyan : VoxalistColours::deEssGreen);
            if (isLeftColumn)
            {
                g.fillRect (pair.getRight() + 1.0f, ry - 1.0f, 3.5f, 2.0f);
            }
            else
            {
                g.fillRect (pair.getX() - 4.5f, ry - 1.0f, 3.5f, 2.0f);
            }
        }
    }

    VoxalistAudioProcessor& processor;

    juce::Slider inputKnob, outputKnob;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> inAttach, outAttach;
    RackToggleButton phaseButton { juce::String::fromUTF8 ("\xc3\x98"), VoxalistColours::compAmber };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> phaseAttach;
    GainMatchButton matchButton;
    AutoGain autoGainState = AutoGain::idle;
    int autoGainTicks = 0;
    double autoGainInPower = 0.0, autoGainOutPower = 0.0;
    float autoGainChangeDb = 0.0f;

    juce::Rectangle<float> oledBounds, inMeterTrack, outMeterTrack;
    juce::Rectangle<int> inKnobLabelBounds, outKnobLabelBounds;

    float dispInDbL = -90.0f, dispInDbR = -90.0f, dispOutDbL = -90.0f, dispOutDbR = -90.0f;
    float inHoldDbL = -90.0f, inHoldDbR = -90.0f, outHoldDbL = -90.0f, outHoldDbR = -90.0f;
    float inNumericHoldDb = -90.0f, outNumericHoldDb = -90.0f;
    float dispInRmsDb = -90.0f, dispOutRmsDb = -90.0f;
    float displayedDiffDb = 0.0f;
    int inHoldFramesL = 0, inHoldFramesR = 0, outHoldFramesL = 0, outHoldFramesR = 0;
    int inNumericHoldFrames = 0, outNumericHoldFrames = 0;
    bool inClipped = false, outClipped = false, hasSignalForDiff = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterIoSection)
};
