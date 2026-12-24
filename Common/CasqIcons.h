#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <map>
#include <tuple>

// Los mini logos de los plugins CASQ, todos con el mismo sistema para que se vean como una familia:
//   - dibujados con líneas del mismo grosor y puntas redondeadas, dentro del mismo cuadrado
//   - el mismo degradado verde CASQ -> morado CASQ
//   - encendidos como luces de neón: halo difuminado de color + núcleo casi blanco
// Son vectores: se dibujan una vez por tamaño, se guardan y luego solo se copian (casi sin CPU).
// Las imágenes intermedias son "de software" a propósito: en Windows JUCE usa Direct2D (GPU) y ahí
// leer/escribir píxeles o difuminar no funciona igual, y el logo podía quedar vacío.
namespace casq::icons
{
    enum class Icon { spice, crystals, crystalsLink, balance, apex, mirror, mixpal, vision, pulse };

    namespace detail
    {
        inline const juce::Colour cyan   { 0xff61ffbd };
        inline const juce::Colour violet { 0xffbd61ff };

        // Dibuja el icono en un cuadrado "b" (las coordenadas van de 0 a 1 dentro del cuadrado)
        inline void paintShape (juce::Graphics& g, juce::Rectangle<float> b, Icon icon)
        {
            const float u = b.getWidth();
            auto P = [&] (float x, float y) { return juce::Point<float> (b.getX() + x * u, b.getY() + y * u); };
            const juce::PathStrokeType stroke (u * 0.058f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
            const float pi = juce::MathConstants<float>::pi;

            g.setGradientFill (juce::ColourGradient (cyan, b.getX(), b.getY(), violet, b.getRight(), b.getBottom(), false));

            auto wave = [&] (auto fn, int steps = 60)
            {
                juce::Path p;
                for (int i = 0; i <= steps; ++i)
                {
                    const float t = (float) i / (float) steps;
                    const auto pt = P (0.08f + t * 0.84f, 0.5f - fn (t) * 0.30f);
                    if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
                }
                g.strokePath (p, stroke);
            };

            switch (icon)
            {
                case Icon::spice:          // onda saturada
                    wave ([pi] (float t) { return std::tanh (std::sin (t * 2.0f * pi) * 3.0f); });
                    break;

                case Icon::balance:        // onda que se va aplanando (la corrección)
                    wave ([pi] (float t) { return std::sin (t * 3.0f * pi) * (1.0f - t * 0.85f); });
                    break;

                case Icon::mixpal:         // dos ondas opuestas que se cruzan
                    for (int k = 0; k < 2; ++k)
                        wave ([pi, k] (float t) { return std::sin (t * 3.0f * pi + (float) k * pi) * (1.0f - std::abs (t - 0.5f)) * 0.9f; });
                    break;

                case Icon::crystals:       // cinco barras de resonancia
                {
                    const float h[5] = { 0.36f, 0.62f, 0.80f, 0.52f, 0.28f };
                    for (int i = 0; i < 5; ++i)
                    {
                        const float x = 0.18f + (float) i * 0.16f;
                        juce::Path p;
                        p.startNewSubPath (P (x, 0.5f - h[i] * 0.5f));
                        p.lineTo (P (x, 0.5f + h[i] * 0.5f));
                        g.strokePath (p, stroke);
                    }
                    break;
                }

                case Icon::mirror:         // barras reflejadas a los lados de un eje
                {
                    const float h[3] = { 0.72f, 0.46f, 0.24f };
                    for (int i = 0; i < 3; ++i)
                        for (int side = -1; side <= 1; side += 2)
                        {
                            const float x = 0.5f + (float) side * (0.15f + (float) i * 0.13f);
                            juce::Path p;
                            p.startNewSubPath (P (x, 0.5f - h[i] * 0.5f));
                            p.lineTo (P (x, 0.5f + h[i] * 0.5f));
                            g.strokePath (p, stroke);
                        }
                    juce::Path axis;
                    axis.startNewSubPath (P (0.5f, 0.08f));
                    axis.lineTo (P (0.5f, 0.92f));
                    g.strokePath (axis, juce::PathStrokeType (u * 0.03f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    break;
                }

                case Icon::apex:           // pico
                {
                    juce::Path p;
                    p.startNewSubPath (P (0.08f, 0.82f));
                    p.lineTo (P (0.36f, 0.40f));
                    p.lineTo (P (0.50f, 0.58f));
                    p.lineTo (P (0.70f, 0.16f));
                    p.lineTo (P (0.92f, 0.82f));
                    g.strokePath (p, stroke);
                    break;
                }

                case Icon::crystalsLink:   // cristal (rombo) con su centro
                {
                    juce::Path p;
                    p.startNewSubPath (P (0.5f, 0.10f));
                    p.lineTo (P (0.86f, 0.5f));
                    p.lineTo (P (0.5f, 0.90f));
                    p.lineTo (P (0.14f, 0.5f));
                    p.closeSubPath();
                    g.strokePath (p, stroke);
                    juce::Path facet;
                    facet.startNewSubPath (P (0.14f, 0.5f));
                    facet.lineTo (P (0.86f, 0.5f));
                    g.strokePath (facet, juce::PathStrokeType (u * 0.03f));
                    g.fillEllipse (juce::Rectangle<float> (u * 0.14f, u * 0.14f).withCentre (P (0.5f, 0.5f)));
                    break;
                }

                case Icon::vision:         // ojo
                {
                    juce::Path p;
                    p.startNewSubPath (P (0.06f, 0.5f));
                    p.quadraticTo (P (0.5f, 0.06f), P (0.94f, 0.5f));
                    p.quadraticTo (P (0.5f, 0.94f), P (0.06f, 0.5f));
                    p.closeSubPath();
                    g.strokePath (p, stroke);
                    const auto iris = juce::Rectangle<float> (u * 0.34f, u * 0.34f).withCentre (P (0.5f, 0.5f));
                    g.drawEllipse (iris, u * 0.05f);
                    g.fillEllipse (iris.reduced (u * 0.105f));
                    break;
                }

                case Icon::pulse:          // ondas que se expanden desde un golpe
                {
                    for (int k = 0; k < 3; ++k)
                    {
                        const float r = u * (0.15f + 0.135f * (float) k);
                        g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (P (0.5f, 0.5f)), u * 0.05f);
                    }
                    g.fillEllipse (juce::Rectangle<float> (u * 0.12f, u * 0.12f).withCentre (P (0.5f, 0.5f)));
                    break;
                }
            }
        }

        inline juce::Image blurred (const juce::Image& src, int down, int kernelSize, float radius)
        {
            const int w = juce::jmax (1, src.getWidth() / down), h = juce::jmax (1, src.getHeight() / down);
            juce::Image small = src.rescaled (w, h, juce::Graphics::highResamplingQuality);
            juce::Image out (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
            juce::ImageConvolutionKernel k (kernelSize);
            k.createGaussianBlur (radius);
            k.applyToImage (out, small, out.getBounds());
            return out;
        }

        // Núcleo de la luz: los colores del icono llevados hacia el blanco
        inline juce::Image hotCore (const juce::Image& src, float towardsWhite)
        {
            juce::Image out = src.createCopy();
            juce::Image::BitmapData bd (out, juce::Image::BitmapData::readWrite);
            for (int y = 0; y < out.getHeight(); ++y)
                for (int x = 0; x < out.getWidth(); ++x)
                {
                    const auto c = bd.getPixelColour (x, y);
                    if (c.getAlpha() > 0)
                        bd.setPixelColour (x, y, c.interpolatedWith (juce::Colours::white.withAlpha (c.getFloatAlpha()), towardsWhite));
                }
            return out;
        }

        // Reduce en pasos de a la mitad (promedia bien los píxeles: sin dientes ni pixelado)
        inline juce::Image shrinkTo (juce::Image img, int targetW, int targetH)
        {
            while (img.getWidth() / 2 >= targetW && img.getHeight() / 2 >= targetH)
                img = img.rescaled (img.getWidth() / 2, img.getHeight() / 2, juce::Graphics::highResamplingQuality);
            if (img.getWidth() != targetW || img.getHeight() != targetH)
                img = img.rescaled (targetW, targetH, juce::Graphics::highResamplingQuality);
            return img;
        }

        // Se dibuja a 4 veces la resolución final y se reduce a los píxeles exactos de la pantalla
        // (physScale = escala de Windows/macOS, ej. 1.25, 1.5, 2), así se ve nítido a cualquier escala.
        inline juce::Image render (Icon icon, int size, float physScale)
        {
            const int pad = size / 2;                 // espacio para que el halo no quede cortado
            const int logical = size + pad * 2;
            const int outPx = juce::jmax (8, juce::roundToInt ((float) logical * physScale));
            const float ss = (float) outPx * 4.0f / (float) logical;     // píxeles por punto al dibujar
            const int full = outPx * 4;

            juce::Image shape (juce::Image::ARGB, full, full, true, juce::SoftwareImageType());
            {
                juce::Graphics g (shape);
                paintShape (g, juce::Rectangle<float> ((float) pad * ss, (float) pad * ss, (float) size * ss, (float) size * ss), icon);
            }

            const float k = ss / 3.0f;                // el desenfoque se ajusta a la resolución
            const auto wide   = blurred (shape, juce::jmax (1, juce::roundToInt (6.0f * k)), 11, (float) size * 0.075f);
            const auto narrow = blurred (shape, juce::jmax (1, juce::roundToInt (3.0f * k)), 9, (float) size * 0.06f);
            const auto core   = hotCore (shape, 0.15f);

            juce::Image out (juce::Image::ARGB, full, full, true, juce::SoftwareImageType());
            {
                juce::Graphics g (out);
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.setOpacity (0.55f);                          // halo ancho, suave
                g.drawImage (wide, out.getBounds().toFloat());
                g.setOpacity (0.6f);                           // halo cercano a la línea
                g.drawImage (narrow, out.getBounds().toFloat());
                g.setOpacity (1.0f);
                g.drawImageAt (core, 0, 0);
            }
            return shrinkTo (out, outPx, outPx);
        }
    }

    // Dibuja el icono encendido, centrado en "box" (se usa el lado más corto)
    inline void draw (juce::Graphics& g, juce::Rectangle<float> box, Icon icon)
    {
        const int size = juce::jmax (8, (int) std::round (juce::jmin (box.getWidth(), box.getHeight())));
        const float physScale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        static std::map<std::tuple<int, int, int>, juce::Image> cache;
        auto& img = cache[{ (int) icon, size, juce::roundToInt (physScale * 100.0f) }];
        if (! img.isValid())
            img = detail::render (icon, size, physScale);

        const float pad = (float) (size / 2);
        const auto dest = juce::Rectangle<float> ((float) size, (float) size).withCentre (box.getCentre()).expanded (pad);
        juce::Graphics::ScopedSaveState s (g);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.setOpacity (1.0f);          // drawImage usa la transparencia del último color elegido: se fija en 100 %
        g.drawImage (img, dest);      // la imagen ya tiene los píxeles exactos: se copia 1 a 1
    }
}
