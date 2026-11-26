#include <JuceHeader.h>
#include <iostream>
#include <cmath>
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    int failures = 0;

    void check (bool cond, const juce::String& message)
    {
        if (! cond)
        {
            std::cerr << "[FAIL] " << message << "\n";
            ++failures;
        }
        else
        {
            std::cout << "[PASS] " << message << "\n";
        }
    }

    float measureSineGainDb (std::function<void (juce::AudioBuffer<float>&)> runFn,
                             double sr, float freqHz, float amp)
    {
        const int settleBlocks = 14;
        const int measureBlocks = 12;
        const int blockSize = 256;
        juce::AudioBuffer<float> buf (2, blockSize);
        double phase = 0.0;
        const double inc = juce::MathConstants<double>::twoPi * (double) freqHz / sr;

        double inSq = 0.0, outSq = 0.0;
        for (int b = 0; b < settleBlocks + measureBlocks; ++b)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = amp * (float) std::sin (phase);
                phase += inc;
                buf.setSample (0, i, s);
                buf.setSample (1, i, s);
                if (b >= settleBlocks)
                {
                    inSq += (double) s * (double) s;
                }
            }
            runFn (buf);
            if (b >= settleBlocks)
            {
                for (int i = 0; i < blockSize; ++i)
                {
                    const double y = buf.getSample (0, i);
                    outSq += y * y;
                }
            }
        }
        return 10.0f * std::log10 ((float) ((outSq + 1.0e-20) / (inSq + 1.0e-20)));
    }

    // Steady-state DFT over a whole number of cycles of every input tone, after `settleSec`.
    // Returns the amplitude at each frequency in `probeHz` (channel 0).
    std::vector<double> toneAmplitudes (std::function<void (juce::AudioBuffer<float>&)> runFn, double sr,
                                        const std::vector<std::pair<double, float>>& tones,
                                        const std::vector<double>& probeHz, double settleSec = 1.0)
    {
        const int blockSize = 256;
        const auto settle = (long) (settleSec * sr);
        const auto window = (size_t) sr; // 1 s: integer cycles for every whole-Hz tone
        juce::AudioBuffer<float> buf (2, blockSize);
        std::vector<double> y;
        y.reserve (window);
        long n = 0;
        while (y.size() < window)
        {
            for (int i = 0; i < blockSize; ++i)
            {
                double s = 0.0;
                for (const auto& t : tones)
                {
                    s += t.second * std::sin (juce::MathConstants<double>::twoPi * t.first * (double) (n + i) / sr);
                }
                buf.setSample (0, i, (float) s);
                buf.setSample (1, i, (float) s);
            }
            runFn (buf);
            for (int i = 0; i < blockSize && y.size() < window; ++i)
            {
                if (n + i >= settle)
                {
                    y.push_back (buf.getSample (0, i));
                }
            }
            n += blockSize;
        }
        std::vector<double> out;
        for (const auto f : probeHz)
        {
            double re = 0.0, im = 0.0;
            for (size_t i = 0; i < y.size(); ++i)
            {
                const auto a = juce::MathConstants<double>::twoPi * f * (double) i / sr;
                re += y[i] * std::cos (a);
                im += y[i] * std::sin (a);
            }
            out.push_back (2.0 * std::hypot (re, im) / (double) y.size());
        }
        return out;
    }

    struct ToneStats { double gainDb, thdPct, h2Dbc, h3Dbc; };

    ToneStats sineStats (std::function<void (juce::AudioBuffer<float>&)> runFn, double sr, double freqHz, float amp)
    {
        std::vector<double> probe;
        for (int k = 1; k * freqHz < 0.5 * sr; ++k)
        {
            probe.push_back (k * freqHz);
        }
        const auto a = toneAmplitudes (runFn, sr, { { freqHz, amp } }, probe);
        double harm = 0.0;
        for (size_t k = 1; k < a.size(); ++k)
        {
            harm += a[k] * a[k];
        }
        const auto dbc = [&] (size_t k) { return k < a.size() ? 20.0 * std::log10 (a[k] / a[0] + 1.0e-12) : -240.0; };
        return { 20.0 * std::log10 (a[0] / amp), 100.0 * std::sqrt (harm) / a[0], dbc (1), dbc (2) };
    }

    // 0 dBFS sine peak = +22 dBu (VoxalistSignalLevel contract).
    float peakForDbu (double dBu) { return (float) std::pow (10.0, (dBu - 22.0) / 20.0); }

    // One processor running a single module in slot 1 (ceiling off), with plain-value overrides.
    void loadSingleSlot (VoxalistAudioProcessor& proc, VoxalistRack::ModuleType type,
                         std::initializer_list<std::pair<const char*, float>> overrides)
    {
        for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterCeiling", 0.0f);
        proc.setSlotModuleType (0, type);
        for (const auto& kv : overrides)
        {
            VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, kv.first), kv.second);
        }
        proc.reset();
    }
}

#if VOXALIST_ALLOCATION_SPY
extern "C"
{
    void allocationSpyArm (int on);
    long allocationSpyCalls (void);
    void allocationSpyReset (void);
}
#endif

int main()
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    // 1. Curve EQ (Pro-Q 2 / Renaissance Graphical Parametric EQ) curve vs DSP accuracy.
    {
        VisualEQModule veq;
        juce::dsp::ProcessSpec spec { 48000.0, 256, 2 };
        veq.prepare (spec);

        VisualEQModule::Parameters p;
        p.hpfHz = 20.0f;
        p.freq[3] = 2800.0f;
        p.gainDb[3] = 6.5f;
        p.q[3] = 1.8f;
        veq.setParameters (p);

        const float measuredCentre = measureSineGainDb ([&] (auto& b) { veq.process (b); }, 48000.0, 2800.0f, 0.1f);
        const float displayCurveDb = (float) TptSvf::magnitudeDb (TptSvf::Mode::bell, 48000.0, 2800.0, 1.8, 6.5, 2800.0);
        check (std::abs (measuredCentre - 6.5f) < 0.08f && std::abs (measuredCentre - displayCurveDb) < 0.05f,
               "Curve EQ TPT bell matches UI curve & +6.5 dB target (" + juce::String (measuredCentre, 3) + " dB)");
    }

    // 2. 10-Band Graphic EQ Boost/Cut Reciprocity.
    {
        GraphicEQModule boostEq, cutEq;
        juce::dsp::ProcessSpec spec { 48000.0, 256, 2 };
        boostEq.prepare (spec);
        cutEq.prepare (spec);

        std::array<float, 10> plusGains { 6.0f, -4.0f, 8.0f, -9.0f, 5.0f, -6.0f, 7.5f, -5.0f, 6.0f, 8.0f };
        std::array<float, 10> minusGains {};
        for (size_t i = 0; i < 10; ++i) minusGains[i] = -plusGains[i];

        boostEq.setParameters (plusGains, true, 20.0f, 20000.0f, 0.0f);
        cutEq.setParameters (minusGains, true, 20.0f, 20000.0f, 0.0f);

        const float net1k = measureSineGainDb ([&] (auto& b) { boostEq.process (b); cutEq.process (b); }, 48000.0, 1400.0f, 0.1f);
        check (std::abs (net1k) < 0.08f,
               "10-Band GraphicEQ boost/cut reciprocity within 0.08 dB (" + juce::String (net1k, 4) + " dB)");
    }

    // 3. Silk DS relative-threshold level invariance & vowel immunity.
    {
        DeEsserModule dsWhisper, dsBelt, dsVowel;
        juce::dsp::ProcessSpec spec { 48000.0, 256, 2 };
        dsWhisper.prepare (spec);
        dsBelt.prepare (spec);
        dsVowel.prepare (spec);

        dsWhisper.setParameters (7000.0f, 60.0f, 10.0f, false, false);
        dsBelt.setParameters (7000.0f, 60.0f, 10.0f, false, false);
        dsVowel.setParameters (7000.0f, 60.0f, 10.0f, false, false);

        const float sibWhisperDb = measureSineGainDb ([&] (auto& b) { dsWhisper.process (b); }, 48000.0, 7000.0f, 0.0158f);
        const float sibBeltDb = measureSineGainDb ([&] (auto& b) { dsBelt.process (b); }, 48000.0, 7000.0f, 0.50f);
        const float vowelBeltDb = measureSineGainDb ([&] (auto& b) { dsVowel.process (b); }, 48000.0, 300.0f, 0.50f);

        check (sibWhisperDb < -5.0f && std::abs (sibWhisperDb - sibBeltDb) < 0.35f,
               "Silk DS suppresses whisper (" + juce::String (sibWhisperDb, 2)
               + " dB) & belt (" + juce::String (sibBeltDb, 2) + " dB) identically");
        check (std::abs (vowelBeltDb) < 0.15f,
               "Silk DS leaves 300 Hz belted vowel untouched (" + juce::String (vowelBeltDb, 3) + " dB)");
    }

    // 4. Verify all 8 Compressors (7 Logic Pro circuits + LA-3A) produce real gain reduction & distinct responses.
    {
        using MT = VoxalistRack::ModuleType;
        static constexpr std::array<MT, 8> compTypes {{
            MT::platComp, MT::redVca, MT::classic160, MT::busVca,
            MT::blackFet, MT::silverFet, MT::opto2A, MT::opto3A
        }};

        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        juce::MidiBuffer midi;

        bool allCompressorsActive = true;
        for (const auto ct : compTypes)
        {
            for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
            proc.setSlotModuleType (0, ct);
            // Reset makeup/output trims to 0 dB unity (or 32.0 dial on LA-2A/3A) so we measure pure GR.
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_platMakeup", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_redMakeup", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_c160Out", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_busMakeup", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_optoGain", 32.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "s1_optoPeak", 55.0f);

            const float netDb = measureSineGainDb ([&] (auto& b) { proc.processBlock (b, midi); }, 48000.0, 1000.0f, 0.50f);
            const float grMeter = proc.getRackEngine().getSlotMeterDb (0);
            if (netDb >= -1.5f || grMeter <= 1.5f)
            {
                std::cerr << "Compressor " << VoxalistRack::displayNameFor (ct)
                          << " netDb=" << netDb << " grMeter=" << grMeter << "\n";
                allCompressorsActive = false;
            }
        }
        check (allCompressorsActive, "All 8 compressors (Plat, Red VCA, 160 VCA, Bus VCA, Black FET, Silver FET, 2A Opto, 3A Opto) compress cleanly");

        // Verify 3A Opto reacts faster on initial transient step than 2A Opto.
        OptoCompressorModule opto2A (OptoCompressorModule::Variant::tube2A);
        OptoCompressorModule opto3A (OptoCompressorModule::Variant::solid3A);
        juce::dsp::ProcessSpec spec { 48000.0, 128, 2 };
        opto2A.prepare (spec);
        opto3A.prepare (spec);
        opto2A.setParameters (32.0f, 65.0f, false, 0.0f);
        opto3A.setParameters (32.0f, 65.0f, false, 0.0f);

        juce::AudioBuffer<float> step2A (2, 128), step3A (2, 128);
        for (int i = 0; i < 128; ++i)
        {
            const float v = 0.6f * std::sin (0.15f * (float) i);
            step2A.setSample (0, i, v); step2A.setSample (1, i, v);
            step3A.setSample (0, i, v); step3A.setSample (1, i, v);
        }
        opto2A.process (step2A);
        opto3A.process (step3A);
        check (opto3A.getGainReductionDb() > opto2A.getGainReductionDb() * 1.4f,
               "LA-3A (3A Opto) grabs initial 2.6ms transient faster than LA-2A (2A Opto)");

        // Noise Gate, Pro-G semantics: Threshold = the side chain's peak, per-style hysteresis,
        // Range floor, 48 dB/oct side-chain HPF.
        {
            // Gain (dB) over the last 100 ms of `seconds` of a 900 Hz (or `hz`) sine whose peak
            // follows peakDb(t); returns {gain at t1, gain at end}.
            const auto runGate = [] (NoiseGateModule::Settings gs, std::function<float (double)> peakDb, double seconds, double hz = 900.0)
            {
                NoiseGateModule g;
                g.prepare ({ 48000.0, 256, 2 });
                g.setParameters (gs);
                const int n = (int) (48000.0 * seconds);
                juce::AudioBuffer<float> b (2, 256);
                double inSq = 0.0, outSq = 0.0;
                for (int s0 = 0; s0 < n; s0 += 256)
                {
                    for (int i = 0; i < 256; ++i)
                    {
                        const double t = (s0 + i) / 48000.0;
                        const float x = (float) (std::pow (10.0, peakDb (t) / 20.0) * std::sin (juce::MathConstants<double>::twoPi * hz * t));
                        b.setSample (0, i, x); b.setSample (1, i, x);
                        if (s0 + i >= n - 4800) inSq += (double) x * x;
                    }
                    g.process (b);
                    for (int i = 0; i < 256; ++i)
                        if (s0 + i >= n - 4800) outSq += (double) b.getSample (0, i) * b.getSample (0, i);
                }
                return 10.0f * std::log10 ((float) ((outSq + 1.0e-30) / (inSq + 1.0e-30)));
            };
            NoiseGateModule::Settings gs;
            gs.style = NoiseGateModule::vocal; gs.thresholdDb = -40.0f; gs.ratio = 100.0f; gs.rangeDb = 40.0f;
            gs.attackMs = 0.1f; gs.holdMs = 0.0f; gs.releaseMs = 50.0f; gs.scHpfHz = 20.0f;
            auto flat = gs; // Classic: no Vocal HF weighting to read the sine's switch-on click
            flat.style = NoiseGateModule::classic;
            const float above = runGate (flat, [] (double) { return -39.5f; }, 1.0);
            const float below = runGate (flat, [] (double) { return -40.5f; }, 1.0);
            const float held = runGate (gs, [] (double t) { return t < 0.5 ? -30.0f : -46.0f; }, 1.5); // 6 dB under: inside 7.6 dB
            const float shut = runGate (gs, [] (double t) { return t < 0.5 ? -30.0f : -49.0f; }, 1.5); // 9 dB under: closes
            check (std::abs (above) < 0.1f && below < -39.0f && std::abs (held) < 0.1f && shut < -39.0f,
                   "Noise Gate opens at the sine's peak (" + juce::String (above, 2) + " / " + juce::String (below, 1)
                   + " dB at +/-0.5 dB) and holds open within its 7.6 dB hysteresis (" + juce::String (held, 2) + " / " + juce::String (shut, 1) + " dB)");

            gs.scHpfHz = 120.0f;
            const float rumble = runGate (gs, [] (double t) { return t < 0.3 ? -10.0f : -30.0f; }, 1.5, 55.0);
            check (rumble < -39.0f, "Noise Gate side-chain HPF ignores 55 Hz rumble 10 dB over threshold (" + juce::String (rumble, 1) + " dB)");

            gs.scHpfHz = 20.0f; gs.ratio = 2.0f; gs.kneeDb = 0.0f; gs.style = NoiseGateModule::clean;
            const float expand = runGate (gs, [] (double t) { return t < 0.3 ? -20.0f : -57.0f; }, 2.5);
            check (std::abs (expand - (-12.8f)) < 0.5f, "Noise Gate 2:1 expander 17 dB under threshold reduces 12.8 dB as Pro-G (" + juce::String (expand, 2) + " dB)");
        }
    }

    // 5. Multi-instance chain duplication + Editor construction + 44.1-192 kHz preset soak.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);

        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        check (editor != nullptr && editor->getWidth() > 1100, "Vertical Rack Editor constructs cleanly");

        // Stress-test switching every slot through every module type (including 10-Band <-> Curve EQ)
        // and opening/closing the expanded Curve EQ view while live attachments are active.
        // Every effect has its own faceplate, and its text ink reads at >= 4.5:1 (WCAG AA).
        {
            std::vector<juce::uint32> seenFaces;
            float worstInk = 99.0f;
            for (int m = 1; m < (int) VoxalistRack::ModuleType::count; ++m)
            {
                const auto face = VoxalistColours::stripStyleFor (static_cast<VoxalistRack::ModuleType> (m)).face;
                if (std::find (seenFaces.begin(), seenFaces.end(), face.getARGB()) == seenFaces.end())
                    seenFaces.push_back (face.getARGB());
                worstInk = juce::jmin (worstInk, VoxalistColours::contrastRatio (face, VoxalistColours::inkOn (face)));
            }
            check (seenFaces.size() == (size_t) VoxalistRack::ModuleType::count - 1 && worstInk >= 4.5f,
                   "All " + juce::String ((int) VoxalistRack::ModuleType::count - 1) + " effect modules have distinct faceplates, text ink >= 4.5:1 (worst "
                       + juce::String (worstInk, 2) + ":1)");
        }

        if (auto* vmrEd = dynamic_cast<VoxalistAudioProcessorEditor*> (editor.get()))
        {
            proc.setSlotModuleType (0, VoxalistRack::ModuleType::visualEq);
            proc.setSlotModuleType (1, VoxalistRack::ModuleType::blackFet);
            vmrEd->refreshAllRackCards (true);

            // Verify Curve EQ is 2x the width of a standard 1x compressor card.
            int eqW = 0, compW = 0;
            for (int c = 0; c < vmrEd->getNumChildComponents(); ++c)
            {
                if (auto* card = dynamic_cast<RackModuleCard*> (vmrEd->getChildComponent (c)))
                {
                    if (eqW == 0)        eqW = card->getWidth();
                    else if (compW == 0) compW = card->getWidth();
                }
            }
            check (eqW > 250 && std::abs (eqW - 2 * compW) <= 2,
                   "EQ rack cards are 2x wider than standard 1x cards (" + juce::String (eqW) + "px vs " + juce::String (compW) + "px)");

            // Verify enlarged studio rotary knob diameter (>= 48px, up from old 33px cap) & right-side vertical I/O section.
            auto& masterIo = vmrEd->getMasterIoSection();
            const auto inMeterB  = masterIo.getInMeterBounds();
            const auto outMeterB = masterIo.getOutMeterBounds();
            const auto inKnobB   = masterIo.getInputKnob().getBounds();
            const auto outKnobB  = masterIo.getOutputKnob().getBounds();

            const float inKnobDiam = VoxalistLookAndFeel::computeRotaryDiameter (
                (float) inKnobB.getWidth(), (float) (inKnobB.getHeight() - masterIo.getInputKnob().getTextBoxHeight()));
            const float outKnobDiam = VoxalistLookAndFeel::computeRotaryDiameter (
                (float) outKnobB.getWidth(), (float) (outKnobB.getHeight() - masterIo.getOutputKnob().getTextBoxHeight()));

            float cardKnobDiam = 0.0f;
            int maxCardRight = 0;
            for (int c = 0; c < vmrEd->getNumChildComponents(); ++c)
            {
                if (auto* card = dynamic_cast<RackModuleCard*> (vmrEd->getChildComponent (c)))
                {
                    maxCardRight = juce::jmax (maxCardRight, card->getRight());
                    if (! card->getKnobs().empty())
                    {
                        const auto& s = card->getKnobs().front()->getSlider();
                        cardKnobDiam = VoxalistLookAndFeel::computeRotaryDiameter (
                            (float) s.getWidth(), (float) (s.getHeight() - s.getTextBoxHeight()));
                    }
                }
            }

            check (cardKnobDiam >= 48.0f && inKnobDiam >= 50.0f && outKnobDiam >= 50.0f,
                   "Rack & Master I/O rotary knobs render at full studio diameter (card="
                   + juce::String (cardKnobDiam, 1) + "px, I/O=" + juce::String (inKnobDiam, 1) + "px)");

            check (masterIo.getX() > maxCardRight
                   && inMeterB.getHeight() > 220 && outMeterB.getHeight() > 220
                   && outMeterB.getX() > inMeterB.getRight()
                   && inKnobB.getY() > inMeterB.getBottom()
                   && outKnobB.getY() > outMeterB.getBottom()
                   && std::abs (inKnobB.getCentreX() - inMeterB.getCentreX()) <= 1
                   && std::abs (outKnobB.getCentreX() - outMeterB.getCentreX()) <= 1,
                   "Right-side Master I/O section places vertical IN & OUT meters with INPUT & OUTPUT knobs aligned below each meter");

            // Drag the card body (header strip above the effect name) with real mouse events:
            // moves Curve EQ & shifts 2x width.
            std::vector<RackModuleCard*> cards;
            for (int c = 0; c < vmrEd->getNumChildComponents(); ++c)
            {
                if (auto* card = dynamic_cast<RackModuleCard*> (vmrEd->getChildComponent (c)))
                {
                    cards.push_back (card);
                }
            }
            if (cards.size() == VoxalistRack::numSlots)
            {
                // Curve EQ controls keep fixed places whichever node (L, 1-5, R) is selected.
                const juce::StringArray tabNames { "L", "1", "2", "3", "4", "5", "R" };
                std::vector<juce::Rectangle<int>> first;
                bool fixed = true;
                for (const auto& name : tabNames)
                {
                    for (int c = 0; c < cards[0]->getNumChildComponents(); ++c)
                        if (auto* tab = dynamic_cast<juce::Button*> (cards[0]->getChildComponent (c));
                            tab != nullptr && tab->getButtonText() == name && tab->onClick)
                            tab->onClick();
                    std::vector<juce::Rectangle<int>> now;
                    for (int c = 0; c < cards[0]->getNumChildComponents(); ++c)
                    {
                        auto* child = cards[0]->getChildComponent (c);
                        auto* button = dynamic_cast<juce::Button*> (child);
                        if (dynamic_cast<juce::Slider*> (child) != nullptr
                            || (button != nullptr && ! tabNames.contains (button->getButtonText())))
                            now.push_back (child->getBounds());
                    }
                    if (first.empty()) first = now; else fixed = fixed && now == first;
                }
                check (fixed && first.size() >= 5, "Curve EQ knobs and switch keep fixed places across all 7 band tabs ("
                                                       + juce::String ((int) first.size()) + " controls)");

                auto& card = *cards[0];
                const juce::Point<int> downLocal { 20, 6 };
                const auto downScreen = card.localPointToGlobal (downLocal);
                const int targetScreenX = cards[2]->localPointToGlobal (juce::Point<int> { cards[2]->getWidth() + 40, 10 }).x;
                const auto now = juce::Time::getCurrentTime();
                const auto mouseAt = [&] (int screenX)
                {
                    // Positions are card-relative at the moment of the event (the card follows the mouse).
                    const auto downPos = card.getLocalPoint (nullptr, downScreen).toFloat();
                    const auto pos = card.getLocalPoint (nullptr, juce::Point<int> { screenX, downScreen.y }).toFloat();
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos,
                                             juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                             &card, &card, now, downPos, now, 1, screenX != downScreen.x);
                };
                card.mouseDown (mouseAt (downScreen.x));
                card.mouseDrag (mouseAt (downScreen.x + (targetScreenX - downScreen.x) / 2));
                card.mouseDrag (mouseAt (targetScreenX));
                card.mouseUp (mouseAt (targetScreenX));
                check (proc.getSlotType (2) == VoxalistRack::ModuleType::visualEq
                       && std::abs (cards[2]->getWidth() - 2 * cards[0]->getWidth()) <= 2,
                       "Dragging a card body moves Curve EQ to Slot 3 & shifts 2x width");
            }

            for (int s = 0; s < VoxalistRack::numSlots; ++s)
            {
                for (int m = 0; m < (int) VoxalistRack::ModuleType::count; ++m)
                {
                    proc.setSlotModuleType (s, static_cast<VoxalistRack::ModuleType> (m));
                    vmrEd->refreshAllRackCards (true);
                }
                proc.setSlotModuleType (s, VoxalistRack::ModuleType::graphicEq);
                vmrEd->refreshAllRackCards (true);
                proc.setSlotModuleType (s, VoxalistRack::ModuleType::visualEq);
                vmrEd->refreshAllRackCards (true);
                vmrEd->openExpandedCurveEq (s);
                vmrEd->closeExpandedCurveEq();
            }

            // Verify Master I/O section tracks Input vs Output level differences accurately.
            for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterInGain", -2.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", 4.5f);
            juce::MidiBuffer ioMidi;
            juce::AudioBuffer<float> ioBuf (2, 256);
            for (int b = 0; b < 140; ++b)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float sVal = 0.25f * std::sin (0.12f * (float) (b * 256 + i));
                    ioBuf.setSample (0, i, sVal);
                    ioBuf.setSample (1, i, sVal);
                }
                proc.processBlock (ioBuf, ioMidi);
                if (b % 4 == 0) vmrEd->getMasterIoSection().tickMeters();
            }
            const float measuredDiff = vmrEd->getMasterIoSection().getDisplayedDiffDb();
            check (std::abs (measuredDiff - 4.5f) < 0.25f,
                   "Master I/O section tracks +4.5 dB Output-vs-Input level difference (" + juce::String (measuredDiff, 2) + " dB)");

            // Auto Gain: listens (silence doesn't count), then sets Output so output = input.
            auto& io = vmrEd->getMasterIoSection();
            io.startAutoGain();
            bool listenedThroughSilence = true;
            for (int b = 0; b < 520; ++b)
            {
                const bool silent = b < 80;
                for (int i = 0; i < 256; ++i)
                {
                    const float sVal = silent ? 0.0f : 0.25f * std::sin (0.12f * (float) (b * 256 + i));
                    ioBuf.setSample (0, i, sVal);
                    ioBuf.setSample (1, i, sVal);
                }
                proc.processBlock (ioBuf, ioMidi);
                if (b % 4 == 0) io.tickMeters();
                if (b == 79) listenedThroughSilence = io.getAutoGainState() == MasterIoSection::AutoGain::listening;
            }
            const float outAfter = proc.getApvts().getRawParameterValue ("masterOutGain")->load();
            check (listenedThroughSilence && io.getAutoGainState() == MasterIoSection::AutoGain::done && std::abs (outAfter) < 0.3f,
                   "Auto Gain waits through silence, then sets Output so output = input (Output 4.5 -> " + juce::String (outAfter, 2) + " dB)");
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterInGain", 0.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", 0.0f);
        }
        check (true, "Switching between 10-Band, Curve EQ, and all 13 modules + expanded Curve EQ is crash-free");

        for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
        proc.setSlotModuleType (0, VoxalistRack::ModuleType::blackFet);

        juce::MidiBuffer midi;
        const float oneFetDb = measureSineGainDb ([&] (auto& b) { proc.processBlock (b, midi); }, 48000.0, 1000.0f, 0.55f);
        proc.setSlotModuleType (1, VoxalistRack::ModuleType::blackFet);
        const float twoFetDb = measureSineGainDb ([&] (auto& b) { proc.processBlock (b, midi); }, 48000.0, 1000.0f, 0.55f);
        check (twoFetDb < oneFetDb - 2.0f,
               "Multi-instance chain runs two Black FET compressors cumulatively (1x: "
               + juce::String (oneFetDb, 2) + " dB, 2x: " + juce::String (twoFetDb, 2) + " dB)");

        // Curve EQ band 3 (the 1 kHz bell added between the old bands 2 and 3), plugin parameter -> DSP.
        for (int s = 0; s < VoxalistRack::numSlots; ++s) proc.clearSlot (s);
        proc.setSlotModuleType (0, VoxalistRack::ModuleType::visualEq);
        VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, "veqHpf"), 20.0f);
        VoxalistPresets::setPlainValue (proc.getApvts(), VoxalistRack::slotParamId (0, "veqB3G"), 6.0f);
        const float band3Db = measureSineGainDb ([&] (auto& b) { proc.processBlock (b, midi); }, 48000.0, 1000.0f, 0.1f);
        check (std::abs (band3Db - 6.0f) < 0.3f,
               "Curve EQ band 3 (1 kHz bell) boosts +6 dB through the rack (" + juce::String (band3Db, 2) + " dB)");

        // Session reload reads switches back exactly (pluginval VST3 "state restoration"): a host
        // leaves Enabled at a raw 0.89, the saved state says ON, the restore must report 1.
        {
            auto* enabled = proc.getApvts().getParameter (VoxalistRack::slotParamId (0, "on"));
            enabled->setValue (1.0f);
            juce::MemoryBlock saved;
            proc.getStateInformation (saved);
            enabled->setValue (0.89f);
            proc.setStateInformation (saved.getData(), (int) saved.getSize());
            check (enabled->getValue() == 1.0f,
                   "Session reload restores switches exactly (Enabled reads " + juce::String (enabled->getValue(), 3) + ")");
        }

        bool allFinite = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            proc.prepareToPlay (sr, 512);
            for (int p = 0; p < proc.getNumPrograms(); ++p)
            {
                proc.setCurrentProgram (p);
                juce::AudioBuffer<float> buf (2, 512);
                for (int block = 0; block < 4; ++block)
                {
                    for (int i = 0; i < 512; ++i)
                    {
                        const float v = 0.42f * std::sin (0.11f * (float) i) + 0.14f * std::sin (1.3f * (float) i);
                        buf.setSample (0, i, v);
                        buf.setSample (1, i, v);
                    }
                    proc.processBlock (buf, midi);
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        for (int i = 0; i < 512; ++i)
                        {
                            const float y = buf.getSample (ch, i);
                            if (! std::isfinite (y) || std::abs (y) > 4.0f)
                            {
                                allFinite = false;
                            }
                        }
                    }
                }
            }
        }
        check (allFinite, "All presets finite & bounded across 44.1-192 kHz");
    }

    using MT = VoxalistRack::ModuleType;
    juce::MidiBuffer noMidi;

    // 6. Compressor colour vs published hardware specs (compression off, 1 kHz, default 2x OS).
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
        const auto thdAt = [&] (MT t, std::initializer_list<std::pair<const char*, float>> o, double dBu)
        {
            loadSingleSlot (proc, t, o);
            return sineStats (run, 48000.0, 1000.0, peakForDbu (dBu)).thdPct;
        };

        const auto c160 = thdAt (MT::classic160, { { "c160Ratio", 1.0f }, { "c160Out", 0.0f } }, 16.0);
        const auto c160Max = thdAt (MT::classic160, { { "c160Ratio", 1.0f }, { "c160Out", 0.0f } }, 24.0);
        check (c160 < 0.01 && c160Max > 0.7 && c160Max < 1.4,
               "160 VCA clean Blackmer path: " + juce::String (c160, 4) + "% THD at +16 dBu, "
               + juce::String (c160Max, 2) + "% at its +24 dBu rated max");

        const auto bus = thdAt (MT::busVca, { { "busThresh", 4.0f }, { "busMakeup", 0.0f } }, 16.0);
        check (bus < 0.01, "Bus VCA clean at +16 dBu (" + juce::String (bus, 4) + "% THD; SSL spec 0.004% at 0 dBu)");

        const auto la2a10 = thdAt (MT::opto2A, { { "optoPeak", 0.0f }, { "optoGain", 32.0f } }, 10.0);
        const auto la2a16 = thdAt (MT::opto2A, { { "optoPeak", 0.0f }, { "optoGain", 32.0f } }, 16.0);
        check (la2a10 > 0.15 && la2a10 < 0.5 && la2a16 > 0.7 && la2a16 < 1.4,
               "2A Opto meets LA-2A spec: " + juce::String (la2a10, 3) + "% at +10 dBm (0.25% typ), "
               + juce::String (la2a16, 2) + "% at +16 dBm max");

        const auto la3a = thdAt (MT::opto3A, { { "optoPeak", 0.0f }, { "optoGain", 32.0f } }, 24.0);
        check (la3a > 0.7 && la3a < 1.4, "3A Opto reaches 1% THD at its +24 dBm rating (" + juce::String (la3a, 2) + "%)");

        loadSingleSlot (proc, MT::blackFet, { { "fetRel", 1.0f }, { "fetIn", 10.0f }, { "fetOut", 17.8f } });
        const auto fet = sineStats (run, 48000.0, 1000.0, 0.1778f);
        const auto fetOutDbu = 22.0 + 20.0 * std::log10 (0.1778) + fet.gainDb;
        check (fet.thdPct <= 0.5 && std::abs (fetOutDbu - 22.0) < 1.0,
               "Black FET under ~13 dB GR at +" + juce::String (fetOutDbu, 1) + " dBu out: "
               + juce::String (fet.thdPct, 3) + "% THD (1176LN spec <= 0.5% at +22 dBm)");
    }

    // 7. Glow Sat: unity small-signal gain, Drive calibrated on a nominal vocal, harmonic
    //    signatures, LF-weighted Iron, and Sib Safe reducing sibilance intermodulation.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
        const auto nominal = 0.1778f; // -18 dBFS RMS sine (+4 dBu)
        bool unity = true, calibrated = true;
        juce::String report;
        for (int type = 0; type < 3; ++type)
        {
            const auto calHz = type == 1 ? 100.0 : 1000.0;
            for (float drive : { 0.0f, 50.0f, 100.0f })
            {
                loadSingleSlot (proc, MT::saturation, { { "satType", (float) type }, { "satDrive", drive }, { "satMix", 100.0f } });
                for (double f : { 1000.0, 10000.0 })
                {
                    unity = unity && std::abs (sineStats (run, 48000.0, f, 0.001f).gainDb) < 0.05;
                    proc.reset();
                }
                const auto thd = sineStats (run, 48000.0, calHz, nominal).thdPct;
                const auto lo = drive == 0.0f ? 0.03 : (drive == 50.0f ? 0.5 : 5.0);
                const auto hi = drive == 0.0f ? 0.2 : (drive == 50.0f ? 2.5 : 15.0);
                calibrated = calibrated && thd > lo && thd < hi;
                report << " " << juce::String (thd, 2);
            }
        }
        check (unity, "Glow Sat small-signal gain is unity (< 0.05 dB) at 1 and 10 kHz across Drive 0/50/100 for Tube, Iron, Tape");
        check (calibrated, "Glow Sat Drive 0/50/100 on a nominal vocal reads ~0.1 / ~1 / ~10% THD (Tube Iron Tape:" + report + ")");

        loadSingleSlot (proc, MT::saturation, { { "satType", 0.0f }, { "satDrive", 75.0f }, { "satMix", 100.0f } });
        const auto tube = sineStats (run, 48000.0, 1000.0, nominal);
        loadSingleSlot (proc, MT::saturation, { { "satType", 2.0f }, { "satDrive", 75.0f }, { "satMix", 100.0f } });
        const auto tape = sineStats (run, 48000.0, 1000.0, nominal);
        loadSingleSlot (proc, MT::saturation, { { "satType", 1.0f }, { "satDrive", 100.0f }, { "satMix", 100.0f } });
        const auto ironLow = sineStats (run, 48000.0, 100.0, nominal).thdPct;
        proc.reset();
        const auto ironHigh = sineStats (run, 48000.0, 1000.0, nominal).thdPct;
        check (tube.h2Dbc > tube.h3Dbc && tape.h3Dbc > tape.h2Dbc && ironHigh < 0.01 && ironLow > 100.0 * ironHigh,
               "Glow Sat signatures: Tube H2 > H3, Tape H3 > H2, Iron " + juce::String (ironLow, 2)
               + "% at 100 Hz vs " + juce::String (ironHigh, 4) + "% at 1 kHz");

        double imd[2][2] {};
        for (int t = 0; t < 2; ++t)
        {
            for (int k = 0; k < 2; ++k)
            {
                loadSingleSlot (proc, MT::saturation, { { "satType", t == 0 ? 0.0f : 2.0f }, { "satDrive", 75.0f },
                                                        { "satMix", 100.0f }, { "satSibSafe", k == 0 ? 0.0f : 100.0f } });
                // 7 kHz + 8.3 kHz "ss": Tube's worst product is the 1.3 kHz difference tone, Tape's 2f1 - f2 at 5.7 kHz.
                const auto a = toneAmplitudes (run, 48000.0, { { 7000.0, 0.063f }, { 8300.0, 0.063f } }, { 7000.0, t == 0 ? 1300.0 : 5700.0 });
                imd[t][k] = 20.0 * std::log10 (a[1] / a[0]);
            }
        }
        check (imd[0][0] - imd[0][1] > 5.0 && imd[1][0] - imd[1][1] > 5.0,
               "Glow Sat Sib Safe cuts sibilance IMD: Tube " + juce::String (imd[0][0], 1) + " -> " + juce::String (imd[0][1], 1)
               + " dBc, Tape " + juce::String (imd[1][0], 1) + " -> " + juce::String (imd[1][1], 1) + " dBc");
    }

    // 8. Air Tone air band tracks the analog 1st-order shelf (incl. 20/40 kHz corners above Nyquist).
    {
        double worst = 0.0;
        for (double sr : { 44100.0, 48000.0 })
        {
            for (int corner = 0; corner < 3; ++corner)
            {
                for (float airDb : { 6.0f, 12.0f })
                {
                    ToneShaperModule ts;
                    ts.prepare ({ sr, 256, 2 });
                    ts.setParameters (0.0f, 0.0f, 0.0f, airDb, corner, 0.0f);
                    ts.reset();
                    const double fc = corner == 0 ? 10000.0 : (corner == 1 ? 20000.0 : 40000.0);
                    const double g = std::pow (10.0, airDb / 20.0);
                    for (double f : { 1000.0, 5000.0, 10000.0, 15000.0, 18000.0 })
                    {
                        const auto r = (f / fc) * (f / fc);
                        const auto analogDb = 10.0 * std::log10 ((1.0 + g * g * r) / (1.0 + r));
                        const auto measured = measureSineGainDb ([&] (auto& b) { ts.process (b); }, sr, (float) f, 0.1f);
                        worst = juce::jmax (worst, std::abs ((double) measured - analogDb));
                    }
                }
            }
        }
        check (worst < 0.25, "Air band matches the analog shelf within 0.25 dB to 18 kHz at 44.1/48 kHz, 10/20/40 kHz (worst "
                             + juce::String (worst, 3) + " dB)");
    }

    // 9. Compressor rack extras: SC HPF keeps an 80 Hz plosive from ducking the voice; Mix 0 = dry.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
        bool immune = true;
        juce::String report;
        for (int m = (int) MT::platComp; m <= (int) MT::opto3A; ++m)
        {
            double level[3];
            for (int k = 0; k < 3; ++k)
            {
                loadSingleSlot (proc, (MT) m, { { "compScHpf", k == 1 ? 160.0f : 20.0f } });
                std::vector<std::pair<double, float>> tones { { 1000.0, 0.1f } };
                if (k < 2) tones.push_back ({ 80.0, 0.5f });
                level[k] = 20.0 * std::log10 (toneAmplitudes (run, 48000.0, tones, { 1000.0 }, 1.5)[0] / 0.1);
            }
            const auto extraOff = level[2] - level[0], extraHpf = level[2] - level[1];
            immune = immune && extraHpf < 0.5 * extraOff;
            report << " " << juce::String (extraOff, 1) << "->" << juce::String (extraHpf, 1);
        }
        check (immune, "SC HPF 160 Hz at least halves the ducking an 80 Hz plosive causes on all 8 compressors (dB:" + report + ")");

        VoxalistAudioProcessor dryRef;
        dryRef.prepareToPlay (48000.0, 256);
        loadSingleSlot (dryRef, MT::empty, {});
        loadSingleSlot (proc, MT::blackFet, { { "compMix", 0.0f }, { "fetIn", 12.0f } });
        double worstDiff = 0.0;
        juce::AudioBuffer<float> a (2, 256), b (2, 256);
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 256; ++i)
            {
                const float s = 0.4f * std::sin (0.07f * (float) (blk * 256 + i));
                a.setSample (0, i, s); a.setSample (1, i, s);
            }
            b.makeCopyOf (a);
            proc.processBlock (a, noMidi);
            dryRef.processBlock (b, noMidi);
            if (blk > 20)
                for (int i = 0; i < 256; ++i)
                    worstDiff = juce::jmax (worstDiff, (double) std::abs (a.getSample (0, i) - b.getSample (0, i)));
        }
        check (worstDiff < 1.0e-6, "Compressor Mix 0% is exactly the dry signal (max diff " + juce::String (worstDiff, 9) + ")");
    }

    // 9b. Gate Lookahead: +10 ms reported latency, the onset passes at full gain, and ACTIVE off
    //     stays exactly the dry signal on the new latency.
    {
        const auto onsetDb = [&] (bool lookahead, int& latency, double& activeOffDiff)
        {
            VoxalistAudioProcessor proc;
            proc.prepareToPlay (48000.0, 256);
            loadSingleSlot (proc, MT::noiseGate, { { "gateStyle", 0.0f }, { "gateThresh", -40.0f }, { "gateRatio", 100.0f },
                                                   { "gateRange", 60.0f }, { "gateAttack", 2.0f }, { "gateHold", 0.0f },
                                                   { "gateLaOn", lookahead ? 1.0f : 0.0f }, { "gateLookahead", 10.0f } });
            juce::AudioBuffer<float> b (2, 256);
            for (int blk = 0; blk < 20; ++blk) { b.clear(); proc.processBlock (b, noMidi); } // latency switch under the fade
            latency = proc.getLatencySamples();
            std::vector<float> in, out;
            for (int blk = 0; blk < 40; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const int k = blk * 256 + i;
                    const float x = k >= 4096 ? 0.3f * (float) std::sin (0.13 * k) : 0.0f; // step onset at 4096
                    b.setSample (0, i, x); b.setSample (1, i, x);
                    in.push_back (x);
                }
                proc.processBlock (b, noMidi);
                for (int i = 0; i < 256; ++i) out.push_back (b.getSample (0, i));
            }
            double pi = 0.0, po = 0.0;
            for (int k = 4096; k < 4096 + 48; ++k) { pi += (double) in[(size_t) k] * in[(size_t) k]; po += (double) out[(size_t) (k + latency)] * out[(size_t) (k + latency)]; }

            VoxalistAudioProcessor ref; // empty rack: the same oversampler path, no gate delay
            ref.prepareToPlay (48000.0, 256);
            loadSingleSlot (ref, MT::empty, {});
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 0.0f);
            for (int blk = 0; blk < 20; ++blk) { b.clear(); proc.processBlock (b, noMidi); }
            const int extra = latency - ref.getLatencySamples();
            activeOffDiff = 0.0;
            std::vector<float> refOut, dryOut;
            juce::AudioBuffer<float> c (2, 256);
            for (int blk = 0; blk < 30; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float x = 0.3f * (float) std::sin (0.031 * (blk * 256 + i));
                    b.setSample (0, i, x); b.setSample (1, i, x);
                }
                c.makeCopyOf (b);
                proc.processBlock (b, noMidi);
                ref.processBlock (c, noMidi);
                for (int i = 0; i < 256; ++i) { dryOut.push_back (b.getSample (0, i)); refOut.push_back (c.getSample (0, i)); }
            }
            for (size_t k = 4000; k < dryOut.size(); ++k)
                activeOffDiff = juce::jmax (activeOffDiff, (double) std::abs (dryOut[k] - refOut[k - (size_t) extra]));
            return 10.0 * std::log10 ((po + 1.0e-30) / (pi + 1.0e-30));
        };
        int latOff = 0, latOn = 0;
        double diffOff = 0.0, diffOn = 0.0;
        const auto dbOff = onsetDb (false, latOff, diffOff), dbOn = onsetDb (true, latOn, diffOn);
        check (latOn - latOff == 480 && dbOn > -0.5 && dbOn > dbOff + 1.0 && diffOn < 1.0e-6,
               "Gate Lookahead adds exactly 10 ms latency (" + juce::String (latOn - latOff) + " samples), passes the onset's first ms at "
               + juce::String (dbOn, 2) + " dB (" + juce::String (dbOff, 2) + " without), ACTIVE off stays aligned (" + juce::String (diffOn, 9) + ")");
    }

    // 9c. Global Mix 0% = the empty rack exactly (dry on the same oversampling + Lookahead delay);
    //     EXT sidechain keys the Noise Gate and the compressors.
    {
        const auto mixZeroDiff = [&] (bool lookaheadGate)
        {
            VoxalistAudioProcessor proc, ref;
            proc.prepareToPlay (48000.0, 256);
            ref.prepareToPlay (48000.0, 256);
            loadSingleSlot (proc, lookaheadGate ? MT::noiseGate : MT::busVca,
                            { { "gateLaOn", 1.0f }, { "gateThresh", -20.0f }, { "busThresh", -30.0f } });
            proc.setSlotModuleType (1, MT::blackFet);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterMix", 0.0f);
            loadSingleSlot (ref, MT::empty, {});
            juce::AudioBuffer<float> a (2, 256), b (2, 256);
            for (int blk = 0; blk < 60; ++blk) { a.clear(); b.clear(); proc.processBlock (a, noMidi); ref.processBlock (b, noMidi); } // Mix glide + latency fade
            const int extra = proc.getLatencySamples() - ref.getLatencySamples();
            std::vector<float> outA, outB;
            for (int blk = 0; blk < 60; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float x = 0.4f * (float) std::sin (0.021 * (blk * 256 + i)) * (float) std::sin (0.0007 * (blk * 256 + i));
                    a.setSample (0, i, x); a.setSample (1, i, x);
                }
                b.makeCopyOf (a);
                proc.processBlock (a, noMidi);
                ref.processBlock (b, noMidi);
                for (int i = 0; i < 256; ++i) { outA.push_back (a.getSample (0, i)); outB.push_back (b.getSample (0, i)); }
            }
            double worst = 0.0;
            for (size_t k = 2000; k < outA.size(); ++k)
                worst = juce::jmax (worst, (double) std::abs (outA[k] - outB[k - (size_t) extra]));
            return std::make_pair (worst, extra);
        };
        const auto [compDiff, compExtra] = mixZeroDiff (false);
        const auto [gateDiff, gateExtra] = mixZeroDiff (true);
        check (compDiff < 1.0e-6 && gateDiff < 1.0e-6 && compExtra == 0 && gateExtra == 480,
               "Global Mix 0% nulls against the empty rack, compressors and a Lookahead gate (max diff "
               + juce::String (compDiff, 9) + " / " + juce::String (gateDiff, 9) + ")");

        // EXT: quiet tone in, loud key only in the second half.
        const auto keyed = [&] (MT type, std::initializer_list<std::pair<const char*, float>> overrides, bool ext)
        {
            VoxalistAudioProcessor proc;
            auto layout = proc.getBusesLayout();
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            const bool ok = proc.setBusesLayout (layout);
            proc.prepareToPlay (48000.0, 256);
            loadSingleSlot (proc, type, overrides);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterScSource", ext ? 1.0f : 0.0f);
            juce::AudioBuffer<float> io (4, 256);
            double first = 0.0, second = 0.0, inFirst = 0.0, inSecond = 0.0;
            for (int blk = 0; blk < 300; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const int k = blk * 256 + i;
                    const float x = 0.01f * (float) std::sin (0.05 * k);                     // -40 dBFS peak
                    const float key = k >= 38400 ? 0.5f * (float) std::sin (0.031 * k) : 0.0f; // -6 dBFS
                    io.setSample (0, i, x); io.setSample (1, i, x); io.setSample (2, i, key); io.setSample (3, i, key);
                }
                proc.processBlock (io, noMidi);
                for (int i = 0; i < 256; ++i)
                {
                    const int k = blk * 256 + i;
                    const double x = 0.01 * std::sin (0.05 * k), y = io.getSample (0, i);
                    if (k > 19200 && k < 38400) { first += y * y; inFirst += x * x; }
                    if (k > 57600) { second += y * y; inSecond += x * x; }
                }
            }
            return std::make_tuple (ok, 10.0 * std::log10 (first / inFirst), 10.0 * std::log10 (second / inSecond));
        };
        const auto [gateOk, gateClosed, gateOpen] = keyed (MT::noiseGate, { { "gateThresh", -30.0f }, { "gateRange", 40.0f }, { "gateStyle", 0.0f } }, true);
        const auto [compOk, compQuiet, compDucked] = keyed (MT::busVca, { { "busThresh", -20.0f }, { "busRatio", 2.0f } }, true);
        const auto [intOk, intQuiet, intLoud] = keyed (MT::busVca, { { "busThresh", -20.0f }, { "busRatio", 2.0f } }, false);
        check (gateOk && compOk && intOk && gateClosed < -35.0 && std::abs (gateOpen) < 0.5
                   && std::abs (compQuiet - compDucked) > 6.0 && std::abs (intQuiet - intLoud) < 0.5,
               "EXT sidechain opens the gate only with the key (" + juce::String (gateClosed, 1) + " -> " + juce::String (gateOpen, 1)
               + " dB) and ducks Bus VCA by the key (" + juce::String (compQuiet - compDucked, 1) + " dB; INT ignores it: "
               + juce::String (intQuiet - intLoud, 2) + " dB)");
    }

    // 9d. Curve EQ band solo (headphones): a bell plays its own band, a low cut what it removes,
    //     and switching solo off returns to the EQ output exactly.
    {
        const auto soloGainDb = [&] (int node, float hz)
        {
            VisualEQModule eq;
            eq.prepare ({ 48000.0, 256, 2 });
            VisualEQModule::Parameters vp;
            vp.hpfHz = 120.0f;
            vp.gainDb = { 0.0f, 0.0f, 6.0f, 0.0f, 0.0f };
            eq.setParameters (vp);
            eq.setSoloNode (node);
            return measureSineGainDb ([&] (auto& b) { eq.process (b); }, 48000.0, hz, 0.1f);
        };
        const float bellIn = soloGainDb (3, 1000.0f), bellLow = soloGainDb (3, 100.0f), bellHigh = soloGainDb (3, 8000.0f);
        const float cutIn = soloGainDb (0, 40.0f), cutOut = soloGainDb (0, 1000.0f);

        VisualEQModule soloed, plain;
        soloed.prepare ({ 48000.0, 256, 2 });
        plain.prepare ({ 48000.0, 256, 2 });
        VisualEQModule::Parameters vp;
        vp.gainDb = { 2.0f, -3.0f, 4.0f, 1.0f, 2.0f };
        soloed.setParameters (vp);
        plain.setParameters (vp);
        juce::AudioBuffer<float> a (2, 256), b (2, 256);
        double offDiff = 0.0;
        for (int blk = 0; blk < 80; ++blk)
        {
            soloed.setSoloNode (blk < 30 ? 2 : -1);
            for (int i = 0; i < 256; ++i)
            {
                const float x = 0.2f * (float) (std::sin (0.07 * (blk * 256 + i)) + std::sin (0.9 * (blk * 256 + i)));
                a.setSample (0, i, x); a.setSample (1, i, x);
            }
            b.makeCopyOf (a);
            soloed.process (a);
            plain.process (b);
            if (blk > 40)
                for (int i = 0; i < 256; ++i)
                    offDiff = juce::jmax (offDiff, (double) std::abs (a.getSample (0, i) - b.getSample (0, i)));
        }
        check (std::abs (bellIn) < 0.5f && bellLow < -15.0f && bellHigh < -15.0f && cutIn > -3.0f && cutOut < -20.0f && offDiff < 1.0e-6,
               "Curve EQ band solo: band 3 passes 1 kHz (" + juce::String (bellIn, 2) + " dB), rejects 100 Hz / 8 kHz ("
               + juce::String (bellLow, 1) + " / " + juce::String (bellHigh, 1) + " dB); low cut plays what it removes ("
               + juce::String (cutIn, 1) + " / " + juce::String (cutOut, 1) + " dB); solo off = EQ output (" + juce::String (offDiff, 9) + ")");
    }

    // 9e. Undo/Redo steps per gesture, A/B keeps two tones; neither touches session settings.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        auto& apvts = proc.getApvts();
        auto& session = proc.getEditSession();
        const auto value = [&] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
        loadSingleSlot (proc, MT::visualEq, {});
        session.commit();
        VoxalistPresets::setPlainValue (apvts, "s1_veqB2G", -4.0f);  session.commit(); // gesture 1
        VoxalistPresets::setPlainValue (apvts, "s1_veqB2G", 6.0f);   session.commit(); // gesture 2
        VoxalistPresets::setPlainValue (apvts, "masterOversampling", 2.0f);
        session.undo();
        bool ok = std::abs (value ("s1_veqB2G") - (-4.0f)) < 0.05f && value ("masterOversampling") > 1.5f;
        session.undo();
        ok = ok && std::abs (value ("s1_veqB2G")) < 0.05f && ! session.canUndo();
        session.redo(); session.redo();
        ok = ok && std::abs (value ("s1_veqB2G") - 6.0f) < 0.05f && ! session.canRedo();

        session.selectSide (1);                                                       // B starts as a copy of A
        ok = ok && std::abs (value ("s1_veqB2G") - 6.0f) < 0.05f;
        VoxalistPresets::setPlainValue (apvts, "s1_veqB2G", -9.0f);
        session.selectSide (0);
        ok = ok && std::abs (value ("s1_veqB2G") - 6.0f) < 0.05f;
        session.selectSide (1);
        ok = ok && std::abs (value ("s1_veqB2G") - (-9.0f)) < 0.05f && value ("masterOversampling") > 1.5f;
        session.copyToOtherSide();                                                    // B -> A
        session.selectSide (0);
        ok = ok && std::abs (value ("s1_veqB2G") - (-9.0f)) < 0.05f;
        check (ok, "Undo/Redo step per gesture and A/B keep two tones without touching session settings");
    }

    // 10. ACTIVE off and host bypass are a latency-matched dry path; the ceiling is a hard guarantee.
    {
        const auto nullAgainstEmpty = [&] (bool hostBypass)
        {
            VoxalistAudioProcessor proc, ref;
            proc.prepareToPlay (48000.0, 256);
            ref.prepareToPlay (48000.0, 256);
            proc.setCurrentProgram (0);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterInGain", 6.0f);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", -3.0f);
            if (! hostBypass) VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 0.0f);
            loadSingleSlot (ref, MT::empty, {});
            juce::AudioBuffer<float> a (2, 256), b (2, 256);
            double worst = 0.0;
            for (int blk = 0; blk < 100; ++blk)
            {
                for (int i = 0; i < 256; ++i)
                {
                    const float s = 0.3f * std::sin (0.031f * (float) (blk * 256 + i));
                    a.setSample (0, i, s); a.setSample (1, i, s);
                }
                b.makeCopyOf (a);
                if (hostBypass) proc.processBlockBypassed (a, noMidi); else proc.processBlock (a, noMidi);
                ref.processBlock (b, noMidi);
                if (blk > 20)
                    for (int i = 0; i < 256; ++i)
                        worst = juce::jmax (worst, (double) std::abs (a.getSample (0, i) - b.getSample (0, i)));
            }
            return worst;
        };
        const auto offDiff = nullAgainstEmpty (false), hostDiff = nullAgainstEmpty (true);
        check (offDiff < 1.0e-6 && hostDiff < 1.0e-6,
               "ACTIVE off and host bypass pass the dry signal on the latency-matched path (max diff "
               + juce::String (offDiff, 9) + " / " + juce::String (hostDiff, 9) + ")");

        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        loadSingleSlot (proc, MT::empty, {});
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterCeiling", 1.0f);
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", 12.0f);
        float peak = 0.0f;
        juce::AudioBuffer<float> buf (2, 256);
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 256; ++i)
            {
                const auto n = (float) (blk * 256 + i);
                const float s = 0.5f * std::sin (0.9f * n) + 0.4f * std::sin (0.013f * n);
                buf.setSample (0, i, s); buf.setSample (1, i, s);
            }
            proc.processBlock (buf, noMidi);
            peak = juce::jmax (peak, buf.getMagnitude (0, 256));
        }
        VoxalistPresets::setPlainValue (proc.getApvts(), "masterOutGain", 0.0f);
        proc.reset();
        const auto below = sineStats ([&] (auto& b) { proc.processBlock (b, noMidi); }, 48000.0, 1000.0, 0.85f);
        check (peak <= 0.98856f && std::abs (below.gainDb) < 0.01 && below.thdPct < 0.001,
               "Safety ceiling holds " + juce::String (peak, 5) + " (<= -0.1 dBFS) at +12 dB out, unity below it ("
               + juce::String (below.gainDb, 3) + " dB, " + juce::String (below.thdPct, 4) + "% THD at -1.4 dBFS)");
    }

    // 12. Preset bar (ported from Threadline): factory + user library, Save/Delete/Prev/Next,
    //     reserved factory names, session settings kept across loads, import/export, and
    //     the current preset surviving a session save/restore. Runs in a temp library.
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getNonexistentChildFile ("VoxalistPresetTest", "");
        VoxalistAudioProcessor proc;
        auto& apvts = proc.getApvts();
        PresetManager presets (apvts, folder);
        const auto value = [&] (const char* id) { return apvts.getRawParameterValue (id)->load(); };

        presets.loadFactory (2);
        bool ok = presets.getCurrentPresetName() == "Rock Bite" && presets.getFactoryIndex() == 2
               && presets.getUserPresets().isEmpty();

        VoxalistPresets::setPlainValue (apvts, "s2_fetIn", 7.5f);
        VoxalistPresets::setPlainValue (apvts, "masterOversampling", 1.0f);
        ok = ok && presets.savePreset ("My Lead") && presets.isCurrentUserPreset()
                && ! presets.savePreset ("Pop Silk") && presets.generateUniqueName ("Pop Silk") == "Pop Silk 2";

        presets.loadFactory (0);
        VoxalistPresets::setPlainValue (apvts, "masterOversampling", 0.0f);
        ok = ok && presets.loadPreset (presets.getUserPresets().getFirst())
                && std::abs (value ("s2_fetIn") - 7.5f) < 0.01f && value ("masterOversampling") < 0.5f;

        presets.loadFactory (PresetManager::getNumFactoryPresets() - 1);
        ok = ok && presets.loadNext() && presets.getCurrentPresetName() == "My Lead"
                && presets.loadNext() && presets.getFactoryIndex() == 0
                && presets.loadPrevious() && presets.getCurrentPresetName() == "My Lead";

        const auto exported = folder.getSiblingFile ("VoxalistPresetTest.vxpreset");
        juce::String importedName;
        const auto bogus = folder.getSiblingFile ("VoxalistPresetTest.xml");
        bogus.replaceWithText ("<NOT_VOXALIST/>");
        ok = ok && presets.exportPresetTo (exported)
                && presets.importPresetFrom (exported, importedName) == PresetManager::ImportOutcome::success
                && importedName == "VoxalistPresetTest" && presets.getUserPresets().size() == 2
                && presets.importPresetFrom (bogus, importedName) == PresetManager::ImportOutcome::notAPreset;

        presets.deleteCurrentPreset();
        ok = ok && presets.getUserPresets().size() == 1 && presets.getCurrentPresetName() == "My Lead";
        presets.deleteCurrentPreset();
        ok = ok && presets.getUserPresets().isEmpty() && presets.getFactoryIndex() == 0;

        proc.setCurrentProgram (3);
        juce::MemoryBlock session;
        proc.getStateInformation (session);
        VoxalistAudioProcessor restored;
        restored.setStateInformation (session.getData(), (int) session.getSize());
        ok = ok && restored.getPresetManager().getCurrentPresetName() == "Velvet Air" && restored.getCurrentProgram() == 3;

        folder.deleteRecursively();
        exported.deleteFile();
        bogus.deleteFile();
        check (ok, "Preset library: factory + user Save/Load/Prev/Next/Delete, reserved factory names, "
                   "session settings kept, import/export, preset name survives session restore");

        // Every button in the editor, header included, must not take keyboard focus on a mouse click.
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        int buttons = 0, grabbing = 0;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (auto* b = dynamic_cast<juce::Button*> (&c))
            {
                ++buttons;
                grabbing += b->getMouseClickGrabsKeyboardFocus() ? 1 : 0;
            }
            for (auto* child : c.getChildren()) walk (*child);
        };
        walk (*editor);
        check (buttons > 20 && grabbing == 0, "No editor button grabs keyboard focus on mouse click ("
                                              + juce::String (buttons) + " buttons, " + juce::String (grabbing) + " grabbing)");
    }

    // 13. Threadline ports (Tones, Redface, Weftline, Desk, Tape) at vocal levels.
    {
        VoxalistAudioProcessor proc;
        proc.prepareToPlay (48000.0, 256);
        const auto run = [&] (auto& b) { proc.processBlock (b, noMidi); };
        const auto stats = [&] (MT t, std::initializer_list<std::pair<const char*, float>> o, double hz, float amp)
        {
            loadSingleSlot (proc, t, o);
            return sineStats (run, 48000.0, hz, amp);
        };

        // Default settings change nothing audible on a small signal. Weftline's +0.2 dB is
        // WetEQ's own stage-to-stage stereo bleed on an L = R source.
        const auto tones = stats (MT::tones, {}, 1000.0, 0.01f).gainDb;
        const auto redface = stats (MT::redface, {}, 1000.0, 0.01f).gainDb;
        const auto weft = stats (MT::weftline, {}, 1000.0, 0.01f).gainDb;
        const auto desk = stats (MT::desk, {}, 1000.0, 0.01f).gainDb;
        const auto tape = stats (MT::tape, {}, 1000.0, 0.01f).gainDb;
        check (std::abs (tones) < 0.02 && std::abs (redface) < 0.02 && std::abs (weft - 0.21) < 0.05
                   && std::abs (desk) < 0.05 && std::abs (tape) < 0.1,
               "Ported modules are level-neutral at defaults (Tones " + juce::String (tones, 3) + ", Redface "
               + juce::String (redface, 3) + ", Weftline " + juce::String (weft, 3) + ", Desk " + juce::String (desk, 3)
               + ", Tape " + juce::String (tape, 3) + " dB)");

        // Redface's line amp, recalibrated to Voxalist's +22 dBu = 0 dBFS: 1073N spec <= 0.07% at +20 dBu.
        const auto rf50 = stats (MT::redface, {}, 50.0, peakForDbu (20.0)).thdPct;
        const auto rf1k = stats (MT::redface, {}, 1000.0, peakForDbu (20.0)).thdPct;
        check (rf50 <= 0.07 && rf1k <= 0.07,
               "Redface meets the 1073N line spec at +20 dBu (" + juce::String (rf50, 3) + "% at 50 Hz, " + juce::String (rf1k, 3) + "% at 1 kHz)");

        // Regression: after a reset Redface used to play prepare()'s placeholder coefficients.
        loadSingleSlot (proc, MT::redface, {});
        sineStats (run, 48000.0, 1000.0, 0.01f);
        loadSingleSlot (proc, MT::tape, {});
        sineStats (run, 48000.0, 1000.0, 0.01f);
        const auto rfAgain = stats (MT::redface, {}, 1000.0, 0.01f).gainDb;
        check (std::abs (rfAgain) < 0.02, "Redface keeps its EQ across module switches and resets (" + juce::String (rfAgain, 3) + " dB)");

        // Tape's record level is anchored to the vocal: Drive noon records -18 dBFS RMS at the A80 reference.
        const auto tape0 = stats (MT::tape, { { "tapeDrive", 0.0f }, { "tapeComp", 0.0f } }, 1000.0, 0.1778f).thdPct;
        const auto tape50 = stats (MT::tape, { { "tapeDrive", 50.0f }, { "tapeComp", 0.0f } }, 1000.0, 0.1778f).thdPct;
        const auto tape100 = stats (MT::tape, { { "tapeDrive", 100.0f }, { "tapeComp", 0.0f } }, 1000.0, 0.1778f).thdPct;
        check (tape0 < 0.15 && tape50 > 0.4 && tape50 < 1.0 && tape100 > 3.0,
               "Tape Drive 0/50/100 on a nominal vocal: " + juce::String (tape0, 2) + " / " + juce::String (tape50, 2)
               + " / " + juce::String (tape100, 2) + "% THD (A80 reference at noon)");

        const auto deskThd = stats (MT::desk, {}, 1000.0, 0.1778f).thdPct;
        check (deskThd > 0.2 && deskThd < 1.5, "Desk (Classic, 35%) colours a nominal vocal at " + juce::String (deskThd, 2) + "% THD");
    }

    // 10b. Mono tracks and automation. A rack in slot 1 only, 2x oversampling (the default).
    {
        const auto makeRack = [] (MT type, bool mono)
        {
            auto p = std::make_unique<VoxalistAudioProcessor>();
            if (mono)
            {
                juce::AudioProcessor::BusesLayout l;
                l.inputBuses.add (juce::AudioChannelSet::mono());
                l.outputBuses.add (juce::AudioChannelSet::mono());
                p->setBusesLayout (l);
            }
            for (int s = 0; s < VoxalistRack::numSlots; ++s)
                p->setSlotModuleType (s, s == 0 ? type : MT::empty);
            p->getApvts().getParameter ("masterCeiling")->setValueNotifyingHost (0.0f);
            p->prepareToPlay (48000.0, 256);
            return p;
        };
        // 120 Hz at -12 dBFS; returns the peak above 2 kHz (dBFS) over blocks [skip, blocks) while
        // `move` runs per block. Phase and the measuring high-pass carry across calls.
        struct Probe
        {
            double phase = 0.0;
            juce::dsp::IIR::Filter<float> hp1 { juce::dsp::IIR::Coefficients<float>::makeHighPass (48000.0, 2000.0f, 0.54f) };
            juce::dsp::IIR::Filter<float> hp2 { juce::dsp::IIR::Coefficients<float>::makeHighPass (48000.0, 2000.0f, 1.31f) };
        };
        const auto hfPeakDb = [] (VoxalistAudioProcessor& p, Probe& probe, int blocks, int skip, std::function<void (int)> move)
        {
            juce::AudioBuffer<float> buf (p.getTotalNumOutputChannels(), 256);
            juce::MidiBuffer midi;
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                if (move) move (b);
                for (int i = 0; i < 256; ++i)
                {
                    probe.phase += 120.0 / 48000.0;
                    const auto x = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * probe.phase);
                    for (int c = 0; c < buf.getNumChannels(); ++c) buf.setSample (c, i, x);
                }
                p.processBlock (buf, midi);
                for (int i = 0; i < 256; ++i)
                {
                    const auto h = std::abs (probe.hp2.processSample (probe.hp1.processSample (buf.getSample (0, i))));
                    if (b >= skip) peak = juce::jmax (peak, h);
                }
            }
            return juce::Decibels::gainToDecibels (peak, -200.0f);
        };

        // Mono at 2x: the oversampler's spare channel must not reach stereo-linked detectors.
        float worstMono = 0.0f;
        for (auto t : { MT::classic160, MT::busVca })
        {
            auto st = makeRack (t, false), mo = makeRack (t, true);
            const auto run = [] (VoxalistAudioProcessor& p)
            {
                return measureSineGainDb ([&p] (juce::AudioBuffer<float>& b)
                {
                    juce::AudioBuffer<float> io (p.getTotalNumOutputChannels(), b.getNumSamples());
                    for (int c = 0; c < io.getNumChannels(); ++c) io.copyFrom (c, 0, b, 0, 0, b.getNumSamples());
                    juce::MidiBuffer midi;
                    p.processBlock (io, midi);
                    for (int c = 0; c < b.getNumChannels(); ++c) b.copyFrom (c, 0, io, 0, 0, b.getNumSamples());
                }, 48000.0, 1000.0f, 0.5f);
            };
            worstMono = juce::jmax (worstMono, std::abs (run (*st) - run (*mo)));
        }
        check (worstMono < 0.01f, "160 / Bus VCA compress a mono track exactly like dual-mono stereo at 2x ("
                                      + juce::String (worstMono, 3) + " dB apart)");

        // Automation: Redface Gain and Tape Age swept 0 -> 1 over ~300 ms in host blocks
        // (they stepped at -25 dBFS before the knob glide and the always-written wow line).
        float worstClick = -200.0f;
        for (auto [type, id] : { std::pair<MT, const char*> { MT::redface, "rfGain" }, { MT::tape, "tapeAge" },
                                 { MT::visualEq, "veqHpf" } })
        {
            auto p = makeRack (type, false);
            auto* prm = p->getApvts().getParameter (VoxalistRack::slotParamId (0, id));
            prm->setValueNotifyingHost (0.0f);
            Probe probe;
            const auto before = hfPeakDb (*p, probe, 150, 75, nullptr);
            const auto moving = hfPeakDb (*p, probe, 80, 0, [prm] (int b) { prm->setValueNotifyingHost (juce::jmin (1.0f, (float) b / 56.0f)); });
            const auto after = hfPeakDb (*p, probe, 150, 75, nullptr);
            // A move only counts when it is louder than both settings at rest (Gain at +20 dB
            // drives the line amp into its rails, which is steady distortion, not a click).
            if (moving > juce::jmax (before, after) + 6.0f)
                worstClick = juce::jmax (worstClick, moving);
        }
        check (worstClick < -60.0f, "Redface Gain, Tape Age and Curve EQ HPF automate without clicks (worst excess "
                                        + (worstClick <= -199.0f ? juce::String ("none") : juce::String (worstClick, 1) + " dBFS")
                                        + " above 2 kHz on a -12 dBFS 120 Hz tone)");
    }

#if VOXALIST_ALLOCATION_SPY
    // 11. The audio thread never touches the heap: module switching, every parameter automated,
    //     slot moves, oversampling switches and bypass, at 48 and 96 kHz.
    {
        allocationSpyReset();
        allocationSpyArm (1);
        auto control = juce::dsp::IIR::Coefficients<float>::makeLowPass (48000.0, 1000.0f);
        allocationSpyArm (0);
        const bool spyWorks = allocationSpyCalls() > 0 && control != nullptr;

        long heapCalls = 0;
        for (double sr : { 48000.0, 96000.0 })
        {
            VoxalistAudioProcessor proc;
            proc.prepareToPlay (sr, 256);
            juce::AudioBuffer<float> buf (2, 256);
            juce::Random rng (7);
            const auto blocks = [&] (int count, bool bypassed = false)
            {
                for (int b = 0; b < count; ++b)
                {
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (1); // let latency updates land
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < 256; ++i)
                            buf.setSample (ch, i, 0.3f * (rng.nextFloat() * 2.0f - 1.0f));
                    allocationSpyReset();
                    allocationSpyArm (1);
                    if (bypassed) proc.processBlockBypassed (buf, noMidi); else proc.processBlock (buf, noMidi);
                    allocationSpyArm (0);
                    heapCalls += allocationSpyCalls();
                }
            };
            blocks (100);
            for (int p = 0; p < proc.getNumPrograms(); ++p) { proc.setCurrentProgram (p); blocks (20); }
            for (int s = 0; s < VoxalistRack::numSlots; ++s)
                for (int m = 0; m < (int) MT::count; ++m) { proc.setSlotModuleType (s, (MT) m); blocks (3); }
            proc.setCurrentProgram (0);
            for (int round = 0; round < 40; ++round)
            {
                for (auto* param : proc.getParameters())
                {
                    if (auto* ranged = dynamic_cast<juce::AudioParameterFloat*> (param))
                        ranged->setValueNotifyingHost (rng.nextFloat());
                }
                blocks (2);
            }
            proc.setCurrentProgram (1);
            for (int s = 0; s < 6; ++s) { proc.moveSlotInRack (s, 7 - s); blocks (4); }
            for (int os : { 0, 2, 1, 2, 0, 1 }) { VoxalistPresets::setPlainValue (proc.getApvts(), "masterOversampling", (float) os); blocks (30); }
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 0.0f); blocks (30);
            VoxalistPresets::setPlainValue (proc.getApvts(), "masterPower", 1.0f); blocks (30);
            blocks (30, true);
            blocks (30);
        }
        check (spyWorks && heapCalls == 0, "Audio thread makes zero heap calls across switching, automation, moves, OS changes, bypass ("
                                           + juce::String (heapCalls) + " calls)");
    }
#endif

    std::cout << (failures == 0 ? "\nALL VOXALIST VALIDATIONS PASSED.\n"
                                : ("\nFAILURES: " + std::to_string (failures) + "\n"));
    return failures == 0 ? 0 : 1;
}
