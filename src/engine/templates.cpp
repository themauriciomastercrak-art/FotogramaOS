#include "engine/templates.h"
#include <algorithm>
#include <cmath>
#include <map>
namespace fg {
const std::vector<Template>& templateCatalog() {
    static const std::vector<Template> v = {
        {"ritmo",
         "Ritmo rápido",
         "Cortes de medio segundo con golpes de zoom",
         "vivido",
         .8,
         {{.8, "", "pulse"},
          {.5, "zoom", "", .2},
          {.5, "push_left", "", .2},
          {.5, "flash", "pulse", .2},
          {.5, "push_up", "", .2},
          {.5, "zoom", "", .2},
          {.5, "glitch", "", .25},
          {.5, "push_right", "", .2},
          {.5, "flash", "pulse", .2},
          {1.4, "zoom", "zoom_in", .2}},
         {{0, 1, "¡VAMOS!", "pop", 0, .085, "#ffffff", "", true}}},
        {"viaje",
         "Diario de viaje",
         "Paisajes con movimiento suave y destino al inicio",
         "verano",
         .75,
         {{2.6, "", "zoom_in"},
          {2, "whip", "pan", .35},
          {2, "push_left", "zoom_out", .4},
          {2, "whip", "pan", .35},
          {2, "circle", "zoom_in", .5},
          {2.6, "whip", "zoom_out", .35}},
         {{0, 1, "MI DESTINO", "slide_up", -.04, .075},
          {0, 1, "Verano 2026", "fade", .04, .032},
          {5, 1, "Continuará…", "typewriter", 0, .045}}},
        {"recuerdos",
         "Recuerdos",
         "Fundidos lentos con aire de película antigua",
         "carrete",
         1,
         {{3, "", "zoom_in"},
          {3, "dissolve", "zoom_out", .9},
          {3, "dissolve", "zoom_in", .9},
          {3, "blur", "zoom_out", .8},
          {3.5, "dissolve", "zoom_in", .9}},
         {{0, 1, "Aquellos días", "fade", 0, .06}, {4, 1, "Gracias por estar", "fade", .3, .036}}},
        {"antes",
         "Antes y después",
         "Dos tomas enfrentadas con cortina",
         "",
         1,
         {{2.5, "", "zoom_in"}, {3.5, "wipe", "", .8}},
         {{0, 1, "ANTES", "pop", -.34, .05, "#ffffff", "#1c1d21"},
          {1, 1, "DESPUÉS", "pop", -.34, .05, "#1c1205", "#ffb03a"}}},
        {"top3",
         "Top 3",
         "Cuenta atrás con número grande",
         "cine",
         .6,
         {{1.6, "", "blur"},
          {2.4, "push_up", "zoom_in", .3},
          {2.4, "push_up", "zoom_in", .3},
          {2.8, "flash", "pulse", .35}},
         {{0, 1, "MI TOP 3", "pop", 0, .08, "#ffffff", "", true},
          {1, 1, "3", "pop", -.3, .16, "#ffb03a", "", true},
          {2, 1, "2", "pop", -.3, .16, "#ffb03a", "", true},
          {3, 1, "1", "pop", -.3, .16, "#ffb03a", "", true},
          {1, 1, "Escribe aquí", "slide_up", .3, .035, "#ffffff", "#1c1d21"},
          {2, 1, "Escribe aquí", "slide_up", .3, .035, "#ffffff", "#1c1d21"},
          {3, 1, "Escribe aquí", "slide_up", .3, .035, "#ffffff", "#1c1d21"}}},
        {"producto",
         "Presenta tu producto",
         "Detalle, ventajas y llamada final",
         "porcelana",
         .6,
         {{2, "", "zoom_in"},
          {1.6, "push_left", "zoom_out", .35},
          {1.6, "push_left", "zoom_in", .35},
          {1.6, "push_left", "zoom_out", .35},
          {2.4, "circle", "zoom_in", .5}},
         {{0, 1, "Nombre del producto", "slide_up", -.3, .05},
          {1, 1, "Ventaja uno", "slide_up", .3, .038, "#1c1d21", "#ffffff"},
          {2, 1, "Ventaja dos", "slide_up", .3, .038, "#1c1d21", "#ffffff"},
          {3, 1, "Ventaja tres", "slide_up", .3, .038, "#1c1d21", "#ffffff"},
          {4, 1, "Consíguelo hoy", "bounce", .28, .05, "#1c1205", "#ffb03a"}}},
        {"pasos",
         "Tutorial en 3 pasos",
         "Cada paso con su rótulo",
         "",
         1,
         {{1.8, "", "zoom_in"}, {3, "wipe", "", .4}, {3, "wipe", "", .4}, {3, "wipe", "", .4}},
         {{0, 1, "Cómo hacerlo\nen 3 pasos", "pop", 0, .06, "#ffffff", "", true},
          {1, 1, "Paso 1", "slide_up", -.36, .042, "#1c1205", "#ffb03a"},
          {2, 1, "Paso 2", "slide_up", -.36, .042, "#1c1205", "#ffb03a"},
          {3, 1, "Paso 3", "slide_up", -.36, .042, "#1c1205", "#ffb03a"}}},
        {"midia",
         "Un día conmigo",
         "Videodiario con horas en pantalla",
         "durazno",
         .8,
         {{2, "", "zoom_in"},
          {1.8, "push_up", "", .3},
          {1.8, "push_up", "", .3},
          {1.8, "push_up", "", .3},
          {2.2, "push_up", "zoom_out", .3}},
         {{0, 1, "Un día conmigo", "typewriter", 0, .055},
          {1, 1, "08:00", "pop", -.36, .045, "#ffffff", "#1c1d21"},
          {2, 1, "13:30", "pop", -.36, .045, "#ffffff", "#1c1d21"},
          {3, 1, "18:00", "pop", -.36, .045, "#ffffff", "#1c1d21"},
          {4, 1, "22:15", "pop", -.36, .045, "#ffffff", "#1c1d21"}}},
        {"fiesta",
         "Fiesta",
         "Destellos, latidos y color",
         "neon",
         .7,
         {{1.5, "", "pulse"},
          {.8, "flash", "shake", .25},
          {.8, "diamond", "pulse", .3},
          {.8, "spin", "", .35},
          {.8, "flash", "shake", .25},
          {.8, "circle", "pulse", .3},
          {2, "flash", "zoom_in", .3}},
         {{0, 1, "¡FELICIDADES!", "bounce", 0, .07, "#ffffff", "", true}}},
        {"retro",
         "Cinta VHS",
         "Textura de videocámara y cortes digitales",
         "cinta",
         1,
         {{2, "", "vhs"},
          {1.5, "glitch", "vhs", .4},
          {1.5, "glitch", "vhs", .4},
          {1.5, "glitch", "vhs", .4},
          {2.2, "glitch", "vhs", .4}},
         {{0, 5, "REC", "typewriter", -.42, .032, "#ff5a4d"}, {0, 1, "1998", "typewriter", .36, .05}}},
        {"cinebn",
         "Corto en blanco y negro",
         "Planos largos, fundidos a negro y créditos",
         "bn_duro",
         .85,
         {{3, "", "zoom_in"},
          {3, "black", "pan", 1},
          {3, "black", "zoom_out", 1},
          {3.5, "black", "zoom_in", 1}},
         {{0, 1, "Título del corto", "fade", 0, .055}, {3, 1, "Fin", "fade", 0, .07}}},
        {"galeria",
         "Galería de fotos",
         "Para fotos: mosaico, reloj y persianas",
         "",
         1,
         {{2, "", "zoom_in"},
          {2, "tiles", "zoom_out", .6},
          {2, "clock", "zoom_in", .6},
          {2, "blinds", "zoom_out", .6},
          {2, "diamond", "zoom_in", .6},
          {2.4, "circle", "zoom_out", .6}},
         {{0, 1, "Mi álbum", "slide_up", .32, .05, "#ffffff", "#1c1d21"}}},
    };
    return v;
}

EditResult applyTemplate(const Project& src, const Template& t, const std::vector<Id>& media, int width,
                         int height, const std::vector<Tick>& beats) {
    std::vector<const MediaItem*> pics, music;
    for (Id id : media)
        if (auto* m = src.findMedia(id)) (m->hasVideo ? pics : music).push_back(m);
    if (pics.empty()) return {nullptr, "Importa o selecciona al menos un video o una foto", 0, {}};
    auto p = std::make_shared<Project>(src);
    auto s = std::make_shared<Sequence>();
    s->id = p->nextId++;
    int same = 1;
    for (auto& q : p->sequences) same += q->name.rfind(t.name, 0) == 0;
    s->name = t.name + (same > 1 ? " " + std::to_string(same) : "");
    s->fps = {30, 1};
    s->width = width;
    s->height = height;
    auto track = [&](TrackKind k, const std::string& n) {
        auto q = std::make_shared<Track>();
        q->id = p->nextId++;
        q->kind = k;
        q->name = n;
        return q;
    };
    auto v1 = track(TrackKind::Video, "V1"), v2 = track(TrackKind::Video, "V2"),
         v3 = track(TrackKind::Video, "V3"), a1 = track(TrackKind::Audio, "A1"),
         a2 = track(TrackKind::Audio, "A2");
    const Tick frame = frameDuration(s->fps);
    // Si sobran medios, se repite la receta desde el segundo hueco para que entren todos.
    std::vector<TemplateSlot> takes = t.takes;
    while (takes.size() < pics.size())
        takes.push_back(
            t.takes[t.takes.size() < 2 ? 0 : 1 + (takes.size() - t.takes.size()) % (t.takes.size() - 1)]);
    std::map<const MediaItem*, int> uses, turn;
    for (size_t i = 0; i < takes.size(); ++i) ++uses[pics[i % pics.size()]];
    Tick at = 0;
    std::vector<Tick> starts;
    for (size_t i = 0; i < takes.size(); ++i) {
        const auto& sl = takes[i];
        const MediaItem* m = pics[i % pics.size()];
        Clip c;
        c.id = p->nextId++;
        c.sourceId = m->id;
        c.name = m->name;
        c.start = at;
        c.duration = snapToFrame(fromSeconds(sl.seconds), s->fps);
        if (!beats.empty()) {
            const Tick want = at + c.duration, least = at + fromSeconds(.28);
            Tick best = -1;
            for (Tick b : beats)
                if (b >= least && (best < 0 || std::abs(b - want) < std::abs(best - want))) best = b;
            if (best > 0) c.duration = std::max(frame, snapToFrame(best, s->fps) - at);
        }
        if (!m->isImage) {
            c.duration = std::max(frame, std::min(c.duration, m->duration / frame * frame));
            const Tick room =
                std::max<Tick>(0, m->duration - c.duration);  // reparte los trozos por toda la toma
            const int n = uses[m];
            c.in = n > 1 ? room / (n - 1) * turn[m]++ : room / 4;
        }
        const double fx = double(width) / std::max(1, m->width), fy = double(height) / std::max(1, m->height);
        c.xf.scale = std::max(fx, fy) / std::min(fx, fy);  // llena el encuadre
        c.look.filter = t.filter;
        c.look.filterMix = t.filterMix;
        c.look.effect = sl.effect;
        if (i > 0 && !sl.transition.empty()) {
            c.transition = sl.transition;
            c.transitionIn = std::min(c.duration, snapToFrame(fromSeconds(sl.transitionSeconds), s->fps));
        }
        starts.push_back(at);
        at += c.duration;
        if (m->hasAudio) {
            Clip a = c;
            a.id = p->nextId++;
            a.linkId = c.linkId = p->nextId++;
            a.look = {};
            a.xf = {};
            a.gainDb = music.empty() ? 0 : -14;
            a1->clips.push_back(a);
        }
        v1->clips.push_back(c);
    }
    starts.push_back(at);
    for (auto& x : t.texts) {
        const size_t a = size_t(x.slot), b = std::min(starts.size() - 1, a + size_t(x.span));
        if (a >= starts.size() - 1) continue;
        Clip c;
        c.id = p->nextId++;
        c.source = SourceKind::Title;
        c.name = "Texto";
        c.title.text = x.text;
        c.title.size = x.size * (height > width ? 1 : height == width ? 1.25 : 1.4);
        c.title.color = x.color;
        c.title.anim = x.anim;
        c.title.outline = x.outline;
        c.title.box = !x.boxColor.empty();
        if (c.title.box) c.title.boxColor = x.boxColor;
        c.title.shadow = !c.title.box && !x.outline;
        c.xf.y = x.y;
        c.start = starts[a];
        c.duration = starts[b] - starts[a];
        for (auto& tr : {v2, v3}) {
            const bool free = std::none_of(tr->clips.begin(), tr->clips.end(), [&](const Clip& k) {
                return k.start < c.end() && c.start < k.end();
            });
            if (!free) continue;
            tr->clips.insert(std::upper_bound(tr->clips.begin(), tr->clips.end(), c.start,
                                              [](Tick q, const Clip& k) { return q < k.start; }),
                             c);
            break;
        }
    }
    Tick mt = 0;
    for (auto* m : music) {
        const Tick d = std::min(at - mt, m->duration / frame * frame);
        if (d < frame) break;
        Clip c;
        c.id = p->nextId++;
        c.sourceId = m->id;
        c.name = m->name;
        c.start = mt;
        c.duration = d;
        mt += d;
        if (mt >= at || m == music.back()) c.fadeOut = std::min(d, kTicksPerSecond);
        a2->clips.push_back(c);
    }
    s->tracks = {v1, v2, v3, a1, a2};
    p->sequences.push_back(s);
    p->activeSequence = s->id;
    return {p, {}, 0, {s->id}};
}
EditResult cutToBeats(const Project& src, Id seq, const std::vector<Tick>& beats) {
    auto p = std::make_shared<const Project>(src);
    auto* s = p->findSequence(seq);
    const Track* v = nullptr;
    if (s)
        for (auto& t : s->tracks)
            if (t->kind == TrackKind::Video && !t->clips.empty()) {
                v = t.get();
                break;
            }
    if (!v || beats.size() < 2) return {nullptr, "Hacen falta clips de video y una música con ritmo", 0, {}};
    const Tick frame = frameDuration(s->fps);
    std::vector<Id> ids;
    for (auto& c : v->clips) ids.push_back(c.id);
    Tick moved = 0;
    for (Id id : ids) {
        auto* c = p->findClip(seq, id);
        if (!c) continue;
        Tick best = -1;
        for (Tick b : beats)
            if (b >= c->start + 4 * frame && (best < 0 || std::abs(b - c->end()) < std::abs(best - c->end())))
                best = b;
        if (best < 0) break;  // se acabó la música
        const Tick d = snapToFrame(best, s->fps) - c->end();
        if (!d) continue;
        auto r = edit::trim(*p, seq, id, Edge::Tail, d, true);
        if (r && r.applied != d) {  // no hay más material: al golpe anterior
            Tick prev = -1;
            for (Tick b : beats)
                if (b >= c->start + 4 * frame && b <= c->end() + r.applied) prev = b;
            if (prev > 0) r = edit::trim(*p, seq, id, Edge::Tail, snapToFrame(prev, s->fps) - c->end(), true);
        }
        if (!r) return r;
        p = r.project;
        ++moved;
    }
    if (!moved) return {nullptr, "Los cortes ya caen en el ritmo", 0, {}};
    return {p, {}, moved, {}};
}
}  // namespace fg
