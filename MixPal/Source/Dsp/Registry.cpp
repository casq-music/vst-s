#include "Registry.h"

namespace mixpal
{

Registry::Registry()
{
    for (auto& s : slots)
    {
        for (auto& b : s.bandPower) b.store (0.0f);
        for (auto& k : s.keyLevel) k.store (-120.0f);
        for (auto& k : s.keyRef) k.store (-120.0f);
    }
}

Registry& Registry::instance()
{
    static Registry r;
    return r;
}

Slot* Registry::find (std::uint64_t id) noexcept
{
    if (id == 0)
        return nullptr;
    for (auto& s : slots)
        if (s.id.load (std::memory_order_acquire) == id)
            return &s;
    return nullptr;
}

Slot* Registry::claim (std::uint64_t id) noexcept
{
    if (auto* existing = find (id))
        return existing;

    for (auto& s : slots)
    {
        std::uint64_t expected = 0;
        if (s.id.compare_exchange_strong (expected, id, std::memory_order_acq_rel))
        {
            s.momentaryLufs.store (-120.0f);
            s.previewOn.store (0);
            s.previewRequest.store (-1);
            for (auto& b : s.bandPower) b.store (0.0f);
            for (auto& k : s.keyLevel) k.store (-120.0f);
            for (auto& k : s.keyRef) k.store (-120.0f);
            {
                const std::lock_guard<std::mutex> lock (s.textLock);
                s.name.clear();
                s.advice.clear();
                s.unmask = {};
                s.levelDelta = 0.0f;
            }
            s.adviceVersion.fetch_add (1);
            return &s;
        }
    }
    return nullptr;     // más de 64 instancias: esta trabaja sola
}

void Registry::release (Slot* slot) noexcept
{
    if (slot == nullptr)
        return;
    if (hubId.load() == slot->id.load())
    {
        hubId.store (0);
        hubGenre.store (-1);
        hubStyle.store (-1);
    }
    slot->id.store (0, std::memory_order_release);
}

std::vector<Slot*> Registry::liveSlots (std::uint64_t exclude, double nowMs) noexcept
{
    std::vector<Slot*> out;
    for (auto& s : slots)
    {
        const auto id = s.id.load (std::memory_order_acquire);
        if (id == 0 || id == exclude)
            continue;
        if (nowMs - s.lastSeen.load() < 2000.0)
            out.push_back (&s);
    }
    return out;
}

} // namespace mixpal
