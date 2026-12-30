#pragma once
#include "core/time.h"
#include "media/ffmpeg.h"
#include "media/image.h"
#include <string>
#include <vector>
namespace fg {
enum class VCodec { H264, HEVC, AV1, ProRes422HQ, ProRes4444, DNxHR_SQ, DNxHR_HQX, ProxyDNxHR };
struct EncodeSpec {
    std::string path, container = "mp4";  // mp4 | mov | mxf | matroska
    VCodec video = VCodec::H264;
    bool hardware = true, tenBit = false;
    int width = 1920, height = 1080;
    Rational fps{25, 1};
    std::int64_t videoBitrate = 16'000'000;
    double gopSeconds = 2;
    bool audio = true;
    int sampleRate = 48000;
    std::int64_t audioBitrate = 320'000;
    bool pcm = false;
};
// Prueba los codificadores por orden (NVENC, Quick Sync, AMF, Media Foundation, CPU) abriéndolos de verdad.
std::vector<std::string> encoderCandidates(VCodec, bool hardware);
bool encoderWorks(const std::string& name);  // para la interfaz: ¿abre en este equipo?

class Encoder {
public:
    explicit Encoder(const EncodeSpec&);  // lanza si nada funciona; escribe en path + ".part"
    ~Encoder();                           // sin finish(): borra el parcial
    void video(const Image&, std::int64_t frameIndex);
    void audio(const float* stereo, int n);
    void finish();
    const std::string& encoderName() const { return name_; }

private:
    void drain(AVCodecContext*, AVStream*);
    void flushAudio(bool last);
    EncodeSpec s_;
    ff::Output out_;
    ff::Codec v_, a_;
    ff::Sws sws_;
    ff::Frame vf_ = ff::frame(), af_ = ff::frame();
    ff::Packet pkt_ = ff::packet();
    AVStream *vs_ = nullptr, *as_ = nullptr;
    std::vector<float> fifo_;
    std::int64_t apts_ = 0;
    std::string name_, part_;
    bool done_ = false;
};
}  // namespace fg
