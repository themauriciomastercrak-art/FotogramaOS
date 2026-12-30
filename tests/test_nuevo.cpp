// Versión 0.3: animación por puntos, croma y recorte, tono constante, ritmo y subtítulos.
#include "ai/archive.h"
#include "ai/speech.h"
#include "check.h"
#include "core/project_io.h"
#include "engine/audio_device.h"
#include "engine/audio_mixer.h"
#include "engine/compositor.h"
#include "engine/templates.h"
#include "media/analysis.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <random>
#include <thread>
using namespace fg;
namespace {
std::string tmp(const std::string& n) {
    const auto d = std::filesystem::temp_directory_path() / "fg_nuevo";
    std::filesystem::create_directories(d);
    const auto u = (d / n).u8string();
    return {u.begin(), u.end()};
}
Clip still(Tick start, Tick dur) {
    Clip c;
    c.source = SourceKind::Title;
    c.start = start;
    c.duration = dur;
    return c;
}
constexpr Tick S = kTicksPerSecond;
bool near(double a, double b, double e) { return std::abs(a - b) <= e; }
// Frecuencia dominante por cruces por cero ascendentes.
double pitch(const std::vector<float>& s, size_t from, size_t to, int rate) {
    int n = 0;
    size_t first = 0, last = 0;
    for (size_t i = from + 1; i < to; ++i)
        if (s[(i - 1) * 2] < 0 && s[i * 2] >= 0) {
            if (!n++) first = i;
            last = i;
        }
    return n > 1 ? double(n - 1) * rate / double(last - first) : 0;
}
ProjectPtr withAudio(const std::string& wav, Id* clip) {
    auto p = newProject({25, 1}, 320, 180);
    auto r = edit::addMedia(*p, probeMedia(wav));
    auto* s = r.project->active();
    auto q = edit::placeMedia(*r.project, s->id, r.ids[0], s->tracks[0]->id, s->tracks[3]->id, 0,
                              PlaceMode::Overwrite);
    *clip = q.ids[0];
    return q.project;
}
}  // namespace

TEST("animación: interpola, se conserva al cortar y recortar, y se estira con la velocidad") {
    auto p = newProject({25, 1}, 320, 180);
    const Id seq = p->activeSequence, tr = p->active()->tracks[0]->id;
    auto r = edit::place(*p, seq, {{tr, still(0, 4 * S)}}, PlaceMode::Overwrite);
    const Id id = r.ids[0];
    p = edit::addKey(*r.project, seq, {id}, S).project;
    p = edit::transform(*p, seq, {id}, 3 * S, [](Transform& t) { t.x = .4; t.scale = 2; }).project;
    auto* c = p->findClip(seq, id);
    CHECK(c->keys.size() == 2);
    CHECK(near(c->xfAt(0).x, 0, 1e-9) && near(c->xfAt(2 * S).x, .2, 1e-9) && near(c->xfAt(4 * S).x, .4, 1e-9));
    CHECK(near(c->xfAt(2 * S).scale, 1.5, 1e-9));
    // mover en un fotograma que ya tiene punto lo reemplaza
    p = edit::transform(*p, seq, {id}, 3 * S, [](Transform& t) { t.x = .6; }).project;
    CHECK(p->findClip(seq, id)->keys.size() == 2);
    auto before = p->findClip(seq, id)->xfAt(fromSeconds(2.52));
    auto s = edit::split(*p, seq, 2 * S);
    const Clip* right = nullptr;
    for (auto& k : s.project->active()->tracks[0]->clips)
        if (k.start == 2 * S) right = &k;
    CHECK(right && near(right->xfAt(fromSeconds(.52)).x, before.x, 1e-9));
    auto t = edit::trim(*p, seq, id, Edge::Head, S, false);
    CHECK(near(t.project->findClip(seq, id)->xfAt(fromSeconds(1.52)).x, before.x, 1e-9));
    // guardar y abrir
    auto q = deserialize(serialize(*p));
    CHECK(q->findClip(seq, id)->keys == p->findClip(seq, id)->keys);
    // quitar el último punto deja fija la posición
    p = edit::removeKey(*p, seq, {id}, S).project;
    p = edit::removeKey(*p, seq, {id}, S).project;
    CHECK(p->findClip(seq, id)->keys.empty() && near(p->findClip(seq, id)->xf.x, .6, 1e-9));
}
TEST("croma: el verde desaparece, el rojo queda opaco y sin reflejo verde") {
    auto im = std::make_shared<Image>(40, 20);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 40; ++x) {
            auto* q = im->row(y) + x * 4;
            q[0] = x < 20 ? 3000 : 52000;
            q[1] = x < 20 ? 50000 : 14000;
            q[2] = x < 20 ? 4000 : 9000;
            q[3] = 65535;
        }
    ChromaKey k;
    k.on = true;
    auto o = isolate(im, nullptr, Cutout::None, k);
    CHECK(o->premultiplied && !o->opaque);
    CHECK(o->row(5)[5 * 4 + 3] < 700);
    CHECK(o->row(5)[30 * 4 + 3] > 65000 && std::abs(int(o->row(5)[30 * 4]) - 52000) < 200);
    CHECK(isolate(im, nullptr, Cutout::Remove, {}) == im);  // sin silueta no cambia nada
    auto m = std::make_shared<Image>(40, 20);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 40; ++x)
            for (int c = 0; c < 4; ++c) m->row(y)[x * 4 + c] = c == 3 || x >= 10 ? 65535 : 0;
    auto z = isolate(im, m, Cutout::Remove, {});
    CHECK(z->row(3)[2 * 4 + 3] == 0 && z->row(3)[15 * 4 + 3] == 65535);
    CHECK(isolate(im, m, Cutout::Blur, {})->row(3)[2 * 4 + 3] == 65535);
}
TEST("velocidad: el tono se conserva a 0,5x, 1,5x y 2x, sin huecos y en sincronía") {
    std::vector<float> w(48000 * 8);
    for (size_t i = 0; i < w.size(); ++i) w[i] = .4f * float(std::sin(2 * std::numbers::pi * 440 * double(i) / 48000));
    const auto f = tmp("tono.wav");
    writeWav(f, w.data(), w.size(), 1, 48000);
    for (double v : {.5, 1.5, 2.}) {
        Id id;
        auto p = withAudio(f, &id);
        const Id seq = p->activeSequence;
        p = edit::setSpeed(*p, seq, id, {{0, v}, {1, v}}, true).project;
        auto render = [&](const Project& q) {
            AudioMixer mx;
            std::vector<float> o;
            for (int b = 0; b < 200; ++b) {
                std::vector<float> k(960);
                mx.mix(q, seq, b * 480, 480, k.data());
                o.insert(o.end(), k.begin(), k.end());
            }
            return o;
        };
        const auto o = render(*p);
        CHECK(near(pitch(o, 9600, 90000, 48000), 440, 3));
        double lo = 1, hi = 0;
        for (size_t i = 9600; i + 480 < 90000; i += 480) {
            double e = 0;
            for (size_t k = 0; k < 480; ++k) e += double(o[(i + k) * 2]) * o[(i + k) * 2];
            lo = std::min(lo, std::sqrt(e / 480));
            hi = std::max(hi, std::sqrt(e / 480));
        }
        CHECK(hi > .1 && lo > hi * .9);  // un tono continuo no puede tener agujeros
        if (lo <= hi * .9) std::printf("    v=%g lo=%g hi=%g\n", v, lo, hi);
        auto r = edit::modifyClips(*p, seq, {id}, [](Clip& c) { c.keepPitch = false; }).project;
        CHECK(near(pitch(render(*r), 9600, 90000, 48000), 440 * v, 5));
    }
}
TEST("velocidad con tono constante: un golpe cae donde debe") {
    std::vector<float> w(48000 * 4, 0.f);
    std::mt19937 g(1);
    std::uniform_real_distribution<float> u(-.8f, .8f);
    for (int i = 0; i < 2400; ++i) w[size_t(48000 * 2 + i)] = u(g);  // a los 2 s
    const auto f = tmp("golpe.wav");
    writeWav(f, w.data(), w.size(), 1, 48000);
    Id id;
    auto p = withAudio(f, &id);
    p = edit::setSpeed(*p, p->activeSequence, id, {{0, 2}, {1, 2}}, true).project;
    AudioMixer mx;
    std::vector<float> o(48000 * 2 * 2);
    mx.mix(*p, p->activeSequence, 0, 48000 * 2, o.data());
    size_t first = 0;
    while (first < 96000 && std::abs(o[first * 2]) < .1f) ++first;
    CHECK(near(double(first) / 48000, 1., .03));
}
TEST("ritmo: encuentra 128 ppm y las plantillas cortan en los golpes") {
    const double bpm = 128, beat = 60 / bpm;
    std::vector<float> w(48000 * 24, 0.f);
    std::mt19937 g(3);
    std::normal_distribution<float> nz(0, .02f);
    for (auto& x : w) x = nz(g);
    for (int k = 0; .25 + k * beat < 23.8; ++k) {
        const size_t at = size_t((.25 + k * beat) * 48000);
        for (int i = 0; i < 6000; ++i)
            w[at + size_t(i)] += float(.7 * std::exp(-i / 1500.) * std::sin(2 * std::numbers::pi * 60 * i / 48000.));
        for (int i = 0; i < 800; ++i)  // platillo a contratiempo, más flojo
            if (at + 11250 + size_t(i) < w.size()) w[at + 11250 + size_t(i)] += nz(g) * 5;
    }
    const auto f = tmp("ritmo.wav");
    writeWav(f, w.data(), w.size(), 1, 48000);
    std::atomic<bool> no{false};
    auto b = findBeats(f, 24 * S, no);
    CHECK(near(b.bpm, 128, 1.5));
    int good = 0;
    for (Tick t : b.at) {
        const double q = (toSeconds(t) - .25) / beat;
        good += std::abs(q - std::round(q)) * beat < .035;
    }
    if (good <= int(b.at.size()) * 9 / 10)
        for (Tick t : b.at) std::printf(" %.3f", (toSeconds(t) - .25) / beat);
    CHECK(b.at.size() > 40 && good > int(b.at.size()) * 9 / 10);

    auto p = newProject();
    MediaItem m;
    m.name = "foto";
    m.hasVideo = m.isImage = true;
    m.width = 100;
    m.height = 100;
    auto r = edit::addMedia(*p, m);
    auto t = applyTemplate(*r.project, templateCatalog()[0], {r.ids[0]}, 1080, 1920, b.at);
    auto* s = t.project->active();
    for (auto& c : s->tracks[0]->clips) {
        double d = 1;
        for (Tick x : b.at) d = std::min(d, std::abs(toSeconds(x - c.end())));
        CHECK(d <= .018);
    }
    auto off = applyTemplate(*r.project, templateCatalog()[0], {r.ids[0]}, 1080, 1920);
    auto cut = cutToBeats(*off.project, off.project->activeSequence, b.at);
    CHECK(bool(cut));
    if (cut)
        for (auto& c : cut.project->active()->tracks[0]->clips) {
            double d = 1;
            for (Tick x : b.at) d = std::min(d, std::abs(toSeconds(x - c.end())));
            CHECK(d <= .018);
        }
    std::vector<float> quiet(48000 * 5, 0.f);
    const auto z = tmp("silencio.wav");
    writeWav(z, quiet.data(), quiet.size(), 1, 48000);
    CHECK(findBeats(z, 5 * S, no).at.empty());
}
TEST("subtítulos: reparte sin palabras sueltas, respeta pausas y puntuación, y no se solapan") {
    std::vector<ai::Word> w;
    double t = 0;
    for (const char* x : {"Hoy", "les", "voy", "a", "mostrar", "tres", "trucos", "para", "editar.", "El", "primero,",
                          "cortar", "bien."}) {
        w.push_back({t, t + .25, x});
        t += .3;
    }
    w.push_back({t + 2, t + 2.3, "Adiós"});
    ai::CaptionOptions o;
    auto c = ai::groupCaptions(w, o);
    size_t words = 0;
    for (size_t i = 0; i < c.size(); ++i) {
        words += c[i].words.size();
        CHECK(c[i].end > c[i].start && (!i || c[i].start >= c[i - 1].end - 1e-9));
        CHECK(c[i].words.size() <= 4);
        CHECK(c[i].words.size() > 1 || c[i].text == "Adiós");
    }
    CHECK(words == w.size() && c.back().text == "Adiós" && c.back().start > t + 1.9);
    o.upper = true;
    o.stripPunctuation = true;
    auto up = ai::groupCaptions({{0, .3, "¿Qué"}, {.3, .6, "año,"}, {.6, .9, "niño?"}}, o);
    CHECK(up[0].text == "¿QUÉ AÑO NIÑO?" || up[0].text == "¿QUÉ AÑO");

    auto p = newProject();
    const Id seq = p->activeSequence;
    TitleSpec st;
    st.wordMode = "color";
    auto r = ai::placeCaptions(*p, seq, c, st, .3);
    CHECK(bool(r) && r.ids.size() == c.size());
    const size_t tracks = r.project->active()->tracks.size();
    auto r2 = ai::placeCaptions(*r.project, seq, c, st, .3);  // repetir reemplaza, no duplica
    size_t n = 0;
    for (auto& q : r2.project->active()->tracks)
        for (auto& k : q->clips) n += k.title.caption;
    CHECK(n == c.size() && r2.project->active()->tracks.size() == tracks);
    CHECK(ai::toSrt(*r2.project, seq).rfind("1\r\n00:00:00,000 --> ", 0) == 0);
    // La palabra activa sigue el tiempo también después de recortar el principio.
    int active = -2;
    Compositor comp(nullptr, nullptr, [&](const TitleSpec& s, int a, int b) {
        active = s.active;
        return std::make_shared<Image>(a, b);
    });
    RenderOptions ro;
    ro.width = 64;
    ro.height = 36;
    comp.render(*r2.project, seq, fromSeconds(.4), ro);
    CHECK(active == 1);
    auto cut = edit::trim(*r2.project, seq, r2.ids[0], Edge::Head, fromSeconds(.4), false);
    comp.render(*cut.project, seq, fromSeconds(.4), ro);
    CHECK(active == 1);
}
TEST("micrófono de prueba: entrega audio continuo y a tiempo") {
#ifdef _WIN32
    _putenv("FG_FAKE_MIC=1");
#else
    setenv("FG_FAKE_MIC", "1", 1);
#endif
    auto r = openMicrophone();
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK(r->level() > .2f && r->firstSampleTime() > 0);
    auto s = r->stop();
    CHECK(s.size() > 14000 && s.size() < 40000);
}
TEST("descarga dañada o cortada: se rechaza") {
    const auto f = tmp("malo.tar.bz2");
    std::ofstream(f, std::ios::binary) << "BZh91AY&SYbasura que no es un archivo válido de verdad";
    std::atomic<bool> no{false};
    bool threw = false;
    try {
        ai::extractTarBz2(f, tmp("salida"), no, {});
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
}
