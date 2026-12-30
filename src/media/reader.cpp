#include "media/reader.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

namespace fg {
namespace ff {
Input openInput(const std::string& path) {
    AVFormatContext* c = nullptr;
    check(avformat_open_input(&c, path.c_str(), nullptr, nullptr), "No se pudo abrir el archivo");
    Input in(c);
    check(avformat_find_stream_info(c, nullptr), "No se pudo leer el archivo");
    return in;
}
Tick startTime(const AVFormatContext* f) {
    return f->start_time == AV_NOPTS_VALUE ? 0 : toTick(f->start_time, AVRational{1, AV_TIME_BASE});
}
}  // namespace ff

namespace {
int rotationOf(const AVStream* st) {
    auto* sd = av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data,
                                       AV_PKT_DATA_DISPLAYMATRIX);
    if (!sd) return 0;
    const double a = -av_display_rotation_get(reinterpret_cast<const std::int32_t*>(sd->data));
    return std::isnan(a) ? 0 : ((int(std::lround(a / 90)) * 90) % 360 + 360) % 360;
}
bool isStill(const AVFormatContext* f) {
    const std::string n = f->iformat->name;
    return n == "image2" || n.ends_with("_pipe");
}
// Un dispositivo por proceso y tipo: crear uno por lector agota la GPU.
AVBufferRef* sharedDevice(AVHWDeviceType type) {
    static std::mutex m;
    static std::map<AVHWDeviceType, AVBufferRef*> devs;
    std::lock_guard l(m);
    auto it = devs.find(type);
    if (it == devs.end()) {
        AVBufferRef* b = nullptr;
        if (av_hwdevice_ctx_create(&b, type, nullptr, nullptr, 0) < 0) b = nullptr;
        it = devs.emplace(type, b).first;
    }
    return it->second;
}
constexpr AVHWDeviceType kHwOrder[] = {
#if defined(_WIN32)
    AV_HWDEVICE_TYPE_D3D11VA,
    AV_HWDEVICE_TYPE_CUDA,
    AV_HWDEVICE_TYPE_QSV,
#elif defined(__APPLE__)
    AV_HWDEVICE_TYPE_VIDEOTOOLBOX,
#else
    AV_HWDEVICE_TYPE_VAAPI,
    AV_HWDEVICE_TYPE_CUDA,
#endif
};
AVPixelFormat pickHwFormat(AVCodecContext* c, const AVPixelFormat* list) {
    const auto want = AVPixelFormat(reinterpret_cast<std::intptr_t>(c->opaque));
    for (auto* p = list; *p != AV_PIX_FMT_NONE; ++p)
        if (*p == want) return want;
    return avcodec_default_get_format(c, list);  // perfil no soportado por la GPU: CPU
}
}  // namespace

MediaItem probeMedia(const std::string& path) {
    auto f = ff::openInput(path);
    MediaItem m;
    m.path = path;
    const auto slash = path.find_last_of("/\\");
    m.name = slash == std::string::npos ? path : path.substr(slash + 1);
    m.duration = f->duration > 0 ? ff::toTick(f->duration, AVRational{1, AV_TIME_BASE}) : 0;
    if (int v = av_find_best_stream(f.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0); v >= 0) {
        auto* st = f->streams[v];
        auto* p = st->codecpar;
        if (!(st->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            m.hasVideo = true;
            m.isImage = isStill(f.get());
            m.width = p->width;
            m.height = p->height;
            m.rotation = rotationOf(st);
            if (m.rotation % 180) std::swap(m.width, m.height);
            const AVRational sar = av_guess_sample_aspect_ratio(f.get(), st, nullptr);
            if (sar.num > 0 && sar.den > 0) m.width = int(std::lround(m.width * av_q2d(sar)));
            const AVRational r = av_guess_frame_rate(f.get(), st, nullptr);
            if (r.num > 0 && r.den > 0) m.fps = {r.num, r.den};
            if (!avcodec_find_decoder(p->codec_id) || m.width <= 0 || m.height <= 0)
                throw std::runtime_error(std::string("Formato de imagen no soportado (") +
                                         avcodec_get_name(p->codec_id) + ")");
            m.videoCodec = avcodec_get_name(p->codec_id);
            if (auto* d = av_pix_fmt_desc_get(AVPixelFormat(p->format))) {
                m.pixelFormat = d->name;
                m.bitDepth = d->comp[0].depth;
            }
            if (auto* d = avcodec_descriptor_get(p->codec_id))
                m.longGop = !(d->props & AV_CODEC_PROP_INTRA_ONLY);
            if (st->duration > 0) m.duration = ff::toTick(st->duration, st->time_base);  // el video manda
        }
    }
    if (int a = av_find_best_stream(f.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0); a >= 0) {
        auto* p = f->streams[a]->codecpar;
        m.hasAudio = true;
        m.audioCodec = avcodec_get_name(p->codec_id);
        m.sampleRate = p->sample_rate;
        m.channels = p->ch_layout.nb_channels;
    }
    if (!m.hasVideo && !m.hasAudio) throw std::runtime_error("El archivo no contiene video ni audio");
    if (!m.isImage && m.duration <= 0) throw std::runtime_error("No se pudo determinar la duración");
    return m;
}
bool shouldProxy(const MediaItem& m) {
    if (!m.hasVideo || m.isImage) return false;
    const auto px = std::int64_t(m.width) * m.height;
    const bool heavy = m.videoCodec == "hevc" || m.videoCodec == "av1" || m.videoCodec == "vvc" ||
                       m.pixelFormat.find("422p10") != std::string::npos;
    return px >= 5000LL * 2500 || (m.longGop && px >= 3800LL * 2000) ||
           (m.longGop && heavy && px > 1920 * 1088);
}

VideoReader::VideoReader(const std::string& path, HwDecode hw, int threads) : fmt_(ff::openInput(path)) {
    stream_ = ff::check(av_find_best_stream(fmt_.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0), "Sin video");
    auto* st = fmt_->streams[stream_];
    for (unsigned i = 0; i < fmt_->nb_streams; ++i)
        if (int(i) != stream_) fmt_->streams[i]->discard = AVDISCARD_ALL;
    const AVCodec* codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec)
        throw std::runtime_error("No hay decodificador para " +
                                 std::string(avcodec_get_name(st->codecpar->codec_id)));
    dec_.reset(avcodec_alloc_context3(codec));
    ff::check(avcodec_parameters_to_context(dec_.get(), st->codecpar), "Parámetros");
    dec_->pkt_timebase = st->time_base;
    dec_->thread_count = threads;
    dec_->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    still_ = isStill(fmt_.get());
    if (hw == HwDecode::Auto && !still_)
        for (auto type : kHwOrder) {
            const AVCodecHWConfig* cfg = nullptr;
            for (int i = 0; (cfg = avcodec_get_hw_config(codec, i)); ++i)
                if ((cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) && cfg->device_type == type)
                    break;
            if (!cfg) continue;
            if (auto* dev = sharedDevice(type)) {
                dec_->hw_device_ctx = av_buffer_ref(dev);
                dec_->get_format = pickHwFormat;
                dec_->extra_hw_frames = 4;
                dec_->opaque = reinterpret_cast<void*>(std::intptr_t(cfg->pix_fmt));
                break;
            }
        }
    ff::check(avcodec_open2(dec_.get(), codec, nullptr), "No se pudo abrir el decodificador");
    origin_ = ff::startTime(fmt_.get());
    rotation_ = rotationOf(st);
    const AVRational r = av_guess_frame_rate(fmt_.get(), st, nullptr);
    frameDur_ = r.num > 0 ? av_rescale(kTicksPerSecond, r.den, r.num) : kTicksPerSecond / 25;
    par_ = av_guess_sample_aspect_ratio(fmt_.get(), st, nullptr);
    if (par_.num <= 0) par_ = {1, 1};
}
bool VideoReader::decodeInto(ff::Frame& out, Tick& pts) {
    for (;;) {
        const int r = avcodec_receive_frame(dec_.get(), out.get());
        if (r == 0) {
            const auto ts = out->best_effort_timestamp;
            pts = ts == AV_NOPTS_VALUE ? (haveCur_ ? curPts_ + frameDur_ : 0)
                                       : ff::toTick(ts, fmt_->streams[stream_]->time_base) - origin_;
            if (hwName_.empty() && out->hw_frames_ctx)
                hwName_ = av_hwdevice_get_type_name(
                    reinterpret_cast<AVHWFramesContext*>(out->hw_frames_ctx->data)->device_ctx->type);
            return true;
        }
        if (r == AVERROR_EOF) {
            eof_ = true;
            return false;
        }
        if (r != AVERROR(EAGAIN)) throw ff::Error("Error al decodificar", r);
        if (draining_) {
            eof_ = true;
            return false;
        }
        const int q = av_read_frame(fmt_.get(), pkt_.get());
        if (q < 0) {
            avcodec_send_packet(dec_.get(), nullptr);
            draining_ = true;
            continue;
        }
        if (pkt_->stream_index == stream_)
            avcodec_send_packet(dec_.get(), pkt_.get());  // un paquete dañado no aborta
        av_packet_unref(pkt_.get());
    }
}
void VideoReader::seek(Tick t) {
    const auto ts = av_rescale_q(t + origin_, ff::tickBase(), fmt_->streams[stream_]->time_base);
    if (av_seek_frame(fmt_.get(), stream_, ts, AVSEEK_FLAG_BACKWARD) < 0)
        av_seek_frame(fmt_.get(), stream_, 0, AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY);
    avcodec_flush_buffers(dec_.get());
    haveCur_ = haveNext_ = eof_ = draining_ = false;
}
ImagePtr VideoReader::frameAt(Tick t, int w, int h) {
    t = std::max<Tick>(0, t);
    if (still_ && haveCur_) return convert(cur_.get(), w, h);
    const Tick eps =
        std::min(frameDur_ / 8,
                 kTicksPerSecond / 900);  // tolera timebases gruesos (1/1000 en MKV) sin adelantar fotogramas
    const Tick jump = kTicksPerSecond;    // más allá de 1 s hacia delante conviene saltar por GOP
    if (haveCur_ && (t + eps < curPts_ || (haveNext_ && t > nextPts_ + jump)))
        seek(t);
    else if (!haveCur_ && t > jump && !still_)
        seek(t);
    for (int attempt = 0; attempt < 3; ++attempt) {
        while (!eof_ && !(haveCur_ && haveNext_ && nextPts_ > t + eps)) {
            if (haveNext_) {
                std::swap(cur_, next_);
                curPts_ = nextPts_;
                haveCur_ = true;
                haveNext_ = false;
            }
            if (!decodeInto(next_, nextPts_)) break;
            haveNext_ = true;
            if (!haveCur_) {
                std::swap(cur_, next_);
                curPts_ = nextPts_;
                haveCur_ = true;
                haveNext_ = false;
                if (still_) return convert(cur_.get(), w, h);
            }
        }
        if (eof_ && haveNext_ && nextPts_ <= t + eps) {
            std::swap(cur_, next_);
            curPts_ = nextPts_;
            haveNext_ = false;
        }
        if (haveCur_ && (curPts_ <= t + eps || curPts_ <= frameDur_ * 2)) break;
        if (attempt < 2)
            seek(std::max<Tick>(0, t - (attempt + 1) * 5 * kTicksPerSecond));  // índice impreciso u open GOP
    }
    return haveCur_ ? convert(cur_.get(), w, h) : nullptr;
}
AVFrame* VideoReader::nextRaw(Tick& pts) {
    if (!decodeInto(cur_, pts)) return nullptr;
    curPts_ = pts;
    haveCur_ = true;
    if (!cur_->hw_frames_ctx) return cur_.get();
    av_frame_unref(sw_.get());
    ff::check(av_hwframe_transfer_data(sw_.get(), cur_.get(), 0), "Copia desde GPU");
    av_frame_copy_props(sw_.get(), cur_.get());
    return sw_.get();
}
ImagePtr VideoReader::convert(const AVFrame* f, int w, int h) {
    if (f->hw_frames_ctx) {
        av_frame_unref(sw_.get());
        ff::check(av_hwframe_transfer_data(sw_.get(), f, 0), "Copia desde GPU");
        av_frame_copy_props(sw_.get(), f);
        f = sw_.get();
    }
    const bool turn = rotation_ % 180 != 0;
    const int ow = turn ? h : w, oh = turn ? w : h;
    const int key[6] = {f->width, f->height, f->format, ow, oh, int(f->colorspace) * 8 + int(f->color_range)};
    auto* desc = av_pix_fmt_desc_get(AVPixelFormat(f->format));
    if (!sws_ || std::memcmp(key, swsKey_, sizeof key)) {
        std::memcpy(swsKey_, key, sizeof key);
        const bool same = f->width == ow && f->height == oh;
        sws_.reset(sws_alloc_context());
        auto* c = sws_.get();
        av_opt_set_int(c, "srcw", f->width, 0);
        av_opt_set_int(c, "srch", f->height, 0);
        av_opt_set_int(c, "src_format", f->format, 0);
        av_opt_set_int(c, "dstw", ow, 0);
        av_opt_set_int(c, "dsth", oh, 0);
        av_opt_set_int(c, "dst_format", AV_PIX_FMT_RGBA64LE, 0);
        av_opt_set_int(c, "sws_flags", same ? SWS_POINT | SWS_ACCURATE_RND : SWS_BILINEAR | SWS_ACCURATE_RND,
                       0);
        av_opt_set_int(c, "threads", 0, 0);
        const int cs =
            f->colorspace == AVCOL_SPC_UNSPECIFIED ? (f->height >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601)
            : f->colorspace == AVCOL_SPC_BT2020_NCL || f->colorspace == AVCOL_SPC_BT2020_CL ? SWS_CS_BT2020
            : f->colorspace == AVCOL_SPC_BT709                                              ? SWS_CS_ITU709
                                                                                            : SWS_CS_ITU601;
        const bool full = f->color_range == AVCOL_RANGE_JPEG || (desc && (desc->flags & AV_PIX_FMT_FLAG_RGB));
        ff::check(sws_init_context(c, nullptr, nullptr), "Conversión de color");
        sws_setColorspaceDetails(c, sws_getCoefficients(cs), full, sws_getCoefficients(SWS_CS_ITU709), 1, 0,
                                 1 << 16, 1 << 16);
    }
    auto img = std::make_shared<Image>(ow, oh);
    img->opaque = !(desc && (desc->flags & AV_PIX_FMT_FLAG_ALPHA));
    // sws_scale_frame habilita el escalado multihilo; el búfer envuelve la Image sin copia.
    ff::Frame dst = ff::frame();
    dst->width = ow;
    dst->height = oh;
    dst->format = AV_PIX_FMT_RGBA64LE;
    dst->data[0] = reinterpret_cast<std::uint8_t*>(img->px.get());
    dst->linesize[0] = ow * 8;
    dst->buf[0] = av_buffer_create(dst->data[0], img->bytes(), [](void*, std::uint8_t*) {}, nullptr, 0);
    ff::check(sws_scale_frame(sws_.get(), dst.get(), f), "Conversión de color");
    if (!rotation_) return img;
    auto rot = std::make_shared<Image>(w, h);
    rot->opaque = img->opaque;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int sx = rotation_ == 90 ? y : rotation_ == 180 ? w - 1 - x : ow - 1 - y;
            const int sy = rotation_ == 90 ? oh - 1 - x : rotation_ == 180 ? h - 1 - y : x;
            std::memcpy(rot->row(y) + x * 4, img->row(sy) + sx * 4, 8);
        }
    return rot;
}

AudioReader::AudioReader(const std::string& path, int rate) : fmt_(ff::openInput(path)), rate_(rate) {
    stream_ = ff::check(av_find_best_stream(fmt_.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0), "Sin audio");
    for (unsigned i = 0; i < fmt_->nb_streams; ++i)
        if (int(i) != stream_) fmt_->streams[i]->discard = AVDISCARD_ALL;
    auto* p = fmt_->streams[stream_]->codecpar;
    auto* c = avcodec_find_decoder(p->codec_id);
    if (!c) throw std::runtime_error("No hay decodificador de audio");
    dec_.reset(avcodec_alloc_context3(c));
    ff::check(avcodec_parameters_to_context(dec_.get(), p), "Parámetros");
    dec_->pkt_timebase = fmt_->streams[stream_]->time_base;
    ff::check(avcodec_open2(dec_.get(), c, nullptr), "No se pudo abrir el audio");
    origin_ = ff::startTime(fmt_.get());
}
void AudioReader::seek(std::int64_t s) {
    const Tick t =
        std::max<Tick>(0, sampleToTick(s, rate_) - kTicksPerSecond / 5) + origin_;  // preroll para AAC/MP3
    av_seek_frame(fmt_.get(), stream_, av_rescale_q(t, ff::tickBase(), fmt_->streams[stream_]->time_base),
                  AVSEEK_FLAG_BACKWARD);
    avcodec_flush_buffers(dec_.get());
    swr_.reset();
    buf_.clear();
    synced_ = eof_ = flushed_ = false;
}
bool AudioReader::decodeMore() {
    for (;;) {
        const int r = avcodec_receive_frame(dec_.get(), fr_.get());
        if (r == 0) {
            if (!swr_) {
                SwrContext* s = nullptr;
                AVChannelLayout st = AV_CHANNEL_LAYOUT_STEREO, in{};
                if (fr_->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
                    av_channel_layout_default(&in, fr_->ch_layout.nb_channels);
                else
                    av_channel_layout_copy(&in, &fr_->ch_layout);
                ff::check(swr_alloc_set_opts2(&s, &st, AV_SAMPLE_FMT_FLT, rate_, &in,
                                              AVSampleFormat(fr_->format), fr_->sample_rate, 0, nullptr),
                          "Remuestreo");
                av_channel_layout_uninit(&in);
                swr_.reset(s);
                ff::check(swr_init(s), "Remuestreo");
            }
            if (!synced_) {
                const auto ts = fr_->best_effort_timestamp;
                bufStart_ = ts == AV_NOPTS_VALUE
                                ? 0
                                : tickToSample(ff::toTick(ts, fmt_->streams[stream_]->time_base) - origin_ +
                                                   kTicksPerSecond / rate_ / 2,
                                               rate_);
                synced_ = true;
            }
            const int cap = swr_get_out_samples(swr_.get(), fr_->nb_samples);
            const size_t old = buf_.size();
            buf_.resize(old + size_t(cap) * 2);
            auto* o = reinterpret_cast<std::uint8_t*>(buf_.data() + old);
            const int n = swr_convert(swr_.get(), &o, cap,
                                      const_cast<const std::uint8_t**>(fr_->extended_data), fr_->nb_samples);
            buf_.resize(old + size_t(std::max(0, n)) * 2);
            return true;
        }
        if (r == AVERROR_EOF) {
            if (swr_ && !flushed_) {
                flushed_ = true;
                const size_t old = buf_.size();
                buf_.resize(old + 8192);
                auto* o = reinterpret_cast<std::uint8_t*>(buf_.data() + old);
                const int n = swr_convert(swr_.get(), &o, 4096, nullptr, 0);
                buf_.resize(old + size_t(std::max(0, n)) * 2);
            }
            eof_ = true;
            return false;
        }
        if (r != AVERROR(EAGAIN)) {
            eof_ = true;
            return false;
        }
        if (av_read_frame(fmt_.get(), pkt_.get()) < 0) {
            avcodec_send_packet(dec_.get(), nullptr);
            continue;
        }
        if (pkt_->stream_index == stream_) avcodec_send_packet(dec_.get(), pkt_.get());
        av_packet_unref(pkt_.get());
    }
}
void AudioReader::read(std::int64_t start, int n, float* out) {
    std::memset(out, 0, size_t(n) * 2 * sizeof(float));
    const std::int64_t end = start + n;
    if (end <= 0) return;
    const std::int64_t have = bufStart_ + std::int64_t(buf_.size() / 2);
    if (!synced_ ? start > rate_ : (start < bufStart_ || start > have + rate_))
        seek(std::max<std::int64_t>(0, start));
    while (!eof_ && (!synced_ || bufStart_ + std::int64_t(buf_.size() / 2) < end)) {
        decodeMore();
        // Descarta lo ya consumido (conserva 0,5 s para retrocesos cortos).
        const std::int64_t drop = start - rate_ / 2 - bufStart_;
        if (synced_ && drop > rate_ && drop * 2 <= std::int64_t(buf_.size())) {
            buf_.erase(buf_.begin(), buf_.begin() + drop * 2);
            bufStart_ += drop;
        }
    }
    const std::int64_t a = std::max(start, bufStart_),
                       b = std::min(end, bufStart_ + std::int64_t(buf_.size() / 2));
    if (a < b)
        std::memcpy(out + (a - start) * 2, buf_.data() + (a - bufStart_) * 2,
                    size_t(b - a) * 2 * sizeof(float));
}
}  // namespace fg
