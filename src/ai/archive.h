#pragma once
#include <atomic>
#include <functional>
#include <string>
namespace fg::ai {
// Descomprime un .tar.bz2 en `dir` sin la carpeta raíz del archivo. Omite test_wavs. Rechaza rutas que salgan de
// `dir`. Lanza si el archivo está dañado.
void extractTarBz2(const std::string& file, const std::string& dir, const std::atomic<bool>& cancel,
                   const std::function<void(double)>& progress);
}  // namespace fg::ai
