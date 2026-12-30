#pragma once
#include <functional>
namespace fg {
// Reparte [0,n) en bandas entre los núcleos; el hilo que llama también trabaja. Reentrante entre hilos.
void parallelFor(int n, int grain, const std::function<void(int, int)>& fn);
}  // namespace fg
