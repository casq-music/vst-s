#include "PluginEditor.h"
#include "UI/Theme.h"

using namespace crystals::ui;

namespace
{
    constexpr int kWidth = 1040;
    constexpr int kHeight = 664;

    const char* const kNoteLabels[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    constexpr bool kIsSharp[12] = { false, true, false, true, false, false, true, false, true, false, true, false };
}

//==============================================================================
CrystalsEditor::CrystalsEditor (CrystalsProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      spectrum (p),
      depthKnob  (p.apvts, "depth",  "Depth",  "%",  0),
      decayKnob  (p.apvts, "decay",  "Decay",  "s",  2),
      spreadKnob (p.apvts, "spread", "Spread", "%",  0),
      shiftKnob  (p.apvts, "shift",  "Shift",  "st", 2),
      driftKnob  (p.apvts, "drift",  "Drift",  "%",  0),
      tiltKnob   (p.apvts, "tilt",   "Tilt",   "%",  0),
      glideKnob  (p.apvts, "glide",  "Glide",  "s",  2),
      outKnob    (p.apvts, "out",    "Out",    "dB", 1),
      presetBar  (p.presetManager),
      rangeBar   (*p.apvts.getParameter ("low"), *p.apvts.getParameter ("high"))
{
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (spectrum);
    addAndMakeVisible (presetBar);

    for (auto* knob : { &depthKnob, &decayKnob, &spreadKnob, &shiftKnob, &driftKnob, &tiltKnob, &glideKnob, &outKnob })
        addAndMakeVisible (*knob);

    addAndMakeVisible (rangeBar);

    // Menús de tónica y escala (se llenan a mano antes de conectarlos al parámetro)
    rootBox.addItemList (CrystalsProcessor::getRootNames(), 1);
    scaleBox.addItemList (CrystalsProcessor::getScaleNames(), 1);
    addAndMakeVisible (rootBox);
    addAndMakeVisible (scaleBox);
    rootAttachment  = std::make_unique<ComboAttachment> (p.apvts, "root",  rootBox);
    scaleAttachment = std::make_unique<ComboAttachment> (p.apvts, "scale", scaleBox);

    // Tipo de resonancia (forma de onda de cada nota)
    for (int t = 0; t < (int) crystals::ResonanceType::count; ++t)
        typeBox.addItem (crystals::resonanceTypeName (t), t + 1);
    typeBox.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (typeBox);
    typeAttachment = std::make_unique<ComboAttachment> (p.apvts, "type", typeBox);

    addAndMakeVisible (midiButton);
    midiAttachment = std::make_unique<ButtonAttachment> (p.apvts, "midi", midiButton);
    midiButton.setTooltip ("MIDI: the notes come from your keyboard. In Ableton Live, put \"Crystals Link\" as the instrument "
                           "of a MIDI track and choose the same Link channel here.");

    linkBox.addItemList ({ "Link Off", "Link 1", "Link 2", "Link 3", "Link 4", "Link 5", "Link 6", "Link 7", "Link 8" }, 1);
    linkBox.setJustificationType (juce::Justification::centred);
    linkBox.setTooltip ("Crystals Link channel to listen to (MIDI mode).");
    addAndMakeVisible (linkBox);
    linkAttachment = std::make_unique<ComboAttachment> (p.apvts, "link", linkBox);

    // Botones de notas
    for (int i = 0; i < 12; ++i)
    {
        noteButtons[(size_t) i] = std::make_unique<NoteButton> (kNoteLabels[i], kIsSharp[i]);
        noteButtons[(size_t) i]->onClick = [this, i] { noteClicked (i); };
        addAndMakeVisible (*noteButtons[(size_t) i]);
    }

    noteCaption.setJustificationType (juce::Justification::centred);
    noteCaption.setFont (font (12.5f));
    noteCaption.setColour (juce::Label::textColourId, textDim);
    addAndMakeVisible (noteCaption);

    setSize (kWidth, kHeight);
    refreshNotes (audioProcessor.getEffectiveMask());
    startTimerHz (20);
}

CrystalsEditor::~CrystalsEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void CrystalsEditor::timerCallback()
{
    const auto mask = audioProcessor.getEffectiveMask();
    const int linkState = audioProcessor.isMidiModeOn() ? (audioProcessor.isLinkSending() ? 2 : 1) : 0;

    if (mask != shownMask || linkState != shownLinkState)
    {
        shownLinkState = linkState;
        refreshNotes (mask);
    }
}

void CrystalsEditor::refreshNotes (std::uint16_t mask)
{
    shownMask = mask;

    juce::String caption;
    for (int i = 0; i < 12; ++i)
    {
        const bool on = ((mask >> i) & 1) != 0;
        noteButtons[(size_t) i]->setToggleState (on, juce::dontSendNotification);

        if (on)
            caption << (caption.isEmpty() ? "" : "   ") << kNoteLabels[i];
    }

    if (caption.isEmpty())
        caption = "No notes selected";
    if (shownLinkState == 2)
        caption = "LINK  -  " + caption;
    else if (shownLinkState == 1)
        caption = "MIDI (waiting for notes)  -  " + caption;
    noteCaption.setText (caption, juce::dontSendNotification);
}

void CrystalsEditor::noteClicked (int pitchClass)
{
    // Con el modo MIDI activo, las notas las manda el teclado
    if (audioProcessor.isMidiModeOn())
        return;

    auto mask = audioProcessor.getEffectiveMask();
    mask = (std::uint16_t) (mask ^ (1u << pitchClass));
    audioProcessor.setCustomMask (mask);
    refreshNotes (audioProcessor.getEffectiveMask());
}

//==============================================================================
void CrystalsEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) getHeight(), false));
    g.fillAll();

    // Marca: cinco barras luminosas y el nombre
    const auto logo = headerArea.withWidth (40).withTrimmedTop (12).withTrimmedBottom (12).toFloat();
    const float heights[5] = { 0.45f, 0.8f, 1.0f, 0.65f, 0.35f };
    for (int i = 0; i < 5; ++i)
    {
        const float h = logo.getHeight() * heights[i];
        const float x = logo.getX() + 4.0f + (float) i * 7.0f;
        const auto c = accentAt ((float) i / 4.0f);
        g.setColour (c.withAlpha (0.25f));
        g.fillRect (x - 2.0f, logo.getCentreY() - h * 0.5f, 6.0f, h);
        g.setColour (c);
        g.fillRect (x, logo.getCentreY() - h * 0.5f, 2.0f, h);
    }

    g.setColour (text);
    g.setFont (font (28.0f, true));
    g.drawText ("CRYSTALS", headerArea.withTrimmedLeft (56).withHeight (headerArea.getHeight() - 14),
                juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (font (11.0f, true));
    g.drawText ("HARMONIC RESONATOR", headerArea.withTrimmedLeft (58).withTrimmedTop (headerArea.getHeight() - 22),
                juce::Justification::centredLeft);

    // Paneles
    auto drawPanel = [&g] (juce::Rectangle<int> r, const juce::String& title)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (r.toFloat(), 16.0f);
        g.setColour (outline.withAlpha (0.8f));
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 16.0f, 1.0f);

        g.setColour (textDim);
        g.setFont (font (11.5f, true));
        g.drawText (title, r.withTrimmedLeft (18).withHeight (34), juce::Justification::centredLeft);
    };

    drawPanel (leftPanel,  "RESONANCE");
    drawPanel (midPanel,   "SCALE");
    drawPanel (rightPanel, "TUNING");
}

void CrystalsEditor::resized()
{
    auto area = getLocalBounds().reduced (18);

    headerArea = area.removeFromTop (66);
    outKnob.setBounds (headerArea.removeFromRight (78));
    {
        auto h = headerArea.withTrimmedLeft (300).withTrimmedRight (24);
        presetBar.setBounds (h.withSizeKeepingCentre (juce::jmin (h.getWidth(), 420), 32));
    }

    area.removeFromTop (8);
    spectrum.setBounds (area.removeFromTop (292));
    area.removeFromTop (14);

    // Tres paneles inferiores
    leftPanel  = area.removeFromLeft (280);
    area.removeFromLeft (12);
    rightPanel = area.removeFromRight (330);
    area.removeFromRight (12);
    midPanel   = area;

    // --- RESONANCE
    {
        auto inner = leftPanel.reduced (14);
        auto titleRow = inner.removeFromTop (28);
        typeBox.setBounds (titleRow.removeFromRight (120).withSizeKeepingCentre (120, 24));

        depthKnob.setBounds (inner.removeFromLeft (146));
        inner.removeFromLeft (6);

        auto column = inner;
        decayKnob.setBounds  (column.removeFromTop (column.getHeight() / 2));
        spreadKnob.setBounds (column);
    }

    // --- SCALE
    {
        auto inner = midPanel.reduced (14);
        inner.removeFromTop (28);

        auto row = inner.removeFromTop (30);
        rootBox.setBounds (row.removeFromLeft (66));
        row.removeFromLeft (8);
        midiButton.setBounds (row.removeFromRight (70));
        row.removeFromRight (6);
        linkBox.setBounds (row.removeFromRight (84));
        row.removeFromRight (8);
        scaleBox.setBounds (row);

        inner.removeFromTop (10);
        noteCaption.setBounds (inner.removeFromBottom (22));

        const float spacing = (float) inner.getWidth() / 7.0f;
        const int sharpY = inner.getY();
        const int naturalY = inner.getY() + 50;

        const int naturals[7] = { 0, 2, 4, 5, 7, 9, 11 };
        for (int i = 0; i < 7; ++i)
        {
            const int cx = inner.getX() + juce::roundToInt (((float) i + 0.5f) * spacing);
            noteButtons[(size_t) naturals[i]]->setBounds (cx - 24, naturalY, 48, 48);
        }

        // Sostenidos entre las naturales (no hay entre Mi-Fa ni Si-Do)
        const int sharps[5]     = { 1, 3, 6, 8, 10 };
        const int afterNatural[5] = { 0, 1, 3, 4, 5 };
        for (int i = 0; i < 5; ++i)
        {
            const int cx = inner.getX() + juce::roundToInt (((float) afterNatural[i] + 1.0f) * spacing);
            noteButtons[(size_t) sharps[i]]->setBounds (cx - 22, sharpY, 44, 44);
        }
    }

    // --- TUNING
    {
        auto inner = rightPanel.reduced (14);
        inner.removeFromTop (28);

        rangeBar.setBounds (inner.removeFromBottom (50));
        inner.removeFromBottom (4);

        const int w = inner.getWidth() / 4;
        shiftKnob.setBounds (inner.removeFromLeft (w));
        driftKnob.setBounds (inner.removeFromLeft (w));
        tiltKnob.setBounds (inner.removeFromLeft (w));
        glideKnob.setBounds (inner);
    }
}
