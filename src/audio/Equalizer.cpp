#include "audio/Equalizer.hpp"

#include <algorithm>
#include <cmath>

void Equalizer::configure(const Curve& curve, int sampleRate) {
    constexpr double pi = 3.141592653589793;
    // У трёх верхних полос центры ближе друг к другу.
    constexpr double q[] = {1, 1.4, 1.6, 1.6, 1.3, 1.2, 1.4, 4, 5, 5};
    targetGain_ = std::pow(10.0, std::clamp(curve[0], -limit, limit) / 40.0);
    for (std::size_t i = 0; i < bands_.size(); ++i) {
        auto& c = bands_[i].target;
        if (frequencies[i] * 2 >= sampleRate || curve[i + 1] == 0) {
            c = {};
            continue;
        }
        // Параметрический фильтр второго порядка (peaking EQ, RBJ).
        const double w = 2 * pi * frequencies[i] / sampleRate;
        const double a = std::pow(10.0, std::clamp(curve[i + 1], -limit, limit) / 80.0);
        const double alpha = std::sin(w) / (2 * q[i]);
        const double norm = 1 / (1 + alpha / a);
        c.b0 = (1 + alpha * a) * norm;
        c.b1 = c.a1 = -2 * std::cos(w) * norm;
        c.b2 = (1 - alpha * a) * norm;
        c.a2 = (1 - alpha / a) * norm;
    }
    if (rate_ != sampleRate) {
        rate_ = sampleRate;
        reset();
    } else {
        ramp_ = sampleRate / 100; // Плавный переход за 10 мс.
    }
}

void Equalizer::reset() {
    ramp_ = 0;
    gain_ = targetGain_;
    for (auto& band : bands_) {
        band.current = band.target;
        for (auto& state : band.channel) state = {};
    }
}

void Equalizer::process(float* stereo, int frames) {
    for (int frame = 0; frame < frames; ++frame) {
        if (ramp_ > 0) {
            const double step = 1.0 / ramp_--;
            gain_ += (targetGain_ - gain_) * step;
            for (auto& band : bands_) {
                auto& c = band.current;
                const auto& t = band.target;
                c.b0 += (t.b0 - c.b0) * step;
                c.b1 += (t.b1 - c.b1) * step;
                c.b2 += (t.b2 - c.b2) * step;
                c.a1 = c.b1;
                c.a2 += (t.a2 - c.a2) * step;
            }
        }
        for (int ch = 0; ch < 2; ++ch) {
            double x = *stereo * gain_;
            for (auto& band : bands_) {
                const auto& c = band.current;
                auto& s = band.channel[ch];
                const double y = x * c.b0 + s.z1;
                s.z1 = x * c.b1 - y * c.a1 + s.z2;
                s.z2 = x * c.b2 - y * c.a2;
                x = y;
            }
            *stereo++ = static_cast<float>(std::clamp(x, -1.0, 1.0));
        }
    }
}
