#pragma once

#include "Filters.h"
#include "Spectrum.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace mixpal
{

// Lugar compartido donde se encuentran todas las instancias de MixPal del proyecto
// (Live carga los plugins en el mismo proceso: todas ven este mismo objeto).
//
//  - El hilo de audio de cada pista solo escribe/lee atómicos (nada de bloqueos).
//  - Los textos (nombre, consejos) se protegen con un mutex y solo los tocan los hilos de mensajes.
struct Slot
{
    std::atomic<std::uint64_t> id { 0 };            // 0 = libre
    std::atomic<int> role { 0 };                    // 0 = pista, 1 = HUB
    std::atomic<int> instrument { (int) 10 };
    std::atomic<std::uint32_t> colour { 0 };
    std::atomic<double> lastSeen { 0.0 };           // ms (para saber si sigue viva y sonando)

    // Datos en vivo (los escribe el audio de esa instancia)
    std::atomic<float> momentaryLufs { -120.0f };

    // PREVIEW de la pista: estado actual y pedido del HUB (-1 = ninguno, 0 = apagar, 1 = prender)
    std::atomic<int> previewOn { 0 };
    std::atomic<int> previewRequest { -1 };
    std::array<std::atomic<float>, kNumBands> bandPower {};
    std::array<std::atomic<float>, KeyBands::kCount> keyLevel {}, keyRef {};

    // Texto y consejos (hilos de mensajes)
    std::mutex textLock;
    std::string name;
    std::string advice;                             // consejos del HUB para esta pista (una línea por consejo)
    std::atomic<int> adviceVersion { 0 };

    // Pedidos del HUB para PREVIEW: hasta 2 bandas dinámicas
    struct UnmaskRequest { std::uint64_t sourceId = 0; float freq = 100.0f, q = 1.0f, depth = 6.0f; };
    std::array<UnmaskRequest, 2> unmask {};
    float levelDelta = 0.0f;                        // dB sugeridos
};

class Registry
{
public:
    static constexpr int kMaxSlots = 64;

    static Registry& instance();

    Slot* claim (std::uint64_t id) noexcept;        // reserva (o recupera) el lugar de una instancia
    void release (Slot* slot) noexcept;
    Slot* find (std::uint64_t id) noexcept;

    // Instancias vivas (vistas en los últimos 2 s), sin contar a quien pregunta
    std::vector<Slot*> liveSlots (std::uint64_t exclude, double nowMs) noexcept;

    std::array<Slot, kMaxSlots> slots;

    // Estilo elegido en el HUB (para que las pistas lo muestren)
    std::atomic<int> hubGenre { -1 }, hubStyle { -1 };
    std::atomic<std::uint64_t> hubId { 0 };

private:
    Registry();
};

} // namespace mixpal
