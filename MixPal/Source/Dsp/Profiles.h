#pragma once

#include "Filters.h"

#include <array>

namespace mixpal
{

// Qué es cada pista
enum class Instrument : int { Kick = 0, Snare, Hats, Drums, Sub, MidBass, Lead, Pad, Vocal, FX, Other, count };
constexpr int kNumInstruments = (int) Instrument::count;
const char* instrumentName (int i);

// Géneros y estilos (subgéneros). El estilo 0 de cada género es "General".
int numGenres();
const char* genreName (int genre);
int numStyles (int genre);
const char* styleName (int genre, int style);

// Perfil de un estilo: balance tonal de la mezcla, loudness de referencia del máster
// y nivel de cada instrumento respecto de la mezcla (dB). Son puntos de partida.
struct Profile
{
    std::array<float, kNumBands> tonal {};          // dB por banda de 1/3 oct (forma: se compara sin el nivel absoluto)
    float loudness = -7.0f;                          // LUFS integrado típico del máster terminado
    std::array<float, kNumInstruments> relLevel {};  // dB respecto de la mezcla
};

Profile makeProfile (int genre, int style);

// ---- Datos por instrumento (para el asistente de pista)
bool hasTonalTarget (Instrument i);
std::array<float, kNumBands> instrumentShape (Instrument i);   // dB, 0 = zona principal

struct CompTarget { bool on; float ratio, attackMs, releaseMs, grDb; };
CompTarget compTarget (Instrument i);

struct HpfRange { bool on; float minHz, maxHz; };
HpfRange hpfRange (Instrument i);

float warmthDefault (Instrument i);

// Para decidir quién cede en un choque de frecuencias
bool inHomeRange (Instrument i, float hz);
int priority (Instrument i);     // mayor = tiene preferencia

} // namespace mixpal
