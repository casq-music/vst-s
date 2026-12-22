#include "PluginProcessor.h"
#include "PluginEditor.h"

CrystalsLinkProcessor::CrystalsLinkProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "CrystalsLinkState",
             { std::make_unique<juce::AudioParameterChoice> (
                 juce::ParameterID { "channel", 1 }, "Link Channel",
                 juce::StringArray { "Link 1", "Link 2", "Link 3", "Link 4", "Link 5", "Link 6", "Link 7", "Link 8" }, 0) })
{
    channelParam = apvts.getRawParameterValue ("channel");
}

bool CrystalsLinkProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

bool CrystalsLinkProcessor::isCrystalsListening() const noexcept
{
    if (auto* link = casq::CrystalsLink::instance().channel (getChannel()))
        return casq::CrystalsLink::isRecent (link->listenerBeat.load());
    return false;
}

void CrystalsLinkProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    buffer.clear();     // no suena: solo pasa las notas

    bool newNote = false;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn())
        {
            held[(size_t) m.getNoteNumber()] = true;
            newNote = true;
        }
        else if (m.isNoteOff())
            held[(size_t) m.getNoteNumber()] = false;
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            held.fill (false);
    }

    std::uint16_t mask = 0;
    for (int n = 0; n < 128; ++n)
        if (held[(size_t) n])
            mask = (std::uint16_t) (mask | (1u << (n % 12)));
    heldMask.store (mask);

    const int channel = getChannel();
    auto* link = casq::CrystalsLink::instance().channel (channel);
    if (link == nullptr)
        return;

    // Al cambiar de canal se reenvía lo último tocado
    const bool channelChanged = channel != lastChannel;
    lastChannel = channel;

    if (mask != 0 && (newNote || mask != latchedMask.load() || channelChanged))
    {
        latchedMask.store (mask);
        link->latched.store (mask, std::memory_order_relaxed);
        link->held.store (mask, std::memory_order_relaxed);
        link->sequence.fetch_add (1, std::memory_order_release);
    }
    else if (mask == 0)
    {
        link->held.store (0, std::memory_order_relaxed);
    }

    link->senderBeat.store (casq::CrystalsLink::nowMs(), std::memory_order_relaxed);
}

void CrystalsLinkProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void CrystalsLinkProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* CrystalsLinkProcessor::createEditor()
{
    return new CrystalsLinkEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CrystalsLinkProcessor();
}
