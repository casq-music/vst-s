#include "Modules.h"

// Módulo experimental: visualizador psicodélico estilo Windows Media Player.
// Cada cuadro se dibuja sobre el anterior con zoom/giro y se va apagando (estela), y encima la escena actual.
namespace vision::ui
{

namespace
{
    const char* sceneNames[] { "STARBURST", "TUNNEL", "RIBBONS", "KALEIDOSCOPE", "FOUNTAIN" };
}

VisualizerModule::VisualizerModule (VisionProcessor& p)
    : Module (p, 8, pink, { "vzScene", "vzChange" })
{
    particles.reserve (900);
    pickScene (true);
}

juce::Colour VisualizerModule::cycle (float offset, float bright) const
{
    static const uint32_t cols[] { palette::sky, palette::pink, palette::yellow, palette::green, palette::violet };
    float t = std::fmod (hue + offset, 1.0f);
    if (t < 0) t += 1.0f;
    t *= 5.0f;
    const int i = (int) t % 5;
    auto c = juce::Colour (palette::mix (cols[i], cols[(i + 1) % 5], t - std::floor (t)));
    return bright > 1.0f ? c.interpolatedWith (white, juce::jlimit (0.0f, 1.0f, bright - 1.0f)) : c.withMultipliedBrightness (juce::jmax (0.0f, bright));
}

// Brillo según el volumen de lo que se dibuja: oscuro si está bajo, pleno si está fuerte,
// y solo lo más fuerte se acerca al blanco (más contraste)
static float loudBright (float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    // Punto medio: lo bajo queda visible (no negro), lo fuerte brilla
    return 0.28f + 0.72f * std::pow (v, 1.3f) + (v > 0.85f ? (v - 0.85f) * 2.0f : 0.0f);
}

void VisualizerModule::pickScene (bool random)
{
    const int fixed = choice ("vzScene");
    if (fixed > 0 && ! random)
        scene = fixed - 1;
    else
    {
        int next = scene;
        while (next == scene)
            next = std::uniform_int_distribution<int> (0, numScenes - 1) (rng);
        scene = next;
    }
    static const double lengths[] { 15.0, 30.0, 60.0, 40.0 };
    sceneLength = lengths[juce::jlimit (0, 3, juce::jmin (3, choice ("vzChange")))] * std::uniform_real_distribution<double> (0.8, 1.25) (rng);
    sceneTime = 0.0;
    labelTime = 0.0;
}

void VisualizerModule::update (Engine& e)
{
    const auto area = content();
    static const int widths[] { 240, 360, 480, 720 };
    const int w = juce::jmin (widths[e.quality()], juce::jmax (32, area.getWidth()));
    const int h = juce::jmax (24, (int) ((float) w * (float) area.getHeight() / (float) juce::jmax (1, area.getWidth())));
    if (! front.isValid() || front.getWidth() != w || front.getHeight() != h)
    {
        front = makeCpuImage (w, h);
        back = makeCpuImage (w, h);
        front.clear (front.getBounds(), juce::Colours::black);
        back.clear (back.getBounds(), juce::Colours::black);
    }

    const float dt = (float) e.dt();
    frameScale = dt * 60.0f;
    time += dt;
    sceneTime += dt;
    labelTime += dt;
    sinceBeat += dt;

    // Rasgos del audio: 48 bandas (30 Hz - 16 kHz), normalizadas a 0..1
    const auto& s = e.spectrum();
    const double binHz = e.sampleRate() / s.size();
    const int nb = (int) bandsNow.size();
    float b = 0, m = 0, hi = 0, total = 0;
    for (int i = 0; i < nb; ++i)
    {
        const double f0 = 30.0 * std::pow (16000.0 / 30.0, (double) i / nb), f1 = 30.0 * std::pow (16000.0 / 30.0, (double) (i + 1) / nb);
        const int k0 = juce::jmax (1, (int) (f0 / binHz)), k1 = juce::jmax (k0 + 1, (int) (f1 / binHz));
        float p = 0.0f;
        for (int k = k0; k < k1 && k < (int) s.powM.size(); ++k)
            p += s.powL[(size_t) k] + s.powR[(size_t) k];
        const float db = 10.0f * std::log10 (p + 1e-20f) + 3.0f * std::log2 ((float) (f0 / 1000.0));    // inclinación para que los agudos se vean
        const float v = juce::jlimit (0.0f, 1.0f, (db + 62.0f) / 56.0f);
        auto& cur = bandsNow[(size_t) i];
        cur = v > cur ? cur + (v - cur) * 0.7f : cur - juce::jmin (cur - v, dt * 1.6f);
        if (i < 9) b += cur; else if (i < 30) m += cur; else hi += cur;
        total += cur;
    }
    bass = b / 9.0f;
    mid = m / 21.0f;
    high = hi / 18.0f;
    level = total / nb;
    levelSlow += (level - levelSlow) * (1.0f - std::exp (-dt / 4.0f));

    // Golpes: graves por encima de su promedio
    const bool isBeat = bass > bassAvg * 1.18f + 0.04f && bass > 0.25f && sinceBeat > 0.22;
    bassAvg += (bass - bassAvg) * (1.0f - std::exp (-dt / 0.9f));
    if (isBeat) { beat = 1.0f; sinceBeat = 0.0; }
    beat = juce::jmax (0.0f, beat - dt * 3.5f);

    hue += dt * (0.025f + 0.08f * mid) + (isBeat ? 0.04f : 0.0f);
    rot += dt * (0.25f + mid * 1.2f);

    // Cambio de escena (solo en modo Random)
    const int fixed = choice ("vzScene");
    if (fixed > 0)
    {
        if (scene != fixed - 1) pickScene (false);
    }
    else if (choice ("vzChange") != 4)          // 4 = Never: se queda en la escena actual
    {
        const bool drops = choice ("vzChange") == 3;
        const bool drop = isBeat && level - levelSlow > 0.12f && sceneTime > 8.0;
        if ((drops && (drop || sceneTime > 90.0)) || (! drops && sceneTime > sceneLength))
        {
            pickScene (true);
            beat = 1.0f;
        }
    }

    // Forma de onda
    wave.resize (512);
    waveR.resize (512);
    e.latest (512, wave.data(), waveR.data());

    // Render con realimentación
    {
        juce::Graphics g (back);
        g.fillAll (juce::Colours::black);
        const float cx = w * 0.5f, cy = h * 0.5f;
        float zoom = 1.02f, spin = 0.0f, dy = 0.0f, decay = 0.88f;
        switch (scene)
        {
            case starburst:    zoom = 1.035f + bass * 0.04f; spin = 0.012f + mid * 0.02f; decay = 0.89f; break;
            case tunnel:       zoom = 1.045f + bass * 0.04f; spin = 0.02f * std::sin ((float) time * 0.4f) + mid * 0.03f; decay = 0.97f; break;
            case ribbons:      zoom = 1.012f + bass * 0.02f; spin = 0.035f + high * 0.03f; decay = 0.94f; break;
            case kaleidoscope: zoom = 0.975f - bass * 0.02f; spin = -0.015f - mid * 0.02f; decay = 0.91f; break;
            case fountain:     zoom = 1.008f; spin = 0.0f; dy = -1.6f * (h / 200.0f); decay = 0.94f; break;
            default: break;
        }
        decay = std::pow (decay, dt * 60.0f);
        const auto t = juce::AffineTransform::translation (-cx, -cy).scaled (zoom).rotated (spin).translated (cx, cy + dy);
        g.drawImageTransformed (front, t, false);

        // Apagado manual: multiplicar y restar un poco, para que la estela llegue a negro de verdad
        // (con solo opacidad, los valores bajos se redondean y queda una neblina gris)
        {
            juce::Image::BitmapData bd (back, juce::Image::BitmapData::readWrite);
            const int k = (int) (decay * 256.0f);
            for (int y = 0; y < bd.height; ++y)
            {
                auto* px = reinterpret_cast<juce::PixelARGB*> (bd.getLinePointer (y));
                for (int x = 0; x < bd.width; ++x)
                {
                    auto& p = px[x];
                    auto f = [k] (int v) { return (juce::uint8) juce::jmax (0, ((v * k) >> 8) - 1); };
                    p.setARGB (255, f (p.getRed()), f (p.getGreen()), f (p.getBlue()));
                }
            }
        }

        drawScene (g, (float) w, (float) h);

        if (beat > 0.05f)
        {
            // Destello del color actual (no blanco: sobre la estela se volvería una neblina gris)
            const auto fc = cycle (0.2f, 1.3f);
            juce::ColourGradient flash (fc.withAlpha ((scene == tunnel ? 0.05f : 0.14f) * beat), cx, cy, fc.withAlpha (0.0f), cx + w * 0.2f, cy, true);
            g.setGradientFill (flash);
            g.fillRect (0, 0, w, h);
        }
    }
    std::swap (front, back);
}

void VisualizerModule::drawScene (juce::Graphics& g, float w, float h)
{
    const float cx = w * 0.5f, cy = h * 0.5f;
    // Zoom: la escena se dibuja más grande o más chica alrededor del centro
    juce::Graphics::ScopedSaveState zoomState (g);
    g.addTransform (juce::AffineTransform::scale (zoom(), zoom(), cx, cy));
    const float R = std::sqrt (w * w + h * h) * 0.5f;
    const int nb = (int) bandsNow.size();

    switch (scene)
    {
        case starburst:
        {
            // Rayos desde el centro (espectro reflejado)
            const int rays = 64;
            for (int i = 0; i < rays; ++i)
            {
                const int band = (i < rays / 2 ? i : rays - 1 - i) * nb / (rays / 2);
                const float v = bandsNow[(size_t) juce::jlimit (0, nb - 1, band)];
                const float ang = (float) i / rays * juce::MathConstants<float>::twoPi + rot * 0.3f;
                const float len = R * (0.12f + v * 0.9f);
                const float half = 0.035f + v * 0.03f;
                juce::Path p;
                p.startNewSubPath (cx, cy);
                p.lineTo (cx + std::cos (ang - half) * len, cy + std::sin (ang - half) * len);
                p.lineTo (cx + std::cos (ang + half) * len, cy + std::sin (ang + half) * len);
                p.closeSubPath();
                const auto col = cycle ((float) band / nb * 0.6f, loudBright (v));
                g.setGradientFill (juce::ColourGradient (col.withAlpha (0.95f), cx, cy, col.withAlpha (0.1f + 0.6f * v), cx + std::cos (ang) * len, cy + std::sin (ang) * len, false));
                g.fillPath (p);
            }
            g.setColour (cycle (0.5f, loudBright (bass) + beat * 0.5f).withAlpha (0.9f));
            const float core = 3.0f + bass * R * 0.08f;
            g.fillEllipse (cx - core, cy - core, core * 2, core * 2);
            break;
        }
        case tunnel:
        {
            // Anillos que nacen en el centro cada tanto (y en cada golpe): la realimentación los agranda
            ringTimer += frameScale / 60.0f;
            if (ringTimer < 0.06f - mid * 0.03f && beat < 0.95f)
                break;
            ringTimer = 0.0f;
            const float r0 = R * (0.06f + bass * 0.06f);
            const float thick = 1.6f + bass * 3.5f + beat * 3.0f;
            const int sides = 6 + (int) (high * 10.0f);
            juce::Path p;
            for (int k = 0; k <= sides; ++k)
            {
                const float a = (float) k / sides * juce::MathConstants<float>::twoPi + rot;
                const float wob = 1.0f + 0.25f * bandsNow[(size_t) ((k * 5) % nb)];
                const float x = cx + std::cos (a) * r0 * wob, y = cy + std::sin (a) * r0 * wob;
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            p.closeSubPath();
            g.setColour (cycle (0.0f, loudBright (bass * 1.3f + 0.2f) + beat * 0.4f));
            g.strokePath (p, juce::PathStrokeType (thick));
            g.setColour (cycle (0.4f, loudBright (high * 1.5f + 0.2f)).withAlpha (0.7f));
            g.strokePath (p, juce::PathStrokeType (thick * 0.4f), juce::AffineTransform::rotation (0.3f, cx, cy).scaled (1.6f, 1.6f, cx, cy));
            break;
        }
        case ribbons:
        {
            // Forma de onda en círculo (L y R), girando
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto& wv = ch == 0 ? wave : waveR;
                juce::Path p;
                const int n = (int) wv.size();
                for (int k = 0; k < n; k += 2)
                {
                    const float a = (float) k / n * juce::MathConstants<float>::twoPi + rot * (ch == 0 ? 1.0f : -0.7f);
                    const float rad = R * (0.22f + 0.04f * ch) * (1.0f + juce::jlimit (-1.0f, 1.0f, wv[(size_t) k]) * 1.8f);
                    const float x = cx + std::cos (a) * rad, y = cy + std::sin (a) * rad;
                    if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
                }
                p.closeSubPath();
                g.setColour (cycle (ch * 0.35f, loudBright (level * 1.8f + 0.15f) + beat * 0.3f).withAlpha (0.95f));
                g.strokePath (p, juce::PathStrokeType (1.2f + level * 3.0f + beat * 2.0f));
            }
            break;
        }
        case kaleidoscope:
        {
            // El espectro en una cuña, repetido 12 veces con espejo
            juce::Path p;
            const float maxR = R * 0.85f;
            for (int i = 0; i < nb; ++i)
            {
                const float rad = (float) (i + 1) / nb * maxR;
                const float a = bandsNow[(size_t) i] * 0.45f;
                const float x = std::cos (a) * rad, y = std::sin (a) * rad;
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            for (int k = 0; k < 12; ++k)
            {
                auto t = juce::AffineTransform::rotation ((float) k / 12.0f * juce::MathConstants<float>::twoPi + rot * 0.25f);
                if (k % 2 == 1) t = juce::AffineTransform::scale (1.0f, -1.0f).followedBy (t);
                t = t.translated (cx, cy);
                const float v = bandsNow[(size_t) ((k * nb) / 12)];
                g.setColour (cycle ((float) k / 12.0f * 0.5f, loudBright (0.5f * v + 0.6f * level) + beat * 0.3f).withAlpha (0.85f));
                g.strokePath (p, juce::PathStrokeType (1.4f + bass * 3.0f), t);
            }
            break;
        }
        case fountain:
        {
            // Partículas que saltan con los graves
            std::uniform_real_distribution<float> u (-1.0f, 1.0f);
            const int spawn = (int) (bass * 14.0f + beat * 70.0f + high * 4.0f);
            for (int k = 0; k < spawn && particles.size() < 900; ++k)
            {
                const float energy = 0.6f + bass + beat;
                particles.push_back ({ cx + u (rng) * w * 0.05f, h * 0.97f, u (rng) * w * 0.006f * energy,
                                       -(0.9f + 0.6f * (u (rng) + 1.0f)) * h * 0.012f * energy,
                                       1.0f, 1.5f + (u (rng) + 1.0f) * 1.5f, (u (rng) + 1.0f) * 0.5f,
                                       juce::jlimit (0.0f, 1.0f, 0.5f * bass + 0.5f * level + 0.4f * beat) });
            }
            const float gravity = h * 0.00045f;
            for (auto& p : particles)
            {
                p.vy += gravity * frameScale;
                p.x += p.vx * frameScale;
                p.y += p.vy * frameScale;
                p.life -= 0.012f * frameScale;
                g.setColour (cycle (p.hue * 0.8f, loudBright (p.energy) * (0.65f + 0.45f * p.life)).withAlpha (juce::jlimit (0.0f, 1.0f, 0.3f + p.life)));
                g.fillEllipse (p.x - p.size, p.y - p.size, p.size * 2, p.size * 2);
            }
            particles.erase (std::remove_if (particles.begin(), particles.end(),
                                             [h] (const Particle& p) { return p.life <= 0.0f || p.y > h + 10; }),
                             particles.end());
            break;
        }
        default: break;
    }
}

void VisualizerModule::paintContent (juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour (juce::Colours::black);
    g.fillRect (area);
    if (front.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        g.drawImage (front, area.toFloat(), juce::RectanglePlacement::stretchToFit);
    }

    // Nombre de la escena por un momento al cambiar
    if (labelTime < 2.5)
    {
        const float a = (float) juce::jlimit (0.0, 1.0, 2.5 - labelTime);
        g.setFont (font (11.0f, true));
        g.setColour (white.withAlpha (0.8f * a));
        g.drawText (sceneNames[scene], area.reduced (8).removeFromBottom (14), juce::Justification::left);
    }
}

} // namespace vision::ui
