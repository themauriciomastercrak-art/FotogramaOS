#include "check.h"
#include "core/edit.h"
#include "core/project_io.h"
#include <random>
using namespace fg;
namespace {
constexpr Tick S = kTicksPerSecond;
const Rational F25{25, 1};
const Tick FR = frameDuration(F25);
struct Fx {  // V1: A[0,4) B[4,8) C[10,14) con audio enlazado en A1. Material de 20 s, entrada en 5 s.
    ProjectPtr p;
    Id seq, v1, v2, a1;
    std::vector<Id> v, a;
    Fx() {
        p = newProject();
        MediaItem m;
        m.path = "m";
        m.name = "m";
        m.duration = 20 * S;
        m.hasVideo = m.hasAudio = true;
        m.width = 1920;
        m.height = 1080;
        p = edit::addMedia(*p, m).project;
        seq = p->activeSequence;
        auto* s = p->active();
        v1 = s->tracks[0]->id;
        v2 = s->tracks[1]->id;
        a1 = s->tracks[3]->id;
        for (Tick at : {0, 4, 10}) {
            auto r = edit::placeMedia(*p, seq, p->media[0]->id, v1, a1, at * S, PlaceMode::Overwrite, 5 * S,
                                      4 * S);
            p = r.project;
            v.push_back(r.ids[0]);
            a.push_back(r.ids[1]);
        }
    }
    const Clip& c(Id id) const { return *p->findClip(seq, id); }
    bool ap(const EditResult& r) {
        CHECK(bool(r));
        if (r) p = r.project;
        return bool(r);
    }
};
// Invariantes que toda operación debe respetar.
void invariants(const Project& p) {
    for (auto& s : p.sequences)
        for (auto& t : s->tracks) {
            Tick end = 0;
            for (auto& c : t->clips) {
                CHECK(c.start >= end);
                CHECK(c.duration >= frameDuration(s->fps));
                CHECK_EQ(c.start % frameDuration(s->fps), 0);
                CHECK_EQ(c.duration % frameDuration(s->fps), 0);
                end = c.end();
                if (c.source == SourceKind::Media) {
                    auto* m = p.findMedia(c.sourceId);
                    CHECK(c.in >= 0);
                    CHECK(c.sourceAt(c.duration) <= m->duration + 2);
                }
            }
        }
}
}  // namespace
TEST("tiempo: ticks exactos en todos los fps y frecuencias") {
    for (Rational r : {Rational{24000, 1001},
                       {24, 1},
                       {25, 1},
                       {30000, 1001},
                       {30, 1},
                       {50, 1},
                       {60000, 1001},
                       {60, 1},
                       {120, 1}}) {
        CHECK_EQ(frameDuration(r) * r.num, kTicksPerSecond * r.den);
        CHECK_EQ(tickToFrame(frameToTick(1234567, r), r), 1234567);
    }
    for (int r : {44100, 48000, 96000}) CHECK_EQ(kTicksPerSecond % r, 0);
    CHECK_EQ(tickToFrame(-1, F25), -1);
    CHECK_EQ(snapToFrame(FR * 3 + FR / 2 - 1, F25), FR * 3);
}
TEST("código de tiempo: drop-frame") {
    const Rational df{30000, 1001};
    auto tc = [&](std::int64_t f) { return timecode(frameToTick(f, df), df); };
    CHECK(tc(1799) == "00:00:59;29");
    CHECK(tc(1800) == "00:01:00;02");
    CHECK(tc(17982) == "00:10:00;00");
    CHECK(tc(107892) == "01:00:00;00");
    CHECK(timecode(90 * S, F25) == "00:01:30:00");
}
TEST("cortar: mitades contiguas, fuente continua y audio enlazado") {
    Fx f;
    auto r = edit::split(*f.p, f.seq, 2 * S);
    f.ap(r);
    CHECK_EQ(r.ids.size(), 2u);
    auto &l = f.c(f.v[0]), &q = f.c(r.ids[0]);
    CHECK_EQ(l.end(), q.start);
    CHECK_EQ(q.in, 7 * S);
    CHECK(q.linkId != l.linkId && q.linkId == f.c(r.ids[1]).linkId);
    invariants(*f.p);
    CHECK(!edit::split(*f.p, f.seq, 9 * S));
}
TEST("borrar con ripple cierra hueco en vídeo y audio") {
    Fx f;
    f.ap(edit::remove(*f.p, f.seq, {f.v[0], f.a[0]}, true));
    CHECK_EQ(f.c(f.v[1]).start, 0);
    CHECK_EQ(f.c(f.v[2]).start, 6 * S);
    CHECK_EQ(f.c(f.a[1]).start, 0);
}
TEST("trim: normal, ripple y límites de material") {
    Fx f;
    auto r = edit::trim(*f.p, f.seq, f.v[2], Edge::Tail, 100 * S, false);
    CHECK_EQ(r.applied, 11 * S);
    r = edit::trim(*f.p, f.seq, f.v[0], Edge::Tail, S, false);
    CHECK_EQ(r.applied, 0);
    r = edit::trim(*f.p, f.seq, f.v[0], Edge::Tail, S, true);
    f.ap(r);
    CHECK_EQ(f.c(f.v[1]).start, 5 * S);
    CHECK_EQ(f.c(f.a[2]).start, 11 * S);
    r = edit::trim(*f.p, f.seq, f.v[0], Edge::Head, 2 * S, true);
    f.ap(r);
    CHECK_EQ(f.c(f.v[0]).start, 0);
    CHECK_EQ(f.c(f.v[0]).in, 7 * S);
    CHECK_EQ(f.c(f.v[1]).start, 3 * S);
    r = edit::trim(*f.p, f.seq, f.v[1], Edge::Head, -100 * S, true);
    CHECK_EQ(r.applied, -5 * S);
    invariants(*r.project);
}
TEST("roll mueve el corte sin cambiar la duración total") {
    Fx f;
    auto r = edit::roll(*f.p, f.seq, f.v[1], S);
    f.ap(r);
    CHECK_EQ(f.c(f.v[0]).duration, 5 * S);
    CHECK_EQ(f.c(f.v[1]).start, 5 * S);
    CHECK_EQ(f.c(f.v[1]).in, 6 * S);
    CHECK_EQ(f.c(f.v[1]).end(), 8 * S);
    CHECK_EQ(f.c(f.a[1]).start, 5 * S);
    CHECK(!edit::roll(*f.p, f.seq, f.v[2], S));
}
TEST("slip cambia solo el material") {
    Fx f;
    auto r = edit::slip(*f.p, f.seq, f.v[0], -100 * S);
    CHECK_EQ(r.applied, -5 * S);
    f.ap(edit::slip(*f.p, f.seq, f.v[0], 2 * S));
    CHECK_EQ(f.c(f.v[0]).in, 7 * S);
    CHECK_EQ(f.c(f.v[0]).start, 0);
    CHECK_EQ(f.c(f.a[0]).in, 7 * S);
}
TEST("slide compensa en los vecinos") {
    Fx f;
    f.ap(edit::slide(*f.p, f.seq, f.v[1], S));
    CHECK_EQ(f.c(f.v[0]).duration, 5 * S);
    CHECK_EQ(f.c(f.v[1]).start, 5 * S);
    CHECK_EQ(f.c(f.v[1]).in, 5 * S);
    CHECK_EQ(f.c(f.v[2]).start, 10 * S);
    auto r = edit::slide(*f.p, f.seq, f.v[1], 50 * S);
    CHECK_EQ(r.applied, S);
    invariants(*f.p);
}
TEST("mover sobrescribe y cambia de pista; insertar abre hueco") {
    Fx f;
    auto r = edit::move(*f.p, f.seq, {f.v[0], f.a[0]}, 5 * S, 0, TrackKind::Video);
    f.ap(r);
    CHECK_EQ(f.c(f.v[1]).duration, S);
    invariants(*f.p);
    Fx g;
    g.ap(edit::move(*g.p, g.seq, {g.v[0]}, 0, 9, TrackKind::Video));
    const Track* t;
    g.p->findClip(g.seq, g.v[0], &t);
    CHECK(t->name == "V3");
    Fx h;
    auto q = edit::placeMedia(*h.p, h.seq, h.p->media[0]->id, h.v2, 0, 2 * S, PlaceMode::Insert, 0, 3 * S);
    h.ap(q);
    CHECK_EQ(h.c(h.v[1]).start, 7 * S);
    CHECK_EQ(h.c(h.a[2]).start, 13 * S);
    CHECK_EQ(h.c(h.v[0]).duration, 2 * S);
    invariants(*h.p);
}
TEST("rampa: conserva el material, es monótona y sobrevive al corte") {
    Fx f;
    auto r = edit::setSpeed(*f.p, f.seq, f.v[0], {{0, .5}, {1, 2}}, true);
    f.ap(r);
    auto c = f.c(f.v[0]);
    CHECK_NEAR(toSeconds(c.duration), 4 / 1.25, .041);
    CHECK_NEAR(toSeconds(c.sourceAt(c.duration)), 9, .1);
    CHECK_EQ(f.c(f.v[1]).start, c.end());
    Tick prev = -1;
    for (Tick t = 0; t < c.duration; t += FR) {
        CHECK(c.sourceAt(t) > prev);
        prev = c.sourceAt(t);
    }
    const Tick cut = 30 * FR;
    auto s = edit::split(*f.p, f.seq, cut);
    f.ap(s);
    auto& q = f.c(s.ids[0]);
    for (int k : {0, 5, 20}) CHECK_NEAR(q.sourceAt(k * FR), c.sourceAt(cut + k * FR), 2);
    invariants(*f.p);
}
TEST("anidar y evitar ciclos") {
    Fx f;
    auto r = edit::nest(*f.p, f.seq, {f.v[0], f.a[0], f.v[1], f.a[1]});
    f.ap(r);
    CHECK_EQ(f.p->sequences.size(), 2u);
    CHECK_EQ(f.c(r.ids[0]).duration, 8 * S);
    Clip c;
    c.source = SourceKind::Sequence;
    c.sourceId = f.seq;
    c.duration = S;
    CHECK(!edit::place(*f.p, f.p->sequences[1]->id, {{f.p->sequences[1]->tracks[0]->id, c}},
                       PlaceMode::Overwrite));
}
TEST("pista bloqueada: ninguna operación la toca") {
    Fx f;
    f.ap(edit::modifyTrack(*f.p, f.seq, f.v1, [](Track& t) { t.locked = true; }));
    CHECK(!edit::trim(*f.p, f.seq, f.v[0], Edge::Tail, -S, false));
    CHECK(!edit::move(*f.p, f.seq, {f.v[0]}, S, 0, TrackKind::Video));
    CHECK(!edit::slide(*f.p, f.seq, f.v[1], S));
}
TEST("snapshots: comparten pistas no tocadas; deshacer es exacto") {
    Fx f;
    History h(f.p);
    auto r = edit::modifyClips(*f.p, f.seq, {f.v[0]}, [](Clip& c) { c.xf.scale = 2; });
    CHECK(r.project->active()->tracks[1] == f.p->active()->tracks[1]);
    CHECK(r.project->active()->tracks[0] != f.p->active()->tracks[0]);
    h.push("escala", r.project);
    CHECK(h.dirty());
    h.undo();
    CHECK(h.current() == f.p);
    CHECK(!h.dirty());
    h.redo();
    CHECK(h.current() == r.project);
}
TEST("proyecto: ida y vuelta idéntica y errores claros") {
    Fx f;
    f.ap(edit::setSpeed(*f.p, f.seq, f.v[0], {{0, .5}, {1, 2}}, true));
    f.ap(edit::addMarker(*f.p, f.seq, {0, S, 0, "ñandú", "#fff"}));
    f.ap(edit::modifyClips(*f.p, f.seq, {f.v[1]}, [](Clip& c) { c.grade.gain[1] = 1.25; }));
    const auto a = serialize(*f.p);
    CHECK(serialize(*deserialize(a)) == a);
    for (auto bad : {"{", "{}", "{\"format\":\"fotograma\",\"version\":9}"}) {
        bool t = false;
        try {
            deserialize(bad);
        } catch (const std::runtime_error&) {
            t = true;
        }
        CHECK(t);
    }
}
TEST("aleatorio: 20.000 operaciones mantienen los invariantes") {
    std::mt19937 g(7);
    Fx f;
    auto R = [&](int n) { return int(g() % unsigned(n)); };
    auto D = [&] { return Tick(R(400) - 200) * FR; };
    const int before = failures();
    int ok = 0;
    for (int i = 0; i < 20000 && failures() == before; ++i) {
        std::vector<Id> ids;
        for (auto& t : f.p->active()->tracks)
            for (auto& c : t->clips) ids.push_back(c.id);
        if (ids.size() < 4) {
            f = Fx{};
            continue;
        }
        const Id c = ids[size_t(R(int(ids.size())))];
        const auto L = edit::withLinked(*f.p, f.seq, {c});
        EditResult r;
        switch (R(10)) {
            case 0:
                r = edit::split(*f.p, f.seq, Tick(R(500)) * FR);
                break;
            case 1:
                r = edit::remove(*f.p, f.seq, L, R(2));
                break;
            case 2:
                r = edit::move(*f.p, f.seq, L, D(), R(5) - 2, R(2) ? TrackKind::Video : TrackKind::Audio);
                break;
            case 3:
                r = edit::trim(*f.p, f.seq, c, R(2) ? Edge::Head : Edge::Tail, D(), R(2));
                break;
            case 4:
                r = edit::roll(*f.p, f.seq, c, D());
                break;
            case 5:
                r = edit::slip(*f.p, f.seq, c, D());
                break;
            case 6:
                r = edit::slide(*f.p, f.seq, c, D());
                break;
            case 7:
                r = edit::setSpeed(*f.p, f.seq, c,
                                   {{0, .25 + R(8) * .25}, {.5, .25 + R(8) * .25}, {1, .25 + R(8) * .25}},
                                   R(2));
                break;
            default:
                r = edit::placeMedia(*f.p, f.seq, f.p->media[0]->id, f.v1, f.a1, Tick(R(400)) * FR,
                                     R(2) ? PlaceMode::Insert : PlaceMode::Overwrite, Tick(R(100)) * FR,
                                     Tick(1 + R(100)) * FR);
        }
        if (r) {
            ++ok;
            f.p = r.project;
            invariants(*f.p);
            if (failures() != before) std::printf("    paso %d\n", i);
        }
        if (ids.size() > 80) f = Fx{};
    }
    CHECK(ok > 8000);
}
