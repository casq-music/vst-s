// Módulos CORE: Dynamic EQ, Dynamics, Equalizer 1/2, Exciter, Imager, Match EQ, Maximizer

#include "Modules.h"

#include <mutex>

namespace apex
{

namespace
{
using P = ParamSpec;

//==============================================================================
// EQUALIZER: corte de graves, estante grave, 3 campanas, estante agudo, corte de agudos
class Equalizer : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("lowcut", "Low Cut", 10, 500, 10, "Hz", 0, 60),
            P::real ("lsf", "Low Freq", 20, 500, 100, "Hz", 0, 100),
            P::real ("lsg", "Low Gain", -12, 12, 0, "dB"),
            P::real ("b1f", "Bell 1 Freq", 40, 1000, 250, "Hz", 0, 200),
            P::real ("b1g", "Bell 1 Gain", -12, 12, 0, "dB"),
            P::real ("b1q", "Bell 1 Q", 0.3f, 8, 1, "", 2, 1.2f),
            P::real ("b2f", "Bell 2 Freq", 200, 5000, 1000, "Hz", 0, 1000),
            P::real ("b2g", "Bell 2 Gain", -12, 12, 0, "dB"),
            P::real ("b2q", "Bell 2 Q", 0.3f, 8, 1, "", 2, 1.2f),
            P::real ("b3f", "Bell 3 Freq", 1000, 16000, 4000, "Hz", 0, 4000),
            P::real ("b3g", "Bell 3 Gain", -12, 12, 0, "dB"),
            P::real ("b3q", "Bell 3 Q", 0.3f, 8, 1, "", 2, 1.2f),
            P::real ("hsf", "High Freq", 1000, 18000, 8000, "Hz", 0, 6000),
            P::real ("hsg", "High Gain", -12, 12, 0, "dB"),
            P::real ("highcut", "High Cut", 2000, 22000, 22000, "Hz", 0, 9000),
        };
    }

    void prepare (double sr, int) override { fs = sr; dirty = true; reset(); }
    void reset() override { for (auto& ch : f) for (auto& x : ch) x.reset(); }

    void setParams (const float* v) override
    {
        bool changed = dirty;
        for (int i = 0; i < 15; ++i)
            if (v[i] != p[(size_t) i]) { p[(size_t) i] = v[i]; changed = true; }
        if (! changed) return;
        dirty = false;

        useLowCut  = p[0] > 10.5f;
        useHighCut = p[14] < 21900.0f && p[14] < 0.47 * fs;
        for (auto& ch : f)
        {
            ch[0].set (Svf::Mode::highpass, fs, p[0], 0.5412);
            ch[1].set (Svf::Mode::highpass, fs, p[0], 1.3066);
            ch[2].set (Svf::Mode::lowShelf, fs, p[1], 0.7071, p[2]);
            ch[3].set (Svf::Mode::bell, fs, p[3], p[5], p[4]);
            ch[4].set (Svf::Mode::bell, fs, p[6], p[8], p[7]);
            ch[5].set (Svf::Mode::bell, fs, p[9], p[11], p[10]);
            ch[6].set (Svf::Mode::highShelf, fs, p[12], 0.7071, p[13]);
            ch[7].set (Svf::Mode::lowpass, fs, p[14], 0.5412);
            ch[8].set (Svf::Mode::lowpass, fs, p[14], 1.3066);
        }
        active = { useLowCut, useLowCut, p[2] != 0.0f, p[4] != 0.0f, p[7] != 0.0f, p[10] != 0.0f, p[13] != 0.0f, useHighCut, useHighCut };
    }

    void process (float* L, float* R, int n) override
    {
        float* io[2] = { L, R };
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 9; ++k)
                if (active[(size_t) k])
                {
                    auto& flt = f[(size_t) c][(size_t) k];
                    for (int i = 0; i < n; ++i) io[c][i] = flt.process (io[c][i]);
                }
                else
                {
                    f[(size_t) c][(size_t) k].reset();
                }
    }

    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        for (int k = 0; k < 9; ++k) if (active[(size_t) k]) addResponse (f[0][(size_t) k], fr, out);
        return true;
    }

private:
    double fs = 48000.0;
    std::array<float, 15> p {};
    bool dirty = true, useLowCut = false, useHighCut = false;
    std::array<bool, 9> active {};
    std::array<std::array<Svf, 9>, 2> f;
};

//==============================================================================
// DYNAMIC EQ: 4 campanas cuya ganancia depende del nivel de su propia banda
class DynamicEq : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        std::vector<ParamSpec> s;
        const float freqs[4] = { 100, 800, 3000, 8000 };
        for (int b = 0; b < 4; ++b)
        {
            const std::string n = std::to_string (b + 1);
            s.push_back (P::real ("f" + n, "Band " + n + " Freq", 20, 20000, freqs[b], "Hz", 0, 1000));
            s.push_back (P::real ("q" + n, "Band " + n + " Q", 0.3f, 8, 1.0f, "", 2, 1.2f));
            s.push_back (P::real ("t" + n, "Band " + n + " Thresh", -60, 0, -20, "dB"));
            s.push_back (P::real ("g" + n, "Band " + n + " Gain", -12, 12, 0, "dB"));
        }
        return s;
    }

    void prepare (double sr, int) override
    {
        fs = sr;
        for (auto& e : env) e.set (fs, 0.005, 0.10);
        reset();
    }
    void reset() override
    {
        for (auto& d : detect) d.reset();
        for (auto& ch : bell) for (auto& b : ch) b.reset();
        for (auto& e : env) e.reset();
        curGain.fill (0.0f);
    }
    void setParams (const float* v) override
    {
        for (int b = 0; b < 4; ++b)
        {
            freq[(size_t) b] = v[b * 4]; q[(size_t) b] = v[b * 4 + 1]; thr[(size_t) b] = v[b * 4 + 2]; gain[(size_t) b] = v[b * 4 + 3];
            detect[(size_t) b].set (Svf::Mode::bandpass, fs, freq[(size_t) b], q[(size_t) b]);
        }
    }
    void process (float* L, float* R, int n) override
    {
        float meterMax = 0.0f;
        for (int start = 0; start < n; start += 32)
        {
            const int m = std::min (32, n - start);

            for (int b = 0; b < 4; ++b)
            {
                if (gain[(size_t) b] == 0.0f && curGain[(size_t) b] == 0.0f)
                    continue;

                // detector en la banda (mono)
                float e = 0.0f;
                for (int i = start; i < start + m; ++i)
                    e = env[(size_t) b].process (detect[(size_t) b].process (0.5f * (L[i] + R[i])));

                const float amt = std::clamp ((gainToDb (e) - thr[(size_t) b]) / 6.0f, 0.0f, 1.0f);
                curGain[(size_t) b] = gain[(size_t) b] * amt;
                meterMax = std::max (meterMax, std::fabs (curGain[(size_t) b]));

                for (auto& ch : bell)
                    ch[(size_t) b].set (Svf::Mode::bell, fs, freq[(size_t) b], q[(size_t) b], curGain[(size_t) b]);

                for (int i = start; i < start + m; ++i)
                {
                    L[i] = bell[0][(size_t) b].process (L[i]);
                    R[i] = bell[1][(size_t) b].process (R[i]);
                }
            }
        }
        setMeter (meterMax);
    }

    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        for (int b = 0; b < 4; ++b) if (curGain[(size_t) b] != 0.0f) addResponse (bell[0][(size_t) b], fr, out);
        return true;
    }

    bool settingsResponseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        for (int b = 0; b < 4; ++b)
            if (gain[(size_t) b] != 0.0f)
            {
                Svf s; s.set (Svf::Mode::bell, fs, freq[(size_t) b], q[(size_t) b], gain[(size_t) b]);
                addResponse (s, fr, out);
            }
        return true;
    }

private:
    double fs = 48000.0;
    std::array<float, 4> freq {}, q {}, thr {}, gain {}, curGain {};
    std::array<Svf, 4> detect;
    std::array<Envelope, 4> env;
    std::array<std::array<Svf, 4>, 2> bell;
};

//==============================================================================
// DYNAMICS: compresor de 3 bandas.
// Detector de cada banda: pico con hold de medio ciclo de la frecuencia más grave de esa banda
// (x 0.707 para que un tono mida igual que su RMS). Así la ganancia no sigue la onda y los graves
// no se distorsionan aunque el ataque y el release sean rápidos.
class Dynamics : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("x1", "Low/Mid", 40, 1000, 150, "Hz", 0, 200),
            P::real ("x2", "Mid/High", 1000, 12000, 3000, "Hz", 0, 3000),
            P::real ("t1", "Low Thresh", -60, 0, -18, "dB"),
            P::real ("r1", "Low Ratio", 1, 10, 2, ":1", 1, 3),
            P::real ("t2", "Mid Thresh", -60, 0, -18, "dB"),
            P::real ("r2", "Mid Ratio", 1, 10, 2, ":1", 1, 3),
            P::real ("t3", "High Thresh", -60, 0, -18, "dB"),
            P::real ("r3", "High Ratio", 1, 10, 2, ":1", 1, 3),
            P::real ("att", "Attack", 0.1f, 100, 10, "ms", 1, 10),
            P::real ("rel", "Release", 10, 1000, 120, "ms", 0, 120),
            P::real ("gain", "Makeup", -12, 12, 0, "dB"),
        };
    }

    void prepare (double sr, int) override { fs = sr; for (auto& c : split) c.set (fs, { x1, x2 }); for (auto& p : pm) p.set (fs, { x1, x2 }); setHolds(); reset(); }
    void reset() override { for (auto& c : split) c.reset(); for (auto& p : pm) p.reset(); for (auto& d : hold) d.reset(); for (auto& g : sm) g.reset(); }
    void phaseMatch (float* L, float* R, int n, int slot) override { pm[(size_t) slot].process (L, R, n); }
    void setParams (const float* v) override
    {
        if (v[0] != x1 || v[1] != x2)
        {
            x1 = v[0]; x2 = std::max (v[1], v[0] * 1.5f);
            for (auto& c : split) c.set (fs, { x1, x2 });
            for (auto& p : pm) p.set (fs, { x1, x2 });
            setHolds();
        }
        for (int b = 0; b < 3; ++b) { thr[(size_t) b] = v[2 + b * 2]; ratio[(size_t) b] = v[3 + b * 2]; }
        for (auto& g : sm) g.set (fs, v[8] * 0.001, v[9] * 0.001);
        makeup = dbToGain (v[10]);
    }
    void process (float* L, float* R, int n) override
    {
        float maxGr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float bl[4], br[4];
            split[0].process (L[i], bl);
            split[1].process (R[i], br);
            float outL = 0.0f, outR = 0.0f;
            for (int b = 0; b < 3; ++b)
            {
                const float lvl = 0.70710678f * hold[(size_t) b].process (std::max (std::fabs (bl[b]), std::fabs (br[b])));
                const float gr = sm[(size_t) b].process (compressorGainReduction (gainToDb (lvl + 1.0e-9f), thr[(size_t) b], ratio[(size_t) b], 6.0f));
                maxGr = std::max (maxGr, gr);
                const float g = dbToGain (-gr);
                outL += bl[b] * g;
                outR += br[b] * g;
            }
            L[i] = outL * makeup;
            R[i] = outR * makeup;
        }
        setMeter (maxGr);
    }

private:
    void setHolds()
    {
        hold[0].setSeconds (0.5 / 25.0, fs);       // banda grave: hasta ~25 Hz
        hold[1].setSeconds (0.5 / x1, fs);
        hold[2].setSeconds (0.5 / x2, fs);
    }

    double fs = 48000.0;
    float x1 = 150, x2 = 3000, makeup = 1.0f;
    std::array<float, 3> thr {}, ratio {};
    std::array<Splitter, 2> split;
    std::array<AllpassChain, 2> pm;
    std::array<SlidingMax, 3> hold;
    std::array<GainSmoother, 3> sm;
};

//==============================================================================
// EXCITER: armónicos en 3 bandas, con oversampling 4x (los armónicos de los agudos no vuelven
// como aliasing) y un pasa bajos a 20 kHz sobre los armónicos generados.
class Exciter : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("x1", "Low/Mid", 100, 2000, 800, "Hz", 0, 600),
            P::real ("x2", "Mid/High", 2000, 12000, 5000, "Hz", 0, 5000),
            P::real ("d1", "Low Drive", 0, 100, 0, "%", 0),
            P::real ("d2", "Mid Drive", 0, 100, 30, "%", 0),
            P::real ("d3", "High Drive", 0, 100, 40, "%", 0),
            P::choice ("mode", "Mode", { "Warm", "Tube", "Tape", "Retro" }, 1),
        };
    }

    void prepare (double sr, int) override
    {
        fs4 = sr * 4.0; fs1 = sr;
        for (auto& c : split) c.set (fs4, { x1, x2 });
        for (auto& p : pm) p.set (fs1, { x1, x2 });
        for (auto& f : harmLp) f.set (Svf::Mode::lowpass, fs4, std::min (20000.0, 0.45 * sr), 0.7071);
        for (auto& d : dc) d.set (sr);
        reset();
    }
    void reset() override { for (auto& o : os) o.reset(); for (auto& c : split) c.reset(); for (auto& p : pm) p.reset(); for (auto& d : dc) d.reset(); for (auto& f : harmLp) f.reset(); }
    void phaseMatch (float* L, float* R, int n, int slot) override { pm[(size_t) slot].process (L, R, n); }
    int latency() const override { return Oversampler4x::kLatency; }

    void setParams (const float* v) override
    {
        if (v[0] != x1 || v[1] != x2)
        {
            x1 = v[0]; x2 = std::max (v[1], v[0] * 1.5f);
            for (auto& c : split) c.set (fs4, { x1, x2 });
            for (auto& p : pm) p.set (fs1, { x1, x2 });
        }
        for (int b = 0; b < 3; ++b) drive[(size_t) b] = v[2 + b] / 100.0f;
        mode = (int) v[5];
    }

    void process (float* L, float* R, int n) override
    {
        float* io[2] = { L, R };
        float activity = 0.0f;

        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < n; ++i)
            {
                const float in = io[c][i];
                float up[4];
                os[(size_t) c].up (in, up);
                for (float& s : up)
                {
                    float bands[4];
                    split[(size_t) c].process (s, bands);
                    float y = 0.0f, harmSum = 0.0f;
                    for (int b = 0; b < 3; ++b)
                    {
                        y += bands[b];
                        const float d = drive[(size_t) b];
                        if (d <= 0.0f) continue;
                        const float g = dbToGain (d * 24.0f);
                        const float harm = shape (bands[b] * g) / g - bands[b];
                        harmSum += harm * d * 2.0f;
                        activity = std::max (activity, std::fabs (harm));
                    }
                    s = y + harmLp[(size_t) c].process (harmSum);     // solo los armónicos audibles (< 20 kHz)
                }
                io[c][i] = dc[(size_t) c].process (os[(size_t) c].down (up));   // la mezcla la hace el Dry/Wet del módulo
            }
        }
        setMeter (std::max (0.0f, gainToDb (activity + 1.0e-6f) + 60.0f));   // actividad: 0 (nada) .. 60
    }

private:
    float shape (float x) const noexcept
    {
        switch (mode)
        {
            case 0:  return satSoft (x);
            case 2:  return satTape (x);
            case 3:  return satRetro (x);
            default: return satTube (x);
        }
    }

    double fs4 = 192000.0, fs1 = 48000.0;
    float x1 = 800, x2 = 5000;
    int mode = 1;
    std::array<float, 3> drive {};
    std::array<Oversampler4x, 2> os;
    std::array<Svf, 2> harmLp;
    std::array<Splitter, 2> split;
    std::array<AllpassChain, 2> pm;
    std::array<DcBlocker, 2> dc;
};

//==============================================================================
// IMAGER: ancho estéreo en 3 bandas
class Imager : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("x1", "Low/Mid", 40, 1000, 250, "Hz", 0, 250),
            P::real ("x2", "Mid/High", 1000, 12000, 4000, "Hz", 0, 4000),
            P::real ("w1", "Low Width", 0, 200, 100, "%", 0),
            P::real ("w2", "Mid Width", 0, 200, 100, "%", 0),
            P::real ("w3", "High Width", 0, 200, 100, "%", 0),
        };
    }
    void prepare (double sr, int) override { fs = sr; for (auto& c : split) c.set (fs, { 250, 4000 }); for (auto& p : pm) p.set (fs, { 250, 4000 }); reset(); }
    void reset() override { for (auto& c : split) c.reset(); for (auto& p : pm) p.reset(); }
    void phaseMatch (float* L, float* R, int n, int slot) override { pm[(size_t) slot].process (L, R, n); }
    void setParams (const float* v) override
    {
        if (v[0] != x1 || v[1] != x2)
        {
            x1 = v[0]; x2 = std::max (v[1], v[0] * 1.5f);
            for (auto& c : split) c.set (fs, { x1, x2 });
            for (auto& p : pm) p.set (fs, { x1, x2 });
        }
        for (int b = 0; b < 3; ++b) width[(size_t) b] = v[2 + b] / 100.0f;
    }
    void process (float* L, float* R, int n) override
    {
        double sideE = 0.0, midE = 0.0;
        for (int i = 0; i < n; ++i)
        {
            float bl[4], br[4];
            split[0].process (L[i], bl);
            split[1].process (R[i], br);
            float ol = 0.0f, orr = 0.0f;
            for (int b = 0; b < 3; ++b)
            {
                const float m = 0.5f * (bl[b] + br[b]);
                const float s = 0.5f * (bl[b] - br[b]) * width[(size_t) b];
                ol += m + s;
                orr += m - s;
            }
            L[i] = ol; R[i] = orr;
            const float m = 0.5f * (ol + orr), s = 0.5f * (ol - orr);
            midE += m * m; sideE += s * s;
        }
        // indicador: relación lados/centro en dB
        setMeter (midE > 1.0e-12 ? (float) (10.0 * std::log10 (std::max (sideE, 1.0e-12) / midE)) : -60.0f);
    }
private:
    double fs = 48000.0;
    float x1 = 250, x2 = 4000;
    std::array<float, 3> width { 1, 1, 1 };
    std::array<Splitter, 2> split;
    std::array<AllpassChain, 2> pm;
};

//==============================================================================
// MATCH EQ: aprende el espectro de una referencia y de tu mezcla, y ecualiza hacia la referencia
class MatchEq : public Module, public MatchEqControl
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("amount", "Amount", 0, 100, 100, "%", 0),
            P::real ("limit", "Max Change", 1, 12, 6, "dB"),
            P::real ("smooth", "Smoothing", 0, 100, 50, "%", 0),
        };
    }

    void prepare (double sr, int) override
    {
        fs = sr;
        for (int b = 0; b < kMatchBands; ++b)
            analysis[(size_t) b].set (Svf::Mode::bandpass, fs, std::min (matchBandFreq (b), 0.45 * fs), 4.32);
        dirty = true;
        reset();
    }
    void reset() override { for (auto& a : analysis) a.reset(); for (auto& ch : bell) for (auto& b : ch) b.reset(); }

    void setParams (const float* v) override
    {
        if (v[0] != amount || v[1] != limit || v[2] != smooth) { amount = v[0]; limit = v[1]; smooth = v[2]; dirty = true; }
        updateFilters();
    }

    void process (float* L, float* R, int n) override
    {
        std::unique_lock<std::mutex> capLock (lock, std::try_to_lock);
        if (capturing.load() && capLock.owns_lock())
        {
            for (int i = 0; i < n; ++i)
            {
                const float x = 0.5f * (L[i] + R[i]);
                for (int b = 0; b < kMatchBands; ++b)
                {
                    const float y = analysis[(size_t) b].process (x);
                    capSum[(size_t) b] += (double) y * y;
                }
            }
            capCount += n;
        }
        if (capLock.owns_lock()) capLock.unlock();

        if (! anyActive) { setMeter (0.0f); return; }

        for (int b = 0; b < kMatchBands; ++b)
        {
            if (gains[(size_t) b] == 0.0f) continue;
            for (int i = 0; i < n; ++i)
            {
                L[i] = bell[0][(size_t) b].process (L[i]);
                R[i] = bell[1][(size_t) b].process (R[i]);
            }
        }
        setMeter (maxAbsGain);
    }

    // ---- MatchEqControl
    void startCapture() override { std::lock_guard<std::mutex> l (lock); capSum.fill (0.0); capCount = 0; capturing.store (true); }
    bool isCapturing() const override { return capturing.load(); }
    void stopCapture (std::array<float, kMatchBands>& out) override
    {
        capturing.store (false);
        std::lock_guard<std::mutex> l (lock);
        for (int b = 0; b < kMatchBands; ++b)
            out[(size_t) b] = capCount > 0 ? 10.0f * std::log10 ((float) (capSum[(size_t) b] / (double) capCount) + 1.0e-20f) : -200.0f;
    }
    void setCurves (const std::array<float, kMatchBands>& ref, const std::array<float, kMatchBands>& src, bool valid) override
    {
        std::lock_guard<std::mutex> l (lock);
        refDb = ref; srcDb = src; curvesValid = valid; dirty = true;
    }

    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        if (anyActive)
            for (int b = 0; b < kMatchBands; ++b) if (gains[(size_t) b] != 0.0f) addResponse (bell[0][(size_t) b], fr, out);
        return true;
    }

private:
    void updateFilters()
    {
        if (! dirty) return;
        std::array<float, kMatchBands> ref, src;
        bool valid;
        {
            std::unique_lock<std::mutex> l (lock, std::try_to_lock);   // nunca esperar en el hilo de audio
            if (! l.owns_lock()) return;                               // se reintenta en el siguiente bloque
            ref = refDb; src = srcDb; valid = curvesValid;
        }
        dirty = false;

        std::array<float, kMatchBands> diff {};
        if (valid)
        {
            // diferencia de forma (sin el nivel general): cada curva se centra en su promedio
            float mr = 0.0f, ms = 0.0f;
            for (int b = 0; b < kMatchBands; ++b) { mr += ref[(size_t) b]; ms += src[(size_t) b]; }
            mr /= kMatchBands; ms /= kMatchBands;
            for (int b = 0; b < kMatchBands; ++b) diff[(size_t) b] = (ref[(size_t) b] - mr) - (src[(size_t) b] - ms);
            // suavizado entre bandas vecinas
            const int passes = (int) std::round (smooth / 25.0f);
            for (int pss = 0; pss < passes; ++pss)
            {
                auto t = diff;
                for (int b = 0; b < kMatchBands; ++b)
                    t[(size_t) b] = 0.25f * diff[(size_t) std::max (0, b - 1)] + 0.5f * diff[(size_t) b]
                                  + 0.25f * diff[(size_t) std::min (kMatchBands - 1, b + 1)];
                diff = t;
            }
        }

        anyActive = false; maxAbsGain = 0.0f;
        for (int b = 0; b < kMatchBands; ++b)
        {
            const float g = valid ? std::clamp (diff[(size_t) b], -limit, limit) * amount / 100.0f * 0.7f : 0.0f;  // 0.7: los filtros se solapan
            gains[(size_t) b] = std::fabs (g) < 0.05f ? 0.0f : g;
            if (gains[(size_t) b] != 0.0f) anyActive = true;
            maxAbsGain = std::max (maxAbsGain, std::fabs (gains[(size_t) b]));
            for (auto& ch : bell)
                ch[(size_t) b].set (Svf::Mode::bell, fs, std::min (matchBandFreq (b), 0.45 * fs), 2.9, gains[(size_t) b]);
        }
    }

    double fs = 48000.0;
    float amount = 100, limit = 6, smooth = 50, maxAbsGain = 0.0f;
    bool dirty = true, anyActive = false, curvesValid = false;
    std::mutex lock;
    std::atomic<bool> capturing { false };
    std::array<double, kMatchBands> capSum {};
    long long capCount = 0;
    std::array<float, kMatchBands> refDb {}, srcDb {}, gains {};
    std::array<Svf, kMatchBands> analysis;
    std::array<std::array<Svf, kMatchBands>, 2> bell;
};

//==============================================================================
// MAXIMIZER: limitador con anticipación (lookahead) a 2x, techo exacto.
// Para que los graves no se distorsionen, la ganancia no se suelta entre los picos de una misma onda:
// después de cada pico se mantiene ("hold") ~ medio ciclo de un bajo de 20 Hz y recién ahí empieza el release.
// Sin esto el volumen subía y bajaba dentro de cada ciclo del bajo (distorsión de ~2-10 % en 40 Hz).
class Maximizer : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("gain", "Gain", 0, 24, 0, "dB"),
            P::real ("ceiling", "Ceiling", -6, 0, -1, "dB", 2),
            P::real ("release", "Release", 1, 1000, 100, "ms", 0, 100),
        };
    }

    void prepare (double sr, int) override
    {
        fs2 = sr * 2.0;
        look = 2 * (int) std::round (0.0015 * fs2) + 1;          // impar: retardo entero a la frecuencia normal
        holdLen = (int) std::round (0.025 * fs2);
        boxBuf.assign ((size_t) look, 1.0f);
        dqVal.assign ((size_t) look + 1, 1.0f);
        dqIdx.assign ((size_t) look + 1, 0);
        for (auto& d : delay) d.setMax (look + 4);
        reset();
    }
    void reset() override
    {
        for (auto& o : os) o.reset();
        for (auto& d : delay) d.reset();
        std::fill (boxBuf.begin(), boxBuf.end(), 1.0f);
        boxSum = (double) look; pos = 0; relEnv = 1.0f; holdLeft = 0;
        dqHead = dqTail = 0; tick = 0;
    }
    int latency() const override { return Oversampler2x::kLatency + (look - 1) / 2; }

    void setParams (const float* v) override
    {
        inGain = dbToGain (v[0]);
        ceil = dbToGain (v[1]);
        relCoef = 1.0f - onePoleCoef (v[2] * 0.001, fs2);
    }

    void process (float* L, float* R, int n) override
    {
        float minGain = 1.0f;
        const int cap = look + 1;
        for (int i = 0; i < n; ++i)
        {
            float ul[2], ur[2];
            os[0].up (L[i] * inGain, ul[0], ul[1]);
            os[1].up (R[i] * inGain, ur[0], ur[1]);

            for (int k = 0; k < 2; ++k)
            {
                const float peak = std::max (std::fabs (ul[k]), std::fabs (ur[k]));
                const float req = peak > ceil ? ceil / peak : 1.0f;

                // hold: un pico igual o más fuerte que el actual renueva la espera; si no, se suelta con el release
                if (req <= relEnv * 1.02f)
                {
                    relEnv = std::min (relEnv, req);
                    holdLeft = holdLen;
                }
                else if (holdLeft > 0)
                    --holdLeft;
                else
                    relEnv = std::min (req, relEnv + (1.0f - relEnv) * relCoef);

                // mínimo de la ventana de anticipación (cola monótona: O(1) por muestra)
                while (dqTail != dqHead && dqVal[(size_t) ((dqTail + cap - 1) % cap)] >= relEnv)
                    dqTail = (dqTail + cap - 1) % cap;
                dqVal[(size_t) dqTail] = relEnv; dqIdx[(size_t) dqTail] = tick;
                dqTail = (dqTail + 1) % cap;
                while (dqIdx[(size_t) dqHead] <= tick - look)
                    dqHead = (dqHead + 1) % cap;
                const float mn = dqVal[(size_t) dqHead];
                ++tick;

                // promedio de la ventana: la ganancia baja suavemente antes del pico
                boxSum += (double) mn - (double) boxBuf[(size_t) pos];
                boxBuf[(size_t) pos] = mn;
                pos = (pos + 1) % look;
                const float g = std::min (1.0f, (float) (boxSum / look));
                minGain = std::min (minGain, g);

                ul[k] = delay[0].process (ul[k], look - 1) * g;
                ur[k] = delay[1].process (ur[k], look - 1) * g;
            }

            // techo exacto en la salida (el filtro de bajada puede sobrepasar unas centésimas de dB)
            L[i] = std::clamp (os[0].down (ul[0], ul[1]), -ceil, ceil);
            R[i] = std::clamp (os[1].down (ur[0], ur[1]), -ceil, ceil);
        }
        if (std::fabs (boxSum) > 1.0e6) boxSum = (double) look;
        setMeter (-gainToDb (minGain));
    }

private:
    double fs2 = 96000.0;
    int look = 289, pos = 0, holdLen = 2400, holdLeft = 0, dqHead = 0, dqTail = 0;
    long long tick = 0;
    float inGain = 1.0f, ceil = 0.89f, relCoef = 0.001f, relEnv = 1.0f;
    double boxSum = 289.0;
    std::vector<float> boxBuf, dqVal;
    std::vector<long long> dqIdx;
    std::array<Oversampler2x, 2> os;
    std::array<Delay, 2> delay;
};

template <typename T>
ModuleInfo makeInfo (std::string id, std::string name, std::string desc)
{
    return { std::move (id), std::move (name), "Core", std::move (desc), T::specs(), [] { return std::unique_ptr<Module> (new T()); } };
}
} // namespace

std::vector<ModuleInfo> coreModules()
{
    return {
        makeInfo<DynamicEq> ("dyneq",   "Dynamic EQ",  "4 bands whose gain follows the level of their own band."),
        makeInfo<Dynamics>  ("dyn",     "Dynamics",    "3-band compressor."),
        makeInfo<Equalizer> ("eq1",     "Equalizer 1", "Low cut, low shelf, 3 bells, high shelf, high cut."),
        makeInfo<Equalizer> ("eq2",     "Equalizer 2", "Second equalizer, same controls."),
        makeInfo<Exciter>   ("exciter", "Exciter",     "Adds harmonics in 3 bands (4x oversampled)."),
        makeInfo<Imager>    ("imager",  "Imager",      "Stereo width in 3 bands."),
        makeInfo<MatchEq>   ("match",   "Match EQ",    "Learns a reference and your mix, then EQs toward the reference."),
        makeInfo<Maximizer> ("maxim",   "Maximizer",   "Look-ahead limiter, 2x oversampled, exact ceiling."),
    };
}

} // namespace apex
