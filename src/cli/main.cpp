// Motor sin interfaz: para CI, granjas de render y medir rendimiento.
#include "ai/archive.h"
#include "ai/matte.h"
#include "ai/runtime.h"
#include "ai/speech.h"
#include "core/edit.h"
#include "core/project_io.h"
#include "engine/exporter.h"
#include "media/analysis.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif
using namespace fg;
static double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static int usage() {
    std::puts(
        "fotograma-cli probe  <medio>\n"
        "fotograma-cli make   <salida.fgproj> <medio>...            proyecto con los medios en fila\n"
        "fotograma-cli render <proyecto.fgproj> <salida> [preset] [--cpu]\n"
        "fotograma-cli bench  <medio> [ancho alto]                  decodificación, composición y etalonaje\n"
        "fotograma-cli encoders                                     codificadores que funcionan en este "
        "equipo\n"
        "fotograma-cli beats    <musica>                            tempo y golpes\n"
        "fotograma-cli unpack   <modelo.tar.bz2> <carpeta>\n"
        "fotograma-cli say      <carpeta de voz> <texto> <salida.wav>\n"
        "fotograma-cli captions <proyecto> <carpeta de modelo> <salida.srt>  guarda también <salida>.fgproj\n"
        "fotograma-cli matte    <medio> <carpeta>                   silueta de las personas\nPresets:");
    for (auto& p : exportPresets()) std::printf("  %-9s %s\n", p.id.c_str(), p.name.c_str());
    return 2;
}
static int run(const std::vector<std::string>& a) {
    if (a.empty()) return usage();
    if (a[0] == "probe" && a.size() == 2) {
        auto m = probeMedia(a[1]);
        std::printf(
            "%s\n  video: %s %dx%d %s %.3f fps rot %d\n  audio: %s %d Hz %d canales\n  duracion: %.3f s  "
            "proxy: %s\n",
            m.name.c_str(), m.videoCodec.c_str(), m.width, m.height, m.pixelFormat.c_str(), m.fps.value(),
            m.rotation, m.audioCodec.c_str(), m.sampleRate, m.channels, toSeconds(m.duration),
            shouldProxy(m) ? "si" : "no");
        return 0;
    }
    std::atomic<bool> never{false};
    auto pct = [](double f) { std::fprintf(stderr, "\r%5.1f %%", f * 100); };
    if (a[0] == "beats" && a.size() == 2) {
        auto m = probeMedia(a[1]);
        auto b = findBeats(m.path, m.duration, never);
        std::printf("%.1f ppm, confianza %.2f, %zu golpes:", b.bpm, b.confidence, b.at.size());
        for (Tick t : b.at) std::printf(" %.2f", toSeconds(t));
        std::puts("");
        return 0;
    }
    if (a[0] == "unpack" && a.size() == 3) {
        ai::extractTarBz2(a[1], a[2], never, pct);
        return 0;
    }
    if (a[0] == "say" && a.size() == 4) {
        const double t = now();
        auto s = ai::speak(a[2], a[1], 1, never);
        writeWav(a[3], s.samples.data(), s.samples.size(), 1, s.rate);
        std::printf("%.2f s de voz en %.2f s\n", double(s.samples.size()) / s.rate, now() - t);
        return 0;
    }
    if (a[0] == "captions" && a.size() == 4) {
        auto p = loadProject(a[1]);
        auto pcm = ai::speechAudio(*p, p->activeSequence, 0, never, {});
        const double t = now();
        auto w = ai::transcribe(pcm, a[2], never, pct);
        std::printf("\n%zu palabras, %.1f s de audio en %.1f s\n", w.size(), double(pcm.size()) / 16000, now() - t);
        TitleSpec st;
        st.wordMode = "color";
        auto r = ai::placeCaptions(*p, p->activeSequence, ai::groupCaptions(w, {}), st, .28);
        if (!r) throw std::runtime_error(r.error);
        std::ofstream(std::filesystem::path(std::u8string(a[3].begin(), a[3].end())), std::ios::binary)
            << ai::toSrt(*r.project, p->activeSequence);
        saveProject(*r.project, a[3] + ".fgproj");
        return 0;
    }
    if (a[0] == "matte" && a.size() == 3) {
        auto m = probeMedia(a[1]);
        const double t = now();
        auto r = ai::makeMatte(m, 0, m.duration, a[2], never, pct);
        std::printf("\n%s en %.1f s\n", r.path.c_str(), now() - t);
        return 0;
    }
    if (a[0] == "encoders") {
        for (auto c : {VCodec::H264, VCodec::HEVC, VCodec::AV1})
            for (auto& n : encoderCandidates(c, true))
                std::printf("%-14s %s\n", n.c_str(), encoderWorks(n) ? "OK" : "-");
        return 0;
    }
    if (a[0] == "make" && a.size() >= 3) {
        ProjectPtr p;
        Tick at = 0;
        for (size_t i = 2; i < a.size(); ++i) {
            auto m = probeMedia(a[i]);
            if (!p) p = newProject(m.fps, m.width ? m.width : 1920, m.height ? m.height : 1080);
            auto r = edit::addMedia(*p, m);
            p = r.project;
            auto* s = p->active();
            auto q = edit::placeMedia(*p, s->id, r.ids[0], s->tracks[0]->id, s->tracks[3]->id, at,
                                      PlaceMode::Overwrite);
            if (!q) throw std::runtime_error(q.error);
            p = q.project;
            at = p->active()->duration();
        }
        saveProject(*p, a[1]);
        return 0;
    }
    if (a[0] == "render" && a.size() >= 3) {
        auto p = loadProject(a[1]);
        ExportJob j;
        j.project = p;
        j.seq = p->activeSequence;
        std::string id = "match";
        bool cpu = false;
        for (size_t i = 3; i < a.size(); ++i)
            if (a[i] == "--cpu")
                cpu = true;
            else
                id = a[i];
        bool found = false;
        for (auto& x : exportPresets())
            if (x.id == id) {
                j.spec = x.spec;
                j.fill = x.fill;
                found = true;
            }
        if (!found) return usage();
        j.spec.path = a[2];
        j.spec.hardware = !cpu;
        std::atomic<bool> no{false};
        auto r = exportSequence(j, {}, no, [](double f, double fps) {
            std::fprintf(stderr, "\r%5.1f %%  %.1f fps ", f * 100, fps);
        });
        std::printf("\n%lld fotogramas en %.2f s (%.1f fps) con %s\n", static_cast<long long>(r.frames),
                    r.seconds, double(r.frames) / r.seconds, r.encoder.c_str());
        return 0;
    }
    if (a[0] == "bench" && a.size() >= 2) {
        auto m = probeMedia(a[1]);
        const int w = a.size() > 3 ? std::stoi(a[2]) : m.width, h = a.size() > 3 ? std::stoi(a[3]) : m.height;
        const Tick d = frameDuration(m.fps);
        const int n = int(std::min<std::int64_t>(120, m.duration / d));
        {
            VideoReader r(m.path);
            double t = now();
            for (int i = 0; i < n; ++i) r.frameAt(i * d, w, h);
            t = now() - t;
            std::printf("decodificar + convertir (%s): %.2f ms/f\n", r.decoderName(), t * 1000 / n);
        }
        {
            VideoReader r(m.path);
            double t = now();
            for (int i = 0; i < 20; ++i) r.frameAt((i * 7919LL % n) * d, w, h);
            std::printf("seek aleatorio: %.1f ms\n", (now() - t) * 50);
        }
        auto p = newProject(m.fps, w, h);
        p = edit::addMedia(*p, m).project;
        auto* s = p->active();
        p = edit::placeMedia(*p, s->id, p->media[0]->id, s->tracks[0]->id, 0, 0, PlaceMode::Overwrite)
                .project;
        RenderOptions o;
        o.width = w;
        o.height = h;
        auto go = [&](const char* name, const ProjectPtr& q) {
            Compositor c(std::make_shared<FrameCache>(size_t(4) << 30),
                         std::make_shared<ReaderPool>(HwDecode::Auto), {});
            const int k = std::min(n, 20);
            for (int i = 0; i < k; ++i) c.render(*q, q->activeSequence, i * d, o);
            double t = now();
            for (int i = 0; i < k; ++i) c.render(*q, q->activeSequence, i * d, o);
            std::printf("%s (fuente en caché): %.2f ms/f\n", name, (now() - t) * 1000 / k);
        };
        const Id c = p->active()->tracks[0]->clips[0].id;
        go("componer 1 capa", p);
        go("+ etalonaje", edit::modifyClips(*p, p->activeSequence, {c}, [](Clip& x) {
                              x.grade.saturation = 1.2;
                              x.grade.gain[0] = 1.1;
                          }).project);
        go("+ rotar y escalar", edit::modifyClips(*p, p->activeSequence, {c}, [](Clip& x) {
                                    x.xf.rotation = 5;
                                    x.xf.scale = .9;
                                }).project);
        return 0;
    }
    return usage();
}
int main(int argc, char** argv) {
    std::vector<std::string> a;
    av_log_set_level(AV_LOG_ERROR);
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    (void)argv;
    int n = argc;
    wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; i < n; ++i) {
        const int k = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(size_t(k), 0);
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), k, nullptr, nullptr);
        s.pop_back();
        a.push_back(s);
    }
    LocalFree(w);
#else
    a.assign(argv + 1, argv + argc);
#endif
    if (const char* d = std::getenv("FG_MOTOR"))
        ai::setMotorDir(d);
    else {
#ifdef _WIN32
        wchar_t me[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, me, MAX_PATH);
        const auto dir = (std::filesystem::path(me).parent_path() / "motor").u8string();
#else
        const auto dir = (std::filesystem::path(argv[0]).parent_path() / "motor").u8string();
#endif
        ai::setMotorDir(std::string(dir.begin(), dir.end()));
    }
    try {
        return run(a);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }
}
