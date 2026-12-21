#pragma once

// Diseñador del filtro de corrección de Balance. No depende de JUCE (C++ estándar),
// así que se puede compilar y medir por separado (ver Balance/tests/dsp_test.cpp).
//
// Entrada: la DESVIACIÓN del audífono respecto a su objetivo, en dB (medida - objetivo).
// Salida:  una respuesta al impulso (FIR) que aplica la corrección inversa.
//
// Dos modos:
//   - Fase lineal: sin distorsión de fase (la más fiel). Añade latencia = taps/2.
//   - Fase mínima: latencia ~0, pero con la fase natural de un ecualizador.

#include <vector>

namespace balance
{

struct Curve
{
    std::vector<double> freqHz;     // ascendente
    std::vector<double> db;         // misma longitud
    bool valid() const { return freqHz.size() >= 4 && freqHz.size() == db.size(); }
};

struct DesignParams
{
    double sampleRate   = 48000.0;
    bool   linearPhase  = true;
    double strength     = 1.0;      // 0..1: qué parte de la corrección (en dB) se aplica
    double maxBoostDb   = 6.0;      // los realces se limitan suavemente a este valor
    double maxCutDb     = 24.0;     // idem para los recortes
    bool   safeHighs    = true;     // no realza por encima de ~6 kHz (los valles agudos cambian con cada oído)
    double bassTrimDb   = 0.0;      // ajuste del objetivo en graves (+ = más graves en el resultado)
    double trebleTrimDb = 0.0;      // ajuste del objetivo en agudos
    bool   autoHeadroom = true;     // baja el nivel lo justo para que la corrección nunca suba de 0 dB
    double fixedHeadroomDb = -1.0;  // >= 0: usa este headroom en vez de calcularlo (L y R deben compartir el mismo
                                    //       para conservar la diferencia de nivel entre canales)
};

struct DesignResult
{
    std::vector<float> ir;                      // respuesta al impulso (un canal)
    int latencySamples = 0;                     // retardo propio del FIR (0 en fase mínima)

    // Para dibujar: rejilla logarítmica de 20 Hz a 20 kHz
    std::vector<double> displayFreq;
    std::vector<double> displayCorrectionDb;    // curva de corrección final (límites y headroom incluidos)
    std::vector<double> displayDeviationDb;     // desviación suavizada del audífono
    double headroomDb = 0.0;                    // atenuación global aplicada (>= 0)
};

int linearPhaseTaps (double sampleRate);        // potencia de 2 (16384 hasta 48 kHz, 32768 hasta 96 kHz...)
int minimumPhaseTaps (double sampleRate);

DesignResult design (const Curve& deviation, const DesignParams& params);

// Atenuación global que pediría el headroom automático para esta curva (cálculo rápido, sin FIR).
double requiredHeadroomDb (const Curve& deviation, const DesignParams& params);

// Respuesta en magnitud (dB) de un FIR en las frecuencias pedidas. Sirve para medir.
std::vector<double> measureResponseDb (const std::vector<float>& ir, double sampleRate,
                                       const std::vector<double>& freqs);

} // namespace balance
