#include "PluginEditor.h"
#include "UI/Theme.h"

using namespace crystals::ui;

namespace
{
    const char* const kNotes[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    constexpr bool kSharp[12] = { false, true, false, true, false, false, true, false, true, false, true, false };
}

CrystalsLinkEditor::CrystalsLinkEditor (CrystalsLinkProcessor& p)
    : AudioProcessorEditor (&p), proc (p), glideKnob (p.apvts, "glide", "Glide", "s", 2)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (glideKnob);
    channelBox.addItemList ({ "Link 1", "Link 2", "Link 3", "Link 4", "Link 5", "Link 6", "Link 7", "Link 8" }, 1);
    channelBox.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (channelBox);
    channelAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "channel", channelBox);

    setSize (560, 300);
    startTimerHz (30);
}

CrystalsLinkEditor::~CrystalsLinkEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void CrystalsLinkEditor::timerCallback()
{
    const auto h = proc.getHeldMask(), l = proc.getLatchedMask();
    const bool listening = proc.isCrystalsListening();
    if (h != shownHeld || l != shownLatched || listening != shownListening)
    {
        shownHeld = h;
        shownLatched = l;
        shownListening = listening;
        repaint();
    }
}

void CrystalsLinkEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) getHeight(), false));
    g.fillAll();

    // Marca: un cristal (rombo) con una línea que sale (la conexión)
    {
        const auto logo = headerArea.withWidth (40).reduced (4, 10).toFloat();
        juce::Path gem;
        gem.addTriangle (logo.getCentreX(), logo.getY(), logo.getRight(), logo.getCentreY(), logo.getX(), logo.getCentreY());
        gem.addTriangle (logo.getX(), logo.getCentreY(), logo.getRight(), logo.getCentreY(), logo.getCentreX(), logo.getBottom());
        g.setGradientFill (juce::ColourGradient (cyan, logo.getX(), logo.getY(), violet, logo.getRight(), logo.getBottom(), false));
        g.fillPath (gem);
    }

    g.setColour (text);
    g.setFont (font (22.0f, true));
    g.drawText ("CRYSTALS LINK", headerArea.withTrimmedLeft (52).withHeight (headerArea.getHeight() - 12), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (font (10.5f, true));
    g.drawText ("SENDS THIS MIDI TRACK'S NOTES TO CRYSTALS", headerArea.withTrimmedLeft (54).withTrimmedTop (headerArea.getHeight() - 20),
                juce::Justification::centredLeft);

    // Notas: brillante = apretada, tenue = la última tanda enviada
    const float w = (float) notesArea.getWidth() / 12.0f;
    for (int i = 0; i < 12; ++i)
    {
        auto r = juce::Rectangle<float> ((float) notesArea.getX() + w * (float) i, (float) notesArea.getY(), w, (float) notesArea.getHeight())
                     .reduced (3.0f, kSharp[i] ? 0.0f : 6.0f);
        const bool held = ((shownHeld >> i) & 1) != 0;
        const bool latched = ((shownLatched >> i) & 1) != 0;
        const auto c = accentAt ((float) i / 11.0f);

        g.setColour (held ? c : (latched ? c.withAlpha (0.35f) : panelHi));
        g.fillRoundedRectangle (r, 8.0f);
        if (held)
        {
            g.setColour (c.withAlpha (0.35f));
            g.drawRoundedRectangle (r.expanded (2.0f), 9.0f, 3.0f);
        }
        g.setColour (held ? bgBottom : (latched ? text : textDim));
        g.setFont (font (11.0f, true));
        g.drawText (kNotes[i], r, juce::Justification::centred);
    }

    // Estado
    auto s = statusArea;
    g.setFont (font (12.0f, true));
    const int ch = proc.getChannel();
    if (! proc.isSharedMemoryOk())
    {
        g.setColour (juce::Colour (0xffff7a7a));
        g.drawFittedText ("Could not open the link (shared memory). Try restarting Live.", s, juce::Justification::centred, 2);
    }
    else if (shownListening)
    {
        g.setColour (cyan);
        g.drawFittedText ("Connected: Crystals is listening on Link " + juce::String (ch), s, juce::Justification::centred, 2);
    }
    else
    {
        g.setColour (textDim);
        g.drawFittedText ("No Crystals on Link " + juce::String (ch) + " yet.\nIn Crystals: turn MIDI on and choose Link "
                              + juce::String (ch) + ".", s, juce::Justification::centred, 3);
    }
}

void CrystalsLinkEditor::resized()
{
    auto area = getLocalBounds().reduced (18);
    headerArea = area.removeFromTop (50);
    channelBox.setBounds (headerArea.removeFromRight (110).withSizeKeepingCentre (110, 28));
    area.removeFromTop (16);
    auto row = area.removeFromTop (110);
    glideKnob.setBounds (row.removeFromRight (84));
    row.removeFromRight (10);
    notesArea = row;
    area.removeFromTop (12);
    statusArea = area;
}
