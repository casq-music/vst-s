#include "ModuleVisual.h"
#include "CasqStyle.h"
#include "Theme.h"
#include "../PluginProcessor.h"

#include <cmath>

namespace apex::ui
{

namespace
{
    constexpr double kMinF = 20.0, kMaxF = 20000.0;
    constexpr float kRangeDb = 15.0f;

    bool isAny (const std::string& id, std::initializer_list<const char*> ids)
    {
        for (auto* i : ids) if (id == i) return true;
        return false;
    }
}

ModuleVisual::ModuleVisual (ApexProcessor& p) : processor (p)
{
    setOpaque (true);   // pinta todo su rectángulo: la ventana no se redibuja detrás en cada cuadro
    for (int i = 0; i < 160; ++i)
        freqs.push_back (kMinF * std::pow (kMaxF / kMinF, (double) i / 159.0));
    response.assign (freqs.size(), 0.0);
}

ModuleVisual::~ModuleVisual()
{
    stopTimer();
    processor.setScopeModule (-1);
}

ModuleVisual::Kind ModuleVisual::kindFor (int m)
{
    if (m < 0) return Kind::none;
    const std::string& id = apex::registry()[(size_t) m].id;
    if (id == "imager") return Kind::scope;
    if (id == "exciter") return Kind::transfer;
    if (isAny (id, { "eq1", "eq2", "dyneq", "match", "clarity", "shaper", "stabilizer", "rebalance", "stemeq", "veq", "vtape" }))
        return Kind::response;
    return Kind::history;    // dyn, maxim, bass, vcomp, vlimit, unlimiter, impact, lowfocus
}

void ModuleVisual::setModule (int m)
{
    module = m;
    kind = kindFor (m);
    history.fill (0.0f);
    std::fill (scopeBuf.begin(), scopeBuf.end(), 0.0f);
    correlation = 0.0f;
    std::fill (response.begin(), response.end(), 0.0);
    settingsCurve.assign (freqs.size(), 0.0);
    sideCurve.assign (freqs.size(), 0.0);
    hasSide = false;

    // Qué curvas se dibujan según el módulo
    preview.reset();
    usesPreview = usesLive = false;
    if (kind == Kind::response)
    {
        const std::string& id = apex::registry()[(size_t) m].id;
        usesPreview = isAny (id, { "eq1", "eq2", "dyneq", "veq", "vtape", "rebalance", "stemeq" });
        usesLive    = isAny (id, { "dyneq", "match", "clarity", "shaper", "stabilizer" });
        if (usesPreview)
        {
            preview = apex::registry()[(size_t) m].create();
            const double sr = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
            preview->prepare (sr, 512);
            previewValues.assign (apex::registry()[(size_t) m].params.size(), 0.0f);
        }
    }
    setActive (active);
}

void ModuleVisual::setActive (bool shouldRun)
{
    active = shouldRun;
    processor.setScopeModule (active && kind == Kind::scope ? module : -1);
    if (active && kind != Kind::none) startTimerHz (30);
    else stopTimer();
    repaint();
}

void ModuleVisual::timerCallback()
{
    if (module < 0) return;

    switch (kind)
    {
        case Kind::response:
        {
            if (usesPreview && preview != nullptr)
            {
                for (size_t p = 0; p < previewValues.size(); ++p)
                    previewValues[p] = processor.apvts.getRawParameterValue (ApexProcessor::paramId (module, (int) p))->load();
                preview->setParams (previewValues.data());
                std::vector<double> s;
                if (preview->settingsResponseDb (freqs, s) && s.size() == settingsCurve.size())
                    settingsCurve = s;
                std::vector<double> sd;
                hasSide = preview->sideResponseDb (freqs, sd) && sd.size() == sideCurve.size();
                if (hasSide) sideCurve = sd;
            }
            if (usesLive)
            {
                std::vector<double> r;
                if (processor.getModuleResponse (module, freqs, r) && r.size() == response.size())
                    response = r;
            }
            break;
        }
        case Kind::scope:
        {
            int got;
            while ((got = processor.pullScope (pull.data(), (int) pull.size() / 2)) > 0)
                for (int i = 0; i < got; ++i)
                {
                    scopeBuf[(size_t) (scopePos * 2)]     = pull[(size_t) (i * 2)];
                    scopeBuf[(size_t) (scopePos * 2 + 1)] = pull[(size_t) (i * 2 + 1)];
                    scopePos = (scopePos + 1) % kScopePoints;
                }
            double lr = 0, ll = 0, rr = 0;
            for (int i = 0; i < kScopePoints; ++i)
            {
                const double l = scopeBuf[(size_t) (i * 2)], r = scopeBuf[(size_t) (i * 2 + 1)];
                lr += l * r; ll += l * l; rr += r * r;
            }
            const float c = (ll > 1e-12 && rr > 1e-12) ? (float) (lr / std::sqrt (ll * rr)) : 0.0f;
            correlation += (c - correlation) * 0.2f;
            break;
        }
        case Kind::history:
            history[(size_t) historyPos] = processor.getModuleMeter (module);
            historyPos = (historyPos + 1) % kHistory;
            break;
        case Kind::transfer:
        case Kind::none:
            break;
    }
    repaint();
}

void ModuleVisual::paint (juce::Graphics& g)
{
    g.fillAll (casq::style::chassisColour);   // esquinas redondeadas con el color del chasis
    const auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff04050a), 0.0f, b.getY(),
                                             juce::Colour (0xff120b1e), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 12.0f);

    const auto area = b.reduced (10.0f);

    if (! active)
    {
        g.setColour (textDim);
        g.setFont (font (12.0f));
        g.drawText ("Visuals off", area.toNearestInt(), juce::Justification::centred);
    }
    else
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (b.toNearestInt());
        switch (kind)
        {
            case Kind::response: paintResponse (g, area); break;
            case Kind::scope:    paintScope (g, area);    break;
            case Kind::history:  paintHistory (g, area);  break;
            case Kind::transfer: paintTransfer (g, area); break;
            case Kind::none:     break;
        }
    }

    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (b.reduced (0.5f), 12.0f, 1.0f);
}

//==============================================================================
void ModuleVisual::paintResponse (juce::Graphics& g, juce::Rectangle<float> r)
{
    r.removeFromBottom (12.0f);
    auto xOf = [&] (double f) { return r.getX() + r.getWidth() * (float) (std::log (f / kMinF) / std::log (kMaxF / kMinF)); };
    auto yOf = [&] (double db) { return r.getCentreY() - (float) db / kRangeDb * r.getHeight() * 0.5f; };

    g.setFont (font (9.5f));
    for (double f : { 100.0, 1000.0, 10000.0 })
    {
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (xOf (f) - 0.5f, r.getY(), 1.0f, r.getHeight());
        g.setColour (textDim.withAlpha (0.7f));
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (xOf (f) - 15.0f, r.getBottom(), 30.0f, 12.0f).toNearestInt(), juce::Justification::centred);
    }
    for (float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
    {
        g.setColour (juce::Colours::white.withAlpha (db == 0.0f ? 0.16f : 0.05f));
        g.fillRect (r.getX(), yOf (db) - 0.5f, r.getWidth(), 1.0f);
    }

    // Curva de los knobs (en los EQ estáticos es la principal; en el Dynamic EQ, la tenue de fondo)
    const std::string& curId = apex::registry()[(size_t) module].id;
    const bool dynamicOnly = ! usesPreview;
    const bool bothCurves = usesPreview && usesLive;
    const std::vector<double>& mainCurve = usesPreview && ! bothCurves ? settingsCurve : response;

    if (bothCurves)
    {
        juce::Path s;
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const float x = xOf (freqs[i]);
            const float y = juce::jlimit (r.getY(), r.getBottom(), yOf (settingsCurve[i]));
            if (i == 0) s.startNewSubPath (x, y); else s.lineTo (x, y);
        }
        g.setColour (violet.withAlpha (0.55f));
        g.strokePath (s, juce::PathStrokeType (1.2f));
    }
    juce::ignoreUnused (dynamicOnly);

    // Lados (Stem EQ): curva morada
    if (hasSide)
    {
        juce::Path sp;
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const float x = xOf (freqs[i]);
            const float y = juce::jlimit (r.getY(), r.getBottom(), yOf (sideCurve[i]));
            if (i == 0) sp.startNewSubPath (x, y); else sp.lineTo (x, y);
        }
        g.setColour (violet.withAlpha (0.25f));
        g.strokePath (sp, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (violet);
        g.strokePath (sp, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Batería (Rebalance y Stem EQ): actúa sobre los golpes, no sobre frecuencias -> barra aparte
    if (curId == "rebalance" || curId == "stemeq")
    {
        const int idx = curId == "rebalance" ? 2 : 3;
        const float setting = processor.apvts.getRawParameterValue (ApexProcessor::paramId (module, idx))->load();
        const float maxOnHits = curId == "rebalance" ? setting : setting * 0.5f;      // dB en los golpes más fuertes
        const float live = processor.getModuleMeter (module);

        auto bar = juce::Rectangle<float> (r.getX() + 8.0f, r.getBottom() - 30.0f, r.getWidth() - 16.0f, 22.0f);
        g.setColour (juce::Colour (0xcc0b0c12));
        g.fillRoundedRectangle (bar.expanded (4.0f, 3.0f), 6.0f);
        auto track = bar.withTrimmedLeft (bar.getWidth() * 0.42f).withTrimmedRight (40.0f).withSizeKeepingCentre (bar.getWidth() * 0.58f - 40.0f, 6.0f);
        g.setColour (juce::Colour (0xff23263a));
        g.fillRoundedRectangle (track, 3.0f);
        const float cx = track.getCentreX();
        auto valX = [&] (float db) { return cx + juce::jlimit (-1.0f, 1.0f, db / 6.0f) * track.getWidth() * 0.5f; };
        g.setColour (violet.withAlpha (0.6f));
        g.fillRoundedRectangle (juce::Rectangle<float> (std::min (cx, valX (maxOnHits)), track.getY(), std::fabs (valX (maxOnHits) - cx), track.getHeight()), 3.0f);
        g.setColour (cyan);
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ valX (live), track.getCentreY() }));
        g.setColour (textDim);
        g.setFont (font (9.5f, true));
        g.drawText ("DRUMS (HITS)", bar.withWidth (bar.getWidth() * 0.42f).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (text);
        g.drawText ((maxOnHits > 0 ? "+" : "") + juce::String (maxOnHits, 1) + " dB", bar.removeFromRight (40.0f).toNearestInt(), juce::Justification::centredRight);
    }

    juce::Path line, fill;
    for (size_t i = 0; i < freqs.size(); ++i)
    {
        const float x = xOf (freqs[i]);
        const float y = juce::jlimit (r.getY(), r.getBottom(), yOf (mainCurve[i]));
        if (i == 0) { line.startNewSubPath (x, y); fill.startNewSubPath (x, yOf (0)); fill.lineTo (x, y); }
        else        { line.lineTo (x, y); fill.lineTo (x, y); }
    }
    fill.lineTo (r.getRight(), yOf (0));
    fill.closeSubPath();

    g.setColour (cyan.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (cyan.withAlpha (0.2f));
    g.strokePath (line, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setGradientFill (juce::ColourGradient (cyan, r.getX(), 0.0f, violet, r.getRight(), 0.0f, false));
    g.strokePath (line, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    g.setColour (textDim);
    g.setFont (font (10.0f, true));
    const std::string& id = apex::registry()[(size_t) module].id;
    g.drawText (id == "stemeq" ? "MID (GREEN) / SIDE (VIOLET)"
                : id == "rebalance" ? "MID RESPONSE"
                : bothCurves ? "SETTINGS (VIOLET) / LIVE (GREEN)"
                : usesLive ? "LIVE RESPONSE (MOVES WITH THE MUSIC)" : "RESPONSE",
                r.removeFromTop (14.0f).toNearestInt(), juce::Justification::centredLeft);
}

void ModuleVisual::paintScope (juce::Graphics& g, juce::Rectangle<float> r)
{
    auto meter = r.removeFromBottom (22.0f);
    const float side = juce::jmin (r.getWidth(), r.getHeight());
    const auto sq = juce::Rectangle<float> (side, side).withCentre (r.getCentre());
    const auto c = sq.getCentre();
    const float rad = side * 0.5f;

    // guías: ejes L, R, M (vertical) y S (horizontal)
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawEllipse (sq.reduced (1.0f), 1.0f);
    g.drawLine (c.x, sq.getY(), c.x, sq.getBottom(), 1.0f);
    g.drawLine (sq.getX(), c.y, sq.getRight(), c.y, 1.0f);
    g.drawLine (c.x - rad * 0.707f, c.y - rad * 0.707f, c.x + rad * 0.707f, c.y + rad * 0.707f, 1.0f);
    g.drawLine (c.x - rad * 0.707f, c.y + rad * 0.707f, c.x + rad * 0.707f, c.y - rad * 0.707f, 1.0f);
    g.setColour (textDim.withAlpha (0.7f));
    g.setFont (font (9.5f, true));
    g.drawText ("L", juce::Rectangle<float> (c.x - rad * 0.72f - 12.0f, c.y - rad * 0.72f - 12.0f, 12.0f, 12.0f).toNearestInt(), juce::Justification::centred);
    g.drawText ("R", juce::Rectangle<float> (c.x + rad * 0.72f, c.y - rad * 0.72f - 12.0f, 12.0f, 12.0f).toNearestInt(), juce::Justification::centred);
    g.drawText ("M", juce::Rectangle<float> (c.x + 3.0f, sq.getY(), 12.0f, 12.0f).toNearestInt(), juce::Justification::centred);

    // puntos: M en vertical, S en horizontal (escala automática suave)
    float peak = 0.0f;
    for (float v : scopeBuf) peak = std::max (peak, std::fabs (v));
    const float scale = rad * 0.9f / std::max (0.05f, peak * 1.2f);

    for (int i = 0; i < kScopePoints; ++i)
    {
        const float l = scopeBuf[(size_t) (i * 2)], rr = scopeBuf[(size_t) (i * 2 + 1)];
        const float x = c.x + (rr - l) * 0.7071f * scale;
        const float y = c.y - (l + rr) * 0.7071f * scale;
        const float age = (float) ((i - scopePos + kScopePoints) % kScopePoints) / (float) kScopePoints;   // 0 viejo .. 1 nuevo
        g.setColour (accentAt (1.0f - age).withAlpha (0.15f + 0.55f * age));
        g.fillRect (x - 0.8f, y - 0.8f, 1.6f, 1.6f);
    }

    // correlación: -1 (fase invertida) .. +1 (mono)
    auto bar = meter.reduced (20.0f, 7.0f);
    g.setColour (juce::Colour (0xff23263a));
    g.fillRoundedRectangle (bar, 3.0f);
    const float cx = bar.getCentreX();
    const float px = cx + correlation * bar.getWidth() * 0.5f;
    g.setColour (correlation < 0.0f ? juce::Colour (0xffff6b6b) : cyan);
    g.fillRoundedRectangle (juce::Rectangle<float> (std::min (cx, px), bar.getY(), std::fabs (px - cx), bar.getHeight()), 3.0f);
    g.setColour (textDim);
    g.setFont (font (9.5f, true));
    g.drawText ("-1", meter.removeFromLeft (18.0f).toNearestInt(), juce::Justification::centred);
    g.drawText ("+1", meter.removeFromRight (18.0f).toNearestInt(), juce::Justification::centred);
    g.drawText ("CORRELATION " + juce::String (correlation, 2), r.removeFromTop (14.0f).toNearestInt(), juce::Justification::centredLeft);
}

void ModuleVisual::paintHistory (juce::Graphics& g, juce::Rectangle<float> r)
{
    const std::string& id = apex::registry()[(size_t) module].id;
    const bool isBoost = isAny (id, { "unlimiter", "impact", "lowfocus" });
    const float maxDb = isBoost ? 12.0f : 24.0f;

    g.setFont (font (10.0f, true));
    g.setColour (textDim);
    g.drawText (isBoost ? "TRANSIENT ACTIVITY (dB)" : "GAIN REDUCTION (dB)", r.removeFromTop (14.0f).toNearestInt(), juce::Justification::centredLeft);

    g.setFont (font (9.5f));
    for (float db : { 3.0f, 6.0f, 12.0f, 18.0f })
    {
        if (db > maxDb) continue;
        const float y = r.getY() + r.getHeight() * db / maxDb;
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (r.getX(), y - 0.5f, r.getWidth(), 1.0f);
        g.setColour (textDim.withAlpha (0.7f));
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (r.getRight() - 22.0f, y - 12.0f, 20.0f, 11.0f).toNearestInt(), juce::Justification::centredRight);
    }

    juce::Path area, line;
    for (int k = 0; k < kHistory; ++k)
    {
        const float v = juce::jlimit (0.0f, maxDb, history[(size_t) ((historyPos + k) % kHistory)]);
        const float x = r.getX() + r.getWidth() * (float) k / (float) (kHistory - 1);
        const float y = r.getY() + r.getHeight() * v / maxDb;
        if (k == 0) { area.startNewSubPath (x, r.getY()); area.lineTo (x, y); line.startNewSubPath (x, y); }
        else        { area.lineTo (x, y); line.lineTo (x, y); }
    }
    area.lineTo (r.getRight(), r.getY());
    area.closeSubPath();

    g.setGradientFill (juce::ColourGradient (violet.withAlpha (0.05f), 0.0f, r.getY(), violet.withAlpha (0.35f), 0.0f, r.getBottom(), false));
    g.fillPath (area);
    g.setColour (violet);
    g.strokePath (line, juce::PathStrokeType (1.6f));

    const float now = history[(size_t) ((historyPos + kHistory - 1) % kHistory)];
    g.setColour (text);
    g.setFont (font (16.0f, true));
    g.drawText (juce::String (now, 1) + " dB", r.removeFromBottom (22.0f).toNearestInt(), juce::Justification::centredRight);
}

void ModuleVisual::paintTransfer (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setFont (font (10.0f, true));
    g.setColour (textDim);
    g.drawText ("TRANSFER  (LOW / MID / HIGH)", r.removeFromTop (14.0f).toNearestInt(), juce::Justification::centredLeft);

    const float side = juce::jmin (r.getWidth(), r.getHeight());
    const auto sq = juce::Rectangle<float> (side, side).withCentre (r.getCentre());
    auto toX = [&] (float v) { return sq.getCentreX() + v * sq.getWidth() * 0.5f; };
    auto toY = [&] (float v) { return sq.getCentreY() - v * sq.getHeight() * 0.5f; };

    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawLine (toX (-1), toY (0), toX (1), toY (0), 1.0f);
    g.drawLine (toX (0), toY (-1), toX (0), toY (1), 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.drawLine (toX (-1), toY (-1), toX (1), toY (1), 1.0f);

    auto param = [&] (int i) { return processor.apvts.getRawParameterValue (ApexProcessor::paramId (module, i))->load(); };
    const int mode = (int) param (5);

    for (int band = 0; band < 3; ++band)
    {
        const float d = param (2 + band) / 100.0f;
        const float gdrv = dbToGain (d * 24.0f);
        juce::Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const float x = -1.0f + 2.0f * (float) i / 120.0f;
            float sat;
            switch (mode)
            {
                case 0:  sat = satSoft (x * gdrv); break;
                case 2:  sat = satTape (x * gdrv); break;
                case 3:  sat = satRetro (x * gdrv); break;
                default: sat = satTube (x * gdrv); break;
            }
            const float y = juce::jlimit (-1.2f, 1.2f, x + (sat / gdrv - x) * d * 2.0f);
            if (i == 0) p.startNewSubPath (toX (x), toY (y)); else p.lineTo (toX (x), toY (y));
        }
        g.setColour (accentAt ((float) band / 2.0f));
        g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

} // namespace apex::ui
