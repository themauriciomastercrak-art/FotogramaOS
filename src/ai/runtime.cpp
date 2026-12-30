#include "ai/runtime.h"
#include <mutex>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace fg::ai {
namespace {
std::string dir;
std::mutex m;
void* libs[2] = {};
void* open(const std::string& path) {
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, w.data(), n);
    for (auto& c : w)
        if (c == L'/') c = L'\\';
    // Ruta completa: Windows trae otra onnxruntime.dll, más vieja, en System32.
    return reinterpret_cast<void*>(LoadLibraryExW(w.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH));
#else
    return dlopen(path.c_str(), RTLD_NOW | RTLD_GLOBAL);
#endif
}
void load() {
    if (libs[1]) return;
#ifdef _WIN32
    const char* names[2] = {"/onnxruntime.dll", "/sherpa-onnx-c-api.dll"};
#else
    const char* names[2] = {"/libonnxruntime.so", "/libsherpa-onnx-c-api.so"};
#endif
    for (int i = 0; i < 2; ++i)  // primero onnxruntime: la otra depende de ella
        if (!libs[i] && !(libs[i] = open(dir + names[i])))
            throw std::runtime_error("Falta la carpeta «motor» o está incompleta. Vuelve a instalar Fotograma");
}
}  // namespace
void setMotorDir(const std::string& d) {
    std::lock_guard l(m);
    dir = d;
}
const std::string& motorDir() { return dir; }
void* symbol(bool onnx, const char* name) {
    std::lock_guard l(m);
    load();
    void* h = libs[onnx ? 0 : 1];
#ifdef _WIN32
    void* f = reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(h), name));
#else
    void* f = dlsym(h, name);
#endif
    if (!f) throw std::runtime_error(std::string("La carpeta «motor» no es de esta versión: falta ") + name);
    return f;
}
bool available() {
    try {
        std::lock_guard l(m);
        load();
        return true;
    } catch (const std::exception&) {
        return false;
    }
}
}  // namespace fg::ai
