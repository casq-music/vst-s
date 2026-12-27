// Módulos MODERN: Bass Control, Clarity, Impact, Low End Focus, Master Rebalance,
// Spectral Shaper, Stabilizer, Stem EQ, Unlimiter
//
// Nota: Master Rebalance y Stem EQ no usan separación de fuentes por IA (como Ozone);
// aproximan voces/bajo/batería/instrumentos con centro/lados, rangos de frecuencia y transitorios.

#include "Modules.h"

namespace apex
{

namespace
{
using P = ParamSpec;

// Detector de transitorios: diferencia entre un seguidor rápido y uno lento (en dB, >= 0 en los ataques).
// Los dos siguen el nivel "con hold" (máximo de medio ciclo de la nota más grave de la banda): un tono
// sostenido da un nivel quieto, así que solo reaccionan los ataques de verdad y no la forma de la onda.
// La ganancia final se suaviza ~1 ms para que no tenga esquinas (sin chasquidos ni aliasing).
struct TransientDetector
{
    void prepare (double fs, double fastRelease = 0.06, double lowestHz = 25.0)
    {
        fast.set (fs, 0.0003, fastRelease);
        slow.set (fs, 0.020, fastRelease);
        hold.setSeconds (0.5 / lowestHz, fs);
        smoothCoef = onePoleCoef (0.001, fs);
    }
    void setLowest (double fs, double lowestHz) { hold.setSeconds (0.5 / lowestHz, fs); hold.reset(); }
    void reset() { fast.reset(); slow.reset(); hold.reset(); out = 0.0f; }
    float process (float x) noexcept
    {
        const float h = hold.process (x);
        const float f = fast.process (h), s = slow.process (h);
        const float t = gainToDb (f + 1.0e-7f) - gainToDb (s + 1.0e-7f);
        out = smoothCoef * out + (1.0f - smoothCoef) * t;
        return out;
    }
    Envelope fast, slow;
    SlidingMax hold;
    float smoothCoef = 0.0f, out = 0.0f;
};

// Banco de bandas dinámicas: analiza N bandas y aplica una campana por banda con la ganancia que
// decide cada módulo (la regla se llama cada 32 muestras con los niveles en dB).
class BandBank
{
public:
    void prepare (double sampleRate, const std::vector<double>& centres, double qAnalysis, double qBell)
    {
        fs = sampleRate; qa = qAnalysis; qb = qBell;
        n = (int) centres.size();
        freq = centres;
        detect.assign ((size_t) n, Svf());
        detect2.assign ((size_t) n, Svf());
        holds.assign ((size_t) n, SlidingMax());
        env.assign ((size_t) n, Envelope());
        levels.assign ((size_t) n, -120.0f);
        gains.assign ((size_t) n, 0.0f);
        for (auto& ch : bell) ch.assign ((size_t) n, Svf());
        setCentres (centres);
        reset();
    }
    void setCentres (const std::vector<double>& centres)
    {
        double lowest = 1.0e9;
        for (int b = 0; b < n; ++b)
        {
            freq[(size_t) b] = std::min (centres[(size_t) b], 0.45 * fs);
            lowest = std::min (lowest, freq[(size_t) b]);
            // detector de 4º orden (dos pasa banda): las bandas agudas ya no "oyen" el bajo
            detect[(size_t) b].set (Svf::Mode::bandpass, fs, freq[(size_t) b], qa);
            detect2[(size_t) b].set (Svf::Mode::bandpass, fs, freq[(size_t) b], qa);
            holds[(size_t) b].setSeconds (0.6 / freq[(size_t) b], fs);    // nivel quieto con un tono constante
        }
        detectHp.set (Svf::Mode::highpass, fs, lowest * 0.5, 0.7071);
    }
    void setTimes (double attackS, double releaseS) { for (auto& e : env) e.set (fs, attackS, releaseS); }
    void reset()
    {
        for (auto& d : detect) d.reset();
        for (auto& d : detect2) d.reset();
        for (auto& h : holds) h.reset();
        detectHp.reset();
        for (auto& e : env) e.reset();
        for (auto& ch : bell) for (auto& b : ch) b.reset();
        std::fill (gains.begin(), gains.end(), 0.0f);
    }

    template <typename Rule>
    void process (float* L, float* R, int num, Rule&& rule)
    {
        for (int start = 0; start < num; start += 32)
        {
            const int m = std::min (32, num - start);
            float mono[32];
            for (int i = 0; i < m; ++i)
                mono[i] = detectHp.process (0.5f * (L[start + i] + R[start + i]));
            for (int b = 0; b < n; ++b)
            {
                float e = 0.0f;
                auto& d1 = detect[(size_t) b];
                auto& d2 = detect2[(size_t) b];
                auto& h = holds[(size_t) b];
                auto& en = env[(size_t) b];
                for (int i = 0; i < m; ++i)
                    e = en.process (h.process (std::fabs (d2.process (d1.process (mono[i])))));
                levels[(size_t) b] = gainToDb (e + 1.0e-9f);
            }

            rule (levels, gains);

            for (int b = 0; b < n; ++b)
            {
                if (std::fabs (gains[(size_t) b]) < 0.01f) { gains[(size_t) b] = 0.0f; }
                for (auto& ch : bell) ch[(size_t) b].set (Svf::Mode::bell, fs, freq[(size_t) b], qb, gains[(size_t) b]);
                if (gains[(size_t) b] == 0.0f) continue;
                for (int i = start; i < start + m; ++i)
                {
                    L[i] = bell[0][(size_t) b].process (L[i]);
                    R[i] = bell[1][(size_t) b].process (R[i]);
                }
            }
        }
    }

    float maxAbsGain() const { float m = 0.0f; for (float g : gains) m = std::max (m, std::fabs (g)); return m; }

    void addResponseTo (const std::vector<double>& fr, std::vector<double>& out) const
    {
        for (int b = 0; b < n; ++b) if (gains[(size_t) b] != 0.0f) addResponse (bell[0][(size_t) b], fr, out);
    }

    int n = 0;
    double fs = 48000.0, qa = 1.0, qb = 1.0;
    std::vector<double> freq;
    std::vector<Svf> detect, detect2;
    std::vector<SlidingMax> holds;
    Svf detectHp;
    std::vector<Envelope> env;
    std::vector<float> levels, gains;
    std::array<std::vector<Svf>, 2> bell;
};

inline float meanOf (const std::vector<float>& v)
{
    float s = 0.0f;
    for (float x : v) s += x;
    return v.empty() ? 0.0f : s / (float) v.size();
}

//==============================================================================
// BASS CONTROL: compresión de la banda grave para que el bajo se mantenga parejo.
// Detector con hold de medio ciclo de 25 Hz: la ganancia no sigue la onda del bajo (sin distorsión).
class BassControl : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("freq", "Crossover", 40, 300, 120, "Hz", 0, 120),
            P::real ("thr", "Threshold", -40, 0, -20, "dB"),
            P::real ("ratio", "Ratio", 1, 10, 3, ":1", 1, 3),
            P::real ("gain", "Bass Gain", -12, 12, 0, "dB"),
            P::toggle ("mono", "Mono Bass", false),
        };
    }
    void prepare (double sr, int) override { fs = sr; for (auto& x : xo) x.set (fs, freq); for (auto& p : pm) p.set (fs, { freq }); hold.setSeconds (0.5 / 25.0, fs); sm.set (fs, 0.010, 0.150); reset(); }
    void reset() override { for (auto& x : xo) x.reset(); for (auto& p : pm) p.reset(); hold.reset(); sm.reset(); }
    void phaseMatch (float* L, float* R, int n, int slot) override { pm[(size_t) slot].process (L, R, n); }
    void setParams (const float* v) override
    {
        if (v[0] != freq) { freq = v[0]; for (auto& x : xo) x.set (fs, freq); for (auto& p : pm) p.set (fs, { freq }); }
        thr = v[1]; ratio = v[2]; gain = dbToGain (v[3]); mono = v[4] > 0.5f;
    }
    void process (float* L, float* R, int n) override
    {
        float maxGr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float ll, lh, rl, rh;
            xo[0].split (L[i], ll, lh);
            xo[1].split (R[i], rl, rh);
            const float lvl = 0.70710678f * hold.process (std::max (std::fabs (ll), std::fabs (rl)));
            const float gr = sm.process (compressorGainReduction (gainToDb (lvl + 1.0e-9f), thr, ratio, 6.0f));
            maxGr = std::max (maxGr, gr);
            const float g = dbToGain (-gr) * gain;
            if (mono) { const float m = 0.5f * (ll + rl); ll = rl = m; }
            L[i] = lh + ll * g;
            R[i] = rh + rl * g;
        }
        setMeter (maxGr);
    }
private:
    double fs = 48000.0;
    float freq = 120, thr = -20, ratio = 3, gain = 1.0f;
    bool mono = false;
    std::array<LR4, 2> xo;
    std::array<AllpassChain, 2> pm;
    SlidingMax hold;
    GainSmoother sm;
};

//==============================================================================
// CLARITY: rellena dinámicamente las bandas medias/agudas que quedan por debajo del promedio
class Clarity : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("amount", "Amount", 0, 100, 50, "%", 0),
            P::real ("focus", "Focus", 200, 4000, 500, "Hz", 0, 1000),
            P::real ("speed", "Speed", 20, 1000, 200, "ms", 0, 200),
            P::real ("max", "Max Boost", 0, 12, 6, "dB"),
        };
    }
    void prepare (double sr, int) override
    {
        bank.prepare (sr, { 250, 500, 1000, 2000, 4000, 8000, 16000 }, 1.4, 1.4);
        bank.setTimes (0.2, 0.2);
    }
    void reset() override { bank.reset(); }
    void setParams (const float* v) override
    {
        amount = v[0] / 100.0f; focus = v[1]; maxB = v[3];
        if (v[2] != speed) { speed = v[2]; bank.setTimes (speed * 0.001, speed * 0.001); }
    }
    void process (float* L, float* R, int n) override
    {
        bank.process (L, R, n, [this] (const std::vector<float>& lv, std::vector<float>& g)
        {
            const float target = meanOf (lv);
            for (size_t b = 0; b < lv.size(); ++b)
            {
                const bool on = bank.freq[b] >= focus && lv[b] > -80.0f;
                g[b] = on ? std::clamp (amount * (target - lv[b]), 0.0f, maxB) : 0.0f;
            }
        });
        setMeter (bank.maxAbsGain());
    }
    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        bank.addResponseTo (fr, out);
        return true;
    }

private:
    float amount = 0.5f, focus = 500, speed = 200, maxB = 6;
    BandBank bank;
};

//==============================================================================
// IMPACT: forma de los transitorios en 4 bandas (más o menos golpe)
class Impact : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("a1", "Low Punch", -100, 100, 0, "%", 0),
            P::real ("a2", "Low-Mid Punch", -100, 100, 0, "%", 0),
            P::real ("a3", "High-Mid Punch", -100, 100, 0, "%", 0),
            P::real ("a4", "High Punch", -100, 100, 0, "%", 0),
        };
    }
    void prepare (double sr, int) override
    {
        for (auto& s : split) s.set (sr, { 150, 1000, 5000 });
        for (auto& p : pm) p.set (sr, { 150, 1000, 5000 });
        static const double lowest[4] = { 25.0, 150.0, 1000.0, 5000.0 };    // nota más grave de cada banda
        for (int b = 0; b < 4; ++b) det[(size_t) b].prepare (sr, 0.06, lowest[b]);
        reset();
    }
    void reset() override { for (auto& s : split) s.reset(); for (auto& p : pm) p.reset(); for (auto& d : det) d.reset(); }
    void phaseMatch (float* L, float* R, int n, int slot) override { pm[(size_t) slot].process (L, R, n); }
    void setParams (const float* v) override { for (int b = 0; b < 4; ++b) amt[(size_t) b] = v[b] / 100.0f; }
    void process (float* L, float* R, int n) override
    {
        float mx = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float bl[4], br[4];
            split[0].process (L[i], bl);
            split[1].process (R[i], br);
            float ol = 0.0f, orr = 0.0f;
            for (int b = 0; b < 4; ++b)
            {
                const float t = std::clamp (det[(size_t) b].process (std::max (std::fabs (bl[b]), std::fabs (br[b]))), 0.0f, 12.0f);
                const float gDb = amt[(size_t) b] * t;
                mx = std::max (mx, std::fabs (gDb));
                const float g = dbToGain (gDb);
                ol += bl[b] * g; orr += br[b] * g;
            }
            L[i] = ol; R[i] = orr;
        }
        setMeter (mx);
    }
private:
    std::array<float, 4> amt {};
    std::array<Splitter, 2> split;
    std::array<AllpassChain, 2> pm;
    std::array<TransientDetector, 4> det;
};

//==============================================================================
// LOW END FOCUS: graves con más golpe (contraste +) o más suaves (contraste -)
class LowEndFocus : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("freq", "Frequency", 40, 400, 150, "Hz", 0, 150),
            P::real ("contrast", "Contrast", -100, 100, 0, "%", 0),
            P::real ("gain", "Gain", -12, 12, 0, "dB"),
            P::toggle ("mono", "Mono Low End", false),
        };
    }
    void prepare (double sr, int) override { fs = sr; for (auto& x : xo) x.set (fs, freq); for (auto& p : pm) p.set (fs, { freq }); det.prepare (fs, 0.08, 25.0); reset(); }
    void reset() override { for (auto& x : xo) x.reset(); for (auto& p : pm) p.reset(); det.reset(); }
    void phaseMatch (float* L, float* R, int n, int slot) override { pm[(size_t) slot].process (L, R, n); }
    void setParams (const float* v) override
    {
        if (v[0] != freq) { freq = v[0]; for (auto& x : xo) x.set (fs, freq); for (auto& p : pm) p.set (fs, { freq }); }
        contrast = v[1] / 100.0f; gain = dbToGain (v[2]); mono = v[3] > 0.5f;
    }
    void process (float* L, float* R, int n) override
    {
        float mx = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float ll, lh, rl, rh;
            xo[0].split (L[i], ll, lh);
            xo[1].split (R[i], rl, rh);
            const float t = std::clamp (det.process (std::max (std::fabs (ll), std::fabs (rl))), 0.0f, 12.0f);
            const float gDb = contrast * t;
            mx = std::max (mx, std::fabs (gDb));
            const float g = dbToGain (gDb) * gain;
            if (mono) { const float m = 0.5f * (ll + rl); ll = rl = m; }
            L[i] = lh + ll * g;
            R[i] = rh + rl * g;
        }
        setMeter (mx);
    }
private:
    double fs = 48000.0;
    float freq = 150, contrast = 0, gain = 1.0f;
    bool mono = false;
    std::array<LR4, 2> xo;
    std::array<AllpassChain, 2> pm;
    TransientDetector det;
};

//==============================================================================
// MASTER REBALANCE: sube o baja voces (centro, medios), bajo (centro, graves) y batería (transitorios)
class MasterRebalance : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("vocals", "Vocals", -6, 6, 0, "dB"),
            P::real ("bass", "Bass", -6, 6, 0, "dB"),
            P::real ("drums", "Drums", -6, 6, 0, "dB"),
        };
    }
    void prepare (double sr, int) override { fs = sr; det.prepare (fs); reset(); }
    void reset() override { vox.reset(); low.reset(); det.reset(); }
    void setParams (const float* v) override
    {
        vox.set (Svf::Mode::bell, fs, 1500, 0.5, v[0]);
        low.set (Svf::Mode::lowShelf, fs, 120, 0.7071, v[1]);
        drums = v[2];
        active = v[0] != 0.0f || v[1] != 0.0f || v[2] != 0.0f;
    }
    void process (float* L, float* R, int n) override
    {
        if (! active) { setMeter (0.0f); return; }
        float drumNow = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float m = 0.5f * (L[i] + R[i]);
            const float s = 0.5f * (L[i] - R[i]);
            m = low.process (vox.process (m));
            const float t = std::clamp (det.process (std::max (std::fabs (L[i]), std::fabs (R[i]))), 0.0f, 12.0f);
            const float gDb = drums / 6.0f * t * 0.5f;
            if (std::fabs (gDb) > std::fabs (drumNow)) drumNow = gDb;
            const float g = dbToGain (gDb);
            L[i] = (m + s) * g;
            R[i] = (m - s) * g;
        }
        setMeter (drumNow);                                   // ganancia de batería aplicada (dB, con signo)
    }
    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        addResponse (vox, fr, out); addResponse (low, fr, out);       // respuesta del centro (mid)
        return true;
    }

private:
    double fs = 48000.0;
    float drums = 0.0f;
    bool active = false;
    Svf vox, low;
    TransientDetector det;
};

//==============================================================================
// SPECTRAL SHAPER: doma resonancias y aspereza (bandas que sobresalen del promedio)
class SpectralShaper : public Module
{
public:
    static constexpr int kBands = 12;
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("amount", "Amount", 0, 100, 50, "%", 0),
            P::real ("low", "Low Freq", 1000, 8000, 2000, "Hz", 0, 3000),
            P::real ("high", "High Freq", 4000, 20000, 12000, "Hz", 0, 10000),
            P::real ("thr", "Sensitivity", 0, 12, 3, "dB"),
            P::real ("rel", "Release", 10, 300, 60, "ms", 0, 60),
        };
    }
    void prepare (double sr, int) override { bank.prepare (sr, centres (2000, 12000), 4.0, 4.0); bank.setTimes (0.002, 0.06); }
    void reset() override { bank.reset(); }
    void setParams (const float* v) override
    {
        amount = v[0] / 100.0f; thr = v[3];
        if (v[1] != lo || v[2] != hi) { lo = v[1]; hi = std::max (v[2], v[1] * 1.5f); bank.setCentres (centres (lo, hi)); }
        if (v[4] != rel) { rel = v[4]; bank.setTimes (0.002, rel * 0.001); }
    }
    void process (float* L, float* R, int n) override
    {
        bank.process (L, R, n, [this] (const std::vector<float>& lv, std::vector<float>& g)
        {
            const float avg = meanOf (lv);
            for (size_t b = 0; b < lv.size(); ++b)
                g[b] = lv[b] > -80.0f ? -std::clamp ((lv[b] - avg - thr) * amount, 0.0f, 12.0f) : 0.0f;
        });
        setMeter (bank.maxAbsGain());
    }
    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        bank.addResponseTo (fr, out);
        return true;
    }

private:
    static std::vector<double> centres (double lo, double hi)
    {
        std::vector<double> c;
        for (int b = 0; b < kBands; ++b) c.push_back (lo * std::pow (hi / lo, (double) b / (kBands - 1)));
        return c;
    }
    float amount = 0.5f, lo = 2000, hi = 12000, thr = 3, rel = 60;
    BandBank bank;
};

//==============================================================================
// STABILIZER: corrige lentamente el balance tonal hacia una curva objetivo
class Stabilizer : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("amount", "Amount", 0, 100, 40, "%", 0),
            P::real ("speed", "Speed", 0.2f, 10, 2, "s", 1, 2),
            P::choice ("target", "Target", { "Neutral", "Warm", "Bright", "Bass Heavy" }, 0),
            P::real ("max", "Max Change", 1, 9, 4, "dB"),
        };
    }
    void prepare (double sr, int) override { bank.prepare (sr, { 63, 125, 250, 500, 1000, 2000, 4000, 8000 }, 1.0, 1.0); bank.setTimes (2.0, 2.0); }
    void reset() override { bank.reset(); }
    void setParams (const float* v) override
    {
        amount = v[0] / 100.0f; target = (int) v[2]; maxC = v[3];
        if (v[1] != speed) { speed = v[1]; bank.setTimes (speed, speed); }
    }
    void process (float* L, float* R, int n) override
    {
        static const float tilt[4] = { 0.0f, -0.75f, 0.75f, -1.2f };   // dB por octava respecto a ruido rosa
        bank.process (L, R, n, [this] (const std::vector<float>& lv, std::vector<float>& g)
        {
            const float avg = meanOf (lv);
            for (size_t b = 0; b < lv.size(); ++b)
            {
                const float t = avg + tilt[std::clamp (target, 0, 3)] * (float) std::log2 (bank.freq[b] / 1000.0);
                g[b] = lv[b] > -80.0f ? std::clamp (amount * (t - lv[b]), -maxC, maxC) : 0.0f;
            }
        });
        setMeter (bank.maxAbsGain());
    }
    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        bank.addResponseTo (fr, out);
        return true;
    }

private:
    float amount = 0.4f, speed = 2, maxC = 4;
    int target = 0;
    BandBank bank;
};

//==============================================================================
// STEM EQ: volumen y tono por "stem" (voces, bajo, batería, instrumentos)
class StemEq : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("vgain", "Vocals Gain", -12, 12, 0, "dB"),
            P::real ("vtone", "Vocals Tone", -6, 6, 0, "dB"),
            P::real ("bgain", "Bass Gain", -12, 12, 0, "dB"),
            P::real ("dgain", "Drums Gain", -12, 12, 0, "dB"),
            P::real ("igain", "Instr. Gain", -12, 12, 0, "dB"),
            P::real ("itone", "Instr. Tone", -6, 6, 0, "dB"),
        };
    }
    void prepare (double sr, int) override { fs = sr; det.prepare (fs); reset(); }
    void reset() override { vox.reset(); vtone.reset(); bass.reset(); itone.reset(); det.reset(); }
    void setParams (const float* v) override
    {
        vox.set (Svf::Mode::bell, fs, 1500, 0.5, v[0]);
        vtone.set (Svf::Mode::highShelf, fs, 5000, 0.7071, v[1]);
        bass.set (Svf::Mode::lowShelf, fs, 120, 0.7071, v[2]);
        drums = v[3]; side = dbToGain (v[4]);
        itone.set (Svf::Mode::highShelf, fs, 5000, 0.7071, v[5]);
        active = false;
        for (int k = 0; k < 6; ++k) if (v[k] != 0.0f) active = true;
    }
    void process (float* L, float* R, int n) override
    {
        if (! active) { setMeter (0.0f); return; }
        float drumNow = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float m = 0.5f * (L[i] + R[i]);
            float s = 0.5f * (L[i] - R[i]);
            m = bass.process (vtone.process (vox.process (m)));
            s = itone.process (s) * side;
            const float t = std::clamp (det.process (std::max (std::fabs (L[i]), std::fabs (R[i]))), 0.0f, 12.0f);
            const float gDb = drums / 12.0f * t * 0.5f;
            if (std::fabs (gDb) > std::fabs (drumNow)) drumNow = gDb;
            const float g = dbToGain (gDb);
            L[i] = (m + s) * g;
            R[i] = (m - s) * g;
        }
        setMeter (drumNow);
    }
    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        addResponse (vox, fr, out); addResponse (vtone, fr, out); addResponse (bass, fr, out);   // centro (mid)
        return true;
    }

    bool sideResponseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), (double) gainToDb (side));     // volumen de los lados
        addResponse (itone, fr, out);                          // y su tono
        return true;
    }

private:
    double fs = 48000.0;
    float drums = 0.0f, side = 1.0f;
    bool active = false;
    Svf vox, vtone, bass, itone;
    TransientDetector det;
};

//==============================================================================
// UNLIMITER: recupera los picos de material sobre-limitado (expansión de transitorios).
// Igual que los otros detectores: nivel con hold (medio ciclo de 25 Hz) y ganancia suavizada ~1 ms,
// para que expanda los golpes y no la forma de la onda.
class Unlimiter : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("amount", "Amount", 0, 100, 50, "%", 0),
            P::real ("recovery", "Recovery", 5, 200, 40, "ms", 0, 40),
            P::real ("out", "Output", -12, 12, -3, "dB"),
        };
    }
    void prepare (double sr, int) override
    {
        fs = sr; slow.set (fs, 0.030, 0.300); fast.set (fs, 0.0001, recovery * 0.001);
        hold.setSeconds (0.5 / 25.0, fs); smoothCoef = onePoleCoef (0.001, fs);
        reset();
    }
    void reset() override { fast.reset(); slow.reset(); hold.reset(); boostSm = 0.0f; }
    void setParams (const float* v) override
    {
        amount = v[0] / 100.0f; out = v[2];
        if (v[1] != recovery) { recovery = v[1]; fast.set (fs, 0.0001, recovery * 0.001); }
    }
    void process (float* L, float* R, int n) override
    {
        float mx = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float a = hold.process (std::max (std::fabs (L[i]), std::fabs (R[i])));
            const float f = fast.process (a), s = slow.process (a);
            const float target = amount * std::clamp (gainToDb (f + 1.0e-7f) - gainToDb (s + 1.0e-7f), 0.0f, 12.0f);
            boostSm = smoothCoef * boostSm + (1.0f - smoothCoef) * target;
            const float boost = boostSm;
            mx = std::max (mx, boost);
            const float g = dbToGain (boost + out);
            L[i] *= g; R[i] *= g;
        }
        setMeter (mx);
    }
private:
    double fs = 48000.0;
    float amount = 0.5f, recovery = 40, out = -3, smoothCoef = 0.0f, boostSm = 0.0f;
    Envelope fast, slow;
    SlidingMax hold;
};

template <typename T>
ModuleInfo makeInfo (std::string id, std::string name, std::string desc)
{
    return { std::move (id), std::move (name), "Modern", std::move (desc), T::specs(), [] { return std::unique_ptr<Module> (new T()); } };
}
} // namespace

std::vector<ModuleInfo> modernModules()
{
    return {
        makeInfo<BassControl>     ("bass",       "Bass Control",     "Keeps the low end even (low-band compression)."),
        makeInfo<Clarity>         ("clarity",    "Clarity",          "Dynamically lifts mid/high bands that fall below the average."),
        makeInfo<Impact>          ("impact",     "Impact",           "More or less punch in 4 bands."),
        makeInfo<LowEndFocus>     ("lowfocus",   "Low End Focus",    "Punchier (+) or smoother (-) low end."),
        makeInfo<MasterRebalance> ("rebalance",  "Master Rebalance", "Vocals / bass / drums level (approximation, no AI separation)."),
        makeInfo<SpectralShaper>  ("shaper",     "Spectral Shaper",  "Tames resonances and harshness."),
        makeInfo<Stabilizer>      ("stabilizer", "Stabilizer",       "Slowly steers the tonal balance toward a target."),
        makeInfo<StemEq>          ("stemeq",     "Stem EQ",          "Level and tone per stem (approximation, no AI separation)."),
        makeInfo<Unlimiter>       ("unlimiter",  "Unlimiter",        "Restores peaks of over-limited material."),
    };
}

} // namespace apex
