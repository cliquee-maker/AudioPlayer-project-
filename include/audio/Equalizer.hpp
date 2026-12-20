#pragma once

#include <array>
#include <cstddef>

// Значения в половинах дБ. Первый регулятор — предусиление.
class Equalizer {
public:
    static constexpr std::array<int, 10> frequencies =
        {60, 170, 310, 600, 1000, 3000, 6000, 12000, 14000, 16000};
    using Curve = std::array<int, frequencies.size() + 1>;
    static constexpr int limit = 24;

    void configure(const Curve& curve, int sampleRate);
    void reset();
    void process(float* stereo, int frames);

private:
    struct Coefficients {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };
    struct State { double z1 = 0, z2 = 0; };
    struct Band {
        Coefficients current, target;
        State channel[2];
    };
    std::array<Band, frequencies.size()> bands_{};
    double gain_ = 1, targetGain_ = 1;
    int ramp_ = 0;
    int rate_ = 0;
};
