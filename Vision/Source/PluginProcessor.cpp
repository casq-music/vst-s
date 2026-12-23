#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const char kStateMagic[4] = { 'V', 'S', 'N', '1' };

    juce::StringArray sa (std::initializer_list<const char*> items)
    {
        juce::StringArray a;
        for (auto* s : items) a.add (s);
        return a;
    }
}

//==============================================================================
const juce::StringArray& VisionProcessor::moduleNames()
{
    static const juce::StringArray names { "Spectrum", "Spectrogram", "Vectorscope", "Loudness", "Meters",
                                           "Oscilloscope", "Stereo Bands", "Notes", "Visualizer" };
    return names;
}

juce::String VisionProcessor::moduleParamID (int index) { return "show" + juce::String (index); }

juce::AudioProcessorValueTreeState::ParameterLayout VisionProcessor::createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto choice = [&p] (const char* id, const char* name, juce::StringArray items, int def)
    {
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def));
    };
    auto toggle = [&p] (const String& id, const String& name, bool def)
    {
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };

    // General
    choice ("quality", "Quality", sa ({ "Low", "Medium", "High", "Ultra" }), 2);
    {
        StringArray soloItems { "None" };
        soloItems.addArray (moduleNames());
        choice ("solo", "Solo Module", soloItems, 0);
    }
    const bool defaults[9] { true, true, true, true, true, false, false, false, false };
    for (int i = 0; i < 9; ++i)
        toggle (moduleParamID (i), "Show " + moduleNames()[i], defaults[i]);

    // Spectrum
    choice ("specChannel",  "Spectrum Channel",  sa ({ "L+R", "Left", "Right", "Mid", "Side", "L / R", "M / S" }), 0);
    choice ("specMode",     "Spectrum Mode",     sa ({ "Peak", "RMS" }), 0);
    choice ("specSlope",    "Spectrum Slope",    sa ({ "0 dB/oct", "3 dB/oct", "4.5 dB/oct" }), 0);
    choice ("specResponse", "Spectrum Response", sa ({ "Fast", "Medium", "Slow" }), 1);
    choice ("specRange",    "Spectrum Range",    sa ({ "60 dB", "80 dB", "100 dB", "120 dB" }), 1);
    toggle ("specHold",     "Spectrum Peak Hold", true);

    // Spectrogram
    choice ("sgDetail", "Spectrogram Detail", sa ({ "Auto", "1024", "2048", "4096", "8192", "16384" }), 0);
    choice ("sgSpeed",  "Spectrogram Speed",  sa ({ "Slow", "Medium", "Fast", "Very Fast" }), 1);
    choice ("sgRange",  "Spectrogram Range",  sa ({ "60 dB", "80 dB", "100 dB", "120 dB" }), 1);
    choice ("sgScale",  "Spectrogram Scale",  sa ({ "Log", "Linear" }), 0);
    choice ("sgColors", "Spectrogram Colors", sa ({ "CASQ Heat", "CASQ Spectrum", "Mono" }), 0);
    choice ("sgMode",   "Spectrogram Mode",   sa ({ "Peak", "RMS" }), 0);

    // Vectorscope
    choice ("vsMode",  "Vectorscope Mode",  sa ({ "Lissajous", "Polar" }), 0);
    choice ("vsTrail", "Vectorscope Trail", sa ({ "Off", "Short", "Long" }), 1);
    toggle ("vsAuto",  "Vectorscope Auto Gain", false);
    choice ("vsDots",   "Vectorscope Dot Size",   sa ({ "Small", "Medium", "Large" }), 1);
    choice ("vsBright", "Vectorscope Brightness", sa ({ "Normal", "Bright", "Max" }), 1);

    // Loudness
    choice ("ldTarget",  "Loudness Target",  sa ({ "Streaming -14", "Apple Music -16", "Club -9", "Loud -7", "Broadcast -23" }), 0);
    choice ("ldHistory", "Loudness History", sa ({ "30 s", "1 min", "5 min" }), 1);
    toggle ("ldAutoReset", "Loudness Reset On Play", true);

    // Meters
    choice ("mtMode",  "Meters Mode",  sa ({ "Peak", "RMS", "Peak + RMS" }), 2);
    choice ("mtRange", "Meters Range", sa ({ "48 dB", "60 dB", "72 dB" }), 1);

    // Oscilloscope
    choice ("scWindow",  "Scope Window",  sa ({ "10 ms", "20 ms", "50 ms", "200 ms", "1 s", "4 s" }), 2);
    choice ("scChannel", "Scope Channel", sa ({ "L / R", "Mid", "Side", "M / S" }), 0);
    choice ("scMode",    "Scope Mode",    sa ({ "Peak", "RMS" }), 0);
    toggle ("scTrigger", "Scope Trigger", true);

    // Stereo Bands
    choice ("sbBands", "Stereo Bands", sa ({ "12", "24", "48" }), 1);

    // Notes
    choice ("ntRef", "Notes Reference", sa ({ "A4 = 432", "A4 = 438", "A4 = 440", "A4 = 442", "A4 = 444" }), 2);

    // Visualizer
    choice ("vzScene",  "Visualizer Scene",  sa ({ "Random", "Starburst", "Tunnel", "Ribbons", "Kaleidoscope", "Fountain" }), 0);
    choice ("vzChange", "Visualizer Change (Random)", sa ({ "Every 15 s", "Every 30 s", "Every 60 s", "On Drops", "Never (keep this one)" }), 1);

    return { p.begin(), p.end() };
}

std::vector<casq::FactoryPreset> VisionProcessor::makeFactoryPresets()
{
    // Solo cambia lo que se indica; el resto queda en su valor por defecto
    auto modules = [] (std::initializer_list<int> on)
    {
        std::vector<std::pair<juce::String, float>> v;
        for (int i = 0; i < 9; ++i)
            v.push_back ({ moduleParamID (i), std::find (on.begin(), on.end(), i) != on.end() ? 1.0f : 0.0f });
        v.push_back ({ "solo", 0.0f });
        return v;
    };
    auto with = [] (std::vector<std::pair<juce::String, float>> base, std::vector<std::pair<juce::String, float>> extra)
    {
        base.insert (base.end(), extra.begin(), extra.end());
        return base;
    };

    // índices: 0 Spectrum, 1 Spectrogram, 2 Vectorscope, 3 Loudness, 4 Meters, 5 Scope, 6 Stereo Bands, 7 Notes, 8 Visualizer
    return {
        { "Full View",         modules ({ 0, 1, 2, 3, 4, 5, 6, 7, 8 }) },
        { "Mixing",            with (modules ({ 0, 1, 2, 3, 4 }), { { "specMode", 0 }, { "specResponse", 1 } }) },
        { "Mastering",         with (modules ({ 0, 2, 3, 4, 6 }), { { "specMode", 1 }, { "specResponse", 2 }, { "mtMode", 2 },
                                                                    { "ldHistory", 2 } }) },
        { "Low End",           with (modules ({ 0, 5, 6, 7 }), { { "specMode", 0 }, { "specChannel", 0 }, { "scWindow", 2 },
                                                                 { "scTrigger", 1 } }) },
        { "Stereo",            with (modules ({ 0, 2, 4, 6 }), { { "specChannel", 6 }, { "vsTrail", 2 } }) },
        { "Spectrogram Focus", with (modules ({ 1 }), { { "quality", 3 }, { "sgDetail", 4 }, { "sgSpeed", 2 } }) },
        { "Minimal",           with (modules ({ 0, 4 }), { { "quality", 0 } }) },
        { "Party",             with (modules ({ 8 }), { { "vzScene", 0 }, { "vzChange", 3 } }) },
    };
}

//==============================================================================
VisionProcessor::VisionProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VisionState", createParameterLayout()),
      presetManager (apvts, "Vision", makeFactoryPresets())
{
    ringL.assign ((size_t) kRingSize, 0.0f);
    ringR.assign ((size_t) kRingSize, 0.0f);
    autoResetParam = apvts.getRawParameterValue ("ldAutoReset");
}

bool VisionProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void VisionProcessor::prepareToPlay (double sampleRate, int)
{
    rate.store (sampleRate);
    meter.prepare (sampleRate);
    loudness.resets.fetch_add (1);
}

void VisionProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int chans = juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels());
    if (chans == 0 || n == 0)
        return;

    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, n);

    const float* l = buffer.getReadPointer (0);
    const float* r = chans > 1 ? buffer.getReadPointer (1) : nullptr;

    // Reinicio del loudness: pedido desde la interfaz, o al empezar a reproducir
    bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            playing = pos->getIsPlaying();
    if ((playing && ! wasPlaying && autoResetParam->load() > 0.5f) || resetRequested.exchange (false))
    {
        meter.reset();
        loudness.resets.fetch_add (1);
    }
    wasPlaying = playing;

    // Copia al búfer circular
    const uint64_t w = written.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        const size_t idx = (size_t) ((w + (uint64_t) i) & (kRingSize - 1));
        ringL[idx] = l[i];
        ringR[idx] = r != nullptr ? r[i] : l[i];
    }
    written.store (w + (uint64_t) n, std::memory_order_release);

    // Loudness y true peak
    meter.process (l, r, n);
    loudness.momentary.store (meter.momentary());
    loudness.shortTerm.store (meter.shortTerm());
    loudness.integrated.store (meter.integrated());
    loudness.range.store (meter.range());
    loudness.truePeakMax.store (meter.truePeakMaxDb());
    for (int c = 0; c < 2; ++c)
    {
        const float tp = meter.takeRecentTruePeak (c);
        float prev = loudness.recentTp[c].load();
        while (tp > prev && ! loudness.recentTp[c].compare_exchange_weak (prev, tp)) {}
    }
}

//==============================================================================
juce::AudioProcessorEditor* VisionProcessor::createEditor() { return new VisionEditor (*this); }

void VisionProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    juce::MemoryOutputStream out (destData, false);
    out.write (kStateMagic, 4);
    state.writeToStream (out);
}

void VisionProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (sizeInBytes < 4 || std::memcmp (data, kStateMagic, 4) != 0)
        return;
    auto state = juce::ValueTree::readFromData (static_cast<const char*> (data) + 4, (size_t) sizeInBytes - 4);
    if (state.isValid() && state.hasType (apvts.state.getType()))
        apvts.replaceState (state);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VisionProcessor(); }
