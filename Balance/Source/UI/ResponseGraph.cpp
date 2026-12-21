#include "ResponseGraph.h"
#include "Theme.h"

#include <cmath>

namespace balance::ui
{

namespace
{
    constexpr double kMinF = 20.0, kMaxF = 20000.0;
    constexpr double kRangeDb = 16.0;
}

void ResponseGraph::setCurves (const DisplayCurves& newData)
{
    data = newData;

    lrDiffer = false;
    for (std::size_t i = 0; i < data.corrL.size() && i < data.corrR.size(); ++i)
        if (std::fabs (data.corrL[i] - data.corrR[i]) > 0.15f)
        {
            lrDiffer = true;
            break;
        }

    repaint();
}

juce::Rectangle<float> ResponseGraph::plotArea() const
{
    return getLocalBounds().toFloat().reduced (14.0f, 12.0f).withTrimmedLeft (30.0f).withTrimmedBottom (18.0f);
}

float ResponseGraph::freqToX (double f, juce::Rectangle<float> r) const
{
    const double t = std::log (f / kMinF) / std::log (kMaxF / kMinF);
    return r.getX() + (float) t * r.getWidth();
}

float ResponseGraph::dbToY (double db, juce::Rectangle<float> r) const
{
    const double t = (db + kRangeDb) / (2.0 * kRangeDb);
    return r.getBottom() - (float) t * r.getHeight();
}

juce::Path ResponseGraph::makePath (const std::vector<float>& freq, const std::vector<float>& db,
                                    juce::Rectangle<float> r, float addDb) const
{
    juce::Path p;
    const std::size_t n = std::min (freq.size(), db.size());

    for (std::size_t i = 0; i < n; ++i)
    {
        const float x = freqToX ((double) freq[i], r);
        const float y = dbToY ((double) (db[i] + addDb), r);
        if (i == 0) p.startNewSubPath (x, y);
        else        p.lineTo (x, y);
    }
    return p;
}

void ResponseGraph::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();

    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff04050a), 0.0f, b.getY(),
                                             juce::Colour (0xff0e0b20), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 16.0f);

    const auto plot = plotArea();

    // ---- Rejilla
    g.setFont (font (10.5f));

    for (int db = -15; db <= 15; db += 5)
    {
        const float y = dbToY ((double) db, plot);
        g.setColour (juce::Colours::white.withAlpha (db == 0 ? 0.20f : 0.06f));
        g.fillRect (plot.getX(), y - 0.5f, plot.getWidth(), 1.0f);

        g.setColour (textDim.withAlpha (0.8f));
        g.drawText ((db > 0 ? "+" : "") + juce::String (db),
                    juce::Rectangle<float> (b.getX() + 4.0f, y - 7.0f, 30.0f, 14.0f).toNearestInt(),
                    juce::Justification::centredRight);
    }

    const double marks[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    for (const double f : marks)
    {
        const float x = freqToX (f, plot);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (x - 0.5f, plot.getY(), 1.0f, plot.getHeight());

        g.setColour (textDim.withAlpha (0.8f));
        const juce::String label = f >= 1000 ? juce::String (f / 1000.0, 0) + "k" : juce::String ((int) f);
        g.drawText (label, juce::Rectangle<float> (x - 18.0f, plot.getBottom() + 3.0f, 36.0f, 14.0f).toNearestInt(),
                    juce::Justification::centred);
    }

    // ---- Curvas
    if (data.freq.empty())
        return;

    {
        juce::Graphics::ScopedSaveState saveState (g);
        g.reduceClipRegion (plot.expanded (0.0f, 4.0f).toNearestInt());

        const auto devL = makePath (data.freq, data.devL, plot);
        const auto corrL = makePath (data.freq, data.corrL, plot);

        // Desviación del audífono (violeta)
        g.setColour (violet.withAlpha (0.18f));
        g.strokePath (devL, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (violet.withAlpha (0.85f));
        g.strokePath (devL, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Corrección (cian, con resplandor)
        g.setColour (cyan.withAlpha (0.14f));
        g.strokePath (corrL, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (cyan);
        g.strokePath (corrL, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (lrDiffer)
        {
            const auto corrR = makePath (data.freq, data.corrR, plot);
            g.setColour (cyan.withAlpha (0.55f));
            g.strokePath (corrR, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Resultado: desviación + corrección + el headroom que se quitó (debería quedar cerca de 0)
        std::vector<float> result (data.devL.size());
        for (std::size_t i = 0; i < result.size() && i < data.corrL.size(); ++i)
            result[i] = data.devL[i] + data.corrL[i] + data.headroomDb;

        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.strokePath (makePath (data.freq, result, plot),
                      juce::PathStrokeType (1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // ---- Leyenda
    auto legend = juce::Rectangle<float> (plot.getX() + 10.0f, plot.getY() + 6.0f, 360.0f, 16.0f);
    auto item = [&] (juce::Colour c, const juce::String& label, float w)
    {
        g.setColour (c);
        g.fillEllipse (legend.getX(), legend.getCentreY() - 3.0f, 6.0f, 6.0f);
        g.setColour (textDim);
        g.setFont (font (11.0f, true));
        g.drawText (label, legend.withTrimmedLeft (12.0f).withWidth (w).toNearestInt(), juce::Justification::centredLeft);
        legend.removeFromLeft (w + 16.0f);
    };

    item (violet, "HEADPHONE VS TARGET", 128.0f);
    item (cyan, "CORRECTION", 84.0f);
    item (juce::Colours::white, "RESULT", 52.0f);

    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (b.reduced (0.5f), 16.0f, 1.0f);
}

} // namespace balance::ui
