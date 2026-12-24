#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cmath>

using namespace pulse;

//==============================================================================
PulseProcessor::PulseProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout()),
      presetManager (apvts, "Pulse", makeFactoryPresets())
{
    for (int v = 0; v < numVoices; ++v)
    {
        auto& vp = voicePtrs[(size_t) v];
        vp.tune  = apvts.getRawParameterValue (paramId (v, "tune"));
        vp.attack = apvts.getRawParameterValue (paramId (v, "attack"));
        vp.decay = apvts.getRawParameterValue (paramId (v, "decay"));
        vp.tone  = apvts.getRawParameterValue (paramId (v, "tone"));
        vp.snap  = apvts.getRawParameterValue (paramId (v, "snap"));
        vp.drive = apvts.getRawParameterValue (paramId (v, "drive"));
        vp.level = apvts.getRawParameterValue (paramId (v, "level"));
        vp.pan   = apvts.getRawParameterValue (paramId (v, "pan"));
        vp.wave  = apvts.getRawParameterValue (paramId (v, "wave"));
        vp.mute  = apvts.getRawParameterValue (paramId (v, "mute"));
        vp.solo  = apvts.getRawParameterValue (paramId (v, "solo"));
        uiTrigger[(size_t) v].store (0.0f);
        levels[(size_t) v].store (0.0f);
        hits[(size_t) v].store (0);
    }
    volumeParam  = apvts.getRawParameterValue ("volume");
    velSensParam = apvts.getRawParameterValue ("velsens");
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout PulseProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto pct = [] { return juce::AudioParameterFloatAttributes().withLabel ("%"); };

    for (int v = 0; v < numVoices; ++v)
    {
        const auto d = defaultParams (v);
        const juce::String name (voiceName (v));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (v, "tune"), 1 }, name + " Tune",
            juce::NormalisableRange<float> (-24.0f, 24.0f, 0.01f), d.tune,
            juce::AudioParameterFloatAttributes().withLabel ("st")));

        juce::NormalisableRange<float> attackRange (0.0f, 250.0f, 0.1f);
        attackRange.setSkewForCentre (25.0f);
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (v, "attack"), 1 }, name + " Attack", attackRange, d.attackMs,
            juce::AudioParameterFloatAttributes().withLabel ("ms")));

        juce::NormalisableRange<float> decayRange (10.0f, 4000.0f, 1.0f);
        decayRange.setSkewForCentre (300.0f);
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (v, "decay"), 1 }, name + " Decay", decayRange, d.decayMs,
            juce::AudioParameterFloatAttributes().withLabel ("ms")));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (v, "tone"), 1 }, name + " Tone",
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), d.tone * 100.0f, pct()));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (v, "snap"), 1 }, name + " Snap",
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), d.snap * 100.0f, pct()));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (v, "drive"), 1 }, name + " Drive",
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), d.drive * 100.0f, pct()));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (v, "level"), 1 }, name + " Level",
            juce::NormalisableRange<float> (-48.0f, 6.0f, 0.1f), d.levelDb,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (v, "pan"), 1 }, name + " Pan",
            juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), d.pan * 100.0f));

        juce::StringArray waves;
        for (int w = 0; w < numWaves; ++w)
            waves.add (waveName (w));
        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { paramId (v, "wave"), 1 }, name + " Wave", waves, d.wave));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { paramId (v, "mute"), 1 }, name + " Mute", false));
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { paramId (v, "solo"), 1 }, name + " Solo", false));
    }

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "volume", 1 }, "Volume",
        juce::NormalisableRange<float> (-36.0f, 6.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "velsens", 1 }, "Velocity",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 70.0f, pct()));

    return layout;
}

// Kits de fábrica. Valores reales: tune en semitonos, decay en ms, tone/snap/drive en %, level en dB,
// pan de -100 a 100. Lo que no se nombra queda como en "Init".
std::vector<casq::FactoryPreset> PulseProcessor::makeFactoryPresets()
{
    using Values = std::vector<std::pair<juce::String, float>>;

    struct V { int voice; float tune, decay, tone, snap, drive, level; };

    auto kit = [] (const juce::String& name, std::initializer_list<V> voices) -> casq::FactoryPreset
    {
        Values values;
        for (const auto& x : voices)
        {
            values.push_back ({ paramId (x.voice, "tune"),  x.tune });
            values.push_back ({ paramId (x.voice, "decay"), x.decay });
            values.push_back ({ paramId (x.voice, "tone"),  x.tone });
            values.push_back ({ paramId (x.voice, "snap"),  x.snap });
            values.push_back ({ paramId (x.voice, "drive"), x.drive });
            values.push_back ({ paramId (x.voice, "level"), x.level });
        }
        return { name, values };
    };

    return {
        kit ("Deep House", {
            { kick,      -2,  420, 45, 30, 10,  0 },
            { snare,      0,  180, 60, 30,  0, -6 },
            { clap,       0,  320, 55, 55,  0, -3 },
            { closedHat,  2,   55, 70, 35,  0, -9 },
            { openHat,    2,  380, 65, 20,  0, -10 },
            { lowTom,    -2,  450, 40, 20,  0, -6 },
            { highTom,   -2,  350, 40, 20,  0, -7 },
            { perc,       0,  180, 55, 30,  0, -10 } }),

        kit ("Classic 808", {
            { kick,      -3, 1200, 35, 20, 15,  0 },
            { snare,      0,  200, 45, 35,  0, -4 },
            { clap,       0,  300, 50, 45,  0, -4 },
            { closedHat,  0,   60, 55, 25,  0, -8 },
            { openHat,    0,  520, 55, 15,  0, -9 },
            { lowTom,     0,  600, 25, 10,  0, -4 },
            { highTom,    0,  450, 25, 10,  0, -5 },
            { perc,       0,  260, 45, 20,  0, -8 } }),

        kit ("Punchy 909", {
            { kick,       0,  380, 75, 55, 30,  0 },
            { snare,      2,  230, 70, 60, 15, -3 },
            { clap,       1,  260, 60, 40,  5, -4 },
            { closedHat,  3,   45, 80, 45,  0, -8 },
            { openHat,    3,  420, 75, 30,  0, -9 },
            { lowTom,     2,  380, 55, 35, 10, -4 },
            { highTom,    2,  300, 55, 35, 10, -5 },
            { perc,       2,  160, 65, 40,  0, -9 } }),

        kit ("Colour Bass", {
            { kick,       1,  520, 80, 70, 55,  0 },
            { snare,      3,  260, 75, 70, 40, -2 },
            { clap,       2,  300, 70, 60, 20, -3 },
            { closedHat,  4,   40, 85, 50,  0, -9 },
            { openHat,    4,  300, 80, 30,  0, -10 },
            { lowTom,     3,  350, 70, 50, 35, -5 },
            { highTom,    3,  280, 70, 50, 35, -6 },
            { perc,       5,  140, 80, 50, 10, -9 } }),

        kit ("Lo-Fi Dusty", {
            { kick,      -4,  350, 30, 15, 45, -1 },
            { snare,     -3,  170, 40, 20, 50, -4 },
            { clap,      -2,  240, 35, 35, 30, -5 },
            { closedHat, -3,   50, 35, 15, 20, -10 },
            { openHat,   -3,  320, 35, 10, 20, -11 },
            { lowTom,    -4,  400, 30, 10, 30, -5 },
            { highTom,   -4,  320, 30, 10, 30, -6 },
            { perc,      -3,  200, 35, 15, 25, -10 } }),

        kit ("Minimal Tight", {
            { kick,       0,  250, 60, 45, 20,  0 },
            { snare,      2,  120, 65, 45,  0, -5 },
            { clap,       2,  160, 65, 30,  0, -5 },
            { closedHat,  5,   30, 80, 40,  0, -9 },
            { openHat,    5,  220, 75, 25,  0, -11 },
            { lowTom,     3,  220, 50, 40,  0, -6 },
            { highTom,    3,  180, 50, 40,  0, -7 },
            { perc,       4,  110, 70, 45,  0, -9 } }),
    };
}

//==============================================================================
void PulseProcessor::prepareToPlay (double sampleRate, int)
{
    for (int v = 0; v < numVoices; ++v)
        engine.setParams (v, readVoiceParams (v));
    engine.prepare (sampleRate);
}

bool PulseProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

pulse::VoiceParams PulseProcessor::readVoiceParams (int v) const
{
    const auto& vp = voicePtrs[(size_t) v];
    VoiceParams p;
    p.tune    = vp.tune->load();
    p.attackMs = vp.attack->load();
    p.decayMs = vp.decay->load();
    p.tone    = vp.tone->load() * 0.01f;
    p.snap    = vp.snap->load() * 0.01f;
    p.drive   = vp.drive->load() * 0.01f;
    p.levelDb = vp.level->load();
    p.pan     = vp.pan->load() * 0.01f;
    p.wave    = juce::jlimit (0, numWaves - 1, (int) vp.wave->load());
    return p;
}

float PulseProcessor::velocityFor (int midiVelocity) const
{
    const float sens = juce::jlimit (0.0f, 1.0f, velSensParam->load() * 0.01f);
    const float v = juce::jlimit (0.0f, 1.0f, (float) midiVelocity / 127.0f);
    return 1.0f - sens + sens * v;
}

bool PulseProcessor::isMuted (int voice) const noexcept
{
    bool anySolo = false;
    for (const auto& vp : voicePtrs)
        anySolo = anySolo || vp.solo->load() > 0.5f;
    const auto& vp = voicePtrs[(size_t) voice];
    return anySolo ? vp.solo->load() < 0.5f : vp.mute->load() > 0.5f;
}

void PulseProcessor::triggerFromUi (int voice, float velocity)
{
    if (voice >= 0 && voice < numVoices)
        uiTrigger[(size_t) voice].store (juce::jlimit (0.01f, 1.0f, velocity));
}

//==============================================================================
void PulseProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    buffer.clear();
    if (numSamples == 0 || buffer.getNumChannels() == 0)
        return;

    for (int v = 0; v < numVoices; ++v)
        engine.setParams (v, readVoiceParams (v));
    // Mute / solo: si hay algún solo, solo se oyen los que tienen solo
    bool anySolo = false;
    for (const auto& vp : voicePtrs)
        anySolo = anySolo || vp.solo->load() > 0.5f;
    for (int v = 0; v < numVoices; ++v)
    {
        const auto& vp = voicePtrs[(size_t) v];
        engine.setAudible (v, anySolo ? vp.solo->load() > 0.5f : vp.mute->load() < 0.5f);
    }

    engine.setMasterGain (juce::Decibels::decibelsToGain (volumeParam->load(), -100.0f));

    auto hit = [this] (int v, float vel)
    {
        engine.trigger (v, vel);
        hits[(size_t) v].fetch_add (1, std::memory_order_relaxed);
    };

    // Pads tocados desde la interfaz
    for (int v = 0; v < numVoices; ++v)
    {
        const float vel = uiTrigger[(size_t) v].exchange (0.0f);
        if (vel > 0.0f)
            hit (v, velocityFor ((int) std::lround (vel * 127.0f)));
    }

    float* left  = buffer.getWritePointer (0);
    float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

    // Si la salida es mono, se renderiza a un buffer auxiliar para el canal derecho
    juce::HeapBlock<float> scratch;
    if (right == nullptr)
    {
        scratch.calloc ((size_t) numSamples);
        right = scratch.get();
    }

    int pos = 0;
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        const int at = juce::jlimit (0, numSamples, metadata.samplePosition);

        if (at > pos)
        {
            engine.render (left + pos, right + pos, at - pos);
            pos = at;
        }

        if (msg.isNoteOn())
        {
            const int v = voiceForNote (msg.getNoteNumber());
            if (v >= 0)
                hit (v, velocityFor (msg.getVelocity()));
        }
    }

    if (pos < numSamples)
        engine.render (left + pos, right + pos, numSamples - pos);

    if (buffer.getNumChannels() == 1)
        for (int i = 0; i < numSamples; ++i)
            left[i] = (left[i] + right[i]) * 0.5f;

    for (int v = 0; v < numVoices; ++v)
        levels[(size_t) v].store (engine.getMeter (v), std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* PulseProcessor::createEditor()
{
    return new PulseEditor (*this);
}

void PulseProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void PulseProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PulseProcessor();
}
