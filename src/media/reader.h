#pragma once
#include "core/model.h"
#include "media/ffmpeg.h"
#include "media/image.h"
#include <vector>

namespace fg {
MediaItem probeMedia(const std::string& path);  // lanza ff::Error
bool shouldProxy(const MediaItem&);             // política automática de proxies

enum class HwDecode { Auto, Off };
// Decodificador de video posicionable. No es thread-safe: un lector por clip e hilo.
class VideoReader {
public:
    VideoReader(const std::string& path, HwDecode hw = HwDecode::Auto, int threads = 0);
    // Fotograma vigente en t (el último con pts <= t), escalado a w×h RGBA16. Fuera de rango: extremo.
    ImagePtr frameAt(Tick t, int w, int h);
    // Siguiente fotograma decodificado sin convertir (para transcodificar). nullptr al final.
    AVFrame* nextRaw(Tick& pts);
    ImagePtr nextImage(Tick& pts, int w, int h) { return nextRaw(pts) ? convert(cur_.get(), w, h) : nullptr; }
    AVRational sampleAspect() const { return par_; }
    const char* decoderName() const { return hwName_.empty() ? "cpu" : hwName_.c_str(); }

private:
    bool decodeInto(ff::Frame& out, Tick& pts);
    void seek(Tick t);
    ImagePtr convert(const AVFrame* f, int w, int h);
    ff::Input fmt_;
    ff::Codec dec_;
    ff::Sws sws_;
    ff::Packet pkt_ = ff::packet();
    ff::Frame cur_ = ff::frame(), next_ = ff::frame(), sw_ = ff::frame();
    Tick curPts_ = 0, nextPts_ = 0, origin_ = 0, frameDur_ = 0;
    bool haveCur_ = false, haveNext_ = false, eof_ = false, draining_ = false, still_ = false;
    int stream_ = -1, rotation_ = 0;
    AVRational par_{1, 1};
    int swsKey_[6] = {};
    std::string hwName_;
};

// Audio a float estéreo a `rate`, direccionable por muestra absoluta desde el origen del medio.
class AudioReader {
public:
    AudioReader(const std::string& path, int rate);
    void read(std::int64_t start, int n, float* interleavedStereo);  // silencio fuera de rango
private:
    bool decodeMore();
    void seek(std::int64_t sample);
    ff::Input fmt_;
    ff::Codec dec_;
    ff::Swr swr_;
    ff::Packet pkt_ = ff::packet();
    ff::Frame fr_ = ff::frame();
    std::vector<float> buf_;
    std::int64_t bufStart_ = 0;
    bool synced_ = false, eof_ = false, flushed_ = false;
    int stream_ = -1, rate_;
    Tick origin_ = 0;
};
}  // namespace fg
