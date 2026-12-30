#include "media/encoder.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>

namespace fg {
namespace {
std::filesystem::path u8(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
bool isHw(const std::string& n) {
    for (auto* k : {"_nvenc", "_qsv", "_amf", "_mf", "_videotoolbox", "_vaapi"})
        if (n.ends_with(k)) return true;
    return false;
}

std::vector<AVPixelFormat> wantedFormats(VCodec c, bool ten) {
    switch (c) {
        case VCodec::ProRes422HQ:
            return {AV_PIX_FMT_YUV422P10LE};
        case VCodec::ProRes4444:
            return {AV_PIX_FMT_YUV444P10LE};
        case VCodec::DNxHR_HQX:
            return {AV_PIX_FMT_YUV422P10LE};
        case VCodec::DNxHR_SQ:
        case VCodec::ProxyDNxHR:
            return {AV_PIX_FMT_YUV422P};
        default:
            return ten ? std::vector<AVPixelFormat>{AV_PIX_FMT_P010LE, AV_PIX_FMT_YUV420P10LE}
                       : std::vector<AVPixelFormat>{AV_PIX_FMT_NV12, AV_PIX_FMT_YUV420P};
    }
}
bool supports(const AVCodec* c, AVPixelFormat f) {
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(61, 13, 100)
    const void* v = nullptr;
    int n = 0;
    if (avcodec_get_supported_config(nullptr, c, AV_CODEC_CONFIG_PIX_FORMAT, 0, &v, &n) < 0 || !v)
        return true;
    auto* p = static_cast<const AVPixelFormat*>(v);
    return std::find(p, p + n, f) != p + n;
#else
    if (!c->pix_fmts) return true;
    for (auto* p = c->pix_fmts; *p != AV_PIX_FMT_NONE; ++p)
        if (*p == f) return true;
    return false;
#endif
}
ff::Codec openVideo(const std::string& name, const EncodeSpec& s, bool globalHeader, int* err) {
    const AVCodec* c = avcodec_find_encoder_by_name(name.c_str());
    *err = AVERROR_ENCODER_NOT_FOUND;
    if (!c) return {};
    AVPixelFormat fmt = AV_PIX_FMT_NONE;
    for (auto f : wantedFormats(s.video, s.tenBit))
        if (supports(c, f)) {
            fmt = f;
            break;
        }
    *err = AVERROR(EINVAL);
    if (fmt == AV_PIX_FMT_NONE) return {};
    ff::Codec x(avcodec_alloc_context3(c));
    x->width = s.width;
    x->height = s.height;
    x->pix_fmt = fmt;
    x->time_base = {s.fps.den, s.fps.num};
    x->framerate = {s.fps.num, s.fps.den};
    x->sample_aspect_ratio = {1, 1};
    x->color_range = AVCOL_RANGE_MPEG;
    x->colorspace = AVCOL_SPC_BT709;
    x->color_primaries = AVCOL_PRI_BT709;
    x->color_trc = AVCOL_TRC_BT709;
    x->thread_count = 0;
    if (globalHeader) x->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    auto opt = [&](const char* k, const char* v) { av_opt_set(x->priv_data, k, v, 0); };
    switch (s.video) {
        case VCodec::H264:
        case VCodec::HEVC:
        case VCodec::AV1:
            x->bit_rate = s.videoBitrate;
            x->rc_max_rate = s.videoBitrate * 3 / 2;
            x->rc_buffer_size = int(std::min<std::int64_t>(s.videoBitrate * 2, 2'000'000'000));
            x->gop_size = std::max(1, int(std::lround(s.fps.value() * s.gopSeconds)));
            x->max_b_frames = s.video == VCodec::AV1 ? 0 : 2;
            if (name.ends_with("_nvenc")) {
                opt("preset", "p5");
                opt("tune", "hq");
                opt("rc", "vbr");
                if (s.video != VCodec::HEVC) opt("spatial-aq", "1");
            } else if (name.ends_with("_amf"))
                opt("quality", "quality");
            else if (name.ends_with("_mf")) {
                opt("hw_encoding", "1");
                x->max_b_frames = 0;
            } else if (name == "libx264" || name == "libx265")
                opt("preset", "fast");
            else if (name == "libsvtav1") {
                opt("preset", "8");
                x->rc_max_rate = 0;
                x->rc_buffer_size = 0;
            }
            if (s.video == VCodec::HEVC) x->codec_tag = MKTAG('h', 'v', 'c', '1');
            break;
        case VCodec::ProRes422HQ:
            x->profile = 3;
            opt("vendor", "apl0");
            break;
        case VCodec::ProRes4444:
            x->profile = 4;
            opt("vendor", "apl0");
            break;
        case VCodec::DNxHR_SQ:
            opt("profile", "dnxhr_sq");
            break;
        case VCodec::DNxHR_HQX:
            opt("profile", "dnxhr_hqx");
            break;
        case VCodec::ProxyDNxHR:
            opt("profile", "dnxhr_lb");
            break;
    }
    *err = avcodec_open2(x.get(), c, nullptr);
    if (*err < 0) return {};
    return x;
}
}  // namespace

std::vector<std::string> encoderCandidates(VCodec c, bool hw) {
    std::vector<std::string> v;
    auto gpu = [&](const std::string& b) {
#if defined(__APPLE__)
        v.push_back(b + "_videotoolbox");
#else
        for (auto* k : {"_nvenc", "_qsv", "_amf"}) v.push_back(b + k);
#if defined(_WIN32)
        v.push_back(b + "_mf");
#endif
#endif
    };
    switch (c) {
        case VCodec::H264:
            if (hw) gpu("h264");
            v.insert(v.end(), {"libx264", "libopenh264"});
            break;
        case VCodec::HEVC:
            if (hw) gpu("hevc");
            v.push_back("libx265");
            break;
        case VCodec::AV1:
            if (hw) gpu("av1");
            v.push_back("libsvtav1");
            break;
        case VCodec::ProRes422HQ:
        case VCodec::ProRes4444:
            v = {"prores_ks"};
            break;
        default:
            v = {"dnxhd"};
    }
    return v;
}
bool encoderWorks(const std::string& name) {
    static std::mutex m;
    static std::map<std::string, bool> known;
    std::lock_guard l(m);
    if (auto it = known.find(name); it != known.end()) return it->second;
    EncodeSpec s;
    s.video = name.starts_with("hevc") || name == "libx265" ? VCodec::HEVC
              : name.find("av1") != std::string::npos       ? VCodec::AV1
                                                            : VCodec::H264;
    s.width = 1280;
    s.height = 720;
    const int lvl = av_log_get_level();
    av_log_set_level(AV_LOG_QUIET);
    int e;
    const bool ok = bool(openVideo(name, s, false, &e));
    av_log_set_level(lvl);
    return known[name] = ok;
}

Encoder::Encoder(const EncodeSpec& spec) : s_(spec), part_(spec.path + ".part") {
    s_.width &= ~1;
    s_.height &= ~1;
    AVFormatContext* f = nullptr;
    ff::check(avformat_alloc_output_context2(&f, nullptr, s_.container.c_str(), part_.c_str()),
              "Contenedor no soportado");
    out_.reset(f);
    const bool gh = f->oformat->flags & AVFMT_GLOBALHEADER;
    std::string tried;
    int err = 0;
    for (auto& n : encoderCandidates(s_.video, s_.hardware)) {
        const int lvl = av_log_get_level();
        if (isHw(n)) av_log_set_level(AV_LOG_QUIET);  // fallar aquí es normal
        v_ = openVideo(n, s_, gh, &err);
        av_log_set_level(lvl);
        if (v_) {
            name_ = n;
            break;
        }
        tried += (tried.empty() ? "" : "; ") + n + ": " + ff::Error::text(err);
    }
    if (!v_) throw std::runtime_error("Ningún codificador disponible (" + tried + ")");
    vs_ = avformat_new_stream(f, nullptr);
    vs_->time_base = v_->time_base;
    vs_->avg_frame_rate = v_->framerate;
    ff::check(avcodec_parameters_from_context(vs_->codecpar, v_.get()), "Flujo de video");
    vf_->width = s_.width;
    vf_->height = s_.height;
    vf_->format = v_->pix_fmt;
    vf_->colorspace = v_->colorspace;
    vf_->color_range = v_->color_range;
    ff::check(av_frame_get_buffer(vf_.get(), 0), "Memoria de video");
    if (s_.audio) {
        const AVCodec* c = avcodec_find_encoder(s_.pcm ? AV_CODEC_ID_PCM_S24LE : AV_CODEC_ID_AAC);
        if (!c) throw std::runtime_error("Falta el codificador de audio");
        a_.reset(avcodec_alloc_context3(c));
        a_->sample_rate = s_.sampleRate;
        a_->sample_fmt = s_.pcm ? AV_SAMPLE_FMT_S32 : AV_SAMPLE_FMT_FLTP;
        AVChannelLayout st = AV_CHANNEL_LAYOUT_STEREO;
        av_channel_layout_copy(&a_->ch_layout, &st);
        a_->time_base = {1, s_.sampleRate};
        if (!s_.pcm) a_->bit_rate = s_.audioBitrate;
        if (gh) a_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        ff::check(avcodec_open2(a_.get(), c, nullptr), "Codificador de audio");
        as_ = avformat_new_stream(f, nullptr);
        as_->time_base = a_->time_base;
        ff::check(avcodec_parameters_from_context(as_->codecpar, a_.get()), "Flujo de audio");
    }
    ff::check(avio_open(&f->pb, part_.c_str(), AVIO_FLAG_WRITE), "No se pudo crear el archivo de salida");
    AVDictionary* d = nullptr;
    if (s_.container == "mp4" || s_.container == "mov")
        av_dict_set(&d, "movflags", "+faststart+write_colr", 0);
    const int r = avformat_write_header(f, &d);
    av_dict_free(&d);
    ff::check(r, "Cabecera del archivo");
}
Encoder::~Encoder() {
    if (done_) return;
    out_.reset();
    std::error_code ec;
    std::filesystem::remove(u8(part_), ec);
}
void Encoder::drain(AVCodecContext* c, AVStream* st) {
    for (;;) {
        const int r = avcodec_receive_packet(c, pkt_.get());
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return;
        ff::check(r, "Error al codificar");
        av_packet_rescale_ts(pkt_.get(), c->time_base, st->time_base);
        pkt_->stream_index = st->index;
        if (!pkt_->duration && st == vs_) pkt_->duration = av_rescale_q(1, c->time_base, st->time_base);
        ff::check(av_interleaved_write_frame(out_.get(), pkt_.get()), "Error al escribir (¿disco lleno?)");
    }
}
void Encoder::video(const Image& img, std::int64_t idx) {
    if (!sws_) {
        sws_.reset(sws_alloc_context());
        auto* c = sws_.get();
        av_opt_set_int(c, "srcw", img.w, 0);
        av_opt_set_int(c, "srch", img.h, 0);
        av_opt_set_int(c, "src_format", AV_PIX_FMT_RGBA64LE, 0);
        av_opt_set_int(c, "dstw", s_.width, 0);
        av_opt_set_int(c, "dsth", s_.height, 0);
        av_opt_set_int(c, "dst_format", v_->pix_fmt, 0);
        av_opt_set_int(c, "sws_flags", SWS_BICUBIC | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INP, 0);
        av_opt_set_int(c, "threads", 0, 0);
        ff::check(sws_init_context(c, nullptr, nullptr), "Conversión de color");
        sws_setColorspaceDetails(c, sws_getCoefficients(SWS_CS_ITU709), 1, sws_getCoefficients(SWS_CS_ITU709),
                                 0, 0, 1 << 16, 1 << 16);
    }
    ff::Frame src = ff::frame();
    src->width = img.w;
    src->height = img.h;
    src->format = AV_PIX_FMT_RGBA64LE;
    src->data[0] = reinterpret_cast<std::uint8_t*>(img.px.get());
    src->linesize[0] = img.w * 8;
    src->buf[0] = av_buffer_create(
        src->data[0], img.bytes(), [](void*, std::uint8_t*) {}, nullptr, AV_BUFFER_FLAG_READONLY);
    ff::check(av_frame_make_writable(vf_.get()), "Memoria de video");
    ff::check(sws_scale_frame(sws_.get(), vf_.get(), src.get()), "Conversión de color");
    vf_->colorspace = v_->colorspace;
    vf_->color_range = v_->color_range;
    vf_->pts = idx;
    ff::check(avcodec_send_frame(v_.get(), vf_.get()), "Error al codificar video");
    drain(v_.get(), vs_);
}
void Encoder::audio(const float* s, int n) {
    if (!a_) return;
    fifo_.insert(fifo_.end(), s, s + size_t(n) * 2);
    flushAudio(false);
}
void Encoder::flushAudio(bool last) {
    const int fs = a_->frame_size > 0 ? a_->frame_size : 1024;
    size_t pos = 0;
    while (fifo_.size() / 2 - pos >= size_t(fs) || (last && fifo_.size() / 2 > pos)) {
        const int n = int(std::min<size_t>(size_t(fs), fifo_.size() / 2 - pos));
        const float* s = fifo_.data() + pos * 2;
        av_frame_unref(af_.get());
        af_->nb_samples = n;
        af_->format = a_->sample_fmt;
        af_->sample_rate = a_->sample_rate;
        av_channel_layout_copy(&af_->ch_layout, &a_->ch_layout);
        ff::check(av_frame_get_buffer(af_.get(), 0), "Memoria de audio");
        if (s_.pcm) {
            auto* d = reinterpret_cast<std::int32_t*>(af_->data[0]);
            for (int i = 0; i < n * 2; ++i)
                d[i] = std::int32_t(std::clamp(double(s[i]), -1.0, 1.0) * 2147483392.0);
        } else
            for (int ch = 0; ch < 2; ++ch) {
                auto* d = reinterpret_cast<float*>(af_->data[ch]);
                for (int i = 0; i < n; ++i) d[i] = s[i * 2 + ch];
            }
        af_->pts = apts_;
        apts_ += n;
        pos += size_t(n);
        ff::check(avcodec_send_frame(a_.get(), af_.get()), "Error al codificar audio");
        drain(a_.get(), as_);
    }
    fifo_.erase(fifo_.begin(), fifo_.begin() + std::ptrdiff_t(pos * 2));
}
void Encoder::finish() {
    avcodec_send_frame(v_.get(), nullptr);
    drain(v_.get(), vs_);
    if (a_) {
        flushAudio(true);
        avcodec_send_frame(a_.get(), nullptr);
        drain(a_.get(), as_);
    }
    ff::check(av_write_trailer(out_.get()), "Cierre del archivo");
    out_.reset();
    std::filesystem::rename(u8(part_), u8(s_.path));
    done_ = true;
}
}  // namespace fg
