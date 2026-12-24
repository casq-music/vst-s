#include "PluginEditor.h"
#include "CasqStyle.h"
#include "CasqIcons.h"
#include "UI/Theme.h"

// Cuadro de mensaje DENTRO de la ventana del plugin (una ventana aparte en Windows arranca con Direct2D y traba)
static void showInsideMessage (juce::Component* parent, juce::MessageBoxIconType icon, const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (icon).withTitle (title).withMessage (message)
                                      .withButton ("OK").withParentComponent (parent), nullptr);
}


using namespace mirror::ui;

namespace
{
    constexpr int kWidth = 1100;
    constexpr int kHeight = 740;
}

//==============================================================================
MirrorEditor::MirrorEditor (MirrorProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      sourceView (p),
      presetBar (p.presetManager),
      envelopeView (p.apvts),
      startKnob     (p.apvts, "start",     "Start"),
      endKnob       (p.apvts, "end",       "End"),
      speedKnob     (p.apvts, "speed",     "Speed"),
      loopStartKnob (p.apvts, "loopStart", "Loop In"),
      loopEndKnob   (p.apvts, "loopEnd",   "Loop Out"),
      coarseKnob    (p.apvts, "coarse",    "Coarse"),
      fineKnob      (p.apvts, "fine",      "Fine"),
      sinesKnob     (p.apvts, "sines",     "Tone"),
      noiseKnob     (p.apvts, "noise",     "Noise"),
      brightKnob    (p.apvts, "bright",    "Bright"),
      formantKnob   (p.apvts, "formant",   "Formant"),
      inharmKnob    (p.apvts, "inharm",    "Inharm"),
      attackKnob    (p.apvts, "attack",    "Attack"),
      decayKnob     (p.apvts, "decay",     "Decay"),
      sustainKnob   (p.apvts, "sustain",   "Sustain"),
      releaseKnob   (p.apvts, "release",   "Release"),
      voicesKnob    (p.apvts, "voices",    "Voices"),
      unisonKnob    (p.apvts, "unison",    "Unison"),
      detuneKnob    (p.apvts, "detune",    "Detune"),
      widthKnob     (p.apvts, "width",     "Width"),
      glideKnob     (p.apvts, "glide",     "Glide"),
      velocityKnob  (p.apvts, "velocity",  "Velocity"),
      outKnob       (p.apvts, "out",       "Out")
{
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (sourceView);
    addAndMakeVisible (presetBar);
    addAndMakeVisible (envelopeView);

    for (auto* k : { &startKnob, &endKnob, &speedKnob, &loopStartKnob, &loopEndKnob, &coarseKnob, &fineKnob,
                     &sinesKnob, &noiseKnob, &brightKnob, &formantKnob, &inharmKnob,
                     &attackKnob, &decayKnob, &sustainKnob, &releaseKnob,
                     &voicesKnob, &unisonKnob, &detuneKnob, &widthKnob, &glideKnob, &velocityKnob, &outKnob })
        addAndMakeVisible (*k);

    // Carga de samples
    loadButton.setColour (juce::TextButton::buttonColourId, cyan.withAlpha (0.14f));
    loadButton.setColour (juce::TextButton::textColourOffId, text);
    loadButton.setColour (juce::ComboBox::outlineColourId, cyan.withAlpha (0.7f));
    loadButton.onClick = [this] { chooseFile(); };
    addAndMakeVisible (loadButton);

    recButton.setColour (juce::TextButton::buttonColourId, violet.withAlpha (0.14f));
    recButton.setColour (juce::TextButton::textColourOffId, text);
    recButton.onClick = [this]
    {
        if (audioProcessor.getRecordState() == MirrorProcessor::kRecIdle && ! audioProcessor.isInputArriving()
            && ! audioProcessor.isSidechainConnected())
        {
            showInsideMessage (this, juce::MessageBoxIconType::InfoIcon, "Mirror - REC",
                "REC records what comes into Mirror's sidechain.\n\n"
                "In Ableton Live: open Mirror's Sidechain section (the triangle on the device title bar), "
                "choose the track to record in \"Audio From\" (your vocal track, or a track with the mic), then press REC and play.");
            return;
        }
        audioProcessor.toggleRecording();
        updateRecButton();
    };
    recButton.setTooltip ("Record from the sidechain input: press REC, then play. It starts with the first sound "
                          "and stops when you press again (max 30 s).");
    addAndMakeVisible (recButton);

    checkButton.setColour (juce::TextButton::buttonColourId, violet.withAlpha (0.14f));
    checkButton.setColour (juce::TextButton::textColourOffId, text);
    checkButton.setTooltip ("Sample troubleshooter: tells you what's inside a file, why it doesn't load, and fixes it if it can.");
    checkButton.onClick = [this] { chooseFileToCheck(); };
    addAndMakeVisible (checkButton);

    sourceView.onLoadClicked = [this] { chooseFile(); };
    sourceView.onFileDropped = [this] (const juce::File& f) { askTypeAndLoad (f); };

    // Menús
    auto setupBox = [this] (juce::ComboBox& box, const juce::StringArray& items)
    {
        box.addItemList (items, 1);
        box.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (box);
    };
    setupBox (typeBox, MirrorProcessor::getTypeNames());
    setupBox (qualityBox, MirrorProcessor::getQualityNames());
    setupBox (rootBox, MirrorProcessor::getRootNames());
    setupBox (loopBox, { "Loop Off", "Loop", "Ping-Pong" });

    typeAttachment    = std::make_unique<ComboAttachment> (p.apvts, "type", typeBox);
    qualityAttachment = std::make_unique<ComboAttachment> (p.apvts, "quality", qualityBox);
    rootAttachment    = std::make_unique<ComboAttachment> (p.apvts, "root", rootBox);
    loopAttachment    = std::make_unique<ComboAttachment> (p.apvts, "loop", loopBox);

    typeBox.setTooltip ("What kind of sound the sample is. Changing it re-analyses the sample.");
    qualityBox.setTooltip ("Recreation detail. Higher = more partials / finer analysis and more CPU.");
    rootBox.setTooltip ("Which note plays the sample at its original pitch. Auto = detected pitch, tuned to the keyboard.");

    addAndMakeVisible (flatButton);
    addAndMakeVisible (keepButton);
    flatAttachment = std::make_unique<ButtonAttachment> (p.apvts, "flat", flatButton);
    keepAttachment = std::make_unique<ButtonAttachment> (p.apvts, "keep", keepButton);
    flatButton.setTooltip ("Flattens the original melody / vibrato so every note is steady.");
    keepButton.setTooltip ("Keeps the timbre (formants) when transposing. Best for vocals.");

    setSize (kWidth, kHeight);
    startTimerHz (30);
}

MirrorEditor::~MirrorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void MirrorEditor::timerCallback()
{
    sourceView.update();
    updateRecButton();
    if (audioProcessor.takeFinishedRecording())
        askType ("your recording", [safe = juce::Component::SafePointer<MirrorEditor> (this)] (mirror::SourceType type)
        {
            if (safe != nullptr)
                safe->audioProcessor.loadRecording (type);
        });
    envelopeView.refresh();
}

void MirrorEditor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a sample to recreate",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   audioProcessor.getAudioWildcard());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<MirrorEditor> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr)
                                  return;
                              const auto file = fc.getResult();
                              if (file.existsAsFile())
                                  safe->askTypeAndLoad (file);
                          });
}

void MirrorEditor::askTypeAndLoad (const juce::File& file)
{
    askType (file.getFileNameWithoutExtension(), [safe = juce::Component::SafePointer<MirrorEditor> (this), file] (mirror::SourceType type)
    {
        if (safe == nullptr)
            return;
        juce::String error;
        if (! safe->audioProcessor.loadFile (file, type, error))
            safe->showSampleReport (file, true);      // explica por qué no se pudo y qué hacer
    });
}

void MirrorEditor::chooseFileToCheck()
{
    checkChooser = std::make_unique<juce::FileChooser> ("Check a sample (troubleshooter)",
                                                        juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*");
    checkChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [safe = juce::Component::SafePointer<MirrorEditor> (this)] (const juce::FileChooser& fc)
                               {
                                   if (safe != nullptr && fc.getResult().existsAsFile())
                                       safe->showSampleReport (fc.getResult(), false);
                               });
}

// Ventana del solucionador: qué tiene el archivo, qué problemas encontró y qué se puede hacer
void MirrorEditor::showSampleReport (const juce::File& file, bool afterFailedLoad)
{
    const auto report = audioProcessor.checkFile (file);
    const bool canOpen = report.decodable || (! afterFailedLoad && report.problems.empty());

    auto* window = new juce::AlertWindow ("Sample troubleshooter",
                                          (afterFailedLoad ? "Mirror couldn't load \"" : "\"") + file.getFileName() + "\"\n\n"
                                              + juce::String (report.text()),
                                          afterFailedLoad ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::InfoIcon,
                                          this);
    if (canOpen && ! afterFailedLoad)
        window->addButton ("Load it", 1);
    if (report.decodable)
        window->addButton ("Save fixed WAV", 2);
    window->addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    addAndMakeVisible (window);                               // dentro de la ventana del plugin
    window->setTopLeftPosition (getLocalBounds().getCentre() - window->getLocalBounds().getCentre());

    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<MirrorEditor> (this), file] (int result)
        {
            if (safe == nullptr)
                return;
            if (result == 1)
                safe->askTypeAndLoad (file);
            else if (result == 2)
            {
                juce::File saved;
                juce::String error;
                if (safe->audioProcessor.saveFixedCopy (file, saved, error))
                {
                    showInsideMessage (safe.getComponent(), juce::MessageBoxIconType::InfoIcon, "Sample troubleshooter",
                                                            "Saved a fixed copy:\n" + saved.getFullPathName()
                                                                + "\n\nIt's a normal 24-bit WAV, so it opens anywhere. Loading it now.");
                    safe->askTypeAndLoad (saved);
                }
                else
                    showInsideMessage (safe.getComponent(), juce::MessageBoxIconType::WarningIcon, "Sample troubleshooter", error);
            }
        }), true);
}

void MirrorEditor::updateRecButton()
{
    const int s = audioProcessor.getRecordState();
    if (s == MirrorProcessor::kRecArmed)
        recButton.setButtonText (audioProcessor.isInputArriving() ? "WAITING..." : "NO INPUT");
    else if (s == MirrorProcessor::kRecRecording)
        recButton.setButtonText ("STOP  " + juce::String (audioProcessor.getRecordedSeconds(), 1) + " s");
    else
        recButton.setButtonText ("REC");
    recButton.setColour (juce::TextButton::buttonColourId,
                         (s == MirrorProcessor::kRecArmed || s == MirrorProcessor::kRecRecording) ? juce::Colour (0xffff5a6e)
                                                                                                    : violet.withAlpha (0.14f));
}

void MirrorEditor::askType (const juce::String& name, std::function<void (mirror::SourceType)> onChosen)
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("What kind of sound is \"" + name + "\"?");
    menu.addItem (1, "Auto - detect it for me");
    menu.addSeparator();
    menu.addItem (2, "Tonal - bass, lead, pad, keys, plucks");
    menu.addItem (3, "Bell - bells, mallets, metallic, inharmonic");
    menu.addItem (4, "Voice - vocals, choirs, speech");
    menu.addItem (5, "Drums - kicks, snares, hits, one-shots");
    menu.addItem (6, "Texture - noise, ambience, risers, FX");

    menu.setLookAndFeel (&getLookAndFeel());   // mismo estilo que el plugin
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadButton).withMinimumWidth (300).withParentComponent (this),
                        [onChosen] (int result)
                        {
                            if (result > 0)
                                onChosen ((mirror::SourceType) (result - 1));
                        });
}

//==============================================================================
void MirrorEditor::paint (juce::Graphics& g)
{
    casq::style::drawChassis (g, getLocalBounds().toFloat());

    // Logo (mismo sistema de luces para todos los plugins CASQ)
    casq::icons::draw (g, headerArea.withWidth (40).toFloat(), casq::icons::Icon::mirror);

    g.setColour (text);
    g.setFont (font (28.0f, true));
    g.drawText ("MIRROR", headerArea.withTrimmedLeft (60).withHeight (headerArea.getHeight() - 14),
                juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (font (11.0f, true));
    g.drawText ("RESYNTHESIS SYNTH", headerArea.withTrimmedLeft (62).withTrimmedTop (headerArea.getHeight() - 22),
                juce::Justification::centredLeft);

    // Leyendas de los menús de la fuente
    g.setFont (font (10.5f, true));
    g.setColour (textDim);
    g.drawText ("TYPE", typeCaption, juce::Justification::centredRight);
    g.drawText ("QUALITY", qualityCaption, juce::Justification::centredRight);
    g.drawText ("ROOT", rootCaption, juce::Justification::centredRight);

    // Paneles
    auto drawPanel = [&g] (juce::Rectangle<int> r, const juce::String& title)
    {
        casq::style::drawRecessedPanel (g, r.toFloat(), 16.0f);
        g.setColour (outline.withAlpha (0.8f));
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 16.0f, 1.0f);

        g.setColour (textDim);
        g.setFont (font (11.5f, true));
        g.drawText (title, r.withTrimmedLeft (18).withHeight (34), juce::Justification::centredLeft);
    };

    drawPanel (playPanel,   "PLAY");
    drawPanel (timbrePanel, "TIMBRE");
    drawPanel (ampPanel,    "AMP");
    drawPanel (voicePanel,  "VOICE");

    // Luz de fondo de menús y botones (backlight)
    casq::style::drawHalos (g, *this);
}

void MirrorEditor::resized()
{
    auto area = getLocalBounds().reduced (18);

    headerArea = area.removeFromTop (60);
    outKnob.setBounds (headerArea.removeFromRight (74));
    {
        auto h = headerArea.withTrimmedLeft (300).withTrimmedRight (24);
        presetBar.setBounds (h.withSizeKeepingCentre (juce::jmin (h.getWidth(), 420), 32));
    }

    area.removeFromTop (6);

    // Barra de la fuente
    barArea = area.removeFromTop (32);
    {
        auto bar = barArea;
        loadButton.setBounds (bar.removeFromLeft (130));
        bar.removeFromLeft (8);
        recButton.setBounds (bar.removeFromLeft (110));
        bar.removeFromLeft (8);
        checkButton.setBounds (bar.removeFromLeft (110));

        auto place = [&bar] (juce::Rectangle<int>& caption, juce::ComboBox& box, int captionW, int boxW)
        {
            box.setBounds (bar.removeFromRight (boxW).reduced (0, 2));
            bar.removeFromRight (8);
            caption = bar.removeFromRight (captionW);
            bar.removeFromRight (20);
        };
        place (rootCaption, rootBox, 40, 96);
        place (qualityCaption, qualityBox, 58, 110);
        place (typeCaption, typeBox, 40, 120);
    }

    area.removeFromTop (10);
    sourceView.setBounds (area.removeFromTop (290));
    area.removeFromTop (14);

    // Cuatro paneles
    const int gap = 12;
    playPanel = area.removeFromLeft (336);
    area.removeFromLeft (gap);
    timbrePanel = area.removeFromLeft (256);
    area.removeFromLeft (gap);
    voicePanel = area.removeFromRight (210);
    area.removeFromRight (gap);
    ampPanel = area;

    // --- PLAY: 6 knobs (3 x 2) + menú de loop + FLAT
    {
        auto inner = playPanel.reduced (12);
        auto title = inner.removeFromTop (26);
        flatButton.setBounds (title.removeFromRight (64).withSizeKeepingCentre (64, 24));
        title.removeFromRight (6);
        loopBox.setBounds (title.removeFromRight (112).withSizeKeepingCentre (112, 24));

        const int w = inner.getWidth() / 4;
        auto row1 = inner.removeFromTop (inner.getHeight() / 2);
        startKnob.setBounds (row1.removeFromLeft (w));
        endKnob.setBounds (row1.removeFromLeft (w));
        speedKnob.setBounds (row1.removeFromLeft (w));
        coarseKnob.setBounds (row1);
        loopStartKnob.setBounds (inner.removeFromLeft (w));
        loopEndKnob.setBounds (inner.removeFromLeft (w));
        inner.removeFromLeft (w);
        fineKnob.setBounds (inner);
    }

    // --- TIMBRE: 5 knobs + KEEP FORMANTS
    {
        auto inner = timbrePanel.reduced (12);
        auto title = inner.removeFromTop (26);
        keepButton.setBounds (title.removeFromRight (130).withSizeKeepingCentre (130, 24));

        const int w = inner.getWidth() / 3;
        auto row1 = inner.removeFromTop (inner.getHeight() / 2);
        sinesKnob.setBounds (row1.removeFromLeft (w));
        noiseKnob.setBounds (row1.removeFromLeft (w));
        brightKnob.setBounds (row1);
        auto row2 = inner.withTrimmedLeft (w / 2).withTrimmedRight (w / 2);
        formantKnob.setBounds (row2.removeFromLeft (row2.getWidth() / 2));
        inharmKnob.setBounds (row2);
    }

    // --- AMP: envolvente + ADSR
    {
        auto inner = ampPanel.reduced (12);
        inner.removeFromTop (26);
        envelopeView.setBounds (inner.removeFromTop (inner.getHeight() / 2 - 6).reduced (4, 2));
        inner.removeFromTop (8);
        const int w = inner.getWidth() / 4;
        attackKnob.setBounds (inner.removeFromLeft (w));
        decayKnob.setBounds (inner.removeFromLeft (w));
        sustainKnob.setBounds (inner.removeFromLeft (w));
        releaseKnob.setBounds (inner);
    }

    // --- VOICE: 6 knobs (2 x 3)
    {
        auto inner = voicePanel.reduced (12);
        inner.removeFromTop (26);
        const int h = inner.getHeight() / 3;
        for (auto pair : { std::pair<LabelledKnob*, LabelledKnob*> { &voicesKnob, &unisonKnob },
                           std::pair<LabelledKnob*, LabelledKnob*> { &detuneKnob, &widthKnob },
                           std::pair<LabelledKnob*, LabelledKnob*> { &glideKnob, &velocityKnob } })
        {
            auto row = inner.removeFromTop (h);
            pair.first->setBounds (row.removeFromLeft (row.getWidth() / 2));
            pair.second->setBounds (row);
        }
    }
}
