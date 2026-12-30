#include "engine/audio_device.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <future>
// clang-format on
#endif
namespace fg {
namespace {
class SoftClockDevice : public AudioDevice {
public:
    SoftClockDevice(int rate, AudioPull p)
        : th_([this, rate, p = std::move(p)] {
              std::vector<float> b(size_t(rate / 100) * 2);
              auto next = std::chrono::steady_clock::now();
              while (!stop_) {
                  p(b.data(), rate / 100, 0);
                  next += std::chrono::milliseconds(10);
                  std::this_thread::sleep_until(next);
              }
          }) {}
    ~SoftClockDevice() override {
        stop_ = true;
        th_.join();
    }
    std::string name() const override { return "Sin dispositivo de audio (reloj interno)"; }

private:
    std::atomic<bool> stop_{false};
    std::thread th_;
};
#ifdef _WIN32
template <class T>
struct Com {
    T* p = nullptr;
    ~Com() {
        if (p) p->Release();
    }
    T* operator->() const { return p; }
    T** out() { return &p; }
};
void hr(HRESULT r, const char* w) {
    if (FAILED(r)) throw std::runtime_error(w);
}
class WasapiDevice : public AudioDevice {
public:
    WasapiDevice(int rate, AudioPull p) {
        std::promise<void> ready;
        auto ok = ready.get_future();
        th_ = std::thread([this, rate, p = std::move(p), &ready] {
            bool signaled = false;
            try {
                run(rate, p, [&] {
                    signaled = true;
                    ready.set_value();
                });
            } catch (...) {
                if (!signaled) ready.set_exception(std::current_exception());
            }
        });
        try {
            ok.get();
        } catch (...) {
            th_.join();
            throw;
        }
    }
    ~WasapiDevice() override {
        stop_ = true;
        if (th_.joinable()) th_.join();
    }
    std::string name() const override { return "WASAPI (compartido)"; }

private:
    void run(int rate, const AudioPull& pull, const std::function<void()>& up) {
        struct ComInit {
            HRESULT r = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            ~ComInit() {
                if (SUCCEEDED(r)) CoUninitialize();
            }
        } ci;
        struct Event {
            HANDLE h = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            ~Event() { CloseHandle(h); }
        } ev;
        bool first = true;
        while (!stop_) {  // se reabre si cambia o se desconecta el dispositivo predeterminado
            try {
                session(rate, pull, ev.h, [&] {
                    if (first) {
                        first = false;
                        up();
                    }
                });
            } catch (...) {
                if (first) throw;
                std::vector<float> b(size_t(rate / 100) * 2);
                for (int i = 0; i < 50 && !stop_; ++i) {
                    pull(b.data(), rate / 100, 0);
                    Sleep(10);
                }
            }
        }
    }
    void session(int rate, const AudioPull& pull, HANDLE ev, const std::function<void()>& up) {
        Com<IMMDeviceEnumerator> en;
        hr(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                            reinterpret_cast<void**>(en.out())),
           "Sin enumerador de audio");
        Com<IMMDevice> dev;
        hr(en->GetDefaultAudioEndpoint(eRender, eConsole, dev.out()), "Sin dispositivo de salida");
        Com<IAudioClient> cl;
        hr(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(cl.out())),
           "IAudioClient");
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        f.nChannels = 2;
        f.nSamplesPerSec = DWORD(rate);
        f.wBitsPerSample = 32;
        f.nBlockAlign = 8;
        f.nAvgBytesPerSec = DWORD(rate) * 8;
        hr(cl->Initialize(AUDCLNT_SHAREMODE_SHARED,
                          AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                              AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                          300000, 0, &f, nullptr),
           "WASAPI Initialize");
        UINT32 cap = 0;
        hr(cl->GetBufferSize(&cap), "WASAPI");
        hr(cl->SetEventHandle(ev), "WASAPI");
        REFERENCE_TIME lat = 0;
        cl->GetStreamLatency(&lat);
        const int hw = int(lat * rate / 10000000);
        Com<IAudioRenderClient> rc;
        hr(cl->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(rc.out())),
           "IAudioRenderClient");
        DWORD idx = 0;
        HANDLE mm = AvSetMmThreadCharacteristicsW(L"Pro Audio", &idx);
        hr(cl->Start(), "WASAPI Start");
        up();
        try {
            while (!stop_) {
                WaitForSingleObject(ev, 200);
                UINT32 pad = 0;
                hr(cl->GetCurrentPadding(&pad), "Dispositivo perdido");
                const UINT32 n = cap - pad;
                if (!n) continue;
                BYTE* b = nullptr;
                hr(rc->GetBuffer(n, &b), "Dispositivo perdido");
                pull(reinterpret_cast<float*>(b), int(n), int(pad) + hw);
                hr(rc->ReleaseBuffer(n, 0), "Dispositivo perdido");
            }
        } catch (...) {
            cl->Stop();
            if (mm) AvRevertMmThreadCharacteristics(mm);
            throw;
        }
        cl->Stop();
        if (mm) AvRevertMmThreadCharacteristics(mm);
    }
    std::atomic<bool> stop_{false};
    std::thread th_;
};
#endif
}  // namespace
std::unique_ptr<AudioDevice> openAudioDevice(int rate, AudioPull pull) {
#ifdef _WIN32
    try {
        return std::make_unique<WasapiDevice>(rate, pull);
    } catch (const std::exception&) {
    }
#endif
    return std::make_unique<SoftClockDevice>(rate, std::move(pull));
}

double steadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
namespace {
class RecorderBase : public AudioRecorder {
public:
    float level() override { return level_.exchange(0); }
    double firstSampleTime() const override { return first_; }
    std::vector<float> stop() override {
        quit_ = true;
        if (th_.joinable()) th_.join();
        std::lock_guard l(m_);
        return std::move(data_);
    }

protected:
    void push(const float* s, size_t n, double when) {
        if (first_ < 0) first_ = when;
        float pk = level_;
        for (size_t i = 0; i < n; ++i) pk = std::max(pk, std::abs(s[i]));
        level_ = pk;
        std::lock_guard l(m_);
        if (data_.size() < size_t(kRate) * 3600) data_.insert(data_.end(), s, s + n);
    }
    std::thread th_;
    std::atomic<bool> quit_{false};

private:
    std::atomic<float> level_{0};
    std::atomic<double> first_{-1};
    std::mutex m_;
    std::vector<float> data_;
};
// Micrófono simulado para las pruebas automáticas: FG_FAKE_MIC=1 genera un tono de 440 Hz.
class FakeMicrophone : public RecorderBase {
public:
    FakeMicrophone() {
        th_ = std::thread([this] {
            std::int64_t n = 0;
            const double t0 = steadySeconds();
            while (!quit_) {
                float b[480];
                for (auto& x : b) x = .3f * float(std::sin(2 * 3.14159265358979 * 440 * double(n++) / kRate));
                push(b, 480, t0);
                std::this_thread::sleep_until(std::chrono::steady_clock::now() +
                                              std::chrono::duration<double>(std::max(
                                                  0., t0 + double(n) / kRate - steadySeconds())));
            }
        });
    }
    ~FakeMicrophone() override { stop(); }
    std::string name() const override { return "Micrófono de prueba"; }
};
#ifdef _WIN32
class WasapiMicrophone : public RecorderBase {
public:
    WasapiMicrophone() {
        std::promise<void> up;
        auto ok = up.get_future();
        th_ = std::thread([this, &up] {
            bool told = false;
            const HRESULT ci = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            try {
                run([&] {
                    told = true;
                    up.set_value();
                });
            } catch (...) {
                if (!told) up.set_exception(std::current_exception());
            }
            if (SUCCEEDED(ci)) CoUninitialize();
        });
        try {
            ok.get();
        } catch (...) {
            th_.join();
            throw;
        }
    }
    ~WasapiMicrophone() override { stop(); }
    std::string name() const override { return "Micrófono predeterminado"; }

private:
    void run(const std::function<void()>& up) {
        Com<IMMDeviceEnumerator> en;
        hr(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                            reinterpret_cast<void**>(en.out())),
           "Windows no ofrece dispositivos de audio");
        Com<IMMDevice> dev;
        hr(en->GetDefaultAudioEndpoint(eCapture, eConsole, dev.out()), "No hay ningún micrófono conectado");
        Com<IAudioClient> cl;
        HRESULT r = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(cl.out()));
        if (r == E_ACCESSDENIED)
            throw std::runtime_error(
                "Windows bloquea el micrófono. Actívalo en Configuración › Privacidad › Micrófono");
        hr(r, "No se pudo abrir el micrófono");
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        f.nChannels = 1;
        f.nSamplesPerSec = kRate;
        f.wBitsPerSample = 32;
        f.nBlockAlign = 4;
        f.nAvgBytesPerSec = kRate * 4;
        r = cl->Initialize(AUDCLNT_SHAREMODE_SHARED,
                           AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 2000000,
                           0, &f, nullptr);
        if (r == E_ACCESSDENIED)
            throw std::runtime_error(
                "Windows bloquea el micrófono. Actívalo en Configuración › Privacidad › Micrófono");
        hr(r, "No se pudo configurar el micrófono");
        Com<IAudioCaptureClient> cc;
        hr(cl->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(cc.out())),
           "No se pudo leer el micrófono");
        hr(cl->Start(), "No se pudo iniciar el micrófono");
        up();
        std::vector<float> zero;
        while (!quit_) {
            UINT32 n = 0;
            if (FAILED(cc->GetNextPacketSize(&n))) break;  // desconectado: se conserva lo grabado
            if (!n) {
                Sleep(5);
                continue;
            }
            BYTE* b = nullptr;
            DWORD fl = 0;
            if (FAILED(cc->GetBuffer(&b, &n, &fl, nullptr, nullptr))) break;
            const double when = steadySeconds() - double(n) / kRate;
            if (fl & AUDCLNT_BUFFERFLAGS_SILENT) {
                zero.assign(n, 0.f);
                push(zero.data(), n, when);
            } else
                push(reinterpret_cast<const float*>(b), n, when);
            cc->ReleaseBuffer(n);
        }
        cl->Stop();
    }
};
#endif
}  // namespace
std::unique_ptr<AudioRecorder> openMicrophone() {
    if (std::getenv("FG_FAKE_MIC")) return std::make_unique<FakeMicrophone>();
#ifdef _WIN32
    return std::make_unique<WasapiMicrophone>();
#else
    throw std::runtime_error("La grabación solo está disponible en Windows");
#endif
}
}  // namespace fg
