#pragma once

// Interfaz común de los 21 módulos de Apex y su registro (nombre, categoría, parámetros).
// C++ estándar: la parte JUCE construye los parámetros automatizables a partir de este registro.

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Core.h"

namespace apex
{

enum class ParamKind { real, choice, toggle };

struct ParamSpec
{
    std::string id;                     // se combina con el id del módulo: "<modulo>_<param>"
    std::string name;
    ParamKind kind = ParamKind::real;
    float min = 0.0f, max = 1.0f, def = 0.0f;
    std::string unit;
    int decimals = 1;
    float centre = 0.0f;                // > 0: el knob tiene su punto medio en este valor (escala no lineal)
    std::vector<std::string> choices;

    static ParamSpec real (std::string id, std::string name, float mn, float mx, float df,
                           std::string unit = {}, int decimals = 1, float centre = 0.0f)
    {
        ParamSpec p; p.id = std::move (id); p.name = std::move (name); p.kind = ParamKind::real;
        p.min = mn; p.max = mx; p.def = df; p.unit = std::move (unit); p.decimals = decimals; p.centre = centre;
        return p;
    }
    static ParamSpec choice (std::string id, std::string name, std::vector<std::string> items, int df)
    {
        ParamSpec p; p.id = std::move (id); p.name = std::move (name); p.kind = ParamKind::choice;
        p.min = 0.0f; p.max = (float) items.size() - 1.0f; p.def = (float) df; p.choices = std::move (items);
        return p;
    }
    static ParamSpec toggle (std::string id, std::string name, bool df)
    {
        ParamSpec p; p.id = std::move (id); p.name = std::move (name); p.kind = ParamKind::toggle;
        p.min = 0.0f; p.max = 1.0f; p.def = df ? 1.0f : 0.0f;
        return p;
    }
};

class Module
{
public:
    virtual ~Module() = default;

    virtual void prepare (double sampleRate, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void setParams (const float* values) = 0;       // valores reales, en el orden del registro
    virtual void process (float* left, float* right, int numSamples) = 0;
    virtual int latency() const { return 0; }

    // Aplica a la señal seca (ya retrasada la latencia) el mismo desfase que el módulo le da a
    // la procesada aunque no la cambie (por ejemplo, los crossovers de los módulos multibanda).
    // slot 0 = Dry/Wet del propio módulo, slot 1 = Dry/Wet general (cada uno con su memoria).
    virtual void phaseMatch (float* /*L*/, float* /*R*/, int /*n*/, int /*slot*/) {}

    // Para el gráfico de respuesta en frecuencia (módulos de tipo EQ). Devuelve false si no aplica.
    // Lee el estado actual de los filtros (incluye las ganancias dinámicas).
    virtual bool responseDb (const std::vector<double>& /*freqs*/, std::vector<double>& /*outDb*/) const { return false; }

    // Curva que definen los knobs (sin la parte dinámica). En los EQ estáticos es igual a responseDb;
    // en el Dynamic EQ muestra el máximo efecto de cada banda.
    virtual bool settingsResponseDb (const std::vector<double>& freqs, std::vector<double>& outDb) const { return responseDb (freqs, outDb); }

    // Curva de los lados (side) para módulos que tratan centro y lados por separado (Stem EQ)
    virtual bool sideResponseDb (const std::vector<double>& /*freqs*/, std::vector<double>& /*outDb*/) const { return false; }

    // Indicador para la interfaz (reducción de ganancia o cantidad de efecto, en dB)
    float getMeter() const noexcept { return meter.load (std::memory_order_relaxed); }

protected:
    void setMeter (float v) noexcept { meter.store (v, std::memory_order_relaxed); }

private:
    std::atomic<float> meter { 0.0f };
};

struct ModuleInfo
{
    std::string id, name, category, description;
    std::vector<ParamSpec> params;
    std::function<std::unique_ptr<Module>()> create;
};

const std::vector<ModuleInfo>& registry();
int findModule (const std::string& id);          // -1 si no existe

// Suma la respuesta de un filtro a una curva (para los gráficos)
inline void addResponse (const Svf& f, const std::vector<double>& freqs, std::vector<double>& out)
{
    for (size_t i = 0; i < freqs.size(); ++i) out[i] += f.magnitudeDb (freqs[i]);
}

// Bandas de 1/3 de octava que usa Match EQ (40 Hz .. 16 kHz)
constexpr int kMatchBands = 27;
inline double matchBandFreq (int i) { return 40.0 * std::pow (2.0, i / 3.0); }

// Acceso a Match EQ (captura y curvas) desde el procesador
class MatchEqControl
{
public:
    virtual ~MatchEqControl() = default;
    virtual void startCapture() = 0;                              // empieza a promediar el espectro de la entrada
    virtual void stopCapture (std::array<float, kMatchBands>& outDb) = 0;
    virtual bool isCapturing() const = 0;
    virtual void setCurves (const std::array<float, kMatchBands>& referenceDb,
                            const std::array<float, kMatchBands>& sourceDb, bool valid) = 0;
};

// Declaraciones de las fábricas (definidas en ModulesCore/Modern/Vintage.cpp)
std::vector<ModuleInfo> coreModules();
std::vector<ModuleInfo> modernModules();
std::vector<ModuleInfo> vintageModules();

} // namespace apex
