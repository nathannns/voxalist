// Voxalist's copy of Threadline's Tools/TimeFX/host/TimeFXHost.cpp (offline AU host) plus a sidechain:
// --key key.wav feeds the plugin's second input bus (Vocal Rider's music key); --buses lists its buses.
// Same output contract as TimeFXHost, so comp_probe.py parses both alike.
//
//   KeyHost <type,sub,manu> [--state f] [--set "Name=v"]... [--at "sec:Name=v"]...
//           [--list] [--buses] [--dumpstate f] [--in in.wav --out out.wav] [--key key.wav] [--block N] [--settle ms]
//
// --settle runs the message loop that long before and after loading the state: plugins that
// finish initialising asynchronously (AmpliTube) otherwise overwrite a state set straight away.
// --set / --at take the parameter's own text ("375 ms", "On", "0.5"), or "#0.25" for a raw
// normalised value (for plugins whose text parsing ignores their own display units).
// The output is stereo 32-bit float, the input's length and rate.
//
// Built as TimeFXLocal (TIMEFX_LOCAL, a target of the plugin's own CMakeLists) it runs the
// working tree's Threadline processor in-process instead of an installed AU: the first
// argument is then ignored ("local"), so a fix can be measured before it is installed.
#include <JuceHeader.h>
#include <cstdio>

namespace
{
    juce::AudioProcessorParameter* findParam (juce::AudioProcessor& p, const juce::String& name)
    {
        for (auto* q : p.getParameters())
            if (q->getName (200) == name)
                return q;
        return nullptr;
    }

    bool setParam (juce::AudioProcessor& p, const juce::String& assignment, bool quiet)
    {
        const auto name = assignment.upToFirstOccurrenceOf ("=", false, false).trim();
        const auto text = assignment.fromFirstOccurrenceOf ("=", false, false).trim();
        auto* q = findParam (p, name);
        if (q == nullptr) { std::fprintf (stderr, "no parameter '%s'\n", name.toRawUTF8()); return false; }
        q->setValueNotifyingHost (text.startsWith ("#") ? text.substring (1).getFloatValue() : q->getValueForText (text));
        if (! quiet) std::printf ("set %s = %s\n", name.toRawUTF8(), q->getCurrentValueAsText().toRawUTF8());
        return true;
    }

    struct Move { juce::int64 sample; juce::String assignment; };
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (argv[i]);
    if (args.isEmpty()) { std::fprintf (stderr, "usage: TimeFXHost type,sub,manu [options]\n"); return 2; }

    auto opt = [&] (const char* key) { const auto i = args.indexOf (key); return i >= 0 && i + 1 < args.size() ? args[i + 1] : juce::String(); };
    const auto inPath = opt ("--in"), outPath = opt ("--out"), statePath = opt ("--state"), dumpPath = opt ("--dumpstate");
    const int block = opt ("--block").isNotEmpty() ? opt ("--block").getIntValue() : 64;
    const int settleMs = opt ("--settle").getIntValue();
    auto settle = [settleMs] { if (settleMs > 0) juce::MessageManager::getInstance()->runDispatchLoopUntil (settleMs); };

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader;
    double sr = 48000.0;
    if (inPath.isNotEmpty())
    {
        reader.reset (formats.createReaderFor (juce::File (inPath)));
        if (reader == nullptr) { std::fprintf (stderr, "cannot read input\n"); return 1; }
        sr = reader->sampleRate;
    }

    std::unique_ptr<juce::AudioProcessor> plugin;
    juce::AudioUnitPluginFormatHeadless au;
    juce::OwnedArray<juce::PluginDescription> types;
    au.findAllTypesForFile (types, "AudioUnit:" + args[0]);
    if (types.isEmpty()) { std::fprintf (stderr, "not found\n"); return 1; }

    juce::String error;
    bool done = false;
    au.createPluginInstanceAsync (*types[0], sr, block, [&] (std::unique_ptr<juce::AudioPluginInstance> p, const juce::String& e)
                                  { plugin = std::move (p); error = e; done = true; });
    while (! done) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    if (plugin == nullptr) { std::fprintf (stderr, "load failed: %s\n", error.toRawUTF8()); return 1; }

    const auto keyPath = opt ("--key");
    std::unique_ptr<juce::AudioFormatReader> keyReader;
    if (keyPath.isNotEmpty() && (keyReader.reset (formats.createReaderFor (juce::File (keyPath))), keyReader == nullptr))
        { std::fprintf (stderr, "cannot read key\n"); return 1; }

    // Stereo in/out when the plugin takes it, else mono in / stereo out, else its default; with --key a second
    // (stereo, else mono) input bus.
    bool laidOut = false;
    for (auto ins : { juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono() })
    {
        for (auto key : { juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono() })
        {
            juce::AudioProcessor::BusesLayout l;
            l.inputBuses.add (ins);
            if (keyReader != nullptr)
            {
                for (int b = 1; b < plugin->getBusCount (true); ++b) l.inputBuses.add (key);
                if (plugin->getBusCount (true) < 2) { std::fprintf (stderr, "no sidechain bus\n"); return 1; }
            }
            l.outputBuses.add (juce::AudioChannelSet::stereo());
            for (int b = 1; b < plugin->getBusCount (false); ++b) l.outputBuses.add (juce::AudioChannelSet::disabled());
            if (plugin->setBusesLayout (l)) { laidOut = true; break; }
            if (keyReader == nullptr) break;
        }
        if (laidOut) break;
    }
    if (keyReader != nullptr && ! laidOut) { std::fprintf (stderr, "sidechain layout refused\n"); return 1; }

    if (args.contains ("--buses"))
        for (auto isInput : { true, false })
            for (int b = 0; b < plugin->getBusCount (isInput); ++b)
                if (auto* bus = plugin->getBus (isInput, b))
                    std::printf ("  %s bus %d '%s': %d ch%s\n", isInput ? "in" : "out", b, bus->getName().toRawUTF8(),
                                 bus->getNumberOfChannels(), bus->isEnabled() ? "" : " (disabled)");

    settle();
    if (statePath.isNotEmpty())
    {
        juce::MemoryBlock mb;
        juce::File (statePath).loadFileAsData (mb);
        plugin->setStateInformation (mb.getData(), (int) mb.getSize());
        settle();
    }

    std::vector<Move> moves;
    for (int i = 0; i + 1 < args.size(); ++i)
    {
        if (args[i] == "--set" && ! setParam (*plugin, args[i + 1], false)) return 1;
        if (args[i] == "--at")
            moves.push_back ({ (juce::int64) std::llround (args[i + 1].upToFirstOccurrenceOf (":", false, false).getDoubleValue() * sr),
                               args[i + 1].fromFirstOccurrenceOf (":", false, false) });
    }
    std::stable_sort (moves.begin(), moves.end(), [] (auto& a, auto& b) { return a.sample < b.sample; });

    if (args.contains ("--list"))
        for (auto* q : plugin->getParameters())
            std::printf ("  %s = %s\n", q->getName (200).toRawUTF8(), q->getCurrentValueAsText().toRawUTF8());

    if (reader != nullptr)
    {
        const int nIn = plugin->getTotalNumInputChannels(), nOut = plugin->getTotalNumOutputChannels();
        const int nMain = plugin->getChannelCountOfBus (true, 0);
        const int nCh = juce::jmax (nIn, nOut, 2);
        const auto len = reader->lengthInSamples;
        juce::AudioBuffer<float> in ((int) reader->numChannels, (int) len), out (2, (int) len), buf (nCh, block), key;
        reader->read (&in, 0, (int) len, 0, true, true);
        if (keyReader != nullptr)
        {
            key.setSize ((int) keyReader->numChannels, (int) len);
            key.clear();
            keyReader->read (&key, 0, (int) juce::jmin ((juce::int64) len, keyReader->lengthInSamples), 0, true, true);
        }
        plugin->setNonRealtime (true);
        plugin->setRateAndBufferSizeDetails (sr, block);
        plugin->prepareToPlay (sr, block);
        std::printf ("io %d in / %d out, latency %d\n", nIn, nOut, plugin->getLatencySamples());
        juce::MidiBuffer midi;
        size_t next = 0;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (juce::int64 pos = 0; pos < len; pos += block)
        {
            const int n = (int) juce::jmin ((juce::int64) block, len - pos);
            while (next < moves.size() && moves[next].sample <= pos)
                setParam (*plugin, moves[next++].assignment, true);
            buf.setSize (nCh, n, false, false, true);
            buf.clear();
            for (int c = 0; c < nMain; ++c)
                buf.copyFrom (c, 0, in, juce::jmin (c, in.getNumChannels() - 1), (int) pos, n);
            if (keyReader != nullptr)
                for (int c = 0; c < plugin->getChannelCountOfBus (true, 1); ++c)
                    buf.copyFrom (plugin->getChannelIndexInProcessBlockBuffer (true, 1, c), 0, key, juce::jmin (c, key.getNumChannels() - 1), (int) pos, n);
            midi.clear();
            plugin->processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                out.copyFrom (c, (int) pos, buf, juce::jmin (c, nOut - 1), 0, n);
        }
        plugin->releaseResources();
        std::printf ("cpu %.2f%% of real time\n", 100.0 * (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0 / (len / sr));

        juce::File f (outPath);
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions{}
                                                        .withSampleRate (sr).withNumChannels (2).withBitsPerSample (32)
                                                        .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)));
        if (w == nullptr || ! w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples())) { std::fprintf (stderr, "cannot write output\n"); return 1; }
    }

    if (dumpPath.isNotEmpty())
    {
        juce::MemoryBlock mb;
        plugin->getStateInformation (mb);
        juce::File (dumpPath).replaceWithData (mb.getData(), mb.getSize());
    }
    plugin.reset();
    return 0;
}
