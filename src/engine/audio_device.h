#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
namespace fg {
// `pull(out, frames, latencyFrames)`: rellena estéreo float. latencyFrames = lo que ya está en cola delante
// de este búfer.
using AudioPull = std::function<void(float* out, int frames, int latencyFrames)>;
class AudioDevice {
public:
    virtual ~AudioDevice() = default;
    virtual std::string name() const = 0;
};
// WASAPI compartido por eventos en Windows. Sin dispositivo: reloj por software, para que la reproducción
// nunca dependa del hardware.
std::unique_ptr<AudioDevice> openAudioDevice(int rate, AudioPull pull);

// Graba el micrófono predeterminado (mono, 48 kHz) en memoria. Lanza si no hay micrófono o Windows lo bloquea.
class AudioRecorder {
public:
    static constexpr int kRate = 48000;
    virtual ~AudioRecorder() = default;
    virtual std::string name() const = 0;
    virtual float level() = 0;                    // pico desde la última consulta
    virtual double firstSampleTime() const = 0;   // reloj monotónico (s) de la primera muestra; <0 si aún no llegó
    virtual std::vector<float> stop() = 0;
};
std::unique_ptr<AudioRecorder> openMicrophone();
double steadySeconds();
}  // namespace fg
