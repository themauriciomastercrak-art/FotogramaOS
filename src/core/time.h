// Tiempo exacto en enteros. 1 tick = 1/705.600.000 s ("flick"): divide sin resto
// 23.976/24/25/29.97/30/50/59.94/60/120 fps y 44.1/48/96 kHz. Nunca se guarda tiempo en double.
#pragma once
#include <cstdint>
#include <string>

namespace fg {
using Tick = std::int64_t;
inline constexpr Tick kTicksPerSecond = 705'600'000;

struct Rational {
    int num = 25, den = 1;
    bool operator==(const Rational&) const = default;
    double value() const { return den ? double(num) / den : 0.0; }
};

constexpr Tick frameDuration(Rational fps) { return kTicksPerSecond * fps.den / fps.num; }
constexpr Tick floorDiv(Tick a, Tick b) {
    Tick q = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}
constexpr std::int64_t tickToFrame(Tick t, Rational fps) { return floorDiv(t, frameDuration(fps)); }
constexpr Tick frameToTick(std::int64_t f, Rational fps) { return f * frameDuration(fps); }
constexpr Tick snapToFrame(Tick t, Rational fps) {
    const Tick d = frameDuration(fps);
    return floorDiv(t + d / 2, d) * d;
}
inline double toSeconds(Tick t) { return double(t) / double(kTicksPerSecond); }
Tick fromSeconds(double s);
constexpr std::int64_t tickToSample(Tick t, int rate) { return floorDiv(t, kTicksPerSecond / rate); }
constexpr Tick sampleToTick(std::int64_t s, int rate) { return s * (kTicksPerSecond / rate); }

// HH:MM:SS:FF; con 29.97/59.94 usa drop-frame (HH:MM:SS;FF).
std::string timecode(Tick t, Rational fps);
}  // namespace fg
