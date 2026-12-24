// Pruebas del Sample Doctor: arma archivos AIFF / AIFF-C / WAV raros a mano y revisa que se lean bien.
//   g++ -std=c++17 -O2 -ISource tests/doctor_test.cpp -o doctor_test && ./doctor_test

#include "Dsp/SampleDoctor.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace mirror::doctor;
using Bytes = std::vector<uint8_t>;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what, double v = 0)
{
    std::printf ("  [%s] %s  %.4f\n", ok ? "OK  " : "FALLA", what.c_str(), v);
    if (! ok) ++failures;
}

void put32be (Bytes& b, uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back ((uint8_t) (v >> (i * 8))); }
void put16be (Bytes& b, uint16_t v) { b.push_back ((uint8_t) (v >> 8)); b.push_back ((uint8_t) v); }
void put32le (Bytes& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back ((uint8_t) (v >> (i * 8))); }
void put16le (Bytes& b, uint16_t v) { b.push_back ((uint8_t) v); b.push_back ((uint8_t) (v >> 8)); }
void tagw (Bytes& b, const char* t) { for (int i = 0; i < 4; ++i) b.push_back ((uint8_t) t[i]); }

void putExtended (Bytes& b, double rate)
{
    int e; double m = std::frexp (rate, &e);           // rate = m * 2^e, 0.5 <= m < 1
    const uint16_t exponent = (uint16_t) (e - 1 + 16383);
    const uint64_t mant = (uint64_t) std::ldexp (m, 64);
    put16be (b, exponent);
    for (int i = 7; i >= 0; --i) b.push_back ((uint8_t) (mant >> (i * 8)));
}

constexpr double kRate = 44100.0;
constexpr int kFrames = 4410;
float sineAt (int i, int ch) { return 0.5f * (float) std::sin (2.0 * M_PI * (440.0 + 220.0 * ch) * i / kRate); }

// AIFF con compresión "comp" y un codificador de muestra. Opciones para romperlo a propósito.
Bytes makeAiff (const char* comp, int bits, int bytesPerSample, int channels,
                std::function<void (Bytes&, float)> encode, bool ssndFirst = false, bool wrongFormSize = false)
{
    Bytes comm, ssnd;
    put16be (comm, (uint16_t) channels); put32be (comm, kFrames); put16be (comm, (uint16_t) bits); putExtended (comm, kRate);
    const bool aifc = std::string (comp) != "NONE";
    if (aifc) { tagw (comm, comp); comm.push_back (0); comm.push_back (0); }   // nombre vacío (pascal string + pad)
    put32be (ssnd, 0); put32be (ssnd, 0);
    for (int i = 0; i < kFrames; ++i)
        for (int c = 0; c < channels; ++c)
            encode (ssnd, sineAt (i, c));
    (void) bytesPerSample;

    Bytes body;
    tagw (body, aifc ? "AIFC" : "AIFF");
    auto addChunk = [&] (const char* id, const Bytes& data)
    {
        tagw (body, id); put32be (body, (uint32_t) data.size());
        body.insert (body.end(), data.begin(), data.end());
        if (data.size() & 1) body.push_back (0);
    };
    if (aifc) { Bytes fver; put32be (fver, 0xA2805140); addChunk ("FVER", fver); }
    if (ssndFirst) { addChunk ("SSND", ssnd); addChunk ("COMM", comm); }
    else           { addChunk ("COMM", comm); addChunk ("SSND", ssnd); }

    Bytes f; tagw (f, "FORM"); put32be (f, wrongFormSize ? 4u : (uint32_t) body.size());
    f.insert (f.end(), body.begin(), body.end());
    return f;
}

double maxError (const Decoded& d, int channels, double tolerance)
{
    double e = 0;
    if (d.numFrames() < kFrames - 64 || (int) d.channels.size() != channels) return 1e9;
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < kFrames - 64; ++i)
            e = std::max (e, (double) std::fabs (d.channels[(size_t) c][(size_t) i] - sineAt (i, c)));
    (void) tolerance;
    return e;
}

void testAiff (const std::string& name, const Bytes& file, int channels, double tol)
{
    Decoded d;
    const auto r = examine (file, &d);
    const double e = r.decodable ? maxError (d, channels, tol) : 1e9;
    check (r.decodable && e < tol && std::fabs (r.sampleRate - kRate) < 0.01, name + " (error max)", e);
}

uint8_t ulawEncode (float x)
{
    int s = (int) std::lround (std::clamp (x, -1.0f, 1.0f) * 32635.0f);
    const int sign = s < 0 ? 0x80 : 0; if (s < 0) s = -s;
    s += 0x84; int exp = 7;
    for (int m = 0x4000; (s & m) == 0 && exp > 0; m >>= 1) --exp;
    const int mant = (s >> (exp + 3)) & 0x0f;
    return (uint8_t) ~(sign | (exp << 4) | mant);
}
}

int main()
{
    auto be16 = [] (Bytes& b, float x) { put16be (b, (uint16_t) (int16_t) std::lround (x * 32767.0f)); };
    auto le16 = [] (Bytes& b, float x) { put16le (b, (uint16_t) (int16_t) std::lround (x * 32767.0f)); };
    auto be24 = [] (Bytes& b, float x) { const int v = (int) std::lround (x * 8388607.0f); b.push_back ((uint8_t) (v >> 16)); b.push_back ((uint8_t) (v >> 8)); b.push_back ((uint8_t) v); };
    auto f32  = [] (Bytes& b, float x) { uint32_t u; std::memcpy (&u, &x, 4); put32be (b, u); };
    auto f64  = [] (Bytes& b, float x) { double dd = x; uint64_t u; std::memcpy (&u, &dd, 8); put32be (b, (uint32_t) (u >> 32)); put32be (b, (uint32_t) u); };

    std::printf ("\n1) AIFF / AIFF-C que se leen bien\n");
    testAiff ("AIFF 16-bit stereo",         makeAiff ("NONE", 16, 2, 2, be16), 2, 1e-3);
    testAiff ("AIFF 24-bit mono",           makeAiff ("NONE", 24, 3, 1, be24), 1, 1e-5);
    testAiff ("AIFF-C sowt 16-bit",         makeAiff ("sowt", 16, 2, 2, le16), 2, 1e-3);
    testAiff ("AIFF-C fl32",                makeAiff ("fl32", 32, 4, 2, f32), 2, 1e-6);
    testAiff ("AIFF-C fl64 (lector normal no)", makeAiff ("fl64", 64, 8, 1, f64), 1, 1e-6);
    testAiff ("AIFF-C ulaw (lector normal no)", makeAiff ("ulaw", 8, 1, 1, [] (Bytes& b, float x) { b.push_back (ulawEncode (x)); }), 1, 0.02);

    std::printf ("\n2) AIFF rotos a propósito\n");
    testAiff ("SSND antes que COMM",        makeAiff ("NONE", 16, 2, 1, be16, true), 1, 1e-3);
    testAiff ("Tamaño FORM mal escrito",    makeAiff ("NONE", 16, 2, 1, be16, false, true), 1, 1e-3);
    {
        auto f = makeAiff ("NONE", 16, 2, 1, be16);
        f.resize (f.size() - 3000);          // archivo cortado
        Decoded d; const auto r = examine (f, &d);
        check (r.decodable && d.numFrames() > 2000 && ! r.problems.empty(), "Archivo cortado: lee lo que hay", d.numFrames());
    }
    {
        Bytes comm, ssnd;   // 20-bit guardado en 3 bytes
        auto f = makeAiff ("NONE", 20, 3, 1, be24);
        Decoded d; const auto r = examine (f, &d);
        check (r.decodable && maxError (d, 1, 1e-4) < 1e-4, "20-bit en 3 bytes", maxError (d, 1, 1e-4));
    }

    std::printf ("\n3) IMA4\n");
    {
        // Un paquete IMA4 en silencio (predictor 0, índice 0, nibbles 0) -> muestras pequeñas, finitas
        Bytes comm, ssnd, body, f;
        put16be (comm, 1); put32be (comm, 640); put16be (comm, 16); putExtended (comm, kRate); tagw (comm, "ima4"); comm.push_back (0); comm.push_back (0);
        put32be (ssnd, 0); put32be (ssnd, 0);
        for (int pk = 0; pk < 10; ++pk) { ssnd.push_back (0); ssnd.push_back (0); for (int i = 0; i < 32; ++i) ssnd.push_back (0x00); }
        tagw (body, "AIFC");
        tagw (body, "COMM"); put32be (body, (uint32_t) comm.size()); body.insert (body.end(), comm.begin(), comm.end());
        tagw (body, "SSND"); put32be (body, (uint32_t) ssnd.size()); body.insert (body.end(), ssnd.begin(), ssnd.end());
        tagw (f, "FORM"); put32be (f, (uint32_t) body.size()); f.insert (f.end(), body.begin(), body.end());
        Decoded d; const auto r = examine (f, &d);
        bool finite = true; for (float v : d.channels[0]) finite = finite && std::isfinite (v) && std::fabs (v) < 0.1f;
        check (r.decodable && d.numFrames() == 640 && finite, "IMA4: 10 paquetes = 640 muestras", d.numFrames());
    }

    std::printf ("\n4) WAV\n");
    {
        Bytes data; for (int i = 0; i < kFrames; ++i) for (int c = 0; c < 2; ++c) le16 (data, sineAt (i, c));
        Bytes f; tagw (f, "RIFF"); put32le (f, 0); tagw (f, "WAVE");          // tamaño RIFF en 0 (mal escrito)
        tagw (f, "fmt "); put32le (f, 16); put16le (f, 1); put16le (f, 2); put32le (f, 44100); put32le (f, 44100 * 4); put16le (f, 4); put16le (f, 16);
        tagw (f, "data"); put32le (f, 0); f.insert (f.end(), data.begin(), data.end());   // tamaño de data en 0
        Decoded d; const auto r = examine (f, &d);
        check (r.decodable && maxError (d, 2, 1e-3) < 1e-3, "WAV con tamaños en 0", maxError (d, 2, 1e-3));
    }

    std::printf ("\n5) Diagnóstico de lo que no se puede abrir\n");
    {
        auto f = makeAiff ("ACE2", 16, 2, 1, be16);
        const auto r = examine (f);
        check (! r.decodable && ! r.advice.empty(), "AIFF-C con compresión desconocida: explica qué hacer", 0);
        std::printf ("%s\n", r.text().c_str());
    }
    {
        Bytes f = { 'c','a','f','f', 0,1,0,0, 0,0,0,0,0,0,0,0 };
        const auto r = examine (f);
        check (! r.decodable && r.container.find ("CAF") != std::string::npos, "Reconoce CAF", 0);
    }

    std::printf ("\n%s\n", failures == 0 ? "TODO OK" : "HAY FALLAS");
    return failures == 0 ? 0 : 1;
}
