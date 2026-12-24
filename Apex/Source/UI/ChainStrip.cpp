#include "ChainStrip.h"
#include "Theme.h"
#include "../PluginProcessor.h"

namespace apex::ui
{

namespace
{
    juce::Colour categoryColour (const std::string& cat)
    {
        if (cat == "Core")   return cyan;
        if (cat == "Modern") return accentAt (0.5f);
        return violet;
    }
}

ChainStrip::ChainStrip (ApexProcessor& p) : processor (p)
{
    chainCache = processor.getChain();
    startTimerHz (10);
}

ChainStrip::~ChainStrip()
{
    stopTimer();
}

void ChainStrip::setSelected (int moduleIndex)
{
    if (selected == moduleIndex) return;
    selected = moduleIndex;
    repaint();
    if (onSelectionChanged) onSelectionChanged (selected);
}

void ChainStrip::timerCallback()
{
    const auto now = processor.getChain();
    if (now != chainCache)
    {
        chainCache = now;
        if (selected >= 0 && std::find (chainCache.begin(), chainCache.end(), selected) == chainCache.end())
            setSelected (chainCache.empty() ? -1 : chainCache.front());
    }
    repaint();       // el estado de bypass puede cambiar por automatización
}

void ChainStrip::layoutChips()
{
    chips.clear();
    auto r = getLocalBounds().toFloat().reduced (4.0f, 8.0f);
    const int n = (int) chainCache.size();
    const float addW = 46.0f;
    const float gap = 8.0f;
    const float w = n > 0 ? juce::jmin (150.0f, (r.getWidth() - addW - gap * (float) n) / (float) n) : 0.0f;

    for (int k = 0; k < n; ++k)
    {
        Chip c;
        c.module = chainCache[(size_t) k];
        c.bounds = r.removeFromLeft (w);
        c.power = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ c.bounds.getX() + 16.0f, c.bounds.getCentreY() });
        chips.push_back (c);
        r.removeFromLeft (gap);
    }
    addButton = r.removeFromLeft (addW);
}

void ChainStrip::paint (juce::Graphics& g)
{
    layoutChips();
    const auto& reg = apex::registry();

    for (size_t k = 0; k < chips.size(); ++k)
    {
        const auto& c = chips[k];
        const auto& info = reg[(size_t) c.module];
        const bool sel = c.module == selected;
        const bool byp = processor.isBypassed (c.module);
        const auto col = categoryColour (info.category);

        if (sel)
        {
            g.setColour (col.withAlpha (0.12f));
            g.fillRoundedRectangle (c.bounds.expanded (3.0f), 13.0f);
        }
        g.setColour (sel ? panelHi.brighter (0.08f) : panelHi);
        g.fillRoundedRectangle (c.bounds, 10.0f);
        g.setColour (sel ? col : outline);
        g.drawRoundedRectangle (c.bounds.reduced (0.5f), 10.0f, sel ? 1.5f : 1.0f);

        // punto de encendido (bypass)
        g.setColour (byp ? juce::Colour (0xff3a3d50) : col);
        g.fillEllipse (c.power.reduced (2.0f));
        if (! byp)
        {
            g.setColour (col.withAlpha (0.3f));
            g.drawEllipse (c.power.expanded (1.5f), 1.5f);
        }

        g.setColour (byp ? textDim.withAlpha (0.6f) : text);
        g.setFont (font (12.0f, true));
        g.drawFittedText (info.name, c.bounds.withTrimmedLeft (30.0f).withTrimmedRight (6.0f).toNearestInt(),
                          juce::Justification::centredLeft, 2);

        // flecha de orden entre fichas
        if (k + 1 < chips.size())
        {
            g.setColour (textDim.withAlpha (0.5f));
            const float x = c.bounds.getRight() + 4.0f, y = c.bounds.getCentreY();
            juce::Path a; a.addTriangle (x - 2.5f, y - 3.5f, x - 2.5f, y + 3.5f, x + 2.5f, y);
            g.fillPath (a);
        }
    }

    // botón "+"
    g.setColour (panelHi);
    g.fillRoundedRectangle (addButton, 10.0f);
    g.setColour (cyan.withAlpha (0.8f));
    g.drawRoundedRectangle (addButton.reduced (0.5f), 10.0f, 1.0f);
    g.setFont (font (22.0f, true));
    g.drawText ("+", addButton.toNearestInt(), juce::Justification::centred);

    if (chips.empty())
    {
        g.setColour (textDim);
        g.setFont (font (12.0f));
        g.drawText ("Empty chain: press + to add modules", getLocalBounds().withTrimmedLeft (60), juce::Justification::centredLeft);
    }
}

void ChainStrip::mouseDown (const juce::MouseEvent& e)
{
    const auto pos = e.position;

    if (addButton.contains (pos))
    {
        showAddMenu();
        return;
    }

    for (const auto& c : chips)
    {
        if (c.power.expanded (4.0f).contains (pos))
        {
            processor.toggleBypass (c.module);
            repaint();
            return;
        }
        if (c.bounds.contains (pos))
        {
            setSelected (c.module);
            return;
        }
    }
}

void ChainStrip::showAddMenu()
{
    const auto& reg = apex::registry();
    juce::PopupMenu menu;

    for (const char* cat : { "Core", "Modern", "Vintage" })
    {
        menu.addSectionHeader (juce::String (cat).toUpperCase());
        for (int m = 0; m < (int) reg.size(); ++m)
            if (reg[(size_t) m].category == cat)
            {
                const bool inChain = std::find (chainCache.begin(), chainCache.end(), m) != chainCache.end();
                menu.addItem (m + 1, reg[(size_t) m].name, ! inChain, inChain);
            }
    }

    juce::Component::SafePointer<ChainStrip> safeThis (this);
    menu.setLookAndFeel (&getLookAndFeel());   // mismo estilo que el plugin
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withParentComponent (getTopLevelComponent()), [safeThis] (int result)
    {
        if (safeThis == nullptr || result <= 0) return;
        auto chainNow = safeThis->processor.getChain();
        const int m = result - 1;
        if (std::find (chainNow.begin(), chainNow.end(), m) != chainNow.end()) return;

        // el Maximizer suele ir al final: los módulos nuevos se insertan antes de él
        const int maxIdx = apex::findModule ("maxim");
        auto it = std::find (chainNow.begin(), chainNow.end(), maxIdx);
        if (m != maxIdx && it != chainNow.end()) chainNow.insert (it, m);
        else chainNow.push_back (m);

        safeThis->processor.setChain (chainNow);
        safeThis->chainCache = chainNow;
        safeThis->setSelected (m);
        safeThis->repaint();
    });
}

} // namespace apex::ui
