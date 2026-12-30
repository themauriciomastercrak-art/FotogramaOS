// Pruebas con archivos reales generados al vuelo: cada fotograma lleva su número codificado en 12 bloques
// blanco/negro.
#include "check.h"
#include "core/edit.h"
#include "engine/audio_mixer.h"
#include "engine/exporter.h"
#include "engine/playback.h"
#include "engine/scopes.h"
#include "engine/templates.h"
#include "core/project_io.h"
#include "media/analysis.h"
#include <chrono>
#include <cstring>
#include <filesystem>
#include <numbers>
#include <random>
using namespace fg;
namespace {
constexpr Tick S = kTicksPerSecond;
const Rational F25{25, 1};
const Tick FR = frameDuration(F25);
std::string dir() {
    static const std::string d = [] {
        auto p = std::filesystem::temp_directory_path() / "fg_tests";
        std::filesystem::remove_all(p);
        std::filesystem::create_directories(p);
        return p.string();
    }();
    return d;
}
constexpr int W = 384, H = 216, BITS = 12;
void stamp(Image& im, int n) {
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x) {
            const std::uint16_t v = (n >> std::min(BITS - 1, x * BITS / im.w)) & 1 ? 60000 : 4000;
            auto* q = im.row(y) + x * 4;
            q[0] = q[1] = q[2] = v;
            q[3] = 65535;
        }
}
int readStamp(const Image& im) {
    int n = 0;
    for (int b = 0; b < BITS; ++b)
        if (im.row(im.h / 2)[(b * im.w / BITS + im.w / BITS / 2) * 4 + 1] > 32768) n |= 1 << b;
    return n;
}
int readStamp8(const ViewFrame& f) {
    int n = 0;
    for (int b = 0; b < BITS; ++b)
        if (f.rgba[size_t(f.h / 2 * f.w + b * f.w / BITS + f.w / BITS / 2) * 4 + 1] > 128) n |= 1 << b;
    return n;
}
std::string makeClip(const char* name, VCodec c, const char* cont, Rational fps, int frames, double hz = 440,
                     int offset = 0) {
    EncodeSpec s;
    s.path = dir() + "/" + name;
    s.video = c;
    s.container = cont;
    s.hardware = false;
    s.width = W;
    s.height = H;
    s.fps = fps;
    s.videoBitrate = 2'000'000;
    s.gopSeconds = 2;
    s.pcm = std::string(cont) != "mp4";
    if (std::filesystem::exists(s.path)) return s.path;
    Encoder e(s);
    std::int64_t a = 0;
    for (int i = 0; i < frames; ++i) {
        Image im(W, H);
        stamp(im, i + offset);
        e.video(im, i);
        const auto b = tickToSample(frameToTick(i + 1, fps), 48000);
        std::vector<float> f;
        for (; a < b; ++a) {
            const float v = float(.25 * std::sin(2 * std::numbers::pi * hz * double(a) / 48000));
            f.push_back(v);
            f.push_back(v);
        }
        e.audio(f.data(), int(f.size() / 2));
    }
    e.finish();
    return s.path;
}
ProjectPtr oneClip(const std::string& path, Rational fps = F25) {
    auto p = newProject(fps, W, H);
    p = edit::addMedia(*p, probeMedia(path)).project;
    auto* s = p->active();
    auto r = edit::placeMedia(*p, s->id, p->media[0]->id, s->tracks[0]->id, s->tracks[3]->id, 0,
                              PlaceMode::Overwrite);
    return r.project;
}
double rms(const std::vector<float>& v) {
    double q = 0;
    for (float x : v) q += double(x) * x;
    return std::sqrt(q / double(v.size()));
}
}  // namespace
TEST("lectura exacta por fotograma: H.264 GOP largo, DNxHR y ProRes") {
    struct {
        const char* n;
        VCodec c;
        const char* k;
        Rational r;
    } cs[] = {{"a.mp4", VCodec::H264, "mp4", F25},
              {"b.mp4", VCodec::H264, "mp4", {30000, 1001}},
              {"c.mov", VCodec::DNxHR_SQ, "mov", {24000, 1001}},
              {"d.mov", VCodec::ProRes422HQ, "mov", {50, 1}},
              {"e.mxf", VCodec::DNxHR_HQX, "mxf", F25}};
    for (auto& c : cs) {
        auto path = makeClip(c.n, c.c, c.k, c.r, 300);
        auto m = probeMedia(path);
        CHECK_EQ(m.width, W);
        CHECK_EQ(m.fps.num * std::int64_t(c.r.den), c.r.num * std::int64_t(m.fps.den));
        CHECK_NEAR(toSeconds(m.duration), 300 / c.r.value(), .05);
        VideoReader r(path, HwDecode::Off);
        std::mt19937 g(1);
        int bad = 0;
        for (int i = 0; i < 300; ++i)
            if (readStamp(*r.frameAt(frameToTick(i, c.r), W, H)) != i) ++bad;
        for (int k = 0; k < 60; ++k) {
            const int i = int(g() % 300);
            if (readStamp(*r.frameAt(frameToTick(i, c.r) + (k % 2 ? frameDuration(c.r) / 2 : 0), W, H)) != i)
                ++bad;
        }
        if (bad) std::printf("    %s: %d errores\n", c.n, bad);
        CHECK_EQ(bad, 0);
        CHECK_EQ(readStamp(*r.frameAt(1000 * S, W, H)), 299);
    }
}
TEST("color: gris y primarios vuelven tras codificar y decodificar") {
    EncodeSpec s;
    s.path = dir() + "/col.mov";
    s.container = "mov";
    s.video = VCodec::ProRes422HQ;
    s.width = W;
    s.height = H;
    s.audio = false;
    Encoder e(s);
    Image im(W, H);
    const std::uint16_t c[4][3] = {
        {32768, 32768, 32768}, {50000, 8000, 8000}, {8000, 50000, 8000}, {65535, 65535, 65535}};
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            auto* q = im.row(y) + x * 4;
            for (int i = 0; i < 3; ++i) q[i] = c[x * 4 / W][i];
            q[3] = 65535;
        }
    e.video(im, 0);
    e.finish();
    VideoReader r(s.path);
    auto o = r.frameAt(0, W, H);
    for (int k = 0; k < 4; ++k)
        for (int i = 0; i < 3; ++i) CHECK_NEAR(o->row(H / 2)[(k * W / 4 + W / 8) * 4 + i], c[k][i], 700);
}
TEST("audio: lectura con seek exacta a la muestra") {
    auto path = makeClip("c.mov", VCodec::DNxHR_SQ, "mov", {24000, 1001}, 300);
    AudioReader a(path, 48000), b(path, 48000);
    std::vector<float> x(960), y(960);
    b.read(0, 480, y.data());
    for (std::int64_t s : {200000, 4321, 100001, 0, 480, 960}) {
        a.read(s, 480, x.data());
        for (int i = 0; i < 480; i += 37)
            CHECK_NEAR(x[size_t(i) * 2], .25 * std::sin(2 * std::numbers::pi * 440 * double(s + i) / 48000),
                       2e-3);
    }
    a.read(-240, 480, x.data());
    CHECK_EQ(x[0], 0.f);
    CHECK_NEAR(x[(240 + 100) * 2], .25 * std::sin(2 * std::numbers::pi * 440 * 100 / 48000), 2e-3);
}
TEST("compositor: corte, disolvencia, transformación, título y mezcla") {
    auto path = makeClip("c.mov", VCodec::DNxHR_SQ, "mov", {24000, 1001}, 300);
    auto p = oneClip(path);
    const Id seq = p->activeSequence;
    TitleRasterizer white = [](const TitleSpec&, int w, int h) {
        auto i = std::make_shared<Image>(w, h);
        i->opaque = false;
        for (int k = 0; k < w * h; ++k) {
            auto* q = i->px.get() + k * 4;
            q[0] = q[1] = q[2] = 65535;
            q[3] = 32768;
        }
        return i;
    };
    Compositor c(std::make_shared<FrameCache>(1 << 26), std::make_shared<ReaderPool>(HwDecode::Off), white);
    RenderOptions o;
    o.width = W;
    o.height = H;
    auto im = c.render(*p, seq, 5 * S, o);
    CHECK_EQ(readStamp(*im), int(5 * 24000 / 1001));
    CHECK_EQ(im->row(0)[3], 65535);
    const Id clip = p->active()->tracks[0]->clips[0].id;
    auto h = edit::modifyClips(*p, seq, {clip}, [](Clip& k) {
                 k.xf.scale = .5;
                 k.xf.x = .25;
                 k.xf.rotation = 90;
             }).project;
    im = c.render(*h, seq, 0, o);
    CHECK_EQ(im->row(H / 2)[8 * 4 + 3], 0);
    CHECK(im->row(H / 2)[W * 3 / 4 * 4 + 3] > 60000);
    // Título blanco al 50 % sobre negro codificado (fotograma 0 = todo 4000).
    Clip t;
    t.source = SourceKind::Title;
    t.duration = S;
    auto q = edit::place(*p, seq, {{p->active()->tracks[1]->id, t}}, PlaceMode::Overwrite).project;
    im = c.render(*q, seq, 0, o);
    CHECK_NEAR(im->row(9)[9 * 4], 65535 * .5 + 4000 * .5, 500);
    // Disolvencia: a mitad, la mezcla de dos fotogramas distintos.
    auto r = edit::split(*p, seq, 4 * S);
    auto d = edit::setTransition(*r.project, seq, r.ids[0], S).project;
    d = edit::slip(*d, seq, r.ids[0], 5 * S).project;
    auto a = c.render(*r.project, seq, 4 * S + S / 2, o);
    im = c.render(*d, seq, 4 * S + S / 2, o);
    VideoReader vr(path);
    auto nx = vr.frameAt(d->findClip(seq, r.ids[0])->sourceAt(S / 2), W, H);
    for (int x = 16; x < W; x += 32)
        CHECK_NEAR(im->row(100)[x * 4], a->row(100)[x * 4] * .48 + nx->row(100)[x * 4] * .52, 400);
    CHECK(c.takeErrors().empty());
    auto n = edit::nest(*p, seq, {clip});
    im = c.render(*n.project, seq, 5 * S, o);
    CHECK_EQ(readStamp(*im), int(5 * 24000 / 1001));
}
TEST("etalonaje: identidad, LUT tetraédrica exacta en función lineal, exposición") {
    std::string t = "LUT_3D_SIZE 5\n";
    char b[64];
    for (int z = 0; z < 5; ++z)
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 5; ++x) {
                std::snprintf(b, sizeof b, "%g %g %g\n", z / 4., x / 4., y / 4.);
                t += b;
            }
    auto l = Lut3D::parse(t);
    std::mt19937 g(3);
    for (int i = 0; i < 500; ++i) {
        float c[3] = {float(g() % 1000) / 999, float(g() % 1000) / 999, float(g() % 1000) / 999},
              o[3] = {c[2], c[0], c[1]};
        l->apply(c);
        for (int k = 0; k < 3; ++k) CHECK_NEAR(c[k], o[k], 1e-5);
    }
    GradeKernel id{Grade{}};
    float c[3] = {.2f, .5f, .9f};
    id.apply(c);
    CHECK_NEAR(c[1], .5, 1e-4);
    Grade e;
    e.exposure = 1;
    GradeKernel k(e);
    float d[3] = {.4f, .4f, .4f};
    k.apply(d);
    CHECK_NEAR(std::pow(d[0], 2.4), 2 * std::pow(.4, 2.4), 1e-3);
    bool th = false;
    try {
        Lut3D::parse("LUT_3D_SIZE 4\n0 0 0\n");
    } catch (const std::exception&) {
        th = true;
    }
    CHECK(th);
}
TEST("mezclador: ganancia, fundido cruzado, EQ, compresor, limitador y continuidad por bloques") {
    auto p = oneClip(makeClip("c.mov", VCodec::DNxHR_SQ, "mov", {24000, 1001}, 300));
    const Id seq = p->activeSequence, tr = p->active()->tracks[3]->id;
    const double base = .25 / std::sqrt(2.);
    auto lvl = [&](const ProjectPtr& q, std::int64_t at = 96000) {
        AudioMixer m;
        std::vector<float> v(96000);
        m.mix(*q, seq, at, 48000, v.data());
        return rms({v.begin() + 48000, v.end()});
    };
    CHECK_NEAR(lvl(p), base, 1e-3);
    auto T = [&](auto f) { return edit::modifyTrack(*p, seq, tr, f).project; };
    CHECK_NEAR(lvl(T([](Track& t) { t.strip.gainDb = -6.0206; })), base / 2, 1e-3);
    CHECK_NEAR(lvl(T([](Track& t) { t.strip.eq[1] = {440, 6.0206, 1}; })), base * 2, 5e-3);
    CHECK_NEAR(lvl(T([](Track& t) { t.strip.eq[0] = {4000, -12, .7}; })), base * std::pow(10, -12 / 20.),
               1e-2);
    CHECK_NEAR(lvl(T([](Track& t) {
                   t.strip.comp = true;
                   t.strip.threshold = -24;
                   t.strip.ratio = 4;
                   t.strip.releaseMs = 500;
               })),
               base * std::pow(10, -(20 * std::log10(.25) + 24) * .75 / 20), 1.2e-2);
    {
        auto q = T([](Track& t) { t.strip.gainDb = 24; });
        AudioMixer m;
        std::vector<float> v(96000);
        m.mix(*q, seq, 0, 48000, v.data());
        float pk = 0;
        for (float x : v) pk = std::max(pk, std::abs(x));
        CHECK(pk <= .967f);
    }
    auto s = edit::split(*p, seq, 4 * S);
    auto d = edit::setTransition(*s.project, seq, s.ids[1], S).project;
    {
        AudioMixer a;
        std::vector<float> v(2000);
        a.mix(*d, seq, 4 * 48000 + 24000, 1000, v.data());
        CHECK_NEAR(rms(v), base * std::sqrt(2.), 8e-3);
    }
    AudioMixer one, many;
    std::vector<float> x(9600 * 2), y(9600 * 2);
    one.mix(*p, seq, 1000, 9600, x.data());
    for (int i = 0; i < 20; ++i) many.mix(*p, seq, 1000 + i * 480, 480, y.data() + i * 960);
    double dm = 0;
    for (size_t i = 0; i < x.size(); ++i) dm = std::max(dm, std::abs(double(x[i]) - y[i]));
    CHECK(dm < 1e-5);
}
TEST("sincronización automática por audio") {
    std::mt19937 g(5);
    std::vector<float> n(48000 * 40);
    float env = 0;
    for (size_t i = 0; i < n.size(); ++i) {
        if (i % 2400 == 0) env = float(g() % 1000) / 1000;
        n[i] = env * env * (float(g() % 2000) / 1000 - 1) * .5f;
    }
    auto wr = [&](const char* name, int from, int len, float gain) {
        EncodeSpec s;
        s.path = dir() + "/" + name;
        s.container = "mov";
        s.video = VCodec::DNxHR_SQ;
        s.width = 256;
        s.height = 120;
        s.pcm = true;
        Encoder e(s);
        Image im(256, 120);
        stamp(im, 0);
        for (int i = 0; i < len / 1920; ++i) e.video(im, i);
        std::vector<float> v;
        for (int i = 0; i < len; ++i) {
            const float q = n[size_t(from + i)] * gain + (float(g() % 2000) / 1000 - 1) * .01f;
            v.push_back(q);
            v.push_back(q);
        }
        e.audio(v.data(), len);
        e.finish();
        return s.path;
    };
    const int off = 48000 * 7 + 11 * 48;
    auto a = wr("sa.mov", 0, 48000 * 30, 1), b = wr("sb.mov", off, 48000 * 20, .3f);
    auto r = findSyncOffset(a, 30 * S, b, 20 * S);
    CHECK_NEAR(toSeconds(r.offset) * 1000, off / 48., 1.01);
    CHECK(r.confidence > .4);
    auto q = findSyncOffset(b, 20 * S, a, 30 * S);
    CHECK_NEAR(toSeconds(q.offset) * 1000, -off / 48., 1.01);
}
TEST("proxy: mismos fotogramas que el original") {
    auto path = makeClip("b.mp4", VCodec::H264, "mp4", {30000, 1001}, 300);
    auto m = probeMedia(path);
    std::atomic<bool> no{false};
    double last = 0;
    auto px = makeProxy(m, dir() + "/prox", no, [&](double f) { last = f; });
    CHECK(last > .9);
    VideoReader r(px);
    int bad = 0;
    for (int i = 0; i < 300; i += 7)
        if (readStamp(*r.frameAt(frameToTick(i, m.fps), W, H)) != i) ++bad;
    CHECK_EQ(bad, 0);
    CHECK(makeProxy(m, dir() + "/prox", no, {}) == px);
}
TEST(
    "exportación: duración, fotogramas y audio correctos; falla si falta un medio; cancelar no deja restos") {
    auto p = oneClip(makeClip("a.mp4", VCodec::H264, "mp4", F25, 300));
    const Id seq = p->activeSequence;
    p = edit::split(*p, seq, 4 * S).project;
    auto id = p->active()->tracks[0]->clips[0].id;
    p = edit::remove(*p, seq, edit::withLinked(*p, seq, {id}), true).project;
    std::atomic<bool> no{false};
    ExportJob j;
    j.project = p;
    j.seq = seq;
    j.spec.path = dir() + "/out.mp4";
    j.spec.width = W;
    j.spec.height = H;
    j.spec.hardware = false;
    auto r = exportSequence(j, {}, no, {});
    CHECK_EQ(r.frames, 200);
    auto m = probeMedia(j.spec.path);
    CHECK_NEAR(toSeconds(m.duration), 8, .001);
    VideoReader v(j.spec.path);
    int bad = 0;
    for (int i = 0; i < 200; i += 3)
        if (readStamp(*v.frameAt(i * FR, W, H)) != i + 100) ++bad;
    CHECK_EQ(bad, 0);
    AudioReader a(j.spec.path, 48000);
    std::vector<float> x(96000);
    a.read(96000, 48000, x.data());
    CHECK_NEAR(rms(x), .25 / std::sqrt(2.), 5e-3);
    auto miss = std::make_shared<MediaItem>(*p->media[0]);
    miss->path = "/no/existe.mp4";
    j.project = edit::replaceMedia(*p, *miss).project;
    j.spec.path = dir() + "/bad.mp4";
    bool th = false;
    try {
        exportSequence(j, {}, no, {});
    } catch (const std::exception&) {
        th = true;
    }
    CHECK(th);
    CHECK(!std::filesystem::exists(dir() + "/bad.mp4.part"));
    std::atomic<bool> yes{true};
    j.project = p;
    j.spec.path = dir() + "/can.mp4";
    th = false;
    try {
        exportSequence(j, {}, yes, {});
    } catch (const std::exception&) {
        th = true;
    }
    CHECK(th);
    CHECK(!std::filesystem::exists(dir() + "/can.mp4") && !std::filesystem::exists(dir() + "/can.mp4.part"));
}
TEST("reproducción: vídeo pegado al reloj de audio, seek y edición en marcha") {
    using namespace std::chrono_literals;
    auto p = oneClip(makeClip("a.mp4", VCodec::H264, "mp4", F25, 300));
    PlaybackEngine e({size_t(64) << 20, HwDecode::Auto, {}});
    e.setProject(p, p->activeSequence);
    e.seek(3 * S);
    auto wait = [&](auto f) {
        for (int i = 0; i < 300; ++i) {
            if (f()) return true;
            std::this_thread::sleep_for(10ms);
        }
        return false;
    };
    CHECK(wait([&] {
        auto f = e.current();
        return f && f->t == 3 * S;
    }));
    CHECK_EQ(readStamp8(*e.current()), 75);
    e.play();
    int bad = 0, n = 0;
    CHECK(wait([&] { return e.position() > 3 * S; }));
    const auto t0 = std::chrono::steady_clock::now();
    const Tick p0 = e.position();
    while (std::chrono::steady_clock::now() - t0 < 2s) {
        auto f = e.current();
        const Tick pos = e.position();
        if (readStamp8(*f) != tickToFrame(f->t, F25)) ++bad;
        if (std::abs(pos - f->t) > 3 * FR) ++bad;
        ++n;
        std::this_thread::sleep_for(8ms);
    }
    CHECK_EQ(bad, 0);
    CHECK(n > 100);
    // El margen cubre la latencia del dispositivo, que se estabiliza en los primeros búferes.
    CHECK_NEAR(toSeconds(e.position() - p0),
               std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), .1);
    e.setProject(edit::modifyClips(*p, p->activeSequence, {p->active()->tracks[0]->clips[0].id},
                                   [](Clip& c) { c.xf.opacity = .9; })
                     .project,
                 p->activeSequence);
    CHECK(e.playing());
    e.seek(11 * S + S / 2);
    CHECK(wait([&] {
        e.current();
        return !e.playing();
    }));
    CHECK_EQ(e.position(), 12 * S - FR);
    e.play(-2);
    CHECK(wait([&] {
        e.current();
        return e.position() < 11 * S;
    }));
    e.pause();
    CHECK(!e.playing());
}
TEST("scopes: gris al 50 % cae en su línea y en el centro del vectorscopio") {
    Image im(64, 64);
    for (int i = 0; i < 64 * 64; ++i) {
        auto* q = im.px.get() + i * 4;
        q[0] = q[1] = q[2] = 32768;
        q[3] = 65535;
    }
    auto s = computeScopes(im);
    CHECK_EQ(s.hist[3][128], 4096u);
    CHECK_EQ(s.vector[128 * 256 + 128], 4096u);
    CHECK(s.luma[127 * 384] > 0);
}

namespace {
std::shared_ptr<Image> flat(int w, int h, std::uint16_t r, std::uint16_t g, std::uint16_t b) {
    auto i = std::make_shared<Image>(w, h);
    i->premultiplied = true;
    i->opaque = false;
    for (int k = 0; k < w * h; ++k) {
        auto* q = i->px.get() + k * 4;
        q[0] = r, q[1] = g, q[2] = b, q[3] = 65535;
    }
    return i;
}
}  // namespace
TEST("transiciones: empiezan en A, acaban en B y nunca dejan huecos") {
    auto a = flat(160, 90, 60000, 0, 0), b = flat(160, 90, 0, 0, 60000);
    for (auto& t : transitionCatalog()) {
        auto avg = [&](double p, int c) {
            auto m = mixTransition(a, b, t.id, p, 4);
            double s = 0;
            for (int k = 0; k < 160 * 90; ++k) s += m->px[size_t(k) * 4 + size_t(c)];
            return s / (160 * 90);
        };
        const int f = failures();
        CHECK(avg(0, 0) > 57000 && avg(0, 2) < 1500);
        CHECK(avg(1, 2) > 57000 && avg(1, 0) < 1500);
        for (double p : {.1, .3, .5, .7, .9}) CHECK(avg(p, 3) > 65000);
        if (f != failures()) std::printf("    en %s\n", t.id.c_str());
    }
}
TEST("filtros y efectos: intensidad 0 no cambia nada, 1 sí, y sin valores fuera de rango") {
    Image im(192, 108);
    std::mt19937 g(2);
    for (int k = 0; k < 192 * 108 * 4; ++k)
        im.px[size_t(k)] = k % 4 == 3 ? 65535 : std::uint16_t((k / 4 % 192) * 300 + g() % 4000);
    auto src = std::make_shared<Image>(192, 108);
    std::memcpy(src->px.get(), im.px.get(), im.bytes());
    for (auto& d : filterCatalog()) {
        FilterKernel z(d, 0), k(d, 1);
        float c[3] = {.7f, .4f, .3f}, e[3] = {.7f, .4f, .3f};
        z.apply(c, .5f, .5f, 1, 1, 1);
        CHECK_NEAR(c[0], .7f, 1e-6);
        k.apply(e, .5f, .5f, 1, 1, 1);
        CHECK(std::abs(e[0] - .7f) + std::abs(e[1] - .4f) + std::abs(e[2] - .3f) > .01f);
    }
    for (auto& d : effectCatalog()) {
        CHECK(stylize(src, d.id, 0, .2) == ImagePtr(src));
        const auto s = stylize(src, d.id, 1, .2);
        const auto p = effectPose(d.id, 1, .3, 2);
        const bool moved = p.scale != 1 || p.dx != 0 || p.rotation != 0;
        CHECK(moved || std::memcmp(s->px.get(), src->px.get(), src->bytes()) != 0);
        CHECK_EQ(s->row(50)[50 * 4 + 3], 65535);
        CHECK(p.scale >= 1);
    }
}
TEST("compositor: filtro, efecto y transición en una secuencia real; se guardan en el proyecto") {
    auto p = oneClip(makeClip("c.mov", VCodec::DNxHR_SQ, "mov", {24000, 1001}, 300));
    const Id seq = p->activeSequence;
    auto r = edit::split(*p, seq, 4 * S);
    auto q = edit::setTransition(*r.project, seq, r.ids[0], S).project;
    q = edit::modifyClips(*q, seq, {r.ids[0]}, [](Clip& c) {
            c.transition = "push_left";
            c.look = {"bn", "zoom_in", 1, 1};
        }).project;
    q = deserialize(serialize(*q));
    CHECK(q->findClip(seq, r.ids[0])->look.filter == "bn" &&
          q->findClip(seq, r.ids[0])->transition == "push_left");
    Compositor c(std::make_shared<FrameCache>(1 << 26), std::make_shared<ReaderPool>(HwDecode::Off), {});
    RenderOptions o;
    o.width = W, o.height = H;
    auto im = c.render(*q, seq, 4 * S + S / 2, o);
    CHECK(im->row(H / 2)[3] > 65000 && im->row(H / 2)[(W - 1) * 4 + 3] > 65000);
    q = edit::modifyClips(*q, seq, {r.ids[0]}, [](Clip& k) {
            k.look.effect = "no_existe", k.look.filter = "tampoco";
        }).project;
    CHECK_EQ(readStamp(*c.render(*q, seq, 6 * S, o)), int(6 * 24000 / 1001));
}
TEST("plantillas: todas dan una secuencia válida, llena y sin solapes, con 1, 3 y 15 medios") {
    auto base = newProject();
    for (int i = 0; i < 16; ++i) {
        MediaItem m;
        m.name = m.path = "m" + std::to_string(i);
        m.hasVideo = i < 15;
        m.hasAudio = i % 2 == 1;
        m.isImage = i % 5 == 4;
        m.width = i % 3 ? 1920 : 1080, m.height = i % 3 ? 1080 : 1920;
        m.duration = (i == 2 ? S / 3 : (i + 1) * S) + 12345;
        base = edit::addMedia(*base, m).project;
    }
    for (auto& t : templateCatalog())
        for (size_t n : {1, 3, 15}) {
            std::vector<Id> ids;
            for (size_t i = 0; i < n; ++i) ids.push_back(base->media[i]->id);
            ids.push_back(base->media[15]->id);
            auto r = applyTemplate(*base, t, ids, 1080, 1920);
            CHECK(bool(r));
            auto* s = r.project->findSequence(r.ids[0]);
            CHECK(s->tracks[0]->clips.size() >= n);
            CHECK_EQ(s->duration(), s->tracks[0]->clips.back().end());
            size_t texts = s->tracks[1]->clips.size() + s->tracks[2]->clips.size();
            CHECK_EQ(texts, t.texts.size());
            for (auto& tr : s->tracks) {
                Tick end = 0;
                for (auto& c : tr->clips) {
                    CHECK(c.start >= end && c.duration > 0 && c.start % frameDuration(s->fps) == 0);
                    end = c.end();
                    if (c.source == SourceKind::Media) {
                        auto* m = r.project->findMedia(c.sourceId);
                        CHECK(c.in >= 0 && (m->isImage || c.in + c.duration <= m->duration));
                    }
                    if (!c.transition.empty())
                        CHECK(std::any_of(transitionCatalog().begin(), transitionCatalog().end(),
                                          [&](auto& d) { return d.id == c.transition; }));
                    if (!c.look.filter.empty()) CHECK(findFilter(c.look.filter) != nullptr);
                }
            }
        }
    CHECK(!applyTemplate(*base, templateCatalog()[0], {base->media[15]->id}, 1080, 1920));
}
