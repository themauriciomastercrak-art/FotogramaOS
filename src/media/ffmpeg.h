// Envoltorios RAII mínimos sobre FFmpeg (6.1 a 8.x).
#pragma once
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/display.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#include "core/time.h"
#include <memory>
#include <stdexcept>
#include <string>

namespace fg::ff {
struct Error : std::runtime_error {
    int code;
    static std::string text(int c) {
        char b[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(c, b, sizeof b);
        return b;
    }
    Error(const std::string& what, int c) : std::runtime_error(what + ": " + text(c)), code(c) {}
};
inline int check(int r, const char* what) {
    if (r < 0) throw Error(what, r);
    return r;
}

template <auto Fn>
struct Del {
    template <class T>
    void operator()(T* p) const {
        Fn(&p);
    }
};
struct SwsDel {
    void operator()(SwsContext* p) const { sws_freeContext(p); }
};
struct InDel {
    void operator()(AVFormatContext* p) const { avformat_close_input(&p); }
};
struct OutDel {
    void operator()(AVFormatContext* p) const {
        if (p->pb && !(p->oformat->flags & AVFMT_NOFILE)) avio_closep(&p->pb);
        avformat_free_context(p);
    }
};
using Frame = std::unique_ptr<AVFrame, Del<av_frame_free>>;
using Packet = std::unique_ptr<AVPacket, Del<av_packet_free>>;
using Codec = std::unique_ptr<AVCodecContext, Del<avcodec_free_context>>;
using Buffer = std::unique_ptr<AVBufferRef, Del<av_buffer_unref>>;
using Input = std::unique_ptr<AVFormatContext, InDel>;
using Output = std::unique_ptr<AVFormatContext, OutDel>;
using Sws = std::unique_ptr<SwsContext, SwsDel>;
using Swr = std::unique_ptr<SwrContext, Del<swr_free>>;
inline Frame frame() { return Frame(av_frame_alloc()); }
inline Packet packet() { return Packet(av_packet_alloc()); }

inline AVRational tickBase() { return {1, int(kTicksPerSecond)}; }
inline Tick toTick(std::int64_t v, AVRational tb) { return av_rescale_q(v, tb, tickBase()); }
Input openInput(const std::string& path);  // abre + find_stream_info
Tick startTime(const AVFormatContext*);    // origen común de todos los flujos
}  // namespace fg::ff
