#include "engine/audio_mixer.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace fg {
namespace {
double db(double v) { return std::pow(10.0, v / 20.0); }
}  // namespace
void AudioMixer::Biquad::run(float* s, int n) {
    for (int c = 0; c < 2; ++c) {
        double z1 = z[c][0], z2 = z[c][1];
        for (int i = 0; i < n; ++i) {
            const double x = s[i * 2 + c], y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            s[i * 2 + c] = float(y);
        }
        z[c][0] = z1;
        z[c][1] = z2;
    }
}
void AudioMixer::reset() {
    strips_.clear();
    nested_.clear();
    stretch_.clear();
    next_ = -1;
    limiter_ = 1;
}

void AudioMixer::process(Strip& st, const ChannelStrip& c, int rate, float* s, int n, float& red) {
    if (!st.ready || !(st.cfg.eq == c.eq)) {  // coeficientes RBJ; conserva z para no hacer clic
        st.eqOn = false;
        for (int i = 0; i < 3; ++i) {
            const auto& e = c.eq[size_t(i)];
            auto& q = st.eq[i];
            if (std::abs(e.gainDb) > .01) st.eqOn = true;
            const double A = std::pow(10, e.gainDb / 40),
                         w = 2 * std::numbers::pi * std::clamp(e.freq, 10.0, rate * .49) / rate,
                         cw = std::cos(w), al = std::sin(w) / (2 * std::max(.1, e.q)),
                         sq = 2 * std::sqrt(A) * al;
            double a0;
            if (i == 1) {
                q.b0 = 1 + al * A;
                q.b1 = -2 * cw;
                q.b2 = 1 - al * A;
                a0 = 1 + al / A;
                q.a1 = -2 * cw;
                q.a2 = 1 - al / A;
            } else {
                const double k = i == 0 ? 1 : -1;  // shelf grave / agudo
                q.b0 = A * ((A + 1) - k * (A - 1) * cw + sq);
                q.b1 = k * 2 * A * ((A - 1) - k * (A + 1) * cw);
                q.b2 = A * ((A + 1) - k * (A - 1) * cw - sq);
                a0 = (A + 1) + k * (A - 1) * cw + sq;
                q.a1 = -k * 2 * ((A - 1) + k * (A + 1) * cw);
                q.a2 = (A + 1) + k * (A - 1) * cw - sq;
            }
            q.b0 /= a0;
            q.b1 /= a0;
            q.b2 /= a0;
            q.a1 /= a0;
            q.a2 /= a0;
        }
    }
    st.ready = true;
    st.cfg = c;
    if (st.eqOn)
        for (auto& q : st.eq) q.run(s, n);
    if (c.comp) {
        const double at = std::exp(-1.0 / (rate * std::max(.1, c.attackMs) / 1000)),
                     rt = std::exp(-1.0 / (rate * std::max(1.0, c.releaseMs) / 1000)), mk = db(c.makeup);
        double worst = 0;
        for (int i = 0; i < n; ++i) {
            const double in = std::max(std::abs(s[i * 2]), std::abs(s[i * 2 + 1]));
            st.env = in > st.env ? at * st.env + (1 - at) * in : rt * st.env + (1 - rt) * in;
            const double over = 20 * std::log10(st.env + 1e-9) - c.threshold,
                         r = over > 0 ? over * (1 - 1 / std::max(1.0, c.ratio)) : 0;
            worst = std::max(worst, r);
            const float g = float(db(-r) * mk);
            s[i * 2] *= g;
            s[i * 2 + 1] *= g;
        }
        red = float(worst);
    }
    // Fader y paneo de balance, con rampa por bloque: sin escalones al mover el control.
    const double g = db(c.gainDb), gl = g * std::min(1.0, 1 - c.pan), gr = g * std::min(1.0, 1 + c.pan);
    if (st.gl < 0) {
        st.gl = gl;
        st.gr = gr;
    }
    for (int i = 0; i < n; ++i) {
        const double u = double(i + 1) / n;
        s[i * 2] *= float(st.gl + (gl - st.gl) * u);
        s[i * 2 + 1] *= float(st.gr + (gr - st.gr) * u);
    }
    st.gl = gl;
    st.gr = gr;
}

bool AudioMixer::stretch(Stretch& st, const Clip& c, int rate, std::int64_t at, int n, const Pull& pull,
                         float* out) {
    const int H = rate / 50, N = 2 * H, D = rate / 90;  // ventana de 40 ms, búsqueda de ±11 ms
    const Tick step = kTicksPerSecond / rate;
    auto ideal = [&](std::int64_t k) {
        return std::int64_t(std::llround(double(c.sourceAt(std::max<Tick>(0, k * H * step))) / double(step)));
    };
    bool fresh = false;
    if (st.next != at) {
        st = {};
        st.next = at;
        st.k = at / H - 1;
        fresh = true;
    }
    std::vector<float> win(size_t(N) * 2), area(size_t(N + 2 * D) * 2), ref(size_t(H) * 2);
    std::vector<float> ma, mr;
    // La muestra x está completa cuando ya se sumaron las ventanas k con k·H <= x < k·H + N.
    while (st.k * H < at + n) {
        std::int64_t p = st.k < 0 ? ideal(0) + st.k * H : ideal(st.k);
        if (!fresh) {
            // Entre las posiciones cercanas a la ideal, la que mejor continúa lo que ya sonaba.
            if (!pull(p - D, N + 2 * D, area.data()) || !pull(st.prev + H, H, ref.data())) return false;
            const int M = H / 4;
            ma.resize(size_t(M + D / 2 + 1));
            mr.resize(size_t(M));
            auto mono = [](const std::vector<float>& v, int i) {
                return v[size_t(i) * 2] + v[size_t(i) * 2 + 1];
            };
            for (int i = 0; i < M; ++i) mr[size_t(i)] = mono(ref, i * 4);
            for (size_t i = 0; i < ma.size(); ++i) ma[i] = mono(area, int(i) * 4);
            auto score = [](double xy, double xx) { return xy / std::sqrt(xx + 1e-9); };
            int best = 0;
            double bs = -1e30;
            for (int s = 0; s <= D / 2; ++s) {
                double xy = 0, xx = 0;
                for (int i = 0; i < M; ++i) {
                    xy += double(ma[size_t(s + i)]) * double(mr[size_t(i)]);
                    xx += double(ma[size_t(s + i)]) * double(ma[size_t(s + i)]);
                }
                if (const double q = score(xy, xx); q > bs) {
                    bs = q;
                    best = s * 4;
                }
            }
            int fine = best;
            bs = -1e30;
            for (int s = std::max(0, best - 3); s <= std::min(2 * D, best + 3); ++s) {
                double xy = 0, xx = 0;
                for (int i = 0; i < H; i += 2) {
                    const double x = mono(area, s + i), y = mono(ref, i);
                    xy += x * y;
                    xx += x * x;
                }
                if (const double q = score(xy, xx); q > bs) {
                    bs = q;
                    fine = s;
                }
            }
            std::copy_n(area.begin() + fine * 2, size_t(N) * 2, win.begin());
            p += fine - D;
        } else if (!pull(p, N, win.data()))
            return false;
        const std::int64_t from = st.k * H - st.next;
        const size_t need = size_t(std::max<std::int64_t>(0, from + N)) * 2;
        if (st.acc.size() < need) st.acc.resize(need, 0.f);
        for (int i = 0; i < N; ++i) {
            if (from + i < 0) continue;
            const float w = float(.5 - .5 * std::cos(2 * std::numbers::pi * (i + .5) / N));
            const size_t o = size_t(from + i) * 2;
            st.acc[o] += win[size_t(i) * 2] * w;
            st.acc[o + 1] += win[size_t(i) * 2 + 1] * w;
        }
        st.prev = p;
        ++st.k;
        fresh = false;
    }
    std::copy_n(st.acc.begin(), size_t(n) * 2, out);
    st.acc.erase(st.acc.begin(), st.acc.begin() + n * 2);
    st.next += n;
    return true;
}
void AudioMixer::clipInto(const Project& p, const Sequence& s, const Track& t, size_t idx, std::int64_t start,
                          int n, float* acc) {
    const Clip& c = t.clips[idx];
    const int rate = s.sampleRate;
    if (!c.enabled) return;
    const Clip* nx =
        idx + 1 < t.clips.size() && t.clips[idx + 1].start == c.end() ? &t.clips[idx + 1] : nullptr;
    const Tick tail = nx ? nx->transitionIn : 0;
    const std::int64_t cs = tickToSample(c.start, rate), ce = tickToSample(c.end(), rate),
                       te = tickToSample(c.end() + tail, rate);
    const std::int64_t a = std::max(start, cs), b = std::min(start + n, te);
    if (a >= b) return;
    const int m = int(b - a);
    std::vector<float> in(size_t(m) * 2);
    auto pull = [&](std::int64_t from, int cnt, float* out) {
        if (c.source == SourceKind::Sequence) {
            auto& q = nested_[c.id];
            if (!q.mixer) {
                q.mixer = std::make_unique<AudioMixer>();
                q.mixer->depth_ = depth_ + 1;
            }
            if (depth_ < 8)
                q.mixer->mix(p, c.sourceId, from, cnt, out);
            else
                std::fill(out, out + cnt * 2, 0.f);
            return true;
        }
        auto* md = p.findMedia(c.sourceId);
        if (!md || !md->hasAudio || bad_.count(md->path)) return false;
        auto& r = readers_[{c.id, md->path}];
        try {
            if (!r) r = std::make_unique<AudioReader>(md->path, rate);
            r->read(from, cnt, out);
        } catch (const std::exception&) {
            bad_[md->path] = true;
            r.reset();
            return false;
        }
        return true;
    };
    const Tick step = kTicksPerSecond / rate;
    if (c.speed.isUnity()) {
        if (!pull(tickToSample(c.in, rate) + (a - cs), m, in.data())) return;
    } else if (c.keepPitch) {
        if (!stretch(stretch_[c.id], c, rate, a - cs, m, pull, in.data())) return;
    } else {  // varispeed: el tono sigue a la velocidad
        const double p0 = double(c.sourceAt((a - cs) * step)) / double(step),
                     p1 = double(c.sourceAt((b - cs) * step)) / double(step);
        const std::int64_t f0 = std::int64_t(std::floor(p0));
        const int cnt = int(std::ceil(p1)) - int(f0) + 3;
        std::vector<float> src(size_t(cnt) * 2);
        if (!pull(f0, cnt, src.data())) return;
        constexpr int B = 64;
        double prev = p0;  // posición exacta cada 64 muestras, lineal entre medias
        for (int i = 0; i < m; i += B) {
            const int k = std::min(B, m - i);
            const double nxp = double(c.sourceAt((a - cs + i + k) * step)) / double(step);
            for (int j = 0; j < k; ++j) {
                const double q = prev + (nxp - prev) * j / k - double(f0);
                const int iq = std::clamp(int(q), 0, cnt - 2);
                const float fr = float(q - iq);
                for (int ch = 0; ch < 2; ++ch)
                    in[size_t(i + j) * 2 + size_t(ch)] = src[size_t(iq) * 2 + size_t(ch)] * (1 - fr) +
                                                         src[size_t(iq + 1) * 2 + size_t(ch)] * fr;
            }
            prev = nxp;
        }
    }
    const double g = db(c.gainDb), gl = g * std::min(1.0, 1 - c.pan), gr = g * std::min(1.0, 1 + c.pan);
    const double fi = double(tickToSample(c.fadeIn, rate)), fo = double(tickToSample(c.fadeOut, rate)),
                 xi = double(tickToSample(c.transitionIn, rate)), xo = double(te - ce);
    for (int i = 0; i < m; ++i) {
        const double pos = double(a - cs + i), left = double(ce - a - i);
        double e = 1;
        if (pos < fi) e *= pos / fi;
        if (left < fo && left >= 0) e *= left / fo;
        if (pos < xi) e *= std::sin(std::numbers::pi / 2 * pos / xi);  // igual potencia
        if (left <= 0) e *= xo > 0 ? std::cos(std::numbers::pi / 2 * -left / xo) : 0;
        const size_t o = size_t(a - start + i) * 2;
        acc[o] += float(in[size_t(i) * 2] * gl * e);
        acc[o + 1] += float(in[size_t(i) * 2 + 1] * gr * e);
    }
}
void AudioMixer::mix(const Project& p, Id seq, std::int64_t start, int n, float* out) {
    std::fill(out, out + n * 2, 0.f);
    auto* s = p.findSequence(seq);
    if (!s || n <= 0) return;
    if (start != next_) reset();
    next_ = start + n;
    if (readers_.size() > 64) readers_.clear();
    const bool solo = std::any_of(s->tracks.begin(), s->tracks.end(),
                                  [](auto& t) { return t->kind == TrackKind::Audio && t->strip.solo; });
    std::map<Id, Meter> mt;
    std::vector<float> b(size_t(n) * 2);
    for (auto& t : s->tracks) {
        if (t->kind != TrackKind::Audio) continue;
        Meter m;
        if (t->enabled && !t->strip.mute && (!solo || t->strip.solo)) {
            std::fill(b.begin(), b.end(), 0.f);
            for (size_t i = 0; i < t->clips.size(); ++i) clipInto(p, *s, *t, i, start, n, b.data());
            process(strips_[t->id], t->strip, s->sampleRate, b.data(), n, m.reduction);
            for (int i = 0; i < n; ++i) {
                m.l = std::max(m.l, std::abs(b[size_t(i) * 2]));
                m.r = std::max(m.r, std::abs(b[size_t(i) * 2 + 1]));
            }
            for (size_t i = 0; i < b.size(); ++i) out[i] += b[i];
        }
        mt[t->id] = m;
    }
    const float mg = float(db(s->masterGainDb));
    const double ceil = db(-0.3), rel = 1 - std::exp(-1.0 / (s->sampleRate * .05));
    Meter mm;
    for (int i = 0; i < n; ++i) {
        float &l = out[i * 2], &r = out[i * 2 + 1];
        l *= mg;
        r *= mg;
        if (depth_ == 0) {
            const double pk = std::max(std::abs(l), std::abs(r));
            limiter_ += (1 - limiter_) * rel;
            if (pk * limiter_ > ceil) limiter_ = ceil / pk;
            l *= float(limiter_);
            r *= float(limiter_);
        }
        mm.l = std::max(mm.l, std::abs(l));
        mm.r = std::max(mm.r, std::abs(r));
    }
    mt[0] = mm;
    std::lock_guard lk(mm_);
    meters_ = std::move(mt);
}
}  // namespace fg
