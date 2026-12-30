#include "engine/exporter.h"
#include "engine/audio_mixer.h"
#include <chrono>
#include <deque>
namespace fg {
ExportReport exportSequence(const ExportJob& j, const TitleRasterizer& titles,
                            const std::atomic<bool>& cancel,
                            const std::function<void(double, double)>& progress) {
    auto* s = j.project->findSequence(j.seq);
    if (!s) throw std::runtime_error("Secuencia no encontrada");
    const Tick to = j.to > 0 ? std::min(j.to, s->duration()) : s->duration();
    if (to <= j.from) throw std::runtime_error("No hay nada que exportar en ese rango");
    EncodeSpec spec = j.spec;
    if (spec.fps.num <= 0) spec.fps = s->fps;
    if (spec.width <= 0) {
        spec.width = s->width;
        spec.height = s->height;
    }
    spec.sampleRate = s->sampleRate;
    const std::int64_t total = tickToFrame(to - j.from + frameDuration(spec.fps) - 1, spec.fps),
                       a0 = tickToSample(j.from, s->sampleRate);
    Encoder enc(spec);
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::shared_ptr<Image>> q;
    bool stop = false;
    std::exception_ptr err;
    std::atomic<std::int64_t> written{0};
    std::thread worker([&] {  // codifica y mezcla audio
        try {
            AudioMixer mix;
            std::vector<float> b;
            for (std::int64_t i = 0; i < total; ++i) {
                std::shared_ptr<Image> im;
                {
                    std::unique_lock l(m);
                    cv.wait(l, [&] { return stop || !q.empty(); });
                    if (q.empty()) return;
                    im = q.front();
                    q.pop_front();
                }
                cv.notify_all();
                enc.video(*im, i);
                if (spec.audio) {
                    const auto s0 = tickToSample(frameToTick(i, spec.fps), s->sampleRate),
                               s1 = tickToSample(frameToTick(i + 1, spec.fps), s->sampleRate);
                    b.resize(size_t(s1 - s0) * 2);
                    mix.mix(*j.project, j.seq, a0 + s0, int(s1 - s0), b.data());
                    enc.audio(b.data(), int(s1 - s0));
                }
                ++written;
            }
        } catch (...) {
            std::lock_guard l(m);
            err = std::current_exception();
            stop = true;
            cv.notify_all();
        }
    });
    const auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    Compositor comp(std::make_shared<FrameCache>(size_t(256) << 20),
                    std::make_shared<ReaderPool>(HwDecode::Auto), titles);
    RenderOptions o;
    o.width = spec.width & ~1;
    o.height = spec.height & ~1;
    o.proxies = false;
    o.fill = j.fill;
    std::string bad;
    try {
        for (std::int64_t i = 0; i < total && !cancel; ++i) {
            auto im = comp.render(*j.project, j.seq, j.from + frameToTick(i, spec.fps), o);
            if (auto e = comp.takeErrors(); !e.empty()) {
                bad = e.front();
                break;
            }  // exportar negro en silencio es peor que fallar
            {
                std::unique_lock l(m);
                cv.wait(l, [&] { return stop || q.size() < 8; });
                if (stop) break;
                q.push_back(std::move(im));
            }
            cv.notify_all();
            if (progress && i % 4 == 0)
                progress(double(written) / double(total), double(written) / std::max(.001, secs()));
        }
    } catch (...) {
        std::lock_guard l(m);
        if (!err) err = std::current_exception();
    }
    {
        std::lock_guard l(m);
        if (cancel || !bad.empty() || err) {
            q.clear();
        }
        stop = true;
    }
    cv.notify_all();
    worker.join();
    if (err) std::rethrow_exception(err);
    if (cancel) throw std::runtime_error("Cancelado");
    if (!bad.empty()) throw std::runtime_error(bad);
    enc.finish();
    if (progress) progress(1, double(total) / std::max(.001, secs()));
    return {total, secs(), enc.encoderName()};
}
const std::vector<ExportPreset>& exportPresets() {
    static const std::vector<ExportPreset> v = [] {
        std::vector<ExportPreset> r;
        auto add = [&](const char* id, const char* name, VCodec c, const char* cont, int w, int h,
                       std::int64_t br, bool fill, bool pcm = false) -> EncodeSpec& {
            EncodeSpec s;
            s.video = c;
            s.container = cont;
            s.width = w;
            s.height = h;
            s.videoBitrate = br;
            s.pcm = pcm;
            s.fps = {0, 1};
            r.push_back({id, name, s, fill});
            return r.back().spec;
        };
        add("match", "Igual que la secuencia · H.264", VCodec::H264, "mp4", 0, 0, 20'000'000, false);
        add("yt1080", "YouTube 1080p · H.264", VCodec::H264, "mp4", 1920, 1080, 12'000'000, false);
        add("yt4k", "YouTube 4K · H.264", VCodec::H264, "mp4", 3840, 2160, 45'000'000, false).gopSeconds = 1;
        add("yt4khevc", "YouTube 4K · HEVC 10 bits", VCodec::HEVC, "mp4", 3840, 2160, 40'000'000, false)
            .tenBit = true;
        add("reels", "Instagram Reels · 1080×1920", VCodec::H264, "mp4", 1080, 1920, 10'000'000, true);
        add("igfeed", "Instagram feed · 1080×1350", VCodec::H264, "mp4", 1080, 1350, 8'000'000, true);
        add("tiktok", "TikTok · 1080×1920", VCodec::H264, "mp4", 1080, 1920, 12'000'000, true);
        add("prores", "Máster · ProRes 422 HQ", VCodec::ProRes422HQ, "mov", 0, 0, 0, false, true);
        add("dnxhr", "Broadcast · DNxHR HQX 10 bits (MXF)", VCodec::DNxHR_HQX, "mxf", 0, 0, 0, false, true);
        add("dnxmov", "Intermedio · DNxHR SQ (MOV)", VCodec::DNxHR_SQ, "mov", 0, 0, 0, false, true);
        return r;
    }();
    return v;
}
RenderQueue::RenderQueue(TitleRasterizer t) : titles_(std::move(t)), th_([this] { loop(); }) {}
RenderQueue::~RenderQueue() {
    {
        std::lock_guard l(m_);
        stop_ = true;
        for (auto& e : q_) e->cancel = true;
    }
    cv_.notify_all();
    th_.join();
}
int RenderQueue::add(ExportJob j) {
    auto e = std::make_shared<Entry>();
    std::lock_guard l(m_);
    e->item = {next_++, j.label, j.spec.path, "", State::Pending, 0, 0};
    e->job = std::move(j);
    q_.push_back(e);
    cv_.notify_all();
    return e->item.id;
}
void RenderQueue::cancel(int id) {
    std::lock_guard l(m_);
    for (auto& e : q_)
        if (e->item.id == id) {
            e->cancel = true;
            if (e->item.state == State::Pending) e->item.state = State::Cancelled;
        }
}
void RenderQueue::clearFinished() {
    std::lock_guard l(m_);
    std::erase_if(q_,
                  [](auto& e) { return e->item.state != State::Pending && e->item.state != State::Running; });
}
std::vector<RenderQueue::Item> RenderQueue::items() const {
    std::lock_guard l(m_);
    std::vector<Item> v;
    for (auto& e : q_) v.push_back(e->item);
    return v;
}
void RenderQueue::loop() {
    std::unique_lock l(m_);
    for (;;) {
        std::shared_ptr<Entry> e;
        cv_.wait(l, [&] {
            if (stop_) return true;
            for (auto& x : q_)
                if (x->item.state == State::Pending) {
                    e = x;
                    return true;
                }
            return false;
        });
        if (stop_) return;
        e->item.state = State::Running;
        l.unlock();
        std::string msg;
        State st = State::Done;
        try {
            auto r = exportSequence(e->job, titles_, e->cancel, [&](double f, double fps) {
                std::lock_guard g(m_);
                e->item.progress = f;
                e->item.fps = fps;
            });
            char b[160];
            std::snprintf(b, sizeof b, "%lld fotogramas en %.1f s · %s", static_cast<long long>(r.frames),
                          r.seconds, r.encoder.c_str());
            msg = b;
        } catch (const std::exception& x) {
            st = e->cancel ? State::Cancelled : State::Failed;
            msg = x.what();
        }
        l.lock();
        e->item.state = st;
        e->item.message = msg;
    }
}
}  // namespace fg
