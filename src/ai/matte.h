// Silueta de las personas (Robust Video Matting): un video en grises, alineado con el original, que el compositor
// usa como transparencia. Se calcula una vez y queda en la caché.
#pragma once
#include "core/model.h"
#include <atomic>
#include <functional>
#include <string>
namespace fg::ai {
struct MatteResult {
    std::string path;  // vacío si se canceló
    Tick from = 0, to = 0;
};
MatteResult makeMatte(const MediaItem&, Tick from, Tick to, const std::string& cacheDir,
                      const std::atomic<bool>& cancel, const std::function<void(double)>& progress);
}  // namespace fg::ai
