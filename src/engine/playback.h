// Reproducción: tres hilos productores (render, audio, precarga) y un consumidor en tiempo real (dispositivo
// de audio). El reloj maestro es la muestra que está sonando; el video se elige contra ese reloj y descarta
// si llega tarde.
#pragma once
#include "engine/audio_device.h"
#include "engine/audio_mixer.h"
#include "engine/compositor.h"
#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
namespace fg {
struct ViewFrame {
    std::shared_ptr<const Image> image;
    std::vector<std::uint8_t> rgba;
    int w = 0, h = 0;
    Tick t = 0;
};
using ViewFramePtr = std::shared_ptr<const ViewFrame>;

class PlaybackEngine {
public:
    struct Config {
        size_t cacheBytes = size_t(1) << 30;
        HwDecode hw = HwDecode::Auto;
        TitleRasterizer titles;
    };
    struct Stats {
        double renderMs = 0;
        std::uint64_t shown = 0, dropped = 0;
        int divisor = 1;
        FrameCache::Stats cache{};
        std::string audio;
    };
    explicit PlaybackEngine(Config);
    ~PlaybackEngine();
    void setProject(ProjectPtr, Id seq);
    void seek(Tick);
    void play(double rate = 1.0);
    void pause();
    bool playing() const { return playing_; }
    double rate() const { return rate_; }
    Tick position() const;
    void setQuality(int divisor);  // 0 = automática; 1, 2, 4
    void setProxies(bool);
    ViewFramePtr current();  // desde la UI, una vez por refresco
    std::map<Id, Meter> meters() const { return mixer_.meters(); }
    Stats stats() const;
    std::vector<std::string> takeErrors() { return comp_.takeErrors(); }
    std::string decoderFor(const std::string& path) const { return pool_->decoderFor(path); }
    std::function<void()> onStillReady;  // se llama desde el hilo de render
private:
    static constexpr int kBlock = 480, kBlocks = 32, kPrime = 8;
    struct Block {
        std::uint64_t epoch = 0;
        std::int64_t start = 0;
        std::array<float, kBlock * 2> s{};
    };
    void renderLoop();
    void audioLoop();
    void prefetchLoop();
    void pull(float*, int, int);
    void restart(Tick from, bool play, double rate);  // con m_ tomado
    RenderOptions options(const Sequence&, bool playing) const;
    ViewFramePtr toView(std::shared_ptr<Image>, Tick);
    static double nowS();

    std::shared_ptr<FrameCache> cache_;
    std::shared_ptr<ReaderPool> pool_;
    Compositor comp_;
    AudioMixer mixer_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    bool stop_ = false, dirty_ = false;
    ProjectPtr project_;
    Id seq_ = 0;
    Tick anchor_ = 0;
    double anchorTime_ = 0;
    std::int64_t nextFrame_ = 0;
    bool useProxies_ = true;
    int quality_ = 0, autoDiv_ = 1, late_ = 0;
    std::atomic<bool> playing_{false};
    std::atomic<double> rate_{1};
    std::deque<ViewFramePtr> queue_;
    ViewFramePtr shown_;
    std::uint64_t shownCount_ = 0, dropped_ = 0;
    double renderMs_ = 0;
    // Anillo SPSC sin locks audioLoop -> callback. Los bloques de otra época (seek, edición) se descartan al
    // leer.
    std::array<Block, kBlocks> ring_;
    std::atomic<std::uint64_t> head_{0}, tail_{0}, epoch_{1};
    int blockPos_ = 0;
    std::uint64_t primed_ = 0;
    std::atomic<double> clock_{0};
    std::atomic<std::int64_t> clockMax_{0};
    std::atomic<std::uint64_t> clockEpoch_{0};
    std::thread render_, audio_, prefetch_;
    std::unique_ptr<AudioDevice> dev_;
};
}  // namespace fg
