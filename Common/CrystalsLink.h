#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <cstdint>
#include <memory>

// Puente de notas entre "Crystals Link" (instrumento en una pista MIDI) y Crystals (efecto).
//
// Live no envía MIDI a los efectos de audio, así que Link escribe las notas que recibe en una
// pequeña memoria compartida (un archivo temporal mapeado en memoria) y Crystals la lee.
// Son plugins distintos, por eso no basta con una variable global: el archivo mapeado
// es visible para ambos (incluso si el DAW los corre en procesos separados).
namespace casq
{

struct LinkChannel
{
    std::atomic<std::uint32_t> latched;     // notas (por clase: bit 0 = C .. bit 11 = B) de la última tanda tocada
    std::atomic<std::uint32_t> held;        // notas apretadas ahora
    std::atomic<std::uint32_t> sequence;    // cambia en cada nota nueva
    std::atomic<std::uint32_t> senderBeat;  // ms (reloj del sistema) del último aviso de Link
    std::atomic<std::uint32_t> listenerBeat;// ms del último Crystals que escuchó este canal
    std::uint32_t reserved[3];
};

struct LinkBlock
{
    std::uint32_t magic;
    std::uint32_t version;
    std::uint32_t reserved[6];
    LinkChannel channels[16];
};

static_assert (sizeof (std::atomic<std::uint32_t>) == sizeof (std::uint32_t), "atomics must be plain 32-bit words");

class CrystalsLink
{
public:
    static constexpr int kChannels = 8;
    static constexpr std::uint32_t kMagic = 0x4b4e4c43;      // "CLNK"

    static CrystalsLink& instance()
    {
        static CrystalsLink link;
        return link;
    }

    // nullptr si no se pudo abrir la memoria compartida
    LinkChannel* channel (int index) noexcept
    {
        if (block == nullptr || index < 1 || index > kChannels)
            return nullptr;
        return &block->channels[index - 1];
    }

    static std::uint32_t nowMs() noexcept { return juce::Time::getMillisecondCounter(); }

    static bool isRecent (std::uint32_t beat, std::uint32_t withinMs = 1500) noexcept
    {
        return beat != 0 && nowMs() - beat < withinMs;
    }

private:
    CrystalsLink()
    {
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("CASQ_CrystalsLink.bin");
        if (! file.existsAsFile() || file.getSize() < (juce::int64) sizeof (LinkBlock))
        {
            juce::MemoryBlock zeros (sizeof (LinkBlock), true);
            file.replaceWithData (zeros.getData(), zeros.getSize());
        }

        map = std::make_unique<juce::MemoryMappedFile> (file, juce::MemoryMappedFile::readWrite, false);
        if (map->getData() != nullptr && map->getSize() >= sizeof (LinkBlock))
        {
            block = static_cast<LinkBlock*> (map->getData());
            if (block->magic != kMagic)
            {
                block->magic = kMagic;
                block->version = 1;
            }
        }
    }

    std::unique_ptr<juce::MemoryMappedFile> map;
    LinkBlock* block = nullptr;
};

} // namespace casq
