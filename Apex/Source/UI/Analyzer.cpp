#include "Analyzer.h"
#include "CasqStyle.h"
#include "Theme.h"
#include "../PluginProcessor.h"

#include <cmath>

namespace apex::ui
{

namespace
{
    constexpr float kMinF = 20.0f, kMaxF = 20000.0f;
    constexpr float kTopDb = 0.0f, kBottomDb = -90.0f;
}

Analyzer::Analyzer (ApexProcessor& p) : processor (p)
{
    setOpaque (true);   // pinta todo su rectángulo: la ventana no se redibuja detrás en cada cuadro
    for (auto* c : { &in, &out }) c->display.fill (kBottomDb);

    powerButton.setToggleState (processor.isAnalyzerOn(), juce::dontSendNotification);
    powerButton.onClick = [this]
    {
        processor.setAnalyzerOn (powerButton.getToggleState());
        for (auto* c : { &in, &out }) c->display.fill (kBottomDb);
        repaint();
    };
    addAndMakeVisible (powerButton);
    startTimerHz (30);
}

Analyzer::~Analyzer()
{
    stopTimer();
}

void Analyzer::resized()
{
    auto b = getLocalBounds().reduced (14, 12);
    b.removeFromRight (130);
    powerButton.setBounds (b.removeFromTop (26).removeFromRight (112));
}

void Analyzer::timerCallback()
{
    const bool on = powerButton.getToggleState();
    for (bool isOut : { false, true })
    {
        if (! on) break;
        auto& c = isOut ? out : in;
        int got = 0;
        while ((got = processor.pullAnalyzer (isOut, pullBuf.data(), (int) pullBuf.size())) > 0)
            for (int i = 0; i < got; ++i)
            {
                c.ring[(size_t) c.writePos] = pullBuf[(size_t) i];
                c.writePos = (c.writePos + 1) % kSize;
            }
        analyse (c);
    }

    // medidores con caída suave
    shownPeak = std::max (processor.getOutputPeakDb(), shownPeak - 1.5f);
    shownLufs = shownLufs + (processor.getLufs() - shownLufs) * 0.25f;
    repaint();
}

void Analyzer::analyse (Channel& c)
{
    for (int i = 0; i < kSize; ++i)
        fftData[(size_t) i] = c.ring[(size_t) ((c.writePos + i) % kSize)];
    std::fill (fftData.begin() + kSize, fftData.end(), 0.0f);

    window.multiplyWithWindowingTable (fftData.data(), (size_t) kSize);
    fft.performFrequencyOnlyForwardTransform (fftData.data());

    const float sr = (float) juce::jmax (8000.0, processor.getSampleRate());
    const float binHz = sr / (float) kSize;
    const float norm = 2.0f / (float) kSize * 2.0f;          // ventana Hann: ganancia coherente 0.5

    for (int k = 0; k < kPoints; ++k)
    {
        const float f0 = kMinF * std::pow (kMaxF / kMinF, (float) k / kPoints);
        const float f1 = kMinF * std::pow (kMaxF / kMinF, (float) (k + 1) / kPoints);
        const int b0 = juce::jlimit (1, kSize / 2 - 1, (int) (f0 / binHz));
        const int b1 = juce::jlimit (b0, kSize / 2 - 1, (int) (f1 / binHz));
        float mx = 0.0f;
        for (int b = b0; b <= b1; ++b) mx = std::max (mx, fftData[(size_t) b]);

        // inclinación de +3 dB/octava: el ruido rosa (y una mezcla equilibrada) se ve plano
        const float fc = std::sqrt (f0 * f1);
        const float db = juce::Decibels::gainToDecibels (mx * norm, -120.0f) + 3.0f * std::log2 (fc / 1000.0f);

        float& d = c.display[(size_t) k];
        d = db > d ? d + (db - d) * 0.6f : d + (db - d) * 0.12f;      // sube rápido, baja lento
    }
}

float Analyzer::freqToX (float f, juce::Rectangle<float> r) const
{
    return r.getX() + r.getWidth() * std::log (f / kMinF) / std::log (kMaxF / kMinF);
}

float Analyzer::dbToY (float db, juce::Rectangle<float> r) const
{
    return r.getY() + r.getHeight() * (kTopDb - db) / (kTopDb - kBottomDb);
}

void Analyzer::paint (juce::Graphics& g)
{
    g.fillAll (casq::style::chassisColour);   // esquinas redondeadas con el color del chasis
    const auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff04050a), 0.0f, b.getY(),
                                             juce::Colour (0xff120b1e), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 16.0f);

    auto area = b.reduced (14.0f, 12.0f);
    auto meters = area.removeFromRight (120.0f);
    area.removeFromRight (10.0f);
    const auto plot = area.withTrimmedBottom (16.0f).withTrimmedLeft (26.0f);

    // Rejilla
    g.setFont (font (10.5f));
    for (float db = -80.0f; db <= -10.0f; db += 10.0f)
    {
        const float y = dbToY (db, plot);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRect (plot.getX(), y - 0.5f, plot.getWidth(), 1.0f);
        g.setColour (textDim.withAlpha (0.7f));
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (b.getX() + 6.0f, y - 7.0f, 30.0f, 14.0f).toNearestInt(),
                    juce::Justification::centredLeft);
    }
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = freqToX (f, plot);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRect (x - 0.5f, plot.getY(), 1.0f, plot.getHeight());
        g.setColour (textDim.withAlpha (0.7f));
        g.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000.0f)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (x - 18.0f, plot.getBottom() + 2.0f, 36.0f, 14.0f).toNearestInt(),
                    juce::Justification::centred);
    }

    const bool on = powerButton.getToggleState();
    if (! on)
    {
        g.setColour (textDim);
        g.setFont (font (13.0f));
        g.drawText ("Analyzer off (saves CPU)", plot.toNearestInt(), juce::Justification::centred);
    }

    // Curvas
    auto makePath = [&] (const std::array<float, kPoints>& d, bool closed)
    {
        juce::Path p;
        for (int k = 0; k < kPoints; ++k)
        {
            const float f = kMinF * std::pow (kMaxF / kMinF, ((float) k + 0.5f) / kPoints);
            const float x = freqToX (f, plot);
            const float y = juce::jlimit (plot.getY(), plot.getBottom(), dbToY (d[(size_t) k], plot));
            if (k == 0) p.startNewSubPath (x, closed ? plot.getBottom() : y), p.lineTo (x, y);
            else        p.lineTo (x, y);
        }
        if (closed) { p.lineTo (plot.getRight(), plot.getBottom()); p.closeSubPath(); }
        return p;
    };

    if (on)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (plot.toNearestInt());

        g.setColour (violet.withAlpha (0.55f));
        g.strokePath (makePath (in.display, false), juce::PathStrokeType (1.2f));

        g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.22f), 0.0f, plot.getY(), cyan.withAlpha (0.0f), 0.0f, plot.getBottom(), false));
        g.fillPath (makePath (out.display, true));
        const auto outPath = makePath (out.display, false);
        g.setColour (cyan.withAlpha (0.18f));
        g.strokePath (outPath, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (cyan);
        g.strokePath (outPath, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Leyenda
    g.setFont (font (11.0f, true));
    g.setColour (cyan);   g.drawText ("OUT", juce::Rectangle<float> (plot.getX() + 8.0f, plot.getY() + 4.0f, 40.0f, 14.0f).toNearestInt(), juce::Justification::centredLeft);
    g.setColour (violet); g.drawText ("IN",  juce::Rectangle<float> (plot.getX() + 46.0f, plot.getY() + 4.0f, 40.0f, 14.0f).toNearestInt(), juce::Justification::centredLeft);

    // Medidores
    auto drawMeter = [&] (juce::Rectangle<float> r, const juce::String& label, float value, const juce::String& unit,
                          float lo, float hi, juce::Colour c)
    {
        g.setColour (panelHi);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (textDim);
        g.setFont (font (10.5f, true));
        g.drawText (label, r.withHeight (20.0f).toNearestInt(), juce::Justification::centred);
        g.setColour (text);
        g.setFont (font (20.0f, true));
        g.drawText (value <= lo ? juce::String ("-inf") : juce::String (value, 1), r.withTrimmedTop (18.0f).withHeight (28.0f).toNearestInt(), juce::Justification::centred);
        g.setColour (textDim);
        g.setFont (font (10.0f));
        g.drawText (unit, r.withTrimmedTop (44.0f).withHeight (14.0f).toNearestInt(), juce::Justification::centred);

        auto bar = r.withTrimmedTop (62.0f).reduced (14.0f, 6.0f);
        g.setColour (juce::Colour (0xff23263a));
        g.fillRoundedRectangle (bar, 3.0f);
        const float t = juce::jlimit (0.0f, 1.0f, (value - lo) / (hi - lo));
        g.setColour (c);
        g.fillRoundedRectangle (bar.withTrimmedTop (bar.getHeight() * (1.0f - t)), 3.0f);
    };

    const float h = meters.getHeight() / 2.0f - 5.0f;
    drawMeter (meters.removeFromTop (h), "PEAK", shownPeak, "dBFS", -60.0f, 0.0f, shownPeak > -0.3f ? juce::Colour (0xffff6b6b) : cyan);
    meters.removeFromTop (10.0f);
    drawMeter (meters.removeFromTop (h), "LOUDNESS", shownLufs, "LUFS (M)", -40.0f, 0.0f, violet);

    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (b.reduced (0.5f), 16.0f, 1.0f);
}

} // namespace apex::ui
