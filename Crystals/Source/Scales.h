#pragma once

#include <cstdint>
#include <initializer_list>

// Escalas musicales como máscaras de 12 bits (una por nota: Do, Do#, Re, ... Si).
// Bit 0 = Do, bit 1 = Do#, ... bit 11 = Si.

namespace crystals
{

constexpr int kNumScales = 14;
constexpr int kCustomScaleIndex = 13;      // "Custom": las notas se eligen una por una

namespace detail
{
    constexpr std::uint16_t bits (std::initializer_list<int> semitones)
    {
        std::uint16_t m = 0;
        for (int s : semitones)
            m = (std::uint16_t) (m | (1u << s));
        return m;
    }
}

inline const char* scaleName (int index)
{
    static const char* const names[kNumScales] = {
        "Chromatic", "Major", "Minor", "Maj Pent", "Min Pent", "Dorian", "Phrygian",
        "Lydian", "Mixolydian", "Harm Min", "Blues", "Whole Tone", "Root + 5th", "Custom"
    };

    return names[index < 0 ? 0 : (index >= kNumScales ? kNumScales - 1 : index)];
}

// Gira una máscara para cambiar la tónica (root = 0 es Do).
inline std::uint16_t rotateMask (std::uint16_t mask, int root)
{
    root = ((root % 12) + 12) % 12;
    return (std::uint16_t) ((((unsigned) mask << root) | ((unsigned) mask >> (12 - root))) & 0x0FFFu);
}

// Devuelve las notas de una escala para una tónica dada. Para "Custom" devuelve 0.
inline std::uint16_t scaleMask (int root, int scale)
{
    static const std::uint16_t base[kNumScales] = {
        0x0FFF,                                     // Chromatic
        detail::bits ({ 0, 2, 4, 5, 7, 9, 11 }),    // Major
        detail::bits ({ 0, 2, 3, 5, 7, 8, 10 }),    // Minor
        detail::bits ({ 0, 2, 4, 7, 9 }),           // Major pentatonic
        detail::bits ({ 0, 3, 5, 7, 10 }),          // Minor pentatonic
        detail::bits ({ 0, 2, 3, 5, 7, 9, 10 }),    // Dorian
        detail::bits ({ 0, 1, 3, 5, 7, 8, 10 }),    // Phrygian
        detail::bits ({ 0, 2, 4, 6, 7, 9, 11 }),    // Lydian
        detail::bits ({ 0, 2, 4, 5, 7, 9, 10 }),    // Mixolydian
        detail::bits ({ 0, 2, 3, 5, 7, 8, 11 }),    // Harmonic minor
        detail::bits ({ 0, 3, 5, 6, 7, 10 }),       // Blues
        detail::bits ({ 0, 2, 4, 6, 8, 10 }),       // Whole tone
        detail::bits ({ 0, 7 }),                    // Root + fifth
        0                                           // Custom
    };

    if (scale < 0 || scale >= kNumScales)
        return 0;

    return rotateMask (base[scale], root);
}

} // namespace crystals
