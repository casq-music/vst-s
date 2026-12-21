#pragma once

#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <vector>

class ApexProcessor;

namespace apex::ui
{

// Analizador de espectro (salida en verde, entrada en morado) + medidores de pico y LUFS.
class Analyzer : public juce::Component, private juce::Timer
{
public:
    explicit Analyzer (ApexProcessor& p);
    ~Analyzer() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int kOrder = 12;
    static constexpr int kSize = 1 << kOrder;
    static constexpr int kPoints = 240;

    struct Channel
    {
        std::vector<float> ring = std::vector<float> (kSize, 0.0f);
        int writePos = 0;
        std::array<float, kPoints> display {};
    };

    void timerCallback() override;
    void analyse (Channel& c);
    float freqToX (float f, juce::Rectangle<float> r) const;
    float dbToY (float db, juce::Rectangle<float> r) const;

    ApexProcessor& processor;
    juce::dsp::FFT fft { kOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) kSize, juce::dsp::WindowingFunction<float>::hann };
    std::vector<float> fftData = std::vector<float> (2 * kSize, 0.0f);
    std::vector<float> pullBuf = std::vector<float> (8192, 0.0f);
    Channel in, out;
    float shownPeak = -100.0f, shownLufs = -70.0f;
    juce::ToggleButton powerButton { "ANALYZER" };
};

} // namespace apex::ui
