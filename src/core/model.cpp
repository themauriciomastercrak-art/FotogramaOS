#include "core/model.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace fg {
Tick fromSeconds(double s) { return Tick(std::llround(s * double(kTicksPerSecond))); }

std::string timecode(Tick t, Rational fps) {
    const bool neg = t < 0;
    std::int64_t f = tickToFrame(neg ? -t : t, fps);
    const int nominal = int(std::lround(fps.value()));
    const bool drop = fps.den == 1001 && (nominal == 30 || nominal == 60);
    if (drop) {
        const int d = nominal / 15;  // 2 o 4 números saltados por minuto
        const std::int64_t perMin = nominal * 60 - d, per10 = perMin * 10 + d;
        const std::int64_t tens = f / per10, rest = f % per10;
        f += d * 9 * tens + (rest >= d ? d * ((rest - d) / perMin) : 0);
    }
    char b[48];
    std::snprintf(b, sizeof b, "%s%02d:%02d:%02d%c%02d", neg ? "-" : "", int(f / (3600LL * nominal)),
                  int(f / (60 * nominal) % 60), int(f / nominal % 60), drop ? ';' : ':', int(f % nominal));
    return b;
}

double SpeedCurve::speedAt(double t) const {
    if (keys.empty()) return 1;
    if (t <= double(keys.front().at)) return keys.front().speed;
    for (size_t i = 1; i < keys.size(); ++i)
        if (t < double(keys[i].at)) {
            const auto &a = keys[i - 1], &b = keys[i];
            return a.speed + (b.speed - a.speed) * (t - double(a.at)) / double(b.at - a.at);
        }
    return keys.back().speed;
}
double SpeedCurve::integral(double t) const {
    if (keys.empty()) return t;
    // F(t) = ∫ desde la primera clave; después se resta F(0).
    auto F = [&](double x) {
        double acc = 0;
        if (x <= double(keys.front().at)) return (x - double(keys.front().at)) * keys.front().speed;
        for (size_t i = 1; i < keys.size(); ++i) {
            const auto &a = keys[i - 1], &b = keys[i];
            const double end = std::min(x, double(b.at)), d = end - double(a.at);
            acc += d * (a.speed + speedAt(end)) * 0.5;
            if (x <= double(b.at)) return acc;
        }
        return acc + (x - double(keys.back().at)) * keys.back().speed;
    };
    return F(t) - F(0);
}
bool SpeedCurve::isUnity() const {
    return std::all_of(keys.begin(), keys.end(), [](const SpeedKey& k) { return k.speed == 1.0; });
}
Transform Clip::xfAt(Tick local) const {
    Transform t = xf;
    if (keys.empty()) return t;
    const Tick at = local + curveOffset;
    auto set = [&](const XfKey& a, const XfKey& b, double u) {
        t.x = a.x + (b.x - a.x) * u;
        t.y = a.y + (b.y - a.y) * u;
        t.scale = a.scale + (b.scale - a.scale) * u;
        t.rotation = a.rotation + (b.rotation - a.rotation) * u;
        t.opacity = a.opacity + (b.opacity - a.opacity) * u;
    };
    if (at <= keys.front().at || keys.size() == 1)
        set(keys.front(), keys.front(), 0);
    else if (at >= keys.back().at)
        set(keys.back(), keys.back(), 0);
    else {
        size_t i = 1;
        while (keys[i].at < at) ++i;
        const double u = double(at - keys[i - 1].at) / double(std::max<Tick>(1, keys[i].at - keys[i - 1].at));
        set(keys[i - 1], keys[i], u * u * (3 - 2 * u));  // arranca y frena con suavidad
    }
    return t;
}
Tick Clip::sourceAt(Tick local) const {
    if (speed.isUnity()) return in + local;
    return in + Tick(std::llround(speed.integral(double(curveOffset + local)) -
                                  speed.integral(double(curveOffset))));
}

const Clip* Track::clipAt(Tick t) const {
    auto it =
        std::upper_bound(clips.begin(), clips.end(), t, [](Tick v, const Clip& c) { return v < c.start; });
    if (it == clips.begin()) return nullptr;
    --it;
    return t < it->end() ? &*it : nullptr;
}
int Track::indexOf(Id id) const {
    for (size_t i = 0; i < clips.size(); ++i)
        if (clips[i].id == id) return int(i);
    return -1;
}
Tick Sequence::duration() const {
    Tick d = 0;
    for (auto& t : tracks)
        if (!t->clips.empty()) d = std::max(d, t->clips.back().end());
    return d;
}
const MediaItem* Project::findMedia(Id id) const {
    for (auto& m : media)
        if (m->id == id) return m.get();
    return nullptr;
}
const Sequence* Project::findSequence(Id id) const {
    for (auto& s : sequences)
        if (s->id == id) return s.get();
    return nullptr;
}
const Clip* Project::findClip(Id seq, Id clip, const Track** out) const {
    if (auto* s = findSequence(seq))
        for (auto& t : s->tracks)
            if (int i = t->indexOf(clip); i >= 0) {
                if (out) *out = t.get();
                return &t->clips[size_t(i)];
            }
    return nullptr;
}
ProjectPtr newProject(Rational fps, int w, int h) {
    auto p = std::make_shared<Project>();
    auto s = std::make_shared<Sequence>();
    s->id = p->nextId++;
    s->name = "Secuencia 1";
    s->fps = fps;
    s->width = w;
    s->height = h;
    for (int i = 0; i < 6; ++i) {
        auto t = std::make_shared<Track>();
        t->id = p->nextId++;
        t->kind = i < 3 ? TrackKind::Video : TrackKind::Audio;
        t->name = (i < 3 ? "V" : "A") + std::to_string(i % 3 + 1);
        s->tracks.push_back(t);
    }
    p->activeSequence = s->id;
    p->sequences.push_back(s);
    return p;
}
}  // namespace fg
