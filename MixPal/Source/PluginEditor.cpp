#include "PluginEditor.h"
#include "UI/Theme.h"

using namespace mixpal::ui;
using Mode = MixPalProcessor::Mode;

namespace
{
    constexpr int kWidth = 1120;
    constexpr int kHeight = 780;

    void styleButton (juce::TextButton& b, juce::Colour accent)
    {
        b.setColour (juce::TextButton::buttonColourId, accent.withAlpha (0.12f));
        b.setColour (juce::TextButton::buttonOnColourId, accent.withAlpha (0.45f));
        b.setColour (juce::TextButton::textColourOffId, text);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        b.setColour (juce::ComboBox::outlineColourId, accent.withAlpha (0.6f));
    }
}

//==============================================================================
MixPalEditor::MixPalEditor (MixPalProcessor& p)
    : AudioProcessorEditor (&p),
      proc (p),
      graph (p),
      amountKnob  (p.apvts, "amount",  "Amount"),
      thrKnob     (p.apvts, "thr",     "Threshold"),
      ratioKnob   (p.apvts, "ratio",   "Ratio"),
      attackKnob  (p.apvts, "attack",  "Attack"),
      releaseKnob (p.apvts, "release", "Release"),
      makeupKnob  (p.apvts, "makeup",  "Makeup"),
      warmthKnob  (p.apvts, "warmth",  "Warmth"),
      gainKnob    (p.apvts, "gain",    "Gain"),
      hpfKnob     (p.apvts, "hpfFreq", "HPF"),
      unmaskKnob  (p.apvts, "unmaskDepth", "Unmask"),
      trackTable (p),
      monoKnob    (p.apvts, "monoFreq", "Mono Below"),
      widthKnob   (p.apvts, "width",    "Width"),
      driveKnob   (p.apvts, "drive",    "Drive"),
      ceilingKnob (p.apvts, "ceiling",  "Ceiling")
{
    setLookAndFeel (&lookAndFeel);

    // ---- Modo
    for (auto* b : { &trackButton, &hubButton })
    {
        styleButton (*b, cyan);
        b->setClickingTogglesState (false);
        addAndMakeVisible (*b);
    }
    trackButton.onClick = [this] { if (auto* prm = proc.apvts.getParameter ("mode")) prm->setValueNotifyingHost (0.0f); };
    hubButton.onClick = [this] { if (auto* prm = proc.apvts.getParameter ("mode")) prm->setValueNotifyingHost (1.0f); };
    trackButton.setTooltip ("Put MixPal in TRACK mode on each track: it listens and recommends what to do there.");
    hubButton.setTooltip ("Put one MixPal in HUB mode on the master: it sees every track and processes the master.");

    addAndMakeVisible (graph);
    addAndMakeVisible (activeButton);
    activeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "active", activeButton);

    for (auto* k : { &amountKnob, &thrKnob, &ratioKnob, &attackKnob, &releaseKnob, &makeupKnob, &warmthKnob, &gainKnob,
                     &hpfKnob, &unmaskKnob, &monoKnob, &widthKnob, &driveKnob, &ceilingKnob })
        addAndMakeVisible (*k);

    for (auto* b : { &compButton, &hpfButton, &monoButton, &limButton })
        addAndMakeVisible (*b);
    compAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "compOn", compButton);
    hpfAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "hpfOn", hpfButton);
    monoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "monoOn", monoButton);
    limAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "limOn", limButton);

    // ---- TRACK
    instrumentBox.addItemList (MixPalProcessor::instrumentChoices(), 1);
    instrumentBox.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (instrumentBox);
    instrumentAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "instrument", instrumentBox);
    instrumentBox.setTooltip ("What this track is. Auto = MixPal recognises it when you press LISTEN.");

    styleButton (listenButton, cyan);
    listenButton.onClick = [this] { proc.startListening(); };
    listenButton.setTooltip ("Play the track (ideally its loudest part) and press LISTEN: MixPal listens ~8 s and recommends.");
    addAndMakeVisible (listenButton);

    styleButton (tryLevelButton, violet);
    tryLevelButton.onClick = [this] { proc.tryHubLevel(); };
    tryLevelButton.setTooltip ("Hear the level the HUB recommends (in PREVIEW). To keep it, set it on your track fader.");
    addAndMakeVisible (tryLevelButton);

    recommendations.setEmptyText ("Play the track and press LISTEN.\n\nMixPal recognises what it is and recommends EQ, "
                                  "compression and level. Your track sounds exactly the same unless you turn PREVIEW on.");
    addAndMakeVisible (recommendations);

    // ---- HUB
    for (int g = 0; g < mixpal::numGenres(); ++g)
        genreBox.addItem (mixpal::genreName (g), g + 1);
    genreAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "genre", genreBox);
    genreBox.onChange = [this] { refreshStyleBox(); };
    styleBox.onChange = [this]
    {
        if (auto* prm = proc.apvts.getParameter ("style"))
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) (styleBox.getSelectedId() - 1)));
    };
    compareBox.addItemList ({ "Compare: Style", "Compare: Ref 1", "Compare: Ref 2", "Compare: Ref 3" }, 1);
    compareAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, "compare", compareBox);
    for (auto* b : { &genreBox, &styleBox, &compareBox })
    {
        b->setJustificationType (juce::Justification::centred);
        addAndMakeVisible (*b);
    }

    styleButton (analyzeButton, cyan);
    analyzeButton.onClick = [this]
    {
        if (proc.isAnalysingMix())
            proc.stopMixAnalysis();
        else
            proc.startMixAnalysis();
    };
    analyzeButton.setTooltip ("Play the drop (with every track that has MixPal) and press ANALYZE MIX. ~20 s of audio.");
    addAndMakeVisible (analyzeButton);

    styleButton (loadRefButton, violet);
    loadRefButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a reference track", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                       proc.getAudioWildcard());
        juce::Component::SafePointer<MixPalEditor> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
                              {
                                  if (safe != nullptr && fc.getResult().existsAsFile())
                                      safe->proc.loadReference (fc.getResult());
                              });
    };
    loadRefButton.setTooltip ("Load a finished song you like: MixPal compares your mix against it (up to 3).");
    addAndMakeVisible (loadRefButton);

    styleButton (myStyleButton, cyan);
    styleButton (heardStyleButton, violet);
    myStyleButton.onClick = [this] { proc.usePreferredStyle(); };
    heardStyleButton.onClick = [this] { proc.useHeardStyle(); };
    addAndMakeVisible (myStyleButton);
    addAndMakeVisible (heardStyleButton);

    addAndMakeVisible (trackTable);
    mixAdvice.setEmptyText ("Play the drop and press ANALYZE MIX.\n\nYou'll get: level of each track vs the style, clashes between "
                            "tracks (and who should make room), tonal balance vs the style or your reference, and what genre it "
                            "sounds like.");
    masterPanel.setEmptyText ("After ANALYZE MIX, MixPal sets the master here: tonal EQ, glue compression, mono bass, width and a "
                              "limiter to the style's loudness. PROCESS turns it on/off.");
    addAndMakeVisible (mixAdvice);
    addAndMakeVisible (masterPanel);

    refreshStyleBox();
    setModeVisibility();
    setSize (kWidth, kHeight);
    startTimerHz (20);
}

MixPalEditor::~MixPalEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void MixPalEditor::refreshStyleBox()
{
    const int g = (int) proc.apvts.getRawParameterValue ("genre")->load();
    const int s = (int) proc.apvts.getRawParameterValue ("style")->load();
    if (g != shownStyleGenre)
    {
        shownStyleGenre = g;
        styleBox.clear (juce::dontSendNotification);
        for (int i = 0; i < mixpal::numStyles (g); ++i)
            styleBox.addItem (mixpal::styleName (g, i), i + 1);
    }
    if (styleBox.getSelectedId() != s + 1)
        styleBox.setSelectedId (juce::jlimit (1, juce::jmax (1, mixpal::numStyles (g)), s + 1), juce::dontSendNotification);
}

void MixPalEditor::setModeVisibility()
{
    const bool hub = proc.getMode() == Mode::Hub;
    trackButton.setToggleState (! hub, juce::dontSendNotification);
    hubButton.setToggleState (hub, juce::dontSendNotification);
    activeButton.setButtonText (hub ? "PROCESS" : "PREVIEW");
    activeButton.setTooltip (hub ? "Turns the master processing on/off."
                                 : "Hear the recommendation on this track (A/B). Off = the track sounds exactly as before.");

    for (juce::Component* c : std::initializer_list<juce::Component*> { &instrumentBox, &listenButton, &tryLevelButton, &hpfKnob,
                                                                        &hpfButton, &unmaskKnob, &recommendations, &warmthKnob })
        c->setVisible (! hub);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &genreBox, &styleBox, &compareBox, &analyzeButton, &loadRefButton,
                                                                        &myStyleButton, &heardStyleButton, &trackTable, &mixAdvice, &masterPanel,
                                                                        &monoKnob, &widthKnob, &driveKnob, &ceilingKnob, &monoButton,
                                                                        &limButton })
        c->setVisible (hub);
}

void MixPalEditor::updateTexts()
{
    const bool hub = proc.getMode() == Mode::Hub;
    if (! hub)
    {
        std::vector<juce::String> lines;
        int highlight = 0;
        for (const auto& a : proc.getHubAdvice())
        {
            lines.push_back ("HUB: " + juce::String (a));
            ++highlight;
        }
        if (proc.getUnmaskCount() > 0)
        {
            lines.push_back ("PREVIEW includes the clash fix (Unmask knob = depth). Do it on the track with sidechain or a dynamic EQ.");
            ++highlight;
        }
        for (const auto& n : proc.getNotes())
            lines.push_back (juce::String (n));
        recommendations.setLines (lines, highlight);

        if (proc.isListening())
            listenButton.setButtonText ("LISTENING " + juce::String ((int) (proc.listenProgress() * 100.0f)) + "%");
        else
            listenButton.setButtonText ("LISTEN");
        tryLevelButton.setEnabled (std::abs (proc.getHubLevelDelta()) > 0.05f);
        return;
    }

    const auto& rep = proc.getReport();
    std::vector<juce::String> advice;
    int highlight = 0;
    if (rep.valid)
    {
        if (! rep.styles.empty())
        {
            const auto& s = rep.styles.front();
            advice.push_back ("Heard: " + juce::String (mixpal::genreName (s.genre)) + " / " + mixpal::styleName (s.genre, s.style)
                              + " (" + juce::String ((int) std::lround (s.score * 100.0f)) + "% match). Using "
                              + (proc.isUsingHeardStyle() ? "HEARD" : "MY STYLE (" + proc.preferredStyleName() + ")")
                              + " - switch with the buttons above.");
            ++highlight;
        }
        for (const auto& c : rep.conflicts)
        {
            const auto range = c.loHz < 1000 ? juce::String (c.loHz, 0) + "-" + juce::String (c.hiHz, 0) + " Hz"
                                             : juce::String (c.loHz / 1000.0f, 1) + "-" + juce::String (c.hiHz / 1000.0f, 1) + " kHz";
            advice.push_back ("Clash " + c.winner + " vs " + c.yielder + " at " + range + ": " + c.yielder
                              + " should make room when " + c.winner + " plays (sidechain / dynamic EQ).");
        }
        for (const auto& t : rep.tonal)
            if (std::abs (t.deviation) >= 1.5f)
                advice.push_back (juce::String (t.region) + " (" + juce::String ((int) t.loHz) + "-" + juce::String ((int) t.hiHz) + " Hz): "
                                  + (t.deviation > 0 ? "+" : "") + juce::String (t.deviation, 1) + " dB vs target"
                                  + (t.deviation > 0 ? " - too much" : " - missing"));
        if (rep.conflicts.empty())
            advice.push_back ("No clear clashes between tracks.");
    }
    else
    {
        for (const auto& n : rep.masterNotes)
            advice.push_back (juce::String (n));
    }
    mixAdvice.setLines (advice, highlight);

    std::vector<juce::String> master;
    if (rep.valid)
        for (const auto& n : rep.masterNotes)
            master.push_back (juce::String (n));
    const float lufs = proc.getIntegratedLufs();
    if (lufs > -70.0f)
        master.insert (master.begin(), "Output: " + juce::String (lufs, 1) + " LUFS (target " + juce::String (proc.targetLoudness(), 1)
                                           + ")" + (proc.isMatchingLoudness() ? " - adjusting the limiter..." : ""));
    masterPanel.setLines (master, lufs > -70.0f ? 1 : 0);

    if (proc.isAnalysingMix())
        analyzeButton.setButtonText ("STOP (" + juce::String ((int) (proc.mixAnalysisProgress() * 100.0f)) + "%)");
    else
        analyzeButton.setButtonText ("ANALYZE MIX");
    // MY STYLE / HEARD: el que se usa queda encendido (y es el que muestran las cajas de la izquierda)
    const bool heard = proc.isUsingHeardStyle();
    myStyleButton.setToggleState (! heard, juce::dontSendNotification);
    heardStyleButton.setToggleState (heard, juce::dontSendNotification);
    heardStyleButton.setEnabled (proc.hasHeardStyle());
    myStyleButton.setTooltip ("Use your own style: " + proc.preferredStyleName());
    heardStyleButton.setTooltip (proc.hasHeardStyle() ? "Use the style MixPal heard: " + proc.heardStyleName()
                                                      : "Press ANALYZE MIX first: MixPal detects what your mix sounds like.");
    loadRefButton.setButtonText (proc.isLoadingReference() ? "LOADING..." : "LOAD REF");

    // Nombres de las referencias cargadas en el menú de comparación
    const auto& refs = proc.getReferences();
    for (int i = 0; i < 3; ++i)
    {
        const auto label = refs[(size_t) i].data.valid ? "Compare: " + refs[(size_t) i].name : "Compare: Ref " + juce::String (i + 1) + " (empty)";
        if (compareBox.getItemText (i + 1) != label)
            compareBox.changeItemText (i + 2, label);
    }
}

void MixPalEditor::timerCallback()
{
    const bool hub = proc.getMode() == Mode::Hub;
    if (trackButton.getToggleState() == hub)
    {
        setModeVisibility();
        resized();
        repaint();
    }
    refreshStyleBox();
    graph.update();
    if (hub)
        trackTable.update();
    updateTexts();
    repaint (statusArea);
}

//==============================================================================
void MixPalEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) getHeight(), false));
    g.fillAll();

    // Marca: dos ondas que se encuentran (pistas que se ayudan)
    {
        const auto logo = headerArea.withWidth (44).reduced (2, 10).toFloat();
        for (int k = 0; k < 2; ++k)
        {
            juce::Path p;
            for (int i = 0; i <= 40; ++i)
            {
                const float t = (float) i / 40.0f;
                const float x = logo.getX() + t * logo.getWidth();
                const float y = logo.getCentreY() + std::sin (t * juce::MathConstants<float>::twoPi * 1.5f + (float) k * juce::MathConstants<float>::pi)
                                                        * logo.getHeight() * 0.35f * (1.0f - std::abs (t - 0.5f));
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            const auto c = k == 0 ? cyan : violet;
            g.setColour (c.withAlpha (0.3f));
            g.strokePath (p, juce::PathStrokeType (5.0f));
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (1.8f));
        }
    }

    g.setColour (text);
    g.setFont (font (28.0f, true));
    g.drawText ("MIXPAL", headerArea.withTrimmedLeft (60).withHeight (headerArea.getHeight() - 14), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (font (11.0f, true));
    g.drawText ("MIX ASSISTANT", headerArea.withTrimmedLeft (62).withTrimmedTop (headerArea.getHeight() - 22), juce::Justification::centredLeft);

    // Estado (nombre de la pista, estilo del HUB, medidores)
    g.setFont (font (11.0f, true));
    const bool hub = proc.getMode() == Mode::Hub;
    juce::String status;
    if (hub)
    {
        const int tracks = proc.getLiveTrackCount();
        status << tracks << (tracks == 1 ? " TRACK CONNECTED" : " TRACKS CONNECTED");
        status << "   -   GR " << juce::String (proc.getGainReduction(), 1) << " dB   LIMIT " << juce::String (proc.getLimiterReduction(), 1) << " dB";
    }
    else
    {
        status << proc.getTrackName().toUpperCase();
        const auto style = proc.getHubStyleName();
        status << "   -   " << (style.isNotEmpty() ? "HUB STYLE: " + style.toUpperCase() : juce::String ("NO HUB ON THE MASTER YET"));
        if (proc.apvts.getRawParameterValue ("active")->load() > 0.5f)
            status << "   -   GR " << juce::String (proc.getGainReduction(), 1) << " dB";
    }
    g.setColour (textDim);
    g.drawText (status, statusArea, juce::Justification::centredRight);

    // Panel de knobs
    g.setColour (panel);
    g.fillRoundedRectangle (knobPanel.toFloat(), 16.0f);
    g.setColour (outline.withAlpha (0.8f));
    g.drawRoundedRectangle (knobPanel.toFloat().reduced (0.5f), 16.0f, 1.0f);
    g.setColour (textDim);
    g.setFont (font (11.5f, true));
    g.drawText (hub ? "MASTER CONTROLS" : "PREVIEW CONTROLS", knobPanel.withTrimmedLeft (18).withHeight (34), juce::Justification::centredLeft);
}

void MixPalEditor::resized()
{
    auto area = getLocalBounds().reduced (18);
    headerArea = area.removeFromTop (56);
    {
        auto h = headerArea;
        auto modes = h.removeFromRight (190).withSizeKeepingCentre (190, 32);
        trackButton.setBounds (modes.removeFromLeft (95).reduced (2, 0));
        hubButton.setBounds (modes.reduced (2, 0));
        statusArea = h.withTrimmedLeft (260).withTrimmedRight (20);
    }
    area.removeFromTop (6);

    if (proc.getMode() == Mode::Hub)
        layoutHub (area);
    else
        layoutTrack (area);
}

void MixPalEditor::layoutTrack (juce::Rectangle<int> area)
{
    auto bar = area.removeFromTop (32);
    instrumentBox.setBounds (bar.removeFromLeft (190).reduced (0, 2));
    bar.removeFromLeft (10);
    listenButton.setBounds (bar.removeFromLeft (150));
    bar.removeFromLeft (10);
    activeButton.setBounds (bar.removeFromLeft (110).reduced (0, 4));
    tryLevelButton.setBounds (bar.removeFromRight (120));

    area.removeFromTop (10);
    graph.setBounds (area.removeFromTop (320));
    area.removeFromTop (12);

    knobPanel = area.removeFromRight (520);
    area.removeFromRight (12);
    recommendations.setBounds (area);

    auto inner = knobPanel.reduced (12);
    auto title = inner.removeFromTop (26);
    compButton.setBounds (title.removeFromRight (80).withSizeKeepingCentre (80, 24));
    hpfButton.setBounds (title.removeFromRight (70).withSizeKeepingCentre (70, 24));

    const int w = inner.getWidth() / 5;
    auto row1 = inner.removeFromTop (inner.getHeight() / 2);
    for (auto* k : { &amountKnob, &hpfKnob, &warmthKnob, &gainKnob, &unmaskKnob })
        k->setBounds (row1.removeFromLeft (w));
    for (auto* k : { &thrKnob, &ratioKnob, &attackKnob, &releaseKnob, &makeupKnob })
        k->setBounds (inner.removeFromLeft (w));
}

void MixPalEditor::layoutHub (juce::Rectangle<int> area)
{
    auto bar = area.removeFromTop (32);
    genreBox.setBounds (bar.removeFromLeft (150).reduced (0, 2));
    bar.removeFromLeft (8);
    styleBox.setBounds (bar.removeFromLeft (160).reduced (0, 2));
    bar.removeFromLeft (8);
    compareBox.setBounds (bar.removeFromLeft (170).reduced (0, 2));
    bar.removeFromLeft (8);
    loadRefButton.setBounds (bar.removeFromLeft (120));
    activeButton.setBounds (bar.removeFromRight (110).reduced (0, 4));
    bar.removeFromRight (10);
    analyzeButton.setBounds (bar.removeFromRight (150));
    bar.removeFromRight (8);
    heardStyleButton.setBounds (bar.removeFromRight (64));
    myStyleButton.setBounds (bar.removeFromRight (78));

    area.removeFromTop (10);
    auto left = area.removeFromLeft (400);
    area.removeFromLeft (12);
    trackTable.setBounds (left);

    graph.setBounds (area.removeFromTop (260));
    area.removeFromTop (12);

    knobPanel = area.removeFromBottom (150);
    area.removeFromBottom (12);
    mixAdvice.setBounds (area.removeFromLeft (area.getWidth() / 2 + 20));
    area.removeFromLeft (12);
    masterPanel.setBounds (area);

    auto inner = knobPanel.reduced (12);
    auto title = inner.removeFromTop (26);
    limButton.setBounds (title.removeFromRight (90).withSizeKeepingCentre (90, 24));
    monoButton.setBounds (title.removeFromRight (110).withSizeKeepingCentre (110, 24));
    compButton.setBounds (title.removeFromRight (80).withSizeKeepingCentre (80, 24));

    const int w = inner.getWidth() / 8;
    for (auto* k : { &amountKnob, &thrKnob, &ratioKnob, &makeupKnob, &monoKnob, &widthKnob, &driveKnob, &ceilingKnob })
        k->setBounds (inner.removeFromLeft (w));
    for (auto* k : { &attackKnob, &releaseKnob, &gainKnob })
        k->setBounds ({});
}
