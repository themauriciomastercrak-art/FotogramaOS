#pragma once
#include "core/model.h"
#include "media/reader.h"
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
namespace fg {
struct Meter {
    float l = 0, r = 0, reduction = 0;
};  // pico lineal; reducción del compresor en dB
class AudioMixer {
public:
    // Mezcla n muestras estéreo desde `start` (muestras de secuencia). Continuar en la muestra siguiente
    // conserva el estado de los filtros.
    void mix(const Project&, Id seq, std::int64_t start, int n, float* out);
    void reset();
    std::map<Id, Meter> meters() const {
        std::lock_guard l(mm_);
        return meters_;
    }  // clave 0 = máster
private:
    struct Biquad {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z[2][2] = {};
        void run(float* s, int n);
    };
    struct Strip {
        ChannelStrip cfg;
        bool ready = false, eqOn = false;
        Biquad eq[3];
        double env = 0, gl = -1, gr = -1;
    };
    // Estiramiento sin cambio de tono (WSOLA): ventanas solapadas que buscan el encaje más parecido.
    struct Stretch {
        std::int64_t next = -1, k = 0, prev = 0;  // próxima muestra a entregar, ventana y su origen
        std::vector<float> acc;                   // suma de ventanas desde `next`
    };
    using Pull = std::function<bool(std::int64_t from, int n, float* out)>;
    bool stretch(Stretch&, const Clip&, int rate, std::int64_t at, int n, const Pull&, float* out);
    std::map<Id, Stretch> stretch_;
    struct Nested {
        std::unique_ptr<AudioMixer> mixer;
    };
    void clipInto(const Project&, const Sequence&, const Track&, size_t idx, std::int64_t start, int n,
                  float* acc);
    void process(Strip&, const ChannelStrip&, int rate, float* s, int n, float& reduction);
    std::map<std::pair<Id, std::string>, std::unique_ptr<AudioReader>> readers_;
    std::map<Id, Strip> strips_;
    std::map<Id, Nested> nested_;
    std::map<std::string, bool> bad_;
    std::int64_t next_ = -1;
    double limiter_ = 1;
    int depth_ = 0;
    mutable std::mutex mm_;
    std::map<Id, Meter> meters_;
};
}  // namespace fg
