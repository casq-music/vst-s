#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <vector>

// Estilo "físico" compartido por los plugins CASQ: chasis negro mate, paneles hundidos,
// cápsulas con luz de fondo (backlight) y knobs de dos niveles con una pestaña de color.
// Todo se dibuja con vectores en el momento: no hay imágenes.
namespace casq::style
{
    inline const juce::Colour violet { 0xffbd61ff };
    inline const juce::Colour cyan   { 0xff61ffbd };

    // Color base del chasis (para que las vistas animadas pinten sus esquinas y puedan ser opacas)
    inline const juce::Colour chassisColour { 0xff0e0f15 };

    // En Windows JUCE dibuja con la tarjeta gráfica (Direct2D). Con repintados seguidos eso trababa la
    // interfaz de Live, así que los plugins CASQ dibujan con la CPU (con sus imágenes guardadas en caché).
    inline void useSoftwareRenderer (juce::Component& editor)
    {
        auto apply = [] (juce::Component& c)
        {
            if (auto* peer = c.getPeer())
            {
                const auto engines = peer->getAvailableRenderingEngines();
                const int software = engines.indexOf ("Software Renderer");
                if (software >= 0 && peer->getCurrentRenderingEngine() != software)
                    peer->setCurrentRenderingEngine (software);
            }
        };
        apply (editor);
        juce::Component::SafePointer<juce::Component> safe (&editor);
        juce::Timer::callAfterDelay (300, [safe, apply] { if (safe != nullptr) apply (*safe); });
    }

    inline juce::Path rounded (juce::Rectangle<float> r, float radius)
    {
        juce::Path p;
        p.addRoundedRectangle (r, radius);
        return p;
    }

    // Desenfoque propio (3 pasadas de caja, sobre una imagen de CPU).
    // OJO: juce::DropShadow crea por dentro una imagen "nativa", que en Windows es de la tarjeta gráfica (Direct2D):
    // leerla y difuminarla ahí es lentísimo (segundos con decenas de sombras). Por eso no se usa.
    inline juce::Image blurredMask (const juce::Path& shape, int w, int h, int radius)
    {
        juce::Image mask (juce::Image::SingleChannel, w, h, true, juce::SoftwareImageType());
        {
            juce::Graphics gm (mask);
            gm.setColour (juce::Colours::white);
            gm.fillPath (shape);
        }
        const int r = juce::jmax (1, juce::roundToInt ((float) radius * 0.5f));
        juce::Image::BitmapData bd (mask, juce::Image::BitmapData::readWrite);
        std::vector<int> line ((size_t) juce::jmax (w, h));
        auto pass = [&] (int count, int length, auto pixel)
        {
            for (int n = 0; n < count; ++n)
                for (int rep = 0; rep < 3; ++rep)
                {
                    for (int i = 0; i < length; ++i) line[(size_t) i] = *pixel (n, i);
                    int sum = 0;
                    for (int i = -r; i <= r; ++i) sum += (i >= 0 && i < length) ? line[(size_t) i] : 0;
                    const int div = r * 2 + 1;
                    for (int i = 0; i < length; ++i)
                    {
                        *pixel (n, i) = (juce::uint8) (sum / div);
                        const int add = i + r + 1, sub = i - r;
                        sum += (add < length ? line[(size_t) add] : 0) - (sub >= 0 ? line[(size_t) sub] : 0);
                    }
                }
        };
        pass (h, w, [&] (int y, int x) { return bd.getPixelPointer (x, y); });
        pass (w, h, [&] (int x, int y) { return bd.getPixelPointer (x, y); });
        return mask;
    }

    // Sombra difuminada GUARDADA: el desenfoque se calcula una sola vez por forma y tamaño, y después solo se copia.
    // (Calcularlo en cada repintado bloqueaba la interfaz de Live cuando los pads o knobs se redibujaban seguido.)
    inline void cachedShadow (juce::Graphics& g, juce::Rectangle<float> r, float corner, float alpha, int blur,
                              juce::Point<int> offset, bool ellipse = false)
    {
        if (r.isEmpty() || alpha <= 0.0f)
            return;
        const int pad = blur + 2;
        const int w = juce::roundToInt (r.getWidth()), h = juce::roundToInt (r.getHeight());
        const auto dest = juce::Rectangle<int> (juce::roundToInt (r.getX()) - pad + offset.x, juce::roundToInt (r.getY()) - pad + offset.y,
                                                w + pad * 2, h + pad * 2);
        if (! g.clipRegionIntersects (dest))
            return;

        const auto key = juce::String (w) + "x" + juce::String (h) + "_" + juce::String (juce::roundToInt (corner * 10.0f))
                       + "_" + juce::String (blur) + (ellipse ? "e" : "r");
        static std::map<juce::String, juce::Image> cache;
        auto& img = cache[key];
        if (! img.isValid())
        {
            img = juce::Image (juce::Image::ARGB, w + pad * 2, h + pad * 2, true, juce::SoftwareImageType());
            juce::Graphics gi (img);
            juce::Path p;
            const auto local = juce::Rectangle<float> ((float) pad, (float) pad, (float) w, (float) h);
            if (ellipse) p.addEllipse (local); else p.addRoundedRectangle (local, corner);
            gi.setColour (juce::Colours::black);
            gi.drawImageAt (blurredMask (p, img.getWidth(), img.getHeight(), blur), 0, 0, true);
        }
        juce::Graphics::ScopedSaveState state (g);
        g.setOpacity (juce::jlimit (0.0f, 1.0f, alpha));
        g.drawImageAt (img, dest.getX(), dest.getY());
    }

    // Bisel: luz arriba, sombra abajo (piezas que sobresalen)
    inline void bevel (juce::Graphics& g, juce::Rectangle<float> r, float radius, float lightAlpha, float shadeAlpha)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (lightAlpha), r.getX(), r.getY(),
                                                 juce::Colours::black.withAlpha (shadeAlpha), r.getX(), r.getBottom(), false));
        g.drawRoundedRectangle (r.reduced (0.6f), radius, 1.2f);
    }

    // Sombra interior liviana: solo una franja degradada arriba + el borde (barata aunque se repinte 60 veces por segundo)
    inline void innerShade (juce::Graphics& g, juce::Rectangle<float> r, float radius, float strength = 1.0f)
    {
        const float depth = juce::jmin (14.0f, r.getHeight() * 0.25f);
        juce::Path band;
        band.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), depth, radius, radius, true, true, false, false);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.45f * strength), 0.0f, r.getY(),
                                                 juce::Colours::black.withAlpha (0.0f), 0.0f, r.getY() + depth, false));
        g.fillPath (band);
        g.setColour (juce::Colours::black.withAlpha (0.35f * strength));
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    // Chasis: el bloque negro mate de todo el plugin.
    // Color sólido + una franja de luz arriba (rellenar toda la ventana con degradado costaba ~4 ms por cuadro).
    inline void drawChassis (juce::Graphics& g, juce::Rectangle<float> bounds)
    {
        g.fillAll (juce::Colour (0xff030304));
        const auto chassis = bounds.reduced (4.0f);
        g.setColour (juce::Colour (0xff0e0f15));
        g.fillRoundedRectangle (chassis, 22.0f);

        const auto top = chassis.withHeight (juce::jmin (140.0f, chassis.getHeight() * 0.3f));
        if (g.clipRegionIntersects (top.toNearestInt()))
        {
            juce::Path band;
            band.addRoundedRectangle (top.getX(), top.getY(), top.getWidth(), top.getHeight(), 22.0f, 22.0f, true, true, false, false);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff17181f), 0.0f, top.getY(),
                                                     juce::Colour (0xff0e0f15), 0.0f, top.getBottom(), false));
            g.fillPath (band);
        }

        g.setColour (juce::Colours::white.withAlpha (0.09f));
        g.drawRoundedRectangle (chassis.reduced (0.6f), 22.0f, 1.2f);
    }

    // Panel hundido en el chasis
    inline void drawRecessedPanel (juce::Graphics& g, juce::Rectangle<float> r, float radius)
    {
        g.setColour (juce::Colour (0xff0e0f15));            // color sólido: rellenar grande con degradado cuesta más
        g.fillRoundedRectangle (r, radius);
        innerShade (g, r, radius);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawRoundedRectangle (r.reduced (0.5f).translated (0.0f, 1.0f), radius, 1.0f);
    }

    // Pantalla hundida: marco + vidrio oscuro
    inline juce::Rectangle<float> drawScreen (juce::Graphics& g, juce::Rectangle<float> area, float radius)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff050508), area.getX(), area.getY(),
                                                 juce::Colour (0xff1c1e27), area.getX(), area.getBottom(), false));
        g.fillRoundedRectangle (area, radius);
        const auto glass = area.reduced (4.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0d0f16), glass.getX(), glass.getY(),
                                                 juce::Colour (0xff07080c), glass.getX(), glass.getBottom(), false));
        g.fillRoundedRectangle (glass, juce::jmax (2.0f, radius - 4.0f));
        innerShade (g, glass, juce::jmax (2.0f, radius - 4.0f), 1.3f);
        return glass;
    }

    //==============================================================================
    // Cápsula con luz de fondo: la cara se ilumina desde abajo con "glowColour".
    // El halo de afuera lo pinta drawHalos() desde la ventana, para que no quede cortado.
    inline void drawCapsule (juce::Graphics& g, juce::Rectangle<float> r, bool hover, bool down,
                             bool active, juce::Colour glowColour = violet)
    {
        const float radius = r.getHeight() * 0.5f;
        const auto shape = rounded (r, radius);
        const float glow = active ? 1.0f : (hover ? 0.8f : 0.55f);

        const auto top    = juce::Colour (down ? 0xff1d1c2a : (hover ? 0xff2d2b40 : 0xff27263a));
        const auto bottom = juce::Colour (down ? 0xff15151f : 0xff191927);
        g.setGradientFill (juce::ColourGradient (top, r.getX(), r.getY(), bottom, r.getX(), r.getBottom(), false));
        g.fillPath (shape);

        g.setGradientFill (juce::ColourGradient (glowColour.withAlpha (0.0f), r.getX(), r.getY(),
                                                 glowColour.withAlpha ((active ? 0.26f : 0.16f) * glow), r.getX(), r.getBottom(), false));
        g.fillPath (shape);

        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (down ? 0.06f : 0.16f), r.getX(), r.getY(),
                                                 juce::Colours::black.withAlpha (0.45f), r.getX(), r.getBottom(), false));
        g.drawRoundedRectangle (r.reduced (0.6f), radius, 1.2f);

        g.setGradientFill (juce::ColourGradient (glowColour.withAlpha (0.0f), r.getX(), r.getCentreY(),
                                                 glowColour.withAlpha (0.55f * glow), r.getX(), r.getBottom(), false));
        g.drawRoundedRectangle (r.reduced (0.6f), radius, 1.0f);

        if (active)
        {
            g.setColour (glowColour.withAlpha (0.8f));
            g.drawRoundedRectangle (r.reduced (1.2f), radius, 1.4f);
        }
    }

    // Halo de luz detrás de una cápsula (se llama desde el componente que está DETRÁS de ella).
    // El desenfoque se calcula una sola vez por tamaño y color, y después solo se copia la imagen guardada.
    inline void drawHalo (juce::Graphics& g, juce::Rectangle<float> r, bool circle, juce::Colour colour, float amount = 1.0f)
    {
        r = r.reduced (1.0f, 2.0f);
        if (circle) r = r.withSizeKeepingCentre (r.getHeight(), r.getHeight());
        constexpr int pad = 24;
        const auto dest = r.expanded ((float) pad);
        if (r.isEmpty() || ! g.clipRegionIntersects (dest.toNearestInt()))
            return;

        const int w = juce::roundToInt (r.getWidth()), h = juce::roundToInt (r.getHeight());
        const auto key = juce::String (w) + "x" + juce::String (h) + "_" + juce::String::toHexString ((int) colour.getARGB())
                       + "_" + juce::String (juce::roundToInt (amount * 100.0f));
        static std::map<juce::String, juce::Image> cache;
        auto& img = cache[key];
        if (! img.isValid())
        {
            img = juce::Image (juce::Image::ARGB, w + pad * 2, h + pad * 2, true, juce::SoftwareImageType());
            juce::Graphics gi (img);
            juce::Path p;
            p.addRoundedRectangle (juce::Rectangle<float> ((float) pad, (float) pad, (float) w, (float) h), (float) h * 0.5f);
            auto layer = [&] (juce::Colour c, int blur, int dy)
            {
                gi.setColour (c);
                gi.drawImageAt (blurredMask (p.createPathWithRoundedCorners (0.0f), img.getWidth(), img.getHeight(), blur), 0, dy, true);
            };
            layer (juce::Colours::black.withAlpha (0.8f), 8, 3);
            layer (colour.withAlpha (0.55f * amount), 16, 2);
            layer (colour.withAlpha (0.35f * amount), 6, 1);
        }
        juce::Graphics::ScopedSaveState state (g);
        g.setOpacity (1.0f);          // drawImage usa la transparencia del último color elegido: se fija en 100 %
        g.drawImageAt (img, juce::roundToInt (dest.getX()), juce::roundToInt (dest.getY()));
    }

    // Botones redondos: las flechas < > y los que tienen la propiedad "casqCircle" (ej. la tuerca de Balance)
    inline bool isArrowButton (const juce::Component* c)
    {
        if (c != nullptr && (bool) c->getProperties().getWithDefault ("casqCircle", false))
            return true;
        if (auto* tb = dynamic_cast<const juce::TextButton*> (c))
            return tb->getButtonText() == "<" || tb->getButtonText() == ">";
        return false;
    }

    // El halo lo pinta el componente de atrás: si un botón se prende o apaga, hay que repintar también
    // alrededor (si no, quedaba el brillo verde viejo debajo de un botón apagado)
    inline void refreshHaloIfChanged (juce::Component& c, bool on)
    {
        auto& props = c.getProperties();
        const bool known = props.contains ("casqHaloOn");
        if (known && (bool) props["casqHaloOn"] == on)
            return;
        props.set ("casqHaloOn", on);
        if (! known)
            return;
        juce::Component::SafePointer<juce::Component> safe (&c);
        juce::MessageManager::callAsync ([safe]
        {
            if (safe != nullptr)
                if (auto* top = safe->getTopLevelComponent())
                    top->repaint (top->getLocalArea (safe.getComponent(), safe->getLocalBounds()).expanded (28));
        });
    }

    // Color de acento de un botón on/off (si el botón tiene uno propio, ej. módulos de Vision)
    inline juce::Colour toggleAccent (const juce::Button& b, juce::Colour fallback)
    {
        return b.isColourSpecified (juce::ToggleButton::tickColourId) ? b.findColour (juce::ToggleButton::tickColourId) : fallback;
    }

    // Pinta los halos de todos los menús y botones que hay dentro de "root" (llamar al final de su paint)
    inline void drawHalos (juce::Graphics& g, juce::Component& root, juce::Colour toggleFallback = cyan)
    {
        std::function<void (juce::Component&)> walk = [&] (juce::Component& parent)
        {
            for (auto* c : parent.getChildren())
            {
                if (! c->isVisible())
                    continue;

                const auto area = root.getLocalArea (c, c->getLocalBounds()).toFloat();

                if (dynamic_cast<juce::ComboBox*> (c) != nullptr)
                    drawHalo (g, area, false, violet);
                else if (auto* tg = dynamic_cast<juce::ToggleButton*> (c))
                {
                    const bool on = tg->getToggleState();
                    drawHalo (g, area.reduced (2.0f, 1.0f), false, on ? toggleAccent (*tg, toggleFallback) : violet, on ? 1.0f : 0.4f);
                }
                else if (auto* tb = dynamic_cast<juce::TextButton*> (c))
                {
                    const bool on = tb->getToggleState();
                    drawHalo (g, area, isArrowButton (c), on ? toggleAccent (*tb, toggleFallback) : violet);
                }
                else if (c->getNumChildComponents() > 0 && ! c->isOpaque())
                    walk (*c);
            }
        };
        walk (root);
    }

    //==============================================================================
    // Knob de dos niveles: base ancha y baja + tapa con una pestaña de color que indica el valor
    inline void drawKnobBody (juce::Graphics& g, juce::Point<float> centre, float baseRadius, float size,
                              float angle, juce::Colour tabColour)
    {
        const auto base = juce::Rectangle<float> (baseRadius * 2.0f, baseRadius * 2.0f).withCentre (centre);
        juce::Path basePath;
        basePath.addEllipse (base);
        cachedShadow (g, base, 0.0f, 0.75f, juce::jmax (3, (int) (size * 0.10f)), { 0, (int) juce::jmax (2.0f, size * 0.035f) }, true);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff262833), centre.x, base.getY(),
                                                 juce::Colour (0xff0d0e14), centre.x, base.getBottom(), false));
        g.fillPath (basePath);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.14f), centre.x, base.getY(),
                                                 juce::Colours::black.withAlpha (0.4f), centre.x, base.getBottom(), false));
        g.drawEllipse (base.reduced (0.6f), 1.2f);

        const float capRadius = baseRadius * 0.66f;
        const auto cap = juce::Rectangle<float> (capRadius * 2.0f, capRadius * 2.0f).withCentre (centre.translated (0.0f, -size * 0.012f));
        juce::Path capPath;
        capPath.addEllipse (cap);
        cachedShadow (g, cap, 0.0f, 0.7f, juce::jmax (2, (int) (size * 0.07f)), { 0, (int) juce::jmax (2.0f, size * 0.03f) }, true);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3c4a), cap.getCentreX() - capRadius * 0.4f, cap.getY(),
                                                 juce::Colour (0xff121319), cap.getCentreX() + capRadius * 0.3f, cap.getBottom(), true));
        g.fillPath (capPath);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.20f), cap.getCentreX(), cap.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), cap.getCentreX(), cap.getCentreY(), false));
        g.drawEllipse (cap.reduced (0.7f), 1.3f);

        const float len = capRadius * 0.55f, wid = juce::jmax (3.0f, capRadius * 0.24f);
        juce::Path tab;
        tab.addRoundedRectangle (-wid * 0.5f, -capRadius * 1.02f, wid, len, wid * 0.35f);
        tab.applyTransform (juce::AffineTransform::rotation (angle).translated (cap.getCentre()));
        g.setColour (tabColour.withAlpha (0.35f));
        g.strokePath (tab, juce::PathStrokeType (4.0f));
        g.setGradientFill (juce::ColourGradient (tabColour.brighter (0.35f), cap.getCentreX(), cap.getY(),
                                                 tabColour.darker (0.35f), cap.getCentreX(), cap.getBottom(), false));
        g.fillPath (tab);
    }

    // Flecha < o > dibujada
    inline void drawArrow (juce::Graphics& g, juce::Point<float> c, bool left, juce::Colour colour)
    {
        juce::Path arrow;
        const float s = 4.5f, dir = left ? -1.0f : 1.0f;
        arrow.startNewSubPath (c.x - dir * s * 0.5f, c.y - s);
        arrow.lineTo (c.x + dir * s * 0.6f, c.y);
        arrow.lineTo (c.x - dir * s * 0.5f, c.y + s);
        g.setColour (colour);
        g.strokePath (arrow, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
