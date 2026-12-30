#include "engine/playback.h"
#include "engine/parallel.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>
namespace fg {
double PlaybackEngine::nowS() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static constexpr int kRate = 48000;

PlaybackEngine::PlaybackEngine(Config c)
    : cache_(std::make_shared<FrameCache>(c.cacheBytes)),
      pool_(std::make_shared<ReaderPool>(c.hw)),
      comp_(cache_, pool_, c.titles),
      project_(newProject()) {
    seq_ = project_->activeSequence;
    render_ = std::thread([this] { renderLoop(); });
    audio_ = std::thread([this] { audioLoop(); });
    prefetch_ = std::thread([this] { prefetchLoop(); });
    dev_ = openAudioDevice(kRate, [this](float* o, int n, int lat) { pull(o, n, lat); });
}
PlaybackEngine::~PlaybackEngine() {
    dev_.reset();
    {
        std::lock_guard l(m_);
        stop_ = true;
    }
    cv_.notify_all();
    render_.join();
    audio_.join();
    prefetch_.join();
}
Tick PlaybackEngine::position() const {
    std::lock_guard l(m_);
    if (!playing_) return anchor_;
    if (rate_ != 1.0) return std::max<Tick>(0, anchor_ + fromSeconds((nowS() - anchorTime_) * rate_));
    if (clockEpoch_ != epoch_) return anchor_;  // aún no suena nada
    const double s = std::min(clock_ + nowS() * kRate, double(clockMax_));
    return std::max(anchor_, sampleToTick(std::int64_t(s), kRate));
}
void PlaybackEngine::restart(Tick from, bool play, double rate) {
    anchor_ = std::max<Tick>(0, from);
    anchorTime_ = nowS();
    rate_ = rate;
    playing_ = play;
    ++epoch_;
    queue_.clear();
    dirty_ = true;
    late_ = 0;
    if (auto* s = project_->findSequence(seq_)) nextFrame_ = tickToFrame(anchor_, s->fps);
    cv_.notify_all();
}
void PlaybackEngine::setProject(ProjectPtr p, Id seq) {
    const Tick at = position();
    std::lock_guard l(m_);
    const bool other = seq != seq_;
    project_ = std::move(p);
    seq_ = seq;
    restart(other ? 0 : at, playing_ && !other, rate_);  // edita sin parar la reproducción
}
void PlaybackEngine::seek(Tick t) {
    std::lock_guard l(m_);
    restart(t, playing_, rate_);
}
void PlaybackEngine::play(double r) {
    const Tick at = position();
    std::lock_guard l(m_);
    restart(at, true, r);
}
void PlaybackEngine::pause() {
    Tick at = position();
    std::lock_guard l(m_);
    if (!playing_) return;
    if (auto* s = project_->findSequence(seq_)) at = frameToTick(tickToFrame(at, s->fps), s->fps);
    restart(at, false, 1.0);
}
void PlaybackEngine::setQuality(int d) {
    std::lock_guard l(m_);
    quality_ = d;
    autoDiv_ = 1;
    dirty_ = true;
    queue_.clear();
    cv_.notify_all();
}
void PlaybackEngine::setProxies(bool on) {
    std::lock_guard l(m_);
    useProxies_ = on;
    dirty_ = true;
    queue_.clear();
    cv_.notify_all();
}
PlaybackEngine::Stats PlaybackEngine::stats() const {
    std::lock_guard l(m_);
    return {renderMs_,       shownCount_,
            dropped_,        quality_ ? quality_ : autoDiv_,
            cache_->stats(), dev_ ? dev_->name() : ""};
}

RenderOptions PlaybackEngine::options(const Sequence& s, bool playing) const {
    const int div = quality_ ? quality_ : playing ? autoDiv_ : 1;
    const double base =
        std::min(1.0, 1080.0 / std::min(s.width, s.height));  // la vista nunca necesita más de 1080p
    RenderOptions o;
    o.width = std::max(2, int(std::lround(s.width * base / div)));
    o.height = std::max(2, int(std::lround(s.height * base / div)));
    o.proxies = useProxies_;
    return o;
}
ViewFramePtr PlaybackEngine::toView(std::shared_ptr<Image> im, Tick t) {
    auto v = std::make_shared<ViewFrame>();
    v->w = im->w;
    v->h = im->h;
    v->t = t;
    v->rgba.resize(size_t(im->w) * size_t(im->h) * 4);
    static constexpr std::uint16_t D[4][4] = {
        {8, 136, 40, 168},
        {200, 72, 232, 104},
        {56, 184, 24, 152},
        {248, 120, 216, 88}};  // tramado ordenado: sin bandas al bajar a 8 bits
    parallelFor(im->h, 32, [&](int a, int b) {
        for (int y = a; y < b; ++y) {
            const auto* s = im->row(y);
            auto* d = v->rgba.data() + size_t(y) * size_t(im->w) * 4;
            const auto* k = D[y & 3];
            for (int x = 0; x < im->w; ++x, s += 4, d += 4) {
                const std::uint32_t q = k[x & 3];
                for (int i = 0; i < 3; ++i) d[i] = std::uint8_t((std::uint32_t(s[i]) * 255 + q * 257) >> 16);
                d[3] = 255;
            }
        }
    });
    v->image = std::move(im);
    return v;
}
ViewFramePtr PlaybackEngine::current() {
    const Tick pos = position();
    std::unique_lock l(m_);
    auto* s = project_->findSequence(seq_);
    if (playing_) {
        const bool back = rate_ < 0;
        bool popped = false;
        while (!queue_.empty() && (back ? queue_.front()->t >= pos : queue_.front()->t <= pos)) {
            if (popped) ++dropped_;
            shown_ = queue_.front();
            queue_.pop_front();
            popped = true;
            ++shownCount_;
        }
        if (popped) cv_.notify_all();
        if (s && ((!back && pos >= s->duration()) || (back && pos <= 0)))
            restart(back ? 0 : std::max<Tick>(0, s->duration() - frameDuration(s->fps)), false, 1.0);
    }
    return shown_;
}
void PlaybackEngine::renderLoop() {
    std::unique_lock l(m_);
    while (!stop_) {
        const bool play = playing_;
        if (play ? queue_.size() >= 6 : !dirty_) {
            cv_.wait_for(l, std::chrono::milliseconds(play ? 20 : 500));
            continue;
        }
        auto p = project_;
        const Id seq = seq_;
        const auto ep = epoch_.load();
        auto* s = p->findSequence(seq);
        dirty_ = false;
        if (!s) continue;
        const double rate = rate_;
        Tick t = anchor_;
        if (play) {
            l.unlock();
            const Tick now = position();
            l.lock();
            if (ep != epoch_) {
                dirty_ = true;
                continue;
            }
            const std::int64_t cur = tickToFrame(now, s->fps),
                               step = std::max<std::int64_t>(1, std::llround(std::abs(rate)));
            if (rate > 0 ? cur > nextFrame_
                         : cur < nextFrame_) {  // va tarde: salta al presente en vez de acumular retraso
                dropped_ += std::uint64_t(std::abs(cur - nextFrame_) / step);
                nextFrame_ = cur;
                if (++late_ > 5 && quality_ == 0 && autoDiv_ < 4) {
                    autoDiv_ *= 2;
                    late_ = 0;
                }
            }
            if (nextFrame_ < 0 || frameToTick(nextFrame_, s->fps) >= s->duration()) {
                cv_.wait_for(l, std::chrono::milliseconds(20));
                continue;
            }
            t = frameToTick(nextFrame_, s->fps);
            nextFrame_ += rate > 0 ? step : -step;
        }
        const auto o = options(*s, play);
        l.unlock();
        const double t0 = nowS();
        auto v = toView(comp_.render(*p, seq, t, o), t);
        const double ms = (nowS() - t0) * 1000;
        l.lock();
        renderMs_ = renderMs_ == 0 ? ms : renderMs_ * .9 + ms * .1;
        if (ep != epoch_) continue;  // resultado de antes de un seek
        if (play)
            queue_.push_back(std::move(v));
        else {
            shown_ = std::move(v);
            if (onStillReady) {
                l.unlock();
                onStillReady();
                l.lock();
            }
        }
    }
}
void PlaybackEngine::prefetchLoop() {
    std::set<Tick> done;
    std::uint64_t ep = 0;
    std::unique_lock l(m_);
    while (!stop_) {
        cv_.wait_for(l, std::chrono::milliseconds(100));
        if (stop_) break;
        if (!playing_ || rate_ <= 0) continue;
        if (ep != epoch_) {
            ep = epoch_;
            done.clear();
        }
        auto p = project_;
        const Id seq = seq_;
        auto* s = p->findSequence(seq);
        if (!s) continue;
        const auto o = options(*s, true);
        l.unlock();
        const Tick now = position();
        Tick next = -1;  // abre y posiciona el siguiente corte hasta 2 s antes
        for (auto& t : s->tracks)
            if (t->kind == TrackKind::Video)
                for (auto& c : t->clips)
                    if (c.start > now && c.start < now + 2 * kTicksPerSecond && !done.count(c.start) &&
                        (next < 0 || c.start < next))
                        next = c.start;
        if (next >= 0) {
            comp_.prefetch(*p, seq, next, o);
            done.insert(next);
        }
        l.lock();
    }
}
void PlaybackEngine::audioLoop() {
    std::uint64_t ep = 0;
    std::int64_t pos = 0;
    ProjectPtr p;
    Id seq = 0;
    for (;;) {
        {
            std::unique_lock l(m_);
            cv_.wait_for(l, std::chrono::milliseconds(5),
                         [&] { return stop_ || (playing_ && rate_ == 1.0 && ep != epoch_); });
            if (stop_) return;
            if (!playing_ || rate_ != 1.0) continue;
            if (ep != epoch_) {
                ep = epoch_;
                pos = tickToSample(anchor_, kRate);
                p = project_;
                seq = seq_;
            }
        }
        while (epoch_ == ep &&
               head_.load(std::memory_order_relaxed) - tail_.load(std::memory_order_acquire) < kBlocks) {
            const auto h = head_.load(std::memory_order_relaxed);
            auto& b = ring_[h % kBlocks];
            b.epoch = ep;
            b.start = pos;
            mixer_.mix(*p, seq, pos, kBlock, b.s.data());
            pos += kBlock;
            head_.store(h + 1, std::memory_order_release);
        }
    }
}
// Hilo de tiempo real: ni locks, ni memoria dinámica, ni E/S.
void PlaybackEngine::pull(float* out, int n, int latency) {
    const auto ep = epoch_.load();
    const bool active = playing_ && rate_ == 1.0;
    int done = 0;
    std::int64_t last = -1;
    while (done < n) {
        const auto t = tail_.load(std::memory_order_relaxed), h = head_.load(std::memory_order_acquire);
        if (t == h) break;
        auto& b = ring_[t % kBlocks];
        if (b.epoch != ep || !active) {
            blockPos_ = 0;
            tail_.store(t + 1, std::memory_order_release);
            continue;
        }
        if (primed_ != ep) {
            if (h - t < kPrime) break;
            primed_ = ep;
        }
        const int k = std::min(n - done, kBlock - blockPos_);
        std::copy_n(b.s.data() + blockPos_ * 2, k * 2, out + done * 2);
        done += k;
        blockPos_ += k;
        last = b.start + blockPos_;
        if (blockPos_ == kBlock) {
            blockPos_ = 0;
            tail_.store(t + 1, std::memory_order_release);
        }
    }
    std::fill(out + done * 2, out + n * 2, 0.f);
    if (last >= 0) {
        clock_ = double(last - done - latency) - nowS() * kRate;
        clockMax_ = last;
        clockEpoch_ = ep;
    }
}
}  // namespace fg
