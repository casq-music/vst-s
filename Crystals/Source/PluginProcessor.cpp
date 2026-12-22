#include "PluginProcessor.h"
#include "CrystalsLink.h"
#include "PluginEditor.h"

#include <cmath>

namespace
{
    const char* const kRootNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    // Compensación de volumen de la señal resonada. Con decay largo los filtros son
    // más angostos y "capturan" menos energía de un sonido ancho, así que se sube un poco.
    // (Valores ajustados con ruido y con tonos; se pueden retocar a gusto.)
    inline float makeupFor (float decaySeconds)
    {
        return 1.2f * std::pow (decaySeconds / 0.8f, 0.20f);
    }
}

//==============================================================================
juce::StringArray CrystalsProcessor::getRootNames()
{
    juce::StringArray names;
    for (auto* n : kRootNames)
        names.add (n);
    return names;
}

juce::StringArray CrystalsProcessor::getScaleNames()
{
    juce::StringArray names;
    for (int i = 0; i < crystals::kNumScales; ++i)
        names.add (crystals::scaleName (i));
    return names;
}

//==============================================================================
CrystalsProcessor::CrystalsProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout()),
      presetManager (apvts, "Crystals", makeFactoryPresets())
{
    depthParam  = apvts.getRawParameterValue ("depth");
    decayParam  = apvts.getRawParameterValue ("decay");
    spreadParam = apvts.getRawParameterValue ("spread");
    shiftParam  = apvts.getRawParameterValue ("shift");
    driftParam  = apvts.getRawParameterValue ("drift");
    tiltParam   = apvts.getRawParameterValue ("tilt");
    lowParam    = apvts.getRawParameterValue ("low");
    highParam   = apvts.getRawParameterValue ("high");
    outParam    = apvts.getRawParameterValue ("out");
    rootParam   = apvts.getRawParameterValue ("root");
    scaleParam  = apvts.getRawParameterValue ("scale");
    typeParam   = apvts.getRawParameterValue ("type");
    midiParam   = apvts.getRawParameterValue ("midi");
    linkParam   = apvts.getRawParameterValue ("link");
    glideParam  = apvts.getRawParameterValue ("glide");
    startTimerHz (15);

    for (int i = 0; i < 12; ++i)
        noteParams[(size_t) i] = apvts.getRawParameterValue ("n" + juce::String (i));
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout CrystalsProcessor::createParameterLayout()
{
    using juce::ParameterID;
    using juce::NormalisableRange;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "depth", 1 }, "Depth",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 60.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    auto decayRange = NormalisableRange<float> (0.05f, 6.0f, 0.001f);
    decayRange.setSkewForCentre (0.8f);
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "decay", 1 }, "Decay", decayRange, 0.8f,
        juce::AudioParameterFloatAttributes().withLabel ("s")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "spread", 1 }, "Spread",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 35.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "shift", 1 }, "Shift",
        NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("st")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "drift", 1 }, "Drift",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 25.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    // Glide: al cambiar de notas, las nuevas se deslizan desde las anteriores (se comparte con Crystals Link)
    {
        NormalisableRange<float> r (0.0f, 2.0f, 0.001f);
        r.setSkewForCentre (0.25f);
        layout.add (std::make_unique<juce::AudioParameterFloat> (ParameterID { "glide", 1 }, "Glide", r, 0.0f));
    }

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "tilt", 1 }, "Tilt",
        NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        ParameterID { "low", 1 }, "Range Low", crystals::kMinNote, crystals::kMaxNote, 36));

    layout.add (std::make_unique<juce::AudioParameterInt> (
        ParameterID { "high", 1 }, "Range High", crystals::kMinNote, crystals::kMaxNote, 96));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "out", 1 }, "Output",
        NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        ParameterID { "root", 1 }, "Root", getRootNames(), 0));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        ParameterID { "scale", 1 }, "Scale", getScaleNames(), 3));      // 3 = Maj Pent

    {
        juce::StringArray types;
        for (int t = 0; t < (int) crystals::ResonanceType::count; ++t)
            types.add (crystals::resonanceTypeName (t));
        layout.add (std::make_unique<juce::AudioParameterChoice> (
            ParameterID { "type", 1 }, "Resonance Type", types, 0));        // 0 = Glass
    }

    layout.add (std::make_unique<juce::AudioParameterBool> (
        ParameterID { "midi", 1 }, "MIDI", false));

    // Canal de Crystals Link (las notas llegan desde una pista MIDI de Live)
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        ParameterID { "link", 1 }, "MIDI Link",
        juce::StringArray { "Link Off", "Link 1", "Link 2", "Link 3", "Link 4", "Link 5", "Link 6", "Link 7", "Link 8" }, 1));

    // Notas manuales (se usan cuando la escala es "Custom"). Por defecto: Do pentatónica mayor.
    const std::uint16_t defaultCustom = crystals::scaleMask (0, 3);
    for (int i = 0; i < 12; ++i)
        layout.add (std::make_unique<juce::AudioParameterBool> (
            ParameterID { "n" + juce::String (i), 1 },
            "Note " + juce::String (kRootNames[i]),
            ((defaultCustom >> i) & 1) != 0));

    return layout;
}

//==============================================================================
// Presets de fabrica. Valores reales: depth/spread/drift en %, decay en s, shift en semitonos,
// tilt en % (-100..100), low/high = nota MIDI, out en dB, root = 0 (C) .. 11 (B),
// scale = indice: 0 Chromatic, 1 Major, 2 Minor, 3 Maj Pent, 4 Min Pent, 5 Dorian, 6 Phrygian,
// 7 Lydian, 8 Mixolydian, 9 Harm Min, 10 Blues, 11 Whole Tone, 12 Root + 5th
std::vector<casq::FactoryPreset> CrystalsProcessor::makeFactoryPresets()
{
    return {
        { "Glass Pad",        { { "scale", 3 },  { "root", 0 }, { "depth", 70 },  { "decay", 2.5f },  { "spread", 60 }, { "drift", 35 }, { "tilt", -20 }, { "low", 48 }, { "high", 96 } } },
        { "Dark Minor Bed",   { { "scale", 2 },  { "root", 9 }, { "depth", 65 },  { "decay", 1.6f },  { "spread", 40 }, { "drift", 20 }, { "tilt", -60 }, { "low", 36 }, { "high", 84 } } },
        { "Colour Bass Stab", { { "type", 1 }, { "scale", 4 },  { "root", 5 }, { "depth", 55 },  { "decay", 0.35f }, { "spread", 25 }, { "drift", 10 }, { "tilt", -30 }, { "low", 36 }, { "high", 79 } } },
        { "Shimmer Fifths",   { { "scale", 12 }, { "root", 0 }, { "depth", 80 },  { "decay", 4.0f },  { "spread", 80 }, { "drift", 45 }, { "tilt", 40 },  { "low", 55 }, { "high", 103 } } },
        { "Metal Ring",       { { "type", 3 }, { "scale", 11 }, { "root", 2 }, { "depth", 100 }, { "decay", 1.2f },  { "spread", 10 }, { "drift", 0 },  { "tilt", 20 },  { "low", 48 }, { "high", 96 } } },
        { "Lydian Air",       { { "scale", 7 },  { "root", 7 }, { "depth", 60 },  { "decay", 3.0f },  { "spread", 70 }, { "drift", 30 }, { "tilt", 50 },  { "low", 60 }, { "high", 100 } } },
        { "Detuned Choir",    { { "type", 6 }, { "scale", 1 },  { "root", 0 }, { "depth", 75 },  { "decay", 2.0f },  { "spread", 100 },{ "drift", 80 }, { "tilt", 0 },   { "low", 48 }, { "high", 88 } } },
        { "Plucked Strings",  { { "type", 4 }, { "scale", 3 },  { "root", 0 }, { "depth", 70 },  { "decay", 1.5f },  { "spread", 40 }, { "drift", 15 }, { "tilt", -20 }, { "low", 40 }, { "high", 84 } } },
        { "Sub Weight",       { { "type", 5 }, { "scale", 4 },  { "root", 5 }, { "depth", 50 },  { "decay", 0.6f },  { "spread", 20 }, { "drift", 10 }, { "tilt", -40 }, { "low", 36 }, { "high", 72 } } },
        { "Hollow Square",    { { "type", 2 }, { "scale", 2 },  { "root", 9 }, { "depth", 65 },  { "decay", 1.2f },  { "spread", 50 }, { "drift", 20 }, { "tilt", -10 }, { "low", 45 }, { "high", 88 } } },
    };
}

//==============================================================================
std::uint16_t CrystalsProcessor::getScaleMask() const noexcept
{
    const int scaleIndex = (int) scaleParam->load();

    if (scaleIndex == crystals::kCustomScaleIndex)
    {
        std::uint16_t mask = 0;
        for (int i = 0; i < 12; ++i)
            if (noteParams[(size_t) i]->load() > 0.5f)
                mask = (std::uint16_t) (mask | (1u << i));
        return mask;
    }

    return crystals::scaleMask ((int) rootParam->load(), scaleIndex);
}

std::uint16_t CrystalsProcessor::getEffectiveMask() const noexcept
{
    if (midiParam->load() > 0.5f)
    {
        const auto latched = latchedMask.load();
        if (latched != 0)
            return latched;         // las notas MIDI mandan
    }

    return getScaleMask();
}

void CrystalsProcessor::setCustomMask (std::uint16_t mask)
{
    for (int i = 0; i < 12; ++i)
        if (auto* p = apvts.getParameter ("n" + juce::String (i)))
            p->setValueNotifyingHost (((mask >> i) & 1) != 0 ? 1.0f : 0.0f);

    if (auto* p = apvts.getParameter ("scale"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) crystals::kCustomScaleIndex));
}

double CrystalsProcessor::getTailLengthSeconds() const
{
    return decayParam != nullptr ? (double) decayParam->load() : 0.0;
}

//==============================================================================
void CrystalsProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    bank.prepare (sampleRate);
    wetBuffer.setSize (2, juce::jmax (1, samplesPerBlock));

    depthSmoothed.reset (sampleRate, 0.03);
    outGainSmoothed.reset (sampleRate, 0.03);
    makeupSmoothed.reset (sampleRate, 0.10);

    depthSmoothed.setCurrentAndTargetValue (depthParam->load() / 100.0f);
    outGainSmoothed.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outParam->load()));
    makeupSmoothed.setCurrentAndTargetValue (makeupFor (decayParam->load()));
}

bool CrystalsProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return out == layouts.getMainInputChannelSet();
}

//==============================================================================
// Mantiene el glide igual que el de Crystals Link (si se usa el modo MIDI con Link)
void CrystalsProcessor::timerCallback()
{
    const int linkIndex = midiParam->load() > 0.5f ? (int) linkParam->load() : 0;
    auto* link = casq::CrystalsLink::instance().channel (linkIndex);
    if (link == nullptr)
    {
        glideSyncChannel = -1;
        return;
    }
    if (linkIndex != glideSyncChannel)
    {
        glideSync = {};
        glideSyncChannel = linkIndex;
    }
    const float v = glideSync.update (*link, glideParam->load(), casq::CrystalsLink::isRecent (link->senderBeat.load()));
    if (v >= 0.0f)
        if (auto* p = apvts.getParameter ("glide"))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
}

bool CrystalsProcessor::isLinkSending() const noexcept
{
    if (auto* link = casq::CrystalsLink::instance().channel ((int) linkParam->load()))
        return casq::CrystalsLink::isRecent (link->senderBeat.load());
    return false;
}

void CrystalsProcessor::handleMidi (const juce::MidiBuffer& midi)
{
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();

        if (msg.isNoteOn())
            heldNotes[(size_t) msg.getNoteNumber()] = true;
        else if (msg.isNoteOff())
            heldNotes[(size_t) msg.getNoteNumber()] = false;
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            heldNotes.fill (false);
    }

    std::uint16_t held = 0;
    for (int n = 0; n < 128; ++n)
        if (heldNotes[(size_t) n])
            held = (std::uint16_t) (held | (1u << (n % 12)));

    // Se conserva la última tanda de notas aunque se suelten las teclas
    if (held != 0)
        latchedMask.store (held);
}

void CrystalsProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numCh = juce::jmin (buffer.getNumChannels(), 2);

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    handleMidi (midi);

    // Notas desde Crystals Link (instrumento en una pista MIDI)
    if (midiParam->load() > 0.5f)
    {
        const int linkIndex = (int) linkParam->load();
        if (auto* link = casq::CrystalsLink::instance().channel (linkIndex))
        {
            link->listenerBeat.store (casq::CrystalsLink::nowMs(), std::memory_order_relaxed);
            const auto seq = link->sequence.load (std::memory_order_acquire);
            if (seq != lastLinkSequence)
            {
                lastLinkSequence = seq;
                const auto mask = (std::uint16_t) (link->latched.load (std::memory_order_relaxed) & 0x0FFFu);
                if (mask != 0)
                    latchedMask.store (mask);
            }
        }
    }

    if (numCh == 0 || numSamples == 0)
        return;

    // ---- Parámetros -> motor DSP
    crystals::BankParams bp;
    bp.noteMask        = getEffectiveMask();
    bp.lowNote         = (int) lowParam->load();
    bp.highNote        = (int) highParam->load();
    bp.decaySeconds    = decayParam->load();
    bp.shiftSemitones  = shiftParam->load();
    bp.drift           = driftParam->load() / 100.0f;
    bp.glideSeconds    = glideParam->load();
    bp.spread          = spreadParam->load() / 100.0f;
    bp.tiltDbPerOctave = tiltParam->load() / 100.0f * 4.5f;
    bp.type            = (int) typeParam->load();
    bank.setParams (bp);

    // ---- Señal resonada (solo "wet") en un búfer aparte
    wetBuffer.setSize (numCh, numSamples, false, false, true);
    bank.process (buffer.getArrayOfReadPointers(), wetBuffer.getArrayOfWritePointers(), numCh, numSamples);

    // ---- Mezcla: dry/wet de potencia constante + volumen de salida
    depthSmoothed.setTargetValue (depthParam->load() / 100.0f);
    outGainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (outParam->load()));
    makeupSmoothed.setTargetValue (makeupFor (decayParam->load()));

    float* dry[2] = { nullptr, nullptr };
    const float* wet[2] = { nullptr, nullptr };
    for (int ch = 0; ch < numCh; ++ch)
    {
        dry[ch] = buffer.getWritePointer (ch);
        wet[ch] = wetBuffer.getReadPointer (ch);
    }

    constexpr float halfPi = juce::MathConstants<float>::halfPi;

    for (int i = 0; i < numSamples; ++i)
    {
        const float depth = depthSmoothed.getNextValue();
        const float dryGain = std::cos (depth * halfPi);
        const float wetGain = std::sin (depth * halfPi) * makeupSmoothed.getNextValue();
        const float outGain = outGainSmoothed.getNextValue();

        for (int ch = 0; ch < numCh; ++ch)
            dry[ch][i] = (dry[ch][i] * dryGain + wet[ch][i] * wetGain) * outGain;
    }
}

//==============================================================================
juce::AudioProcessorEditor* CrystalsProcessor::createEditor()
{
    return new CrystalsEditor (*this);
}

void CrystalsProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void CrystalsProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CrystalsProcessor();
}
