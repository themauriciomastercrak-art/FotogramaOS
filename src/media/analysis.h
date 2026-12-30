#pragma once
#include "core/model.h"
#include <atomic>
#include <functional>
#include <memory>
#include <vector>
namespace fg {
struct Peaks {
    static constexpr int kStep = 480, kRate = 48000;
    std::vector<std::int8_t> mm;
};  // pares min,max cada 10 ms
using PeaksPtr = std::shared_ptr<const Peaks>;
PeaksPtr computePeaks(const std::string& path, Tick duration, const std::atomic<bool>& cancel);

// Desfase de b respecto a a por correlación cruzada (FFT) de envolventes: 10 ms y refinado a 1 ms.
// b empieza `offset` después de a. confidence: pico normalizado 0..1; por debajo de ~0.3 no es fiable.
struct SyncResult {
    Tick offset = 0;
    double confidence = 0;
};
SyncResult findSyncOffset(const std::string& a, Tick durA, const std::string& b, Tick durB);

// Pulso de una música: tempo y golpes, desde el inicio del archivo. confidence < 0.1: sin ritmo claro.
struct Beats {
    double bpm = 0, confidence = 0;
    std::vector<Tick> at;
};
Beats findBeats(const std::string& path, Tick duration, const std::atomic<bool>& cancel);
// PCM de 16 bits.
void writeWav(const std::string& path, const float* interleaved, size_t frames, int channels, int rate);

// Proxy intra-frame (DNxHR LB 1/2..1/4) con los mismos tiempos que el original. Devuelve la ruta.
std::string proxyPathFor(const MediaItem&, const std::string& cacheDir);
std::string makeProxy(const MediaItem&, const std::string& cacheDir, const std::atomic<bool>& cancel,
                      const std::function<void(double)>& progress);
}  // namespace fg
