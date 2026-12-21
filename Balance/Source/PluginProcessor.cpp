#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>

namespace
{
    const char* const kParamIds[] = { "strength", "bass", "treble", "boost", "safe", "phase", "channels" };
}

//==============================================================================
BalanceProcessor::BalanceProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    bypassParam   = apvts.getRawParameterValue ("bypass");
    strengthParam = apvts.getRawParameterValue ("strength");
    bassParam     = apvts.getRawParameterValue ("bass");
    trebleParam   = apvts.getRawParameterValue ("treble");
    boostParam    = apvts.getRawParameterValue ("boost");
    safeParam     = apvts.getRawParameterValue ("safe");
    phaseParam    = apvts.getRawParameterValue ("phase");
    channelsParam = apvts.getRawParameterValue ("channels");

    for (auto* id : kParamIds)
        apvts.addParameterListener (id, this);

    library.reload();
}

BalanceProcessor::~BalanceProcessor()
{
    cancelPendingUpdate();

    for (auto* id : kParamIds)
        apvts.removeParameterListener (id, this);
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout BalanceProcessor::createParameterLayout()
{
    using juce::ParameterID;
    using juce::NormalisableRange;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "strength", 1 }, "Strength",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "bass", 1 }, "Bass Trim",
        NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "treble", 1 }, "Treble Trim",
        NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        ParameterID { "boost", 1 }, "Max Boost",
        NormalisableRange<float> (0.0f, 12.0f, 0.1f), 6.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "safe", 1 }, "Safe Highs", true));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        ParameterID { "phase", 1 }, "Phase Mode",
        juce::StringArray { "Linear phase", "Zero latency" }, 0));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        ParameterID { "channels", 1 }, "Channels",
        juce::StringArray { "L / R separate", "Average" }, 0));

    layout.add (std::make_unique<juce::AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));

    return layout;
}

//==============================================================================
juce::String BalanceProcessor::getPresetName() const
{
    return apvts.state.getProperty ("preset").toString();
}

void BalanceProcessor::setPresetName (const juce::String& name)
{
    apvts.state.setProperty ("preset", name, nullptr);
    triggerAsyncUpdate();
}

std::vector<PresetInfo> BalanceProcessor::getPresetInfos() const
{
    const juce::ScopedLock sl (designLock);

    std::vector<PresetInfo> out;
    for (const auto& p : library.all())
        out.push_back ({ p.name, p.category, p.source, p.note, p.builtIn });
    return out;
}

void BalanceProcessor::reloadPresets()
{
    {
        const juce::ScopedLock sl (designLock);
        library.reload();
    }
    triggerAsyncUpdate();
}

juce::String BalanceProcessor::getPresetReport() const
{
    const juce::ScopedLock sl (designLock);
    return library.getReport();
}

DisplayCurves BalanceProcessor::getDisplayCopy() const
{
    const juce::SpinLock::ScopedLockType sl (displayLock);
    return display;
}

//==============================================================================
void BalanceProcessor::parameterChanged (const juce::String&, float)
{
    triggerAsyncUpdate();
}

void BalanceProcessor::handleAsyncUpdate()
{
    redesign();
}

// Calcula los dos FIR (L y R) y se los entrega al convolucionador. Nunca corre en el hilo de audio.
void BalanceProcessor::redesign()
{
    const juce::ScopedLock sl (designLock);

    if (! prepared)
        return;

    balance::DesignParams dp;
    dp.sampleRate   = currentSampleRate;
    dp.linearPhase  = ((int) phaseParam->load()) == 0;
    dp.strength     = (double) strengthParam->load() / 100.0;
    dp.maxBoostDb   = (double) boostParam->load();
    dp.safeHighs    = safeParam->load() > 0.5f;
    dp.bassTrimDb   = (double) bassParam->load();
    dp.trebleTrimDb = (double) trebleParam->load();

    const juce::String name = getPresetName();
    const HeadphonePreset* preset = name.isNotEmpty() ? library.find (name) : nullptr;

    balance::Curve left, right;
    if (preset != nullptr)
    {
        left = preset->left;
        right = preset->right;

        if (((int) channelsParam->load()) == 1)            // promedio de L y R
        {
            for (std::size_t i = 0; i < left.db.size(); ++i)
                left.db[i] = 0.5 * (left.db[i] + right.db[i]);
            right = left;
        }
    }

    // El headroom es comun a L y R para no borrar la diferencia de nivel entre canales
    dp.fixedHeadroomDb = std::max (balance::requiredHeadroomDb (left, dp), balance::requiredHeadroomDb (right, dp));

    const balance::DesignResult rl = balance::design (left, dp);
    const balance::DesignResult rr = balance::design (right, dp);

    const int taps = (int) rl.ir.size();
    juce::AudioBuffer<float> ir (2, taps);
    ir.copyFrom (0, 0, rl.ir.data(), taps);
    ir.copyFrom (1, 0, rr.ir.data(), taps);

    convolution.loadImpulseResponse (std::move (ir), currentSampleRate,
                                     juce::dsp::Convolution::Stereo::yes,
                                     juce::dsp::Convolution::Trim::no,
                                     juce::dsp::Convolution::Normalise::no);

    const int latency = rl.latencySamples + convolution.getLatency();
    dryDelaySamples.store (latency);
    setLatencySamples (latency);

    // Datos para la interfaz
    {
        const juce::SpinLock::ScopedLockType dl (displayLock);
        display.freq.assign (rl.displayFreq.begin(), rl.displayFreq.end());
        display.corrL.assign (rl.displayCorrectionDb.begin(), rl.displayCorrectionDb.end());
        display.corrR.assign (rr.displayCorrectionDb.begin(), rr.displayCorrectionDb.end());
        display.devL.assign (rl.displayDeviationDb.begin(), rl.displayDeviationDb.end());
        display.devR.assign (rr.displayDeviationDb.begin(), rr.displayDeviationDb.end());
        display.headroomDb = (float) rl.headroomDb;
        display.latencySamples = latency;
        display.sampleRate = currentSampleRate;
        display.presetName = preset != nullptr ? preset->name : juce::String();
    }
    ++displayVersion;
}

//==============================================================================
void BalanceProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    {
        const juce::ScopedLock sl (designLock);
        currentSampleRate = sampleRate;
        prepared = true;
    }

    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, samplesPerBlock), 2 };

    convolution.prepare (spec);
    convolution.reset();

    dryDelay.prepare (spec);
    dryDelay.reset();

    dryBuffer.setSize (2, juce::jmax (1, samplesPerBlock));

    wetMix.reset (sampleRate, 0.03);
    wetMix.setCurrentAndTargetValue (bypassParam->load() > 0.5f ? 0.0f : 1.0f);

    redesign();
}

bool BalanceProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

//==============================================================================
void BalanceProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numCh = juce::jmin (buffer.getNumChannels(), 2);

    if (numSamples == 0 || numCh == 0)
        return;

    // 1) Copia de la señal original retrasada lo mismo que el filtro (para comparar con Bypass sin saltos de tiempo)
    dryBuffer.setSize (numCh, numSamples, false, false, true);
    dryDelay.setDelay ((float) dryDelaySamples.load());

    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* in = buffer.getReadPointer (ch);
        float* d = dryBuffer.getWritePointer (ch);

        for (int i = 0; i < numSamples; ++i)
        {
            dryDelay.pushSample (ch, in[i]);
            d[i] = dryDelay.popSample (ch);
        }
    }

    // 2) Señal corregida
    juce::dsp::AudioBlock<float> block (buffer);
    convolution.process (juce::dsp::ProcessContextReplacing<float> (block));

    // 3) Mezcla (con rampa) entre corregida y original
    wetMix.setTargetValue (bypassParam->load() > 0.5f ? 0.0f : 1.0f);

    for (int i = 0; i < numSamples; ++i)
    {
        const float m = wetMix.getNextValue();

        for (int ch = 0; ch < numCh; ++ch)
        {
            float* out = buffer.getWritePointer (ch);
            out[i] = dryBuffer.getSample (ch, i) * (1.0f - m) + out[i] * m;
        }
    }
}

//==============================================================================
juce::AudioProcessorEditor* BalanceProcessor::createEditor()
{
    return new BalanceEditor (*this);
}

void BalanceProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void BalanceProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            triggerAsyncUpdate();
        }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BalanceProcessor();
}
