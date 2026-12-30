#include "core/edit.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace fg {
namespace {
constexpr Tick kInf = std::numeric_limits<Tick>::max() / 4;

// Copia en escritura: clona solo la secuencia y las pistas que se tocan.
struct Tx {
    std::shared_ptr<Project> p;
    std::shared_ptr<Sequence> s;
    std::map<size_t, std::shared_ptr<Track>> open;
    Tx(const Project& src, Id seq) : p(std::make_shared<Project>(src)) {
        for (auto& q : p->sequences)
            if (q->id == seq) {
                s = std::make_shared<Sequence>(*q);
                q = s;
            }
    }
    Track& track(size_t i) {
        auto& t = open[i];
        if (!t) {
            t = std::make_shared<Track>(*s->tracks[i]);
            s->tracks[i] = t;
        }
        return *t;
    }
    int trackIndex(Id id) const {
        for (size_t i = 0; i < s->tracks.size(); ++i)
            if (s->tracks[i]->id == id) return int(i);
        return -1;
    }
    bool locate(Id clip, size_t& ti, int& ci) const {
        for (ti = 0; ti < s->tracks.size(); ++ti)
            if ((ci = s->tracks[ti]->indexOf(clip)) >= 0) return true;
        return false;
    }
    Id newId() { return p->nextId++; }
    Tick frame() const { return frameDuration(s->fps); }
    Tick snap(Tick t) const { return snapToFrame(t, s->fps); }
    EditResult done(Tick applied = 0, std::vector<Id> ids = {}) { return {p, {}, applied, std::move(ids)}; }
};
EditResult fail(std::string e) { return {nullptr, std::move(e), 0, {}}; }

void trimHead(Clip& c, Tick d) {  // d>0 recorta, d<0 extiende
    c.in = c.sourceAt(d);
    c.curveOffset += d;
    c.start += d;
    c.duration -= d;
    c.fadeIn = std::min(c.fadeIn, c.duration);
    c.transitionIn = std::min(c.transitionIn, c.duration);
}
Tick sourceLength(const Project& p, const Clip& c) {
    if (c.source == SourceKind::Title) return kInf;
    if (c.source == SourceKind::Sequence) {
        auto* s = p.findSequence(c.sourceId);
        return s ? s->duration() : 0;
    }
    auto* m = p.findMedia(c.sourceId);
    return !m ? 0 : m->isImage ? kInf : m->duration;
}
Tick floorFrame(Tick t, Tick f) { return floorDiv(t, f) * f; }
// Mayor n en [0,hi] que cumple ok(n), con ok monótona (velocidad siempre > 0, mínima 0,05x).
template <class F>
Tick maxFrames(Tick hi, F ok) {
    Tick lo = 0;
    while (lo < hi) {
        const Tick m = lo + (hi - lo + 1) / 2;
        if (ok(m))
            lo = m;
        else
            hi = m - 1;
    }
    return lo;
}
// Cuánto puede crecer la cola / la cabeza con el material disponible.
Tick tailHandle(const Project& p, const Clip& c, Tick frame) {
    const Tick len = sourceLength(p, c);
    if (len >= kInf) return kInf;
    if (c.speed.isUnity()) return std::max<Tick>(0, floorFrame(len - c.sourceAt(c.duration), frame));
    return maxFrames((len - c.in) / frame * 21 + 1,
                     [&](Tick n) { return c.sourceAt(c.duration + n * frame) <= len; }) *
           frame;
}
Tick headHandle(const Project& p, const Clip& c, Tick frame) {
    if (sourceLength(p, c) >= kInf) return c.start;
    if (c.speed.isUnity()) return std::min(c.start, floorFrame(c.in, frame));
    return maxFrames(std::min(c.start / frame, c.in / frame * 21 + 21),
                     [&](Tick n) { return c.sourceAt(-n * frame) >= 0; }) *
           frame;
}
void insertSorted(Track& t, Clip c) {
    auto it = std::upper_bound(t.clips.begin(), t.clips.end(), c.start,
                               [](Tick v, const Clip& x) { return v < x.start; });
    t.clips.insert(it, std::move(c));
}
// Vacía [a,b) en la pista: borra, recorta o parte lo que haya.
void carve(Tx& tx, Track& t, Tick a, Tick b) {
    std::vector<Clip> out;
    out.reserve(t.clips.size() + 1);
    for (auto& c : t.clips) {
        if (c.end() <= a || c.start >= b) {
            out.push_back(std::move(c));
            continue;
        }
        if (c.start < a) {
            Clip l = c;
            l.duration = a - l.start;
            l.fadeOut = 0;
            out.push_back(std::move(l));
        }
        if (c.end() > b) {
            Clip r = c;
            if (c.start < a) {
                r.id = tx.newId();
                r.linkId = 0;
            }
            r.transitionIn = 0;
            trimHead(r, b - c.start);
            out.push_back(std::move(r));
        }
    }
    t.clips = std::move(out);
}
void splitTrack(Tx& tx, Track& t, Tick at, std::map<Id, Id>& links, std::vector<Id>* ids) {
    for (size_t i = 0; i < t.clips.size(); ++i) {
        Clip& c = t.clips[i];
        if (at <= c.start || at >= c.end()) continue;
        Clip r = c;
        r.id = tx.newId();
        r.transitionIn = 0;
        r.fadeIn = 0;
        trimHead(r, at - c.start);
        if (c.linkId) {
            auto& l = links[c.linkId];
            if (!l) l = tx.newId();
            r.linkId = l;
        }
        c.duration = at - c.start;
        c.fadeOut = 0;
        if (ids) ids->push_back(r.id);
        t.clips.insert(t.clips.begin() + std::ptrdiff_t(i) + 1, std::move(r));
        return;
    }
}
void shiftFrom(Track& t, Tick from, Tick d) {
    for (auto& c : t.clips)
        if (c.start >= from) c.start += d;
}
}  // namespace

namespace edit {
std::vector<Id> withLinked(const Project& p, Id seq, const std::vector<Id>& ids) {
    std::set<Id> out(ids.begin(), ids.end()), links;
    auto* s = p.findSequence(seq);
    if (!s) return ids;
    for (auto& t : s->tracks)
        for (auto& c : t->clips)
            if (c.linkId && out.count(c.id)) links.insert(c.linkId);
    for (auto& t : s->tracks)
        for (auto& c : t->clips)
            if (c.linkId && links.count(c.linkId)) out.insert(c.id);
    return {out.begin(), out.end()};
}
bool sequenceContains(const Project& p, Id outer, Id inner) {
    if (outer == inner) return true;
    if (auto* s = p.findSequence(outer))
        for (auto& t : s->tracks)
            for (auto& c : t->clips)
                if (c.source == SourceKind::Sequence && sequenceContains(p, c.sourceId, inner)) return true;
    return false;
}
EditResult addMedia(const Project& p, MediaItem m) {
    auto q = std::make_shared<Project>(p);
    m.id = q->nextId++;
    Id id = m.id;
    q->media.push_back(std::make_shared<MediaItem>(std::move(m)));
    return {q, {}, 0, {id}};
}
EditResult replaceMedia(const Project& p, MediaItem m) {
    auto q = std::make_shared<Project>(p);
    for (auto& x : q->media)
        if (x->id == m.id) {
            x = std::make_shared<MediaItem>(std::move(m));
            return {q, {}, 0, {}};
        }
    return fail("Medio no encontrado");
}
EditResult addTrack(const Project& p, Id seq, TrackKind k) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    auto t = std::make_shared<Track>();
    t->id = tx.newId();
    t->kind = k;
    size_t n = size_t(
        std::count_if(tx.s->tracks.begin(), tx.s->tracks.end(), [&](auto& x) { return x->kind == k; }));
    t->name = (k == TrackKind::Video ? "V" : "A") + std::to_string(n + 1);
    size_t pos = k == TrackKind::Video ? n : tx.s->tracks.size();
    tx.s->tracks.insert(tx.s->tracks.begin() + std::ptrdiff_t(pos), t);
    return tx.done(0, {t->id});
}
EditResult removeTrack(const Project& p, Id seq, Id track) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    int i = tx.trackIndex(track);
    if (i < 0) return fail("Pista no encontrada");
    if (tx.s->tracks[size_t(i)]->locked) return fail("La pista está bloqueada");
    tx.s->tracks.erase(tx.s->tracks.begin() + i);
    return tx.done();
}
EditResult modifyTrack(const Project& p, Id seq, Id track, const std::function<void(Track&)>& f) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    int i = tx.trackIndex(track);
    if (i < 0) return fail("Pista no encontrada");
    f(tx.track(size_t(i)));
    return tx.done();
}
EditResult modifySequence(const Project& p, Id seq, const std::function<void(Sequence&)>& f) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    f(*tx.s);
    return tx.done();
}
EditResult place(const Project& p, Id seq, std::vector<Placement> items, PlaceMode mode) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    if (items.empty()) return fail("Nada que colocar");
    Tick a = kInf, b = 0;
    for (auto& it : items) {
        int i = tx.trackIndex(it.track);
        if (i < 0) return fail("Pista no encontrada");
        if (tx.s->tracks[size_t(i)]->locked) return fail("La pista está bloqueada");
        auto& c = it.clip;
        if (c.source == SourceKind::Sequence && sequenceContains(p, c.sourceId, seq))
            return fail("Una secuencia no puede contenerse a sí misma");
        c.start = std::max<Tick>(0, tx.snap(c.start));
        c.duration = std::max(tx.frame(), floorFrame(c.duration, tx.frame()));
        a = std::min(a, c.start);
        b = std::max(b, c.end());
    }
    if (mode ==
        PlaceMode::Insert) {  // abre hueco en todas las pistas sin bloquear: mantiene la sincronía global
        std::map<Id, Id> links;
        for (size_t i = 0; i < tx.s->tracks.size(); ++i) {
            if (tx.s->tracks[i]->locked || tx.s->tracks[i]->clips.empty() ||
                tx.s->tracks[i]->clips.back().end() <= a)
                continue;
            auto& t = tx.track(i);
            splitTrack(tx, t, a, links, nullptr);
            shiftFrom(t, a, b - a);
        }
    }
    std::vector<Id> ids;
    std::map<Id, Id> links;
    for (auto& it : items) {
        auto& t = tx.track(size_t(tx.trackIndex(it.track)));
        carve(tx, t, it.clip.start, it.clip.end());
        it.clip.id = tx.newId();
        ids.push_back(it.clip.id);
        if (it.clip.linkId) {
            auto& l = links[it.clip.linkId];
            if (!l) l = tx.newId();
            it.clip.linkId = l;
        }
        insertSorted(t, std::move(it.clip));
    }
    return tx.done(a, ids);
}
EditResult placeMedia(const Project& p, Id seq, Id media, Id vt, Id at, Tick start, PlaceMode mode, Tick in,
                      Tick duration) {
    auto* m = p.findMedia(media);
    auto* s = p.findSequence(seq);
    if (!m || !s) return fail("Medio no encontrado");
    Clip c;
    c.sourceId = media;
    c.name = m->name;
    c.start = start;
    c.in = in;
    c.linkId = 1;
    c.duration = duration ? duration : m->isImage ? 5 * kTicksPerSecond : m->duration - in;
    std::vector<Placement> v;
    if (m->hasVideo && vt) v.push_back({vt, c});
    if (m->hasAudio && at) v.push_back({at, c});
    if (v.size() == 1) v[0].clip.linkId = 0;
    return place(p, seq, std::move(v), mode);
}
EditResult split(const Project& p, Id seq, Tick at, const std::vector<Id>& only) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    at = tx.snap(at);
    std::set<Id> sel(only.begin(), only.end());
    std::map<Id, Id> links;
    std::vector<Id> ids;
    for (size_t i = 0; i < tx.s->tracks.size(); ++i) {
        auto& t = *tx.s->tracks[i];
        const Clip* c = t.clipAt(at);
        if (t.locked || !c || c->start == at || (!sel.empty() && !sel.count(c->id))) continue;
        splitTrack(tx, tx.track(i), at, links, &ids);
    }
    return ids.empty() ? fail("No hay clips que cortar en ese punto") : tx.done(at, ids);
}
EditResult remove(const Project& p, Id seq, const std::vector<Id>& clips, bool ripple) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    std::set<Id> sel(clips.begin(), clips.end());
    bool any = false;
    for (size_t i = 0; i < tx.s->tracks.size(); ++i) {
        auto& src = *tx.s->tracks[i];
        if (src.locked ||
            std::none_of(src.clips.begin(), src.clips.end(), [&](auto& c) { return sel.count(c.id); }))
            continue;
        auto& t = tx.track(i);
        std::vector<Clip> out;
        Tick gap = 0;
        any = true;
        for (auto& c : t.clips) {
            if (sel.count(c.id)) {
                gap += c.duration;
                continue;
            }
            if (ripple) c.start -= gap;
            out.push_back(std::move(c));
        }
        t.clips = std::move(out);
    }
    return any ? tx.done() : fail("Nada que borrar");
}
EditResult move(const Project& p, Id seq, const std::vector<Id>& clips, Tick delta, int td, TrackKind kind) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    std::set<Id> sel(clips.begin(), clips.end());
    delta = tx.snap(delta);
    auto valid = [&](int from, int d) {
        int j = from + d;
        return j >= 0 && j < int(tx.s->tracks.size()) &&
               tx.s->tracks[size_t(j)]->kind == tx.s->tracks[size_t(from)]->kind &&
               !tx.s->tracks[size_t(j)]->locked;
    };
    for (size_t i = 0; i < tx.s->tracks.size(); ++i)
        for (auto& c : tx.s->tracks[i]->clips)
            if (sel.count(c.id)) {
                if (tx.s->tracks[i]->locked) return fail("La pista está bloqueada");
                delta = std::max(delta, -c.start);
                if (tx.s->tracks[i]->kind == kind)
                    while (td && !valid(int(i), td)) td += td > 0 ? -1 : 1;
            }
    std::vector<std::pair<size_t, Clip>> moving;
    for (size_t i = 0; i < tx.s->tracks.size(); ++i) {
        if (std::none_of(tx.s->tracks[i]->clips.begin(), tx.s->tracks[i]->clips.end(),
                         [&](auto& c) { return sel.count(c.id); }))
            continue;
        auto& t = tx.track(i);
        for (auto it = t.clips.begin(); it != t.clips.end();) {
            if (!sel.count(it->id)) {
                ++it;
                continue;
            }
            it->start += delta;
            moving.emplace_back(size_t(int(i) + (t.kind == kind ? td : 0)), std::move(*it));
            it = t.clips.erase(it);
        }
    }
    if (moving.empty()) return fail("Nada que mover");
    for (auto& [ti, c] : moving) carve(tx, tx.track(ti), c.start, c.end());
    for (auto& [ti, c] : moving) insertSorted(tx.track(ti), std::move(c));
    return tx.done(delta);
}
EditResult trim(const Project& p, Id seq, Id clip, Edge e, Tick d, bool ripple) {
    Tx tx(p, seq);
    size_t ti;
    int ci;
    if (!tx.s || !tx.locate(clip, ti, ci)) return fail("Clip no encontrado");
    const Tick f = tx.frame();
    d = tx.snap(d);
    const Id link = tx.s->tracks[ti]->clips[size_t(ci)].linkId;
    struct Ref {
        size_t t;
        int c;
    };
    std::vector<Ref> refs;
    for (size_t i = 0; i < tx.s->tracks.size(); ++i)
        for (size_t j = 0; j < tx.s->tracks[i]->clips.size(); ++j) {
            auto& c = tx.s->tracks[i]->clips[j];
            if (c.id == clip || (link && c.linkId == link)) refs.push_back({i, int(j)});
        }
    for (auto [i, j] : refs) {  // el delta legal es la intersección de todos los enlazados
        auto& t = *tx.s->tracks[i];
        auto& c = t.clips[size_t(j)];
        if (t.locked) return fail("La pista está bloqueada");
        if (e == Edge::Tail) {
            Tick maxGrow = tailHandle(p, c, f);
            if (!ripple && size_t(j) + 1 < t.clips.size())
                maxGrow = std::min(maxGrow, t.clips[size_t(j) + 1].start - c.end());
            d = std::clamp(d, f - c.duration, std::max<Tick>(0, maxGrow));
        } else {
            Tick maxGrow = headHandle(p, c, f);
            if (ripple) {
                Clip z = c;
                z.start = kInf / 2;
                maxGrow = headHandle(p, z, f);
            } else if (j > 0)
                maxGrow = std::min(maxGrow, c.start - t.clips[size_t(j) - 1].end());
            d = std::clamp(d, -std::max<Tick>(0, maxGrow), c.duration - f);
        }
    }
    for (auto [i, j] : refs) {
        auto& t = tx.track(i);
        auto& c = t.clips[size_t(j)];
        Tick oldEnd = c.end(), oldStart = c.start;
        if (e == Edge::Tail) {
            c.duration += d;
            c.fadeOut = std::min(c.fadeOut, c.duration);
            if (ripple)
                for (size_t k = size_t(j) + 1; k < t.clips.size(); ++k)
                    if (t.clips[k].start >= oldEnd) t.clips[k].start += d;
        } else {
            trimHead(c, d);
            if (ripple) {
                c.start = oldStart;
                for (size_t k = size_t(j) + 1; k < t.clips.size(); ++k) t.clips[k].start -= d;
            }
        }
    }
    return tx.done(d);
}
EditResult roll(const Project& p, Id seq, Id right, Tick d) {
    Tx tx(p, seq);
    size_t ti;
    int ci;
    if (!tx.s || !tx.locate(right, ti, ci)) return fail("Clip no encontrado");
    const Id link = tx.s->tracks[ti]->clips[size_t(ci)].linkId;
    const Tick f = tx.frame();
    d = tx.snap(d);
    std::vector<std::pair<size_t, size_t>> cuts;
    for (size_t i = 0; i < tx.s->tracks.size(); ++i)
        for (size_t j = 1; j < tx.s->tracks[i]->clips.size(); ++j) {
            auto &r = tx.s->tracks[i]->clips[j], &l = tx.s->tracks[i]->clips[j - 1];
            if ((r.id != right && !(link && r.linkId == link)) || l.end() != r.start) continue;
            if (tx.s->tracks[i]->locked) return fail("La pista está bloqueada");
            Clip z = r;
            z.start = kInf / 2;
            d = std::clamp(d, -std::min(l.duration - f, headHandle(p, z, f)),
                           std::min(r.duration - f, tailHandle(p, l, f)));
            cuts.emplace_back(i, j);
        }
    if (cuts.empty()) return fail("Roll necesita dos clips contiguos");
    for (auto [i, j] : cuts) {
        auto& t = tx.track(i);
        t.clips[j - 1].duration += d;
        trimHead(t.clips[j], d);
    }
    return tx.done(d);
}
EditResult slip(const Project& p, Id seq, Id clip, Tick d) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    d = tx.snap(d);
    auto ids = withLinked(p, seq, {clip});
    std::vector<std::pair<size_t, int>> refs;
    for (Id id : ids) {
        size_t ti;
        int ci;
        if (!tx.locate(id, ti, ci)) return fail("Clip no encontrado");
        if (tx.s->tracks[ti]->locked) return fail("La pista está bloqueada");
        auto& c = tx.s->tracks[ti]->clips[size_t(ci)];
        const Tick len = sourceLength(p, c);
        if (len < kInf) {
            const Tick hi = std::max<Tick>(0, len - c.sourceAt(c.duration));
            d = std::clamp(d, -std::min(c.in, floorFrame(c.in, tx.frame())), floorFrame(hi, tx.frame()));
        }
        refs.emplace_back(ti, ci);
    }
    for (auto [ti, ci] : refs) tx.track(ti).clips[size_t(ci)].in += d;
    return refs.empty() ? fail("Clip no encontrado") : tx.done(d);
}
EditResult slide(const Project& p, Id seq, Id clip, Tick d) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    const Tick f = tx.frame();
    d = tx.snap(d);
    std::vector<std::pair<size_t, size_t>> refs;
    for (Id id : withLinked(p, seq, {clip})) {
        size_t ti;
        int ci;
        if (!tx.locate(id, ti, ci)) return fail("Clip no encontrado");
        auto& t = *tx.s->tracks[ti];
        if (t.locked) return fail("La pista está bloqueada");
        size_t j = size_t(ci);
        auto& c = t.clips[j];
        Tick lo = -c.start, hi = kInf;
        if (j > 0) {
            auto& l = t.clips[j - 1];
            const bool adj = l.end() == c.start;
            lo = adj ? -(l.duration - f) : l.end() - c.start;
            if (adj) hi = std::min(hi, tailHandle(p, l, f));
        }
        if (j + 1 < t.clips.size()) {
            auto& r = t.clips[j + 1];
            const bool adj = c.end() == r.start;
            hi = std::min(hi, adj ? r.duration - f : r.start - c.end());
            if (adj) {
                Clip z = r;
                z.start = kInf / 2;
                lo = std::max(lo, -headHandle(p, z, f));
            }
        }
        d = std::clamp(d, lo, hi);
        refs.emplace_back(ti, j);
    }
    for (auto [ti, j] : refs) {
        auto& t = tx.track(ti);
        auto& c = t.clips[j];
        if (j > 0 && t.clips[j - 1].end() == c.start) t.clips[j - 1].duration += d;
        if (j + 1 < t.clips.size() && c.end() == t.clips[j + 1].start) trimHead(t.clips[j + 1], d);
        c.start += d;
    }
    return refs.empty() ? fail("Clip no encontrado") : tx.done(d);
}
EditResult modifyClips(const Project& p, Id seq, const std::vector<Id>& ids,
                       const std::function<void(Clip&)>& f) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    bool any = false;
    for (Id id : ids) {
        size_t ti;
        int ci;
        if (tx.locate(id, ti, ci) && !tx.s->tracks[ti]->locked) {
            f(tx.track(ti).clips[size_t(ci)]);
            any = true;
        }
    }
    return any ? tx.done() : fail("Selecciona un clip en una pista sin bloquear");
}
namespace {
Tick keyTime(const Clip& c, Tick at) { return std::clamp<Tick>(at - c.start, 0, c.duration) + c.curveOffset; }
XfKey keyFrom(Tick at, const Transform& t) { return {at, t.x, t.y, t.scale, t.rotation, t.opacity}; }
void putKey(Clip& c, const XfKey& k, Tick frame) {
    for (auto& q : c.keys)
        if (std::abs(q.at - k.at) < frame / 2) {
            const Tick at = q.at;
            q = k;
            q.at = at;
            return;
        }
    c.keys.insert(std::upper_bound(c.keys.begin(), c.keys.end(), k.at,
                                   [](Tick t, const XfKey& q) { return t < q.at; }),
                  k);
}
Tick seqFrame(const Project& p, Id seq) {
    auto* s = p.findSequence(seq);
    return s ? frameDuration(s->fps) : kTicksPerSecond / 25;
}
}  // namespace
EditResult transform(const Project& p, Id seq, const std::vector<Id>& ids, Tick at,
                     const std::function<void(Transform&)>& f) {
    const Tick fr = seqFrame(p, seq);
    return modifyClips(p, seq, ids, [&](Clip& c) {
        if (c.keys.empty()) {
            f(c.xf);
            return;
        }
        const Tick k = keyTime(c, at);
        Transform t = c.xfAt(k - c.curveOffset);
        f(t);
        c.xf.blend = t.blend;
        putKey(c, keyFrom(k, t), fr);
    });
}
EditResult addKey(const Project& p, Id seq, const std::vector<Id>& ids, Tick at) {
    const Tick fr = seqFrame(p, seq);
    return modifyClips(p, seq, ids, [&](Clip& c) {
        const Tick k = keyTime(c, at);
        putKey(c, keyFrom(k, c.xfAt(k - c.curveOffset)), fr);
    });
}
EditResult removeKey(const Project& p, Id seq, const std::vector<Id>& ids, Tick at) {
    return modifyClips(p, seq, ids, [&](Clip& c) {
        if (c.keys.empty()) return;
        const Tick k = keyTime(c, at);
        auto it = std::min_element(c.keys.begin(), c.keys.end(), [&](const XfKey& a, const XfKey& b) {
            return std::abs(a.at - k) < std::abs(b.at - k);
        });
        if (c.keys.size() == 1) {  // sin puntos queda fijo donde estaba
            const auto b = c.xf.blend;
            c.xf = {it->x, it->y, it->scale, it->rotation, it->opacity, b};
        }
        c.keys.erase(it);
    });
}
EditResult setSpeed(const Project& p, Id seq, Id clip, std::vector<std::pair<double, double>> keys,
                    bool ripple) {
    Tx tx(p, seq);
    size_t t0;
    int c0;
    if (!tx.s || !tx.locate(clip, t0, c0)) return fail("Clip no encontrado");
    if (keys.empty()) keys = {{0, 1}};
    std::sort(keys.begin(), keys.end());
    SpeedCurve unit;  // curva normalizada: 1e9 ticks = todo el clip
    for (auto& [u, v] : keys)
        unit.keys.push_back({Tick(std::clamp(u, 0.0, 1.0) * 1e9), std::clamp(v, 0.05, 20.0)});
    const double mean = unit.integral(1e9) / 1e9;
    Tick applied = 0;
    for (Id id : withLinked(p, seq, {clip})) {
        size_t ti;
        int ci;
        if (!tx.locate(id, ti, ci)) continue;
        if (tx.s->tracks[ti]->locked) return fail("La pista está bloqueada");
        auto& t = tx.track(ti);
        auto& c = t.clips[size_t(ci)];
        if (c.source == SourceKind::Title) return fail("Un título no tiene velocidad");
        const Tick used = c.sourceAt(c.duration) - c.in, oldEnd = c.end();
        const double raw = double(used) / mean;
        if (raw < double(tx.frame())) return fail("El clip quedaría por debajo de un fotograma");
        Tick dur = std::max(tx.frame(), snapToFrame(Tick(std::llround(raw)), tx.s->fps));
        if (dur > Tick(raw) + 1) dur = std::max(tx.frame(), dur - tx.frame());  // nunca pasa del material
        if (!ripple && size_t(ci) + 1 < t.clips.size())
            dur = std::min(dur, t.clips[size_t(ci) + 1].start - c.start);
        for (auto& k : c.keys)  // la animación se estira con el clip
            k.at = Tick(std::llround(double(k.at - c.curveOffset) * double(dur) / double(c.duration)));
        c.speed.keys.clear();
        c.curveOffset = 0;
        for (auto& k : unit.keys)
            c.speed.keys.push_back({Tick(std::llround(double(k.at) / 1e9 * raw)), k.speed});
        if (c.speed.isUnity()) c.speed.keys.clear();
        c.duration = dur;
        c.fadeIn = std::min(c.fadeIn, dur);
        c.fadeOut = std::min(c.fadeOut, dur);
        applied = c.end() - oldEnd;
        if (ripple)
            for (size_t k = size_t(ci) + 1; k < t.clips.size(); ++k) t.clips[k].start += applied;
    }
    return tx.done(applied);
}
EditResult setTransition(const Project& p, Id seq, Id clip, Tick dur) {
    Tx tx(p, seq);
    size_t ti;
    int ci;
    if (!tx.s || !tx.locate(clip, ti, ci)) return fail("Clip no encontrado");
    if (tx.s->tracks[ti]->locked) return fail("La pista está bloqueada");
    auto& c = tx.track(ti).clips[size_t(ci)];
    c.transitionIn = std::clamp<Tick>(tx.snap(dur), 0, c.duration);
    return tx.done(c.transitionIn);
}
EditResult nest(const Project& p, Id seq, const std::vector<Id>& clips) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    std::set<Id> sel(clips.begin(), clips.end());
    Tick a = kInf, b = 0;
    int vTrack = -1, aTrack = -1;
    auto inner = std::make_shared<Sequence>();
    inner->fps = tx.s->fps;
    inner->width = tx.s->width;
    inner->height = tx.s->height;
    inner->sampleRate = tx.s->sampleRate;
    inner->id = tx.newId();
    inner->name = "Anidada " + std::to_string(p.sequences.size());
    for (size_t i = 0; i < tx.s->tracks.size(); ++i)
        for (auto& c : tx.s->tracks[i]->clips)
            if (sel.count(c.id)) {
                if (tx.s->tracks[i]->locked) return fail("La pista está bloqueada");
                a = std::min(a, c.start);
                b = std::max(b, c.end());
                int& first = tx.s->tracks[i]->kind == TrackKind::Video ? vTrack : aTrack;
                if (first < 0) first = int(i);
            }
    if (b == 0) return fail("Selecciona los clips que quieres anidar");
    for (size_t i = 0; i < tx.s->tracks.size(); ++i) {
        auto t = std::make_shared<Track>(*tx.s->tracks[i]);
        t->id = tx.newId();
        t->clips.clear();
        t->strip = {};
        t->locked = false;
        t->enabled = true;
        std::vector<Clip> keep;
        bool hit = false;
        for (auto c : tx.s->tracks[i]->clips) {
            if (sel.count(c.id)) {
                c.start -= a;
                t->clips.push_back(c);
                hit = true;
            } else
                keep.push_back(c);
        }
        if (hit) tx.track(i).clips = std::move(keep);
        inner->tracks.push_back(t);
    }
    Clip n;
    n.source = SourceKind::Sequence;
    n.sourceId = inner->id;
    n.name = inner->name;
    n.start = a;
    n.duration = b - a;
    n.linkId = vTrack >= 0 && aTrack >= 0 ? tx.newId() : 0;
    std::vector<Id> ids;
    for (int i : {vTrack, aTrack})
        if (i >= 0) {
            n.id = tx.newId();
            ids.push_back(n.id);
            auto& t = tx.track(size_t(i));
            carve(tx, t, a, b);
            insertSorted(t, n);
        }
    tx.p->sequences.push_back(inner);
    return tx.done(0, ids);
}
EditResult addMarker(const Project& p, Id seq, Marker m) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    m.id = tx.newId();
    m.at = tx.snap(m.at);
    Id id = m.id;
    tx.s->markers.push_back(std::move(m));
    std::sort(tx.s->markers.begin(), tx.s->markers.end(), [](auto& x, auto& y) { return x.at < y.at; });
    return tx.done(0, {id});
}
EditResult removeMarker(const Project& p, Id seq, Id id) {
    Tx tx(p, seq);
    if (!tx.s) return fail("Secuencia no encontrada");
    std::erase_if(tx.s->markers, [&](auto& m) { return m.id == id; });
    return tx.done();
}
}  // namespace edit

void History::push(std::string label, ProjectPtr p) {
    items_.resize(pos_ + 1);
    if (saved_ > pos_) saved_ = size_t(-1);
    items_.emplace_back(std::move(label), std::move(p));
    ++pos_;
    if (items_.size() > 500) {
        items_.erase(items_.begin() + 1);
        --pos_;
        if (saved_ != size_t(-1) && saved_ > 0) --saved_;
    }
}
}  // namespace fg
