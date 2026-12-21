#include "Chain.h"

#include <algorithm>

namespace apex
{

Chain::Chain()
{
    for (const auto& info : registry())
    {
        Slot s;
        s.module = info.create();
        slots.push_back (std::move (s));
    }
}

void Chain::prepare (double sampleRate, int maxBlock)
{
    fs = sampleRate;
    fadeStep = (float) (1.0 / (0.02 * fs));
    scratchL.assign ((size_t) std::max (1, maxBlock), 0.0f);
    scratchR.assign ((size_t) std::max (1, maxBlock), 0.0f);
    tapL.assign ((size_t) std::max (1, maxBlock), 0.0f);
    dryBufL.assign ((size_t) std::max (1, maxBlock), 0.0f);
    dryBufR.assign ((size_t) std::max (1, maxBlock), 0.0f);
    tapR.assign ((size_t) std::max (1, maxBlock), 0.0f);

    const auto& reg = registry();
    for (size_t i = 0; i < slots.size(); ++i)
    {
        auto& s = slots[i];
        s.module->prepare (fs, maxBlock);

        // parámetros por defecto, para que el módulo quede listo aunque nadie los haya enviado aún
        std::vector<float> defaults;
        for (const auto& p : reg[i].params) defaults.push_back (p.def);
        s.module->setParams (defaults.data());

        const int lat = s.module->latency();
        s.dryL.setMax (lat + 1);
        s.dryR.setMax (lat + 1);
        s.pathL.setMax (lat + 1);
        s.pathR.setMax (lat + 1);
        s.mix = s.bypassed ? 0.0f : 1.0f;
        s.wet = s.wetTarget;
    }
    reset();
}

void Chain::reset()
{
    for (auto& s : slots)
    {
        s.module->reset();
        s.dryL.reset();
        s.dryR.reset();
        s.pathL.reset();
        s.pathR.reset();
    }
}

void Chain::processDryPath (float* L, float* R, int n, const int* order, int count)
{
    for (int k = 0; k < count; ++k)
    {
        const int idx = order[k];
        if (idx < 0 || idx >= (int) slots.size()) continue;
        auto& s = slots[(size_t) idx];
        const int lat = s.module->latency();
        if (lat > 0)
            for (int i = 0; i < n; ++i)
            {
                L[i] = s.pathL.process (L[i], lat);
                R[i] = s.pathR.process (R[i], lat);
            }
        s.module->phaseMatch (L, R, n, 1);
    }
}

int Chain::latencyOf (const int* order, int count) const
{
    int total = 0;
    for (int k = 0; k < count; ++k)
        if (order[k] >= 0 && order[k] < (int) slots.size())
            total += slots[(size_t) order[k]].module->latency();
    return total;
}

void Chain::process (float* L, float* R, int n, const int* order, int count)
{
    if (n > (int) scratchL.size())
    {
        // bloque más grande de lo anunciado: se procesa por partes
        const int part = (int) scratchL.size();
        for (int start = 0; start < n; start += part)
            process (L + start, R + start, std::min (part, n - start), order, count);
        return;
    }

    tapCount = 0;
    for (int k = 0; k < count; ++k)
    {
        const int idx = order[k];
        if (idx < 0 || idx >= (int) slots.size()) continue;
        auto& s = slots[(size_t) idx];
        const int lat = s.module->latency();
        const float target = s.bypassed ? 0.0f : 1.0f;

        // Los módulos en bypass siguen procesando (se descarta su salida): así su estado interno
        // está al día y al reactivarlos no hay clics.
        std::copy (L, L + n, scratchL.begin());
        std::copy (R, R + n, scratchR.begin());
        s.module->process (L, R, n);

        // Señal seca alineada: mismo retardo y misma fase que la procesada (sin filtro peine)
        for (int i = 0; i < n; ++i)
        {
            dryBufL[(size_t) i] = lat > 0 ? s.dryL.process (scratchL[(size_t) i], lat) : scratchL[(size_t) i];
            dryBufR[(size_t) i] = lat > 0 ? s.dryR.process (scratchR[(size_t) i], lat) : scratchR[(size_t) i];
        }
        s.module->phaseMatch (dryBufL.data(), dryBufR.data(), n, 0);

        for (int i = 0; i < n; ++i)
        {
            const float dl = dryBufL[(size_t) i];
            const float dr = dryBufR[(size_t) i];

            if (s.mix != target)
                s.mix = target > s.mix ? std::min (target, s.mix + fadeStep) : std::max (target, s.mix - fadeStep);
            if (s.wet != s.wetTarget)
                s.wet = s.wetTarget > s.wet ? std::min (s.wetTarget, s.wet + fadeStep) : std::max (s.wetTarget, s.wet - fadeStep);

            const float m = s.mix * s.wet;
            if (m < 1.0f)
            {
                L[i] = dl + (L[i] - dl) * m;
                R[i] = dr + (R[i] - dr) * m;
            }
        }

        if (idx == tapModule)
        {
            std::copy (L, L + n, tapL.begin());
            std::copy (R, R + n, tapR.begin());
            tapCount = n;
        }
    }
}

} // namespace apex
