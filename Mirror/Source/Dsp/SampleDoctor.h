#pragma once

// Sample Doctor: revisa un archivo de audio, explica qué tiene y, si el lector normal no puede abrirlo,
// intenta leerlo con un lector más tolerante (sin JUCE, para poder probarlo aparte).
//
// Lo que arregla (AIFF / AIFF-C, los que más fallaban):
//   - tamaño del archivo (FORM) mal escrito por el programa que lo exportó
//   - bloque de audio (SSND) antes que el de formato (COMM)
//   - tamaños de bloque que pasan el final del archivo (archivo cortado)
//   - profundidades raras (12, 20 bits...) guardadas en bytes completos
//   - compresiones de AIFF-C: NONE, twos, sowt, raw, in24, in32, 42ni, 23ni, fl32, FL32, fl64, FL64,
//     ulaw, ULAW, alaw, ALAW, ima4
// Y además WAV con encabezados raros: PCM 8-32 bits, float 32/64, u-law, a-law, WAVE_FORMAT_EXTENSIBLE.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace mirror::doctor
{

struct Report
{
    std::string container = "Unknown";     // "AIFF", "AIFF-C", "WAV", "FLAC", "MP3", ...
    std::string codec;                      // "16-bit PCM", "IMA4 (compressed)", ...
    double sampleRate = 0.0;
    int bits = 0, channels = 0;
    double seconds = 0.0;
    std::vector<std::string> problems;      // lo que tiene de raro
    std::vector<std::string> fixes;         // lo que el lector tolerante corrigió
    bool decodable = false;                 // el lector tolerante lo puede abrir
    std::string advice;                     // qué hacer si no se puede

    std::string text() const
    {
        auto fmt = [] (double v, int decimals)
        {
            char b[32];
            std::snprintf (b, sizeof (b), "%.*f", decimals, v);
            return std::string (b);
        };
        std::string t = "Format: " + container + (codec.empty() ? "" : "  (" + codec + ")") + "\n";
        if (sampleRate > 0.0) t += "Sample rate: " + fmt (sampleRate, sampleRate == std::floor (sampleRate) ? 0 : 2) + " Hz\n";
        if (bits > 0)         t += "Bit depth: " + std::to_string (bits) + "-bit\n";
        if (channels > 0)     t += "Channels: " + std::string (channels == 1 ? "mono" : channels == 2 ? "stereo" : std::to_string (channels)) + "\n";
        if (seconds > 0.0)    t += "Length: " + fmt (seconds, 2) + " s\n";
        if (! problems.empty())
        {
            t += "\nProblems found:\n";
            for (auto& p : problems) t += "  - " + p + "\n";
        }
        if (! fixes.empty())
        {
            t += "\nFixed by the troubleshooter:\n";
            for (auto& f : fixes) t += "  - " + f + "\n";
        }
        if (! advice.empty())
            t += "\n" + advice + "\n";
        return t;
    }
};

struct Decoded
{
    std::vector<std::vector<float>> channels;   // audio por canal (-1..1)
    double sampleRate = 0.0;
    int numFrames() const { return channels.empty() ? 0 : (int) channels[0].size(); }
};

namespace detail
{
    inline uint32_t be32 (const uint8_t* p) { return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3]; }
    inline uint16_t be16 (const uint8_t* p) { return (uint16_t) ((p[0] << 8) | p[1]); }
    inline uint32_t le32 (const uint8_t* p) { return ((uint32_t) p[3] << 24) | ((uint32_t) p[2] << 16) | ((uint32_t) p[1] << 8) | p[0]; }
    inline uint16_t le16 (const uint8_t* p) { return (uint16_t) ((p[1] << 8) | p[0]); }
    inline bool tag (const uint8_t* p, const char* t) { return std::memcmp (p, t, 4) == 0; }

    // Número de 80 bits (IEEE extendido) de AIFF -> double, sin límites raros
    inline double extended80 (const uint8_t* b)
    {
        const int sign = (b[0] & 0x80) ? -1 : 1;
        const int exponent = ((b[0] & 0x7f) << 8) | b[1];
        uint64_t mantissa = 0;
        for (int i = 0; i < 8; ++i) mantissa = (mantissa << 8) | b[2 + i];
        if (exponent == 0 && mantissa == 0) return 0.0;
        if (exponent == 0x7fff) return 0.0;
        return sign * std::ldexp ((double) mantissa, exponent - 16383 - 63);
    }

    inline float ulaw (uint8_t u)
    {
        u = (uint8_t) ~u;
        const int t = ((u & 0x0f) << 3) + 0x84;
        const int v = (t << ((u & 0x70) >> 4)) - 0x84;
        return (float) ((u & 0x80) ? -v : v) / 32768.0f;
    }

    inline float alaw (uint8_t a)
    {
        a ^= 0x55;
        int t = (a & 0x0f) << 4;
        const int seg = (a & 0x70) >> 4;
        if (seg == 0) t += 8;
        else if (seg == 1) t += 0x108;
        else { t += 0x108; t <<= seg - 1; }
        return (float) ((a & 0x80) ? t : -t) / 32768.0f;
    }

    inline float pcm (const uint8_t* p, int bytes, bool little, bool unsigned8)
    {
        if (bytes == 1)
            return unsigned8 ? ((float) p[0] - 128.0f) / 128.0f : (float) (int8_t) p[0] / 128.0f;
        int64_t v = 0;
        for (int i = 0; i < bytes; ++i)
        {
            const uint8_t b = little ? p[bytes - 1 - i] : p[i];
            v = (v << 8) | b;
        }
        const int shift = 64 - bytes * 8;
        v = (int64_t) ((uint64_t) v << shift) >> shift;      // extensión de signo
        return (float) ((double) v / (double) (1LL << (bytes * 8 - 1)));
    }

    inline float ieee (const uint8_t* p, int bytes, bool little)
    {
        uint8_t b[8];
        for (int i = 0; i < bytes; ++i) b[i] = little ? p[i] : p[bytes - 1 - i];   // a little-endian
        if (bytes == 4) { float f; std::memcpy (&f, b, 4); return std::isfinite (f) ? f : 0.0f; }
        double d; std::memcpy (&d, b, 8); return std::isfinite (d) ? (float) d : 0.0f;
    }

    // IMA4 de Apple (AIFF-C): paquetes de 34 bytes por canal = 64 muestras
    inline void ima4Packet (const uint8_t* p, float* out)
    {
        static const int indexTable[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
        static const int stepTable[89] = {
            7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
            130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
            1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
            7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
        const int header = (p[0] << 8) | p[1];
        int predictor = (int16_t) (header & 0xff80);
        int index = std::clamp (header & 0x7f, 0, 88);
        for (int i = 0; i < 64; ++i)
        {
            const int nibble = (p[2 + i / 2] >> ((i & 1) * 4)) & 0x0f;
            const int step = stepTable[index];
            int diff = step >> 3;
            if (nibble & 4) diff += step;
            if (nibble & 2) diff += step >> 1;
            if (nibble & 1) diff += step >> 2;
            predictor += (nibble & 8) ? -diff : diff;
            predictor = std::clamp (predictor, -32768, 32767);
            index = std::clamp (index + indexTable[nibble], 0, 88);
            out[i] = (float) predictor / 32768.0f;
        }
    }

    struct Chunk { const uint8_t* data = nullptr; size_t size = 0; };
}

// Revisa y, si puede, decodifica. "maxSeconds" corta archivos muy largos.
inline Report examine (const std::vector<uint8_t>& file, Decoded* out = nullptr, double maxSeconds = 1.0e9)
{
    using namespace detail;
    Report r;
    const size_t n = file.size();
    const uint8_t* d = file.data();

    if (n < 12)
    {
        r.problems.push_back ("The file is empty or almost empty (" + std::to_string (n) + " bytes).");
        r.advice = "The file is damaged. Export it again from the program that made it.";
        return r;
    }

    // ---------- Otros formatos: solo se identifican
    auto other = [&] (const char* name, const char* adv)
    {
        r.container = name;
        r.advice = adv;
        return r;
    };
    if (tag (d, "fLaC")) return other ("FLAC", "Mirror can open FLAC files. If this one fails, it may be damaged: export it again or convert it to WAV.");
    if (tag (d, "OggS")) return other ("Ogg", "Mirror can open Ogg Vorbis. Ogg Opus is not supported: convert it to WAV.");
    if (tag (d, "caff")) return other ("CAF (Apple Core Audio)", "CAF files are not supported: convert it to WAV or AIFF.");
    if (std::memcmp (d + 4, "ftyp", 4) == 0) return other ("MP4 / M4A / AAC", "M4A/AAC files are not supported: convert it to WAV.");
    if (std::memcmp (d, "ID3", 3) == 0 || (d[0] == 0xff && (d[1] & 0xe0) == 0xe0))
        return other ("MP3", "Mirror can open MP3 files. If this one fails, it may be damaged: convert it to WAV.");

    const bool isAiff = tag (d, "FORM") && (tag (d + 8, "AIFF") || tag (d + 8, "AIFC"));
    const bool isWav  = (tag (d, "RIFF") || tag (d, "RF64") || tag (d, "RIFX")) && tag (d + 8, "WAVE");

    if (! isAiff && ! isWav)
    {
        r.problems.push_back ("The file doesn't start like any audio format Mirror knows.");
        r.advice = "It may not be an audio file (or the extension is wrong). Open it in your DAW and export it as WAV.";
        return r;
    }

    // ---------- Recorrer los bloques (chunks) sin confiar en el tamaño total
    const bool bigEndianChunks = isAiff || tag (d, "RIFX");
    const uint32_t declared = bigEndianChunks ? be32 (d + 4) : le32 (d + 4);
    if ((size_t) declared + 8 != n && ! tag (d, "RF64"))
    {
        if ((size_t) declared + 8 > n)
            r.problems.push_back ("The file is shorter than its header says (it was cut or not finished writing).");
        else
            r.problems.push_back ("The header says the file is shorter than it really is.");
        r.fixes.push_back ("Read the whole file, ignoring the wrong size in the header.");
    }

    std::vector<std::pair<std::string, Chunk>> chunks;
    size_t pos = 12;
    while (pos + 8 <= n)
    {
        std::string id (reinterpret_cast<const char*> (d + pos), 4);
        uint64_t size = bigEndianChunks ? be32 (d + pos + 4) : le32 (d + pos + 4);
        const size_t start = pos + 8;
        if (start + size > n)
        {
            if (id == "SSND" || id == "data")
            {
                r.problems.push_back ("The audio block is cut off at the end.");
                r.fixes.push_back ("Used the audio that is there.");
            }
            size = n - start;
        }
        if (size == 0 && (id == "data" || id == "SSND") && start < n)    // algunos programas dejan el tamaño en 0
        {
            size = n - start;
            r.problems.push_back ("The audio block size was left at 0 by the program that wrote it.");
            r.fixes.push_back ("Used everything until the end of the file as audio.");
        }
        chunks.push_back ({ id, { d + start, (size_t) size } });
        pos = start + (size_t) size + (size & 1);      // los bloques van alineados a 2 bytes
        if (id[0] < 32 || id[0] > 126) break;           // basura: no seguir
    }

    auto find = [&] (const char* id) -> const Chunk*
    {
        for (auto& c : chunks) if (c.first == id) return &c.second;
        return nullptr;
    };

    // Formato de muestra común
    enum class Enc { pcm, ieee, ulaw, alaw, ima4, unsupported };
    Enc enc = Enc::pcm;
    bool little = false, unsigned8 = false;
    int bytes = 0;
    uint64_t frames = 0;
    const uint8_t* audio = nullptr;
    size_t audioSize = 0;

    if (isAiff)
    {
        const bool aifc = tag (d + 8, "AIFC");
        r.container = aifc ? "AIFF-C" : "AIFF";
        const Chunk* comm = find ("COMM");
        const Chunk* ssnd = find ("SSND");
        if (comm == nullptr || comm->size < 18)
        {
            r.problems.push_back ("The format block (COMM) is missing or damaged.");
            r.advice = "Without it the file can't be read. Export it again from the program that made it.";
            return r;
        }
        // ¿SSND antes que COMM?
        for (auto& c : chunks)
        {
            if (c.first == "COMM") break;
            if (c.first == "SSND")
            {
                r.problems.push_back ("The audio block comes before the format block (some apps write it like this).");
                r.fixes.push_back ("Read the blocks in any order.");
                break;
            }
        }

        r.channels = be16 (comm->data);
        frames = be32 (comm->data + 2);
        r.bits = be16 (comm->data + 6);
        r.sampleRate = extended80 (comm->data + 8);

        std::string comp = "NONE";
        if (comm->size >= 22)
            comp.assign (reinterpret_cast<const char*> (comm->data + 18), 4);

        bytes = std::max (1, (r.bits + 7) / 8);
        if (r.bits % 8 != 0)
        {
            r.problems.push_back (std::to_string (r.bits) + "-bit audio (an unusual depth).");
            r.fixes.push_back ("Read it as " + std::to_string (bytes * 8) + "-bit.");
        }

        if (comp == "NONE" || comp == "twos")       { enc = Enc::pcm; little = false; r.codec = std::to_string (r.bits) + "-bit PCM"; }
        else if (comp == "sowt")                    { enc = Enc::pcm; little = true;  r.codec = std::to_string (r.bits) + "-bit PCM, little-endian (sowt)"; }
        else if (comp == "raw ")                    { enc = Enc::pcm; unsigned8 = true; bytes = 1; r.bits = 8; r.codec = "8-bit unsigned PCM"; }
        else if (comp == "in24" || comp == "42ni")  { enc = Enc::pcm; little = comp == "42ni"; bytes = 3; r.bits = 24; r.codec = "24-bit PCM (" + comp + ")"; }
        else if (comp == "in32" || comp == "23ni")  { enc = Enc::pcm; little = comp == "23ni"; bytes = 4; r.bits = 32; r.codec = "32-bit PCM (" + comp + ")"; }
        else if (comp == "fl32" || comp == "FL32")  { enc = Enc::ieee; bytes = 4; r.bits = 32; r.codec = "32-bit float"; }
        else if (comp == "fl64" || comp == "FL64")  { enc = Enc::ieee; bytes = 8; r.bits = 64; r.codec = "64-bit float"; }
        else if (comp == "ulaw" || comp == "ULAW")  { enc = Enc::ulaw; bytes = 1; r.bits = 8; r.codec = "u-law (compressed)"; }
        else if (comp == "alaw" || comp == "ALAW")  { enc = Enc::alaw; bytes = 1; r.bits = 8; r.codec = "A-law (compressed)"; }
        else if (comp == "ima4")                    { enc = Enc::ima4; r.bits = 16; r.codec = "IMA4 / ADPCM (compressed)"; }
        else                                        { enc = Enc::unsupported; r.codec = "compression \"" + comp + "\""; }

        if (comp != "NONE" && comp != "twos" && comp != "sowt" && comp != "fl32" && comp != "FL32")
            r.problems.push_back ("It uses " + r.codec + ", which the normal reader doesn't open.");

        if (ssnd == nullptr || ssnd->size < 8)
        {
            r.problems.push_back ("There is no audio block (SSND) in the file.");
            r.advice = "The file has no sound in it. Export it again.";
            return r;
        }
        const uint32_t offset = be32 (ssnd->data);
        audio = ssnd->data + 8 + std::min<size_t> (offset, ssnd->size - 8);
        audioSize = ssnd->size - 8 - std::min<size_t> (offset, ssnd->size - 8);
    }
    else
    {
        r.container = tag (d, "RF64") ? "WAV (RF64)" : "WAV";
        little = ! tag (d, "RIFX");
        const Chunk* fmt = find ("fmt ");
        const Chunk* data = find ("data");
        if (fmt == nullptr || fmt->size < 16)
        {
            r.problems.push_back ("The format block (fmt) is missing or damaged.");
            r.advice = "Export it again from the program that made it.";
            return r;
        }
        auto u16 = [&] (const uint8_t* p) { return little ? le16 (p) : be16 (p); };
        auto u32 = [&] (const uint8_t* p) { return little ? le32 (p) : be32 (p); };
        int format = u16 (fmt->data);
        r.channels = u16 (fmt->data + 2);
        r.sampleRate = u32 (fmt->data + 4);
        r.bits = u16 (fmt->data + 14);
        if (format == 0xFFFE && fmt->size >= 40)        // WAVE_FORMAT_EXTENSIBLE
            format = u16 (fmt->data + 24);
        bytes = std::max (1, (r.bits + 7) / 8);
        unsigned8 = bytes == 1;
        if (format == 1)        { enc = Enc::pcm;  r.codec = std::to_string (r.bits) + "-bit PCM"; }
        else if (format == 3)   { enc = Enc::ieee; r.codec = std::to_string (r.bits) + "-bit float"; }
        else if (format == 7)   { enc = Enc::ulaw; bytes = 1; r.codec = "u-law (compressed)"; r.problems.push_back ("It uses u-law compression."); }
        else if (format == 6)   { enc = Enc::alaw; bytes = 1; r.codec = "A-law (compressed)"; r.problems.push_back ("It uses A-law compression."); }
        else if (format == 2 || format == 0x11)
                                { enc = Enc::unsupported; r.codec = "ADPCM (compressed)"; }
        else if (format == 0x55){ enc = Enc::unsupported; r.codec = "MP3 inside a WAV"; }
        else                    { enc = Enc::unsupported; r.codec = "format code " + std::to_string (format); }
        if (data == nullptr)
        {
            r.problems.push_back ("There is no audio block (data) in the file.");
            r.advice = "The file has no sound in it. Export it again.";
            return r;
        }
        audio = data->data;
        audioSize = data->size;
    }

    if (r.channels <= 0 || r.channels > 64)
    {
        r.problems.push_back ("The number of channels is invalid (" + std::to_string (r.channels) + ").");
        r.advice = "The header is damaged. Export it again.";
        return r;
    }
    if (! (r.sampleRate >= 1000.0 && r.sampleRate <= 768000.0))
    {
        r.problems.push_back ("The sample rate in the header is invalid.");
        r.sampleRate = 44100.0;
        r.fixes.push_back ("Assumed 44100 Hz.");
    }
    else if (r.sampleRate != std::floor (r.sampleRate))
    {
        r.problems.push_back ("The sample rate is not a whole number.");
        r.fixes.push_back ("Read it with the exact rate.");
    }

    if (enc == Enc::unsupported)
    {
        r.advice = "Mirror can't decode " + r.codec + ". Open it in your DAW (or Audacity) and export it as WAV, 24-bit.";
        return r;
    }

    // ---------- Decodificar
    const int ch = r.channels;
    size_t total = 0;
    if (enc == Enc::ima4)
        total = (audioSize / (34 * (size_t) ch)) * 64;
    else
        total = audioSize / ((size_t) bytes * (size_t) ch);

    if (isAiff && frames > 0 && frames < total && enc != Enc::ima4)
        total = (size_t) frames;
    if (isAiff && frames > total && enc != Enc::ima4)
        r.problems.push_back ("The header says there is more audio than the file has.");

    const auto maxFrames = (size_t) std::max (1.0, maxSeconds * r.sampleRate);
    total = std::min (total, maxFrames);
    r.seconds = (double) total / r.sampleRate;

    if (total == 0)
    {
        r.problems.push_back ("The audio block is empty.");
        r.advice = "The file has no sound in it. Export it again.";
        return r;
    }

    r.decodable = true;
    if (out == nullptr)
        return r;

    out->sampleRate = r.sampleRate;
    out->channels.assign ((size_t) ch, std::vector<float> (total, 0.0f));

    if (enc == Enc::ima4)
    {
        float tmp[64];
        const size_t packets = total / 64;
        for (size_t pk = 0; pk < packets; ++pk)
            for (int c = 0; c < ch; ++c)
            {
                ima4Packet (audio + (pk * (size_t) ch + (size_t) c) * 34, tmp);
                std::copy (tmp, tmp + 64, out->channels[(size_t) c].begin() + (long) (pk * 64));
            }
    }
    else
    {
        const size_t frameBytes = (size_t) bytes * (size_t) ch;
        for (size_t i = 0; i < total; ++i)
            for (int c = 0; c < ch; ++c)
            {
                const uint8_t* p = audio + i * frameBytes + (size_t) c * (size_t) bytes;
                float v = 0.0f;
                switch (enc)
                {
                    case Enc::pcm:  v = pcm (p, bytes, little, unsigned8); break;
                    case Enc::ieee: v = ieee (p, bytes, little); break;
                    case Enc::ulaw: v = ulaw (p[0]); break;
                    case Enc::alaw: v = alaw (p[0]); break;
                    default: break;
                }
                out->channels[(size_t) c][i] = v;
            }
    }
    return r;
}

} // namespace mirror::doctor
