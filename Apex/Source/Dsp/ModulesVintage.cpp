// Módulos VINTAGE: Vintage Comp, Vintage EQ, Vintage Limiter, Vintage Tape

#include "Modules.h"

namespace apex
{

namespace
{
using P = ParamSpec;

//==============================================================================
// VINTAGE COMP: compresor de válvulas con release dependiente del programa y color
class VintageComp : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("thr", "Threshold", -40, 0, -15, "dB"),
            P::choice ("ratio", "Ratio", { "2:1", "4:1", "8:1", "12:1" }, 0),
            P::real ("att", "Attack", 0.1f, 80, 10, "ms", 1, 10),
            P::real ("rel", "Release", 50, 1200, 300, "ms", 0, 300),
            P::real ("drive", "Tube Drive", 0, 100, 20, "%", 0),
            P::real ("makeup", "Makeup", 0, 18, 0, "dB"),
        };
    }
    void prepare (double sr, int) override { fs = sr; rms.set (fs, 0.01); for (auto& d : dc) d.set (fs); reset(); }
    void reset() override { rms.reset(); fastSm.reset(); slowSm.reset(); for (auto& d : dc) d.reset(); }
    void setParams (const float* v) override
    {
        static const float ratios[4] = { 2, 4, 8, 12 };
        thr = v[0]; ratio = ratios[std::clamp ((int) v[1], 0, 3)];
        fastSm.set (fs, v[2] * 0.001, v[3] * 0.001);
        slowSm.set (fs, v[2] * 0.001, v[3] * 0.004);             // segunda etapa, 4 veces más lenta
        drive = v[4] / 100.0f; makeup = dbToGain (v[5]);
    }
    void process (float* L, float* R, int n) override
    {
        float maxGr = 0.0f;
        const float dg = 1.0f + drive * 3.0f;
        for (int i = 0; i < n; ++i)
        {
            const float lvl = rms.process (std::max (std::fabs (L[i]), std::fabs (R[i])));
            const float target = compressorGainReduction (gainToDb (lvl), thr, ratio, 10.0f);
            const float gr = 0.6f * fastSm.process (target) + 0.4f * slowSm.process (target);
            maxGr = std::max (maxGr, gr);
            const float g = dbToGain (-gr);
            float* io[2] = { L, R };
            for (int c = 0; c < 2; ++c)
            {
                float y = io[c][i] * g;
                if (drive > 0.0f) y = dc[(size_t) c].process (satTube (y * dg) / dg);
                io[c][i] = y * makeup;                       // la mezcla la hace el Dry/Wet del módulo
            }
        }
        setMeter (maxGr);
    }
private:
    double fs = 48000.0;
    float thr = -15, ratio = 2, drive = 0.2f, makeup = 1;
    RmsDetector rms;
    GainSmoother fastSm, slowSm;
    std::array<DcBlocker, 2> dc;
};

//==============================================================================
// VINTAGE EQ: estilo ecualizador pasivo de válvulas (realce y atenuación de graves a la vez)
class VintageEq : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::choice ("lf", "Low Freq", { "20 Hz", "30 Hz", "60 Hz", "100 Hz" }, 2),
            P::real ("lboost", "Low Boost", 0, 10, 0, "dB"),
            P::real ("latten", "Low Atten", 0, 10, 0, "dB"),
            P::choice ("hf", "High Freq", { "3k", "4k", "5k", "8k", "10k", "12k", "16k" }, 4),
            P::real ("hboost", "High Boost", 0, 10, 0, "dB"),
            P::real ("bw", "Bandwidth", 1, 10, 5, "", 1),
            P::choice ("af", "Atten Freq", { "5k", "10k", "20k" }, 1),
            P::real ("hatten", "High Atten", 0, 10, 0, "dB"),
            P::real ("tube", "Tube", 0, 100, 20, "%", 0),
        };
    }
    void prepare (double sr, int) override { fs = sr; for (auto& d : dc) d.set (fs); reset(); }
    void reset() override { for (auto& ch : f) for (auto& x : ch) x.reset(); for (auto& d : dc) d.reset(); }
    void setParams (const float* v) override
    {
        static const double lfs[4] = { 20, 30, 60, 100 };
        static const double hfs[7] = { 3000, 4000, 5000, 8000, 10000, 12000, 16000 };
        static const double afs[3] = { 5000, 10000, 20000 };
        const double lf = lfs[std::clamp ((int) v[0], 0, 3)];
        const double hf = hfs[std::clamp ((int) v[3], 0, 6)];
        const double af = afs[std::clamp ((int) v[6], 0, 2)];
        const double q = 2.5 - (v[5] - 1.0) / 9.0 * 2.1;          // ancho 1 = estrecho, 10 = amplio
        for (auto& ch : f)
        {
            ch[0].set (Svf::Mode::lowShelf, fs, lf, 0.6, v[1]);
            ch[1].set (Svf::Mode::lowShelf, fs, lf * 1.6, 0.6, -v[2]);   // atenuar un poco más arriba: el "truco" clásico
            ch[2].set (Svf::Mode::bell, fs, hf, q, v[4]);
            ch[3].set (Svf::Mode::highShelf, fs, af, 0.6, -v[7]);
        }
        on = { v[1] != 0.0f, v[2] != 0.0f, v[4] != 0.0f, v[7] != 0.0f };
        tube = v[8] / 100.0f;
    }
    void process (float* L, float* R, int n) override
    {
        float* io[2] = { L, R };
        const float tg = 1.0f + tube * 1.5f;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                float x = io[c][i];
                for (int k = 0; k < 4; ++k) if (on[(size_t) k]) x = f[(size_t) c][(size_t) k].process (x);
                if (tube > 0.0f) x = dc[(size_t) c].process (satTube (x * tg) / tg);
                io[c][i] = x;
            }
    }
    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), 0.0);
        for (int k = 0; k < 4; ++k) if (on[(size_t) k]) addResponse (f[0][(size_t) k], fr, out);
        return true;
    }

private:
    double fs = 48000.0;
    float tube = 0.2f;
    std::array<bool, 4> on {};
    std::array<std::array<Svf, 4>, 2> f;
    std::array<DcBlocker, 2> dc;
};

//==============================================================================
// VINTAGE LIMITER: limitador de válvulas de varias constantes de tiempo
class VintageLimiter : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("input", "Input", 0, 24, 0, "dB"),
            P::real ("thr", "Threshold", -24, 0, -6, "dB"),
            P::choice ("time", "Time Constant", { "1", "2", "3", "4", "5", "6" }, 1),
            P::real ("color", "Color", 0, 100, 30, "%", 0),
            P::real ("out", "Output", -24, 6, 0, "dB"),
        };
    }
    void prepare (double sr, int) override { fs = sr; det.set (fs, 0.0002, 0.05); for (auto& d : dc) d.set (fs); reset(); }
    void reset() override { det.reset(); fastSm.reset(); slowSm.reset(); for (auto& d : dc) d.reset(); }
    void setParams (const float* v) override
    {
        static const double att[6] = { 0.0002, 0.0002, 0.0004, 0.0008, 0.0002, 0.0004 };
        static const double rel[6] = { 0.3, 0.8, 2.0, 5.0, 2.0, 5.0 };
        const int t = std::clamp ((int) v[2], 0, 5);
        input = dbToGain (v[0]); thr = v[1]; out = dbToGain (v[4]); color = v[3] / 100.0f;
        autoRel = t >= 4;
        fastSm.set (fs, att[t], autoRel ? 0.3 : rel[t]);
        slowSm.set (fs, att[t], rel[t]);
    }
    void process (float* L, float* R, int n) override
    {
        float maxGr = 0.0f;
        const float cg = 1.0f + color * 2.0f;
        for (int i = 0; i < n; ++i)
        {
            float l = L[i] * input, r = R[i] * input;
            const float lvl = det.process (std::max (std::fabs (l), std::fabs (r)));
            const float target = compressorGainReduction (gainToDb (lvl), thr, 20.0f, 6.0f);
            const float gr = autoRel ? std::max (fastSm.process (target), 0.5f * slowSm.process (target)) : slowSm.process (target);
            maxGr = std::max (maxGr, gr);
            const float g = dbToGain (-gr);
            l *= g; r *= g;
            if (color > 0.0f) { l = dc[0].process (satSoft (l * cg) / cg); r = dc[1].process (satSoft (r * cg) / cg); }
            L[i] = l * out; R[i] = r * out;
        }
        setMeter (maxGr);
    }
private:
    double fs = 48000.0;
    float input = 1, thr = -6, out = 1, color = 0.3f;
    bool autoRel = false;
    Envelope det;
    GainSmoother fastSm, slowSm;
    std::array<DcBlocker, 2> dc;
};

//==============================================================================
// VINTAGE TAPE: saturación de cinta (2x), "head bump" en graves y caída de agudos según velocidad
class VintageTape : public Module
{
public:
    static std::vector<ParamSpec> specs()
    {
        return {
            P::real ("drive", "Drive", -12, 18, 0, "dB"),
            P::choice ("speed", "Speed", { "7.5 ips", "15 ips", "30 ips" }, 1),
            P::real ("bias", "Bias", -100, 100, 0, "%", 0),
            P::real ("bump", "Head Bump", 0, 6, 2, "dB"),
            P::real ("out", "Output", -12, 12, 0, "dB"),
        };
    }
    void prepare (double sr, int) override
    {
        fs = sr;
        for (auto& d : dc) d.set (fs);
        reset();
    }
    void reset() override { for (auto& o : os) o.reset(); for (auto& ch : f) for (auto& x : ch) x.reset(); for (auto& d : dc) d.reset(); }
    int latency() const override { return Oversampler2x::kLatency; }
    void setParams (const float* v) override
    {
        static const double bumpF[3] = { 45, 70, 110 };
        static const double lpF[3] = { 10000, 16000, 20000 };
        const int sp = std::clamp ((int) v[1], 0, 2);
        drive = dbToGain (v[0]); bias = v[2] / 100.0f * 0.3f; out_ = dbToGain (v[4]);
        for (auto& ch : f)
        {
            ch[0].set (Svf::Mode::bell, fs, bumpF[sp], 1.2, v[3]);
            ch[1].set (Svf::Mode::lowpass, fs, std::min (lpF[sp], 0.45 * fs), 0.6);
        }
        lowpassOn = lpF[sp] < 0.45 * fs;
    }
    void process (float* L, float* R, int n) override
    {
        float* io[2] = { L, R };
        const float b0 = satTape (bias);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                float u[2];
                os[(size_t) c].up (io[c][i] * drive, u[0], u[1]);
                for (float& s : u) s = satTape (s + bias) - b0;
                float y = dc[(size_t) c].process (os[(size_t) c].down (u[0], u[1])) / drive;
                y = f[(size_t) c][0].process (y);
                if (lowpassOn) y = f[(size_t) c][1].process (y);
                io[c][i] = y * out_;
            }
    }
    bool responseDb (const std::vector<double>& fr, std::vector<double>& out) const override
    {
        out.assign (fr.size(), (double) gainToDb (out_));   // Output desplaza toda la curva
        addResponse (f[0][0], fr, out);
        if (lowpassOn) addResponse (f[0][1], fr, out);
        return true;
    }

private:
    double fs = 48000.0;
    float drive = 1, bias = 0, out_ = 1;
    bool lowpassOn = true;
    std::array<Oversampler2x, 2> os;
    std::array<std::array<Svf, 2>, 2> f;
    std::array<DcBlocker, 2> dc;
};

template <typename T>
ModuleInfo makeInfo (std::string id, std::string name, std::string desc)
{
    return { std::move (id), std::move (name), "Vintage", std::move (desc), T::specs(), [] { return std::unique_ptr<Module> (new T()); } };
}
} // namespace

std::vector<ModuleInfo> vintageModules()
{
    return {
        makeInfo<VintageComp>    ("vcomp",  "Vintage Comp",    "Tube compressor with program-dependent release."),
        makeInfo<VintageEq>      ("veq",    "Vintage EQ",      "Passive tube-style EQ (boost and cut the lows at once)."),
        makeInfo<VintageLimiter> ("vlimit", "Vintage Limiter", "Tube limiter with 6 time constants."),
        makeInfo<VintageTape>    ("vtape",  "Vintage Tape",    "Tape saturation, head bump and high roll-off by speed."),
    };
}

//==============================================================================
const std::vector<ModuleInfo>& registry()
{
    static const std::vector<ModuleInfo> all = []
    {
        std::vector<ModuleInfo> v;
        for (auto& m : coreModules())    v.push_back (std::move (m));
        for (auto& m : modernModules())  v.push_back (std::move (m));
        for (auto& m : vintageModules()) v.push_back (std::move (m));
        return v;
    }();
    return all;
}

int findModule (const std::string& id)
{
    const auto& r = registry();
    for (size_t i = 0; i < r.size(); ++i)
        if (r[i].id == id) return (int) i;
    return -1;
}

} // namespace apex
