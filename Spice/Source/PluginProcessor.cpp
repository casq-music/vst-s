#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cmath>

namespace
{
    constexpr int kOversamplingPower = 3;      // 2^3 = 8x (+ ADAA: aliasing muy bajo aun con mucho Drive)
    constexpr int kToneUpdateInterval = 16;    // muestras entre recalculos de los filtros de tono
}

//==============================================================================
SpiceProcessor::SpiceProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout()),
      presetManager (apvts, "Spice", makeFactoryPresets())
{
    driveParam  = apvts.getRawParameterValue ("drive");
    outputParam = apvts.getRawParameterValue ("output");
    mixParam    = apvts.getRawParameterValue ("mix");
    typeParam   = apvts.getRawParameterValue ("type");
    lowParam    = apvts.getRawParameterValue ("low");
    highParam   = apvts.getRawParameterValue ("high");
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout SpiceProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "drive", 1 }, "Drive",
        juce::NormalisableRange<float> (0.0f, 36.0f, 0.1f), 12.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "output", 1 }, "Output",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), -6.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "mix", 1 }, "Mix",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    juce::StringArray curves;
    for (int i = 0; i < (int) spice::Curve::count; ++i)
        curves.add (spice::curveName (i));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "type", 1 }, "Curve", curves, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "low", 1 }, "Low",
        juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "high", 1 }, "High",
        juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    return layout;
}

// Valores reales: drive/output/low/high en dB, mix en %, type = indice de la curva
// (0 Soft, 1 Hard, 2 Tube, 3 Tape, 4 Fuzz, 5 Fold)
std::vector<casq::FactoryPreset> SpiceProcessor::makeFactoryPresets()
{
    return {
        { "Warm Tape",       { { "type", 3 }, { "drive",  9 }, { "mix", 100 }, { "output", -3 },  { "low",  2 },   { "high", -2 } } },
        { "Tube Glow",       { { "type", 2 }, { "drive", 12 }, { "mix",  70 }, { "output", -4 },  { "low",  1 },   { "high", 1.5f } } },
        { "Hard Edge",       { { "type", 1 }, { "drive", 18 }, { "mix", 100 }, { "output", -10 }, { "low",  0 },   { "high", -3 } } },
        { "Fuzz Bass",       { { "type", 4 }, { "drive", 24 }, { "mix",  85 }, { "output", -12 }, { "low",  4 },   { "high", -4 } } },
        { "Wavefold Grit",   { { "type", 5 }, { "drive", 14 }, { "mix",  60 }, { "output", -6 },  { "low",  0 },   { "high",  2 } } },
        { "Parallel Crunch", { { "type", 0 }, { "drive", 28 }, { "mix",  35 }, { "output", -3 },  { "low",  0 },   { "high",  3 } } },
        { "Subtle Warmth",   { { "type", 0 }, { "drive",  6 }, { "mix", 100 }, { "output", -2 },  { "low",  1.5f },{ "high", -1 } } },
    };
}

//==============================================================================
void SpiceProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    baseSampleRate = sampleRate;

    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
        2, kOversamplingPower, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    oversampling->initProcessing ((size_t) juce::jmax (1, samplesPerBlock));
    setLatencySamples ((int) std::lround (oversampling->getLatencyInSamples()));

    const double osRate = sampleRate * (double) (1 << kOversamplingPower);

    driveGain.reset  (osRate, 0.05);
    outputGain.reset (osRate, 0.05);
    mixAmount.reset  (osRate, 0.05);
    driveGain.setCurrentAndTargetValue  (juce::Decibels::decibelsToGain (driveParam->load()));
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));
    mixAmount.setCurrentAndTargetValue  (mixParam->load() / 100.0f);

    lowDb.reset (sampleRate, 0.05);
    highDb.reset (sampleRate, 0.05);
    lowDb.setCurrentAndTargetValue (lowParam->load());
    highDb.setCurrentAndTargetValue (highParam->load());

    for (int ch = 0; ch < 2; ++ch)
    {
        lowShelf[(size_t) ch].setup (spice::Shelf::Type::low, sampleRate, lowShelfHz, lowDb.getCurrentValue());
        highShelf[(size_t) ch].setup (spice::Shelf::Type::high, sampleRate, highShelfHz, highDb.getCurrentValue());
        lowShelf[(size_t) ch].reset();
        highShelf[(size_t) ch].reset();
        dcBlock[(size_t) ch].setup (sampleRate);
        dcBlock[(size_t) ch].reset();
    }

    currentCurve = previousCurve = (spice::Curve) (int) typeParam->load();
    curveFadeLength = juce::jmax (1, (int) (osRate * 0.02));
    adaaPrev = { 0.0f, 0.0f };
    dryPrev = { 0.0f, 0.0f };
    curveFadeLeft = 0;

    inputLevel.store (0.0f);
}

bool SpiceProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return out == layouts.getMainInputChannelSet();
}

//==============================================================================
void SpiceProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (buffer.getNumChannels(), 2);
    if (numSamples == 0 || numChannels == 0 || oversampling == nullptr)
        return;

    // ---- Medidor de entrada (pico del bloque, con caída de ~300 ms)
    float peak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        peak = juce::jmax (peak, buffer.getMagnitude (ch, 0, numSamples));
    const float release = std::exp (-(float) numSamples / (float) (0.3 * baseSampleRate + 1.0));
    inputLevel.store (juce::jmax (peak, inputLevel.load (std::memory_order_relaxed) * release),
                      std::memory_order_relaxed);

    // ---- Parámetros
    driveGain.setTargetValue  (juce::Decibels::decibelsToGain (driveParam->load()));
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));
    mixAmount.setTargetValue  (mixParam->load() / 100.0f);

    const auto requested = (spice::Curve) juce::jlimit (0, (int) spice::Curve::count - 1, (int) typeParam->load());
    if (requested != currentCurve)
    {
        previousCurve = currentCurve;
        currentCurve = requested;
        curveFadeLeft = curveFadeLength;
    }

    // ---- Saturación a 4x
    juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numChannels, (size_t) numSamples);
    auto os = oversampling->processSamplesUp (block);
    const int osSamples = (int) os.getNumSamples();

    for (int i = 0; i < osSamples; ++i)
    {
        const float drive = driveGain.getNextValue();
        const float out   = outputGain.getNextValue();
        const float mix   = mixAmount.getNextValue();

        float fade = 0.0f;                         // 0 = solo la curva nueva
        if (curveFadeLeft > 0)
        {
            fade = (float) curveFadeLeft / (float) curveFadeLength;
            --curveFadeLeft;
        }

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float x = os.getSample (ch, i) * drive;
            float& xp = adaaPrev[(size_t) ch];
            const float dryIn = os.getSample (ch, i);
            float& dp = dryPrev[(size_t) ch];
            const float dry = 0.5f * (dryIn + dp);          // mismo medio paso que el ADAA: quedan alineadas
            dp = dryIn;

            float wet = spice::shapeAdaa (currentCurve, x, xp);
            if (fade > 0.0f)
                wet = wet * (1.0f - fade) + spice::shapeAdaa (previousCurve, x, xp) * fade;
            xp = x;

            os.setSample (ch, i, (dry * (1.0f - mix) + wet * mix) * out);
        }
    }

    oversampling->processSamplesDown (block);

    // ---- Quitar DC y tono (a la frecuencia normal)
    lowDb.setTargetValue (lowParam->load());
    highDb.setTargetValue (highParam->load());

    for (int start = 0; start < numSamples; start += kToneUpdateInterval)
    {
        const int n = juce::jmin (kToneUpdateInterval, numSamples - start);

        const float lo = lowDb.skip (n);
        const float hi = highDb.skip (n);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            lowShelf[(size_t) ch].setup (spice::Shelf::Type::low, baseSampleRate, lowShelfHz, lo);
            highShelf[(size_t) ch].setup (spice::Shelf::Type::high, baseSampleRate, highShelfHz, hi);
        }

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* d = buffer.getWritePointer (ch, start);
            auto& dc = dcBlock[(size_t) ch];
            auto& ls = lowShelf[(size_t) ch];
            auto& hs = highShelf[(size_t) ch];

            for (int i = 0; i < n; ++i)
                d[i] = hs.process (ls.process (dc.process (d[i])));
        }
    }
}

//==============================================================================
juce::AudioProcessorEditor* SpiceProcessor::createEditor()
{
    return new SpiceEditor (*this);
}

void SpiceProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SpiceProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SpiceProcessor();
}
