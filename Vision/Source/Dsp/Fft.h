#pragma once

#include <cmath>
#include <utility>
#include <vector>

namespace vision
{

// FFT compleja radix-2 (in place, re/im separados). Sin dependencias para poder probarla sin JUCE.
class Fft
{
public:
    Fft() = default;
    explicit Fft (int size) { setSize (size); }

    void setSize (int newSize)
    {
        n = newSize;
        int bits = 0;
        while ((1 << bits) < n)
            ++bits;

        rev.assign ((size_t) n, 0);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                if (i & (1 << b))
                    r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }

        cosT.resize ((size_t) (n / 2));
        sinT.resize ((size_t) (n / 2));
        for (int i = 0; i < n / 2; ++i)
        {
            const double a = -2.0 * 3.14159265358979323846 * (double) i / (double) n;
            cosT[(size_t) i] = (float) std::cos (a);
            sinT[(size_t) i] = (float) std::sin (a);
        }
    }

    int size() const noexcept { return n; }

    void forward (float* re, float* im) const noexcept { transform (re, im, false); }

    // Inversa con escala 1/N
    void inverse (float* re, float* im) const noexcept
    {
        transform (re, im, true);
        const float s = 1.0f / (float) n;
        for (int i = 0; i < n; ++i)
        {
            re[i] *= s;
            im[i] *= s;
        }
    }

private:
    void transform (float* re, float* im, bool inv) const noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const int j = rev[(size_t) i];
            if (j > i)
            {
                std::swap (re[i], re[j]);
                std::swap (im[i], im[j]);
            }
        }

        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1;
            const int step = n / len;

            for (int i = 0; i < n; i += len)
            {
                for (int k = 0; k < half; ++k)
                {
                    const float wr = cosT[(size_t) (k * step)];
                    const float wi = inv ? -sinT[(size_t) (k * step)] : sinT[(size_t) (k * step)];

                    const int a = i + k, b = a + half;
                    const float tr = re[b] * wr - im[b] * wi;
                    const float ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr;
                    im[b] = im[a] - ti;
                    re[a] += tr;
                    im[a] += ti;
                }
            }
        }
    }

    int n = 0;
    std::vector<int> rev;
    std::vector<float> cosT, sinT;
};

} // namespace vision
