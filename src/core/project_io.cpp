#include "core/project_io.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>

// Los campos ausentes toman el valor por defecto: un proyecto viejo abre en una versión nueva.
namespace fg {
using nlohmann::json;
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Rational, num, den)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MediaItem, id, path, name, proxyPath, duration, hasVideo,
                                                hasAudio, isImage, width, height, rotation, fps, videoCodec,
                                                pixelFormat, audioCodec, sampleRate, channels, bitDepth,
                                                longGop, mattePath, matteFrom, matteTo)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SpeedKey, at, speed)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SpeedCurve, keys)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Grade, lift, gamma, gain, exposure, contrast, saturation,
                                                temperature, tint, lutPath, lutMix)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Transform, x, y, scale, rotation, opacity, blend)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(TitleSpec, text, font, color, size, bold, shadow, outline,
                                                box, boxColor, anim, caption, words, wordMode, wordColor)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(XfKey, at, x, y, scale, rotation, opacity)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ChromaKey, on, color, tolerance, softness, spill)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Look, filter, effect, filterMix, effectMix)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Clip, id, linkId, source, sourceId, title, name, start,
                                                duration, in, speed, curveOffset, xf, grade, gainDb, pan,
                                                fadeIn, fadeOut, transitionIn, look, transition, enabled, keys, chroma,
                                                cutout, keepPitch)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(EqBand, freq, gainDb, q)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ChannelStrip, gainDb, pan, mute, solo, eq, comp, threshold,
                                                ratio, attackMs, releaseMs, makeup)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Track, id, kind, name, locked, enabled, strip, clips)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Marker, id, at, duration, name, color)

std::string serialize(const Project& p) {
    json j{{"format", "fotograma"},
           {"version", 1},
           {"ticksPerSecond", kTicksPerSecond},
           {"activeSequence", p.activeSequence},
           {"nextId", p.nextId}};
    j["media"] = json::array();
    j["sequences"] = json::array();
    for (auto& m : p.media) j["media"].push_back(*m);
    for (auto& s : p.sequences) {
        json q{{"id", s->id},
               {"name", s->name},
               {"fps", s->fps},
               {"width", s->width},
               {"height", s->height},
               {"sampleRate", s->sampleRate},
               {"masterGainDb", s->masterGainDb},
               {"markers", s->markers},
               {"tracks", json::array()}};
        for (auto& t : s->tracks) q["tracks"].push_back(*t);
        j["sequences"].push_back(std::move(q));
    }
    return j.dump(1);
}
ProjectPtr deserialize(const std::string& text) {
    try {
        json j = json::parse(text);
        if (j.value("format", "") != "fotograma") throw std::runtime_error("no es un proyecto de Fotograma");
        if (j.value("version", 0) > 1) throw std::runtime_error("el proyecto es de una versión más nueva");
        auto p = std::make_shared<Project>();
        p->activeSequence = j.at("activeSequence");
        p->nextId = j.at("nextId");
        for (auto& m : j.at("media")) p->media.push_back(std::make_shared<MediaItem>(m.get<MediaItem>()));
        for (auto& q : j.at("sequences")) {
            auto s = std::make_shared<Sequence>();
            s->id = q.at("id");
            s->name = q.value("name", "");
            s->fps = q.at("fps").get<Rational>();
            s->width = q.at("width");
            s->height = q.at("height");
            s->sampleRate = q.value("sampleRate", 48000);
            s->masterGainDb = q.value("masterGainDb", 0.0);
            s->markers = q.value("markers", std::vector<Marker>{});
            if (s->fps.num <= 0 || s->fps.den <= 0 || s->width < 16 || s->height < 16 || s->width > 16384 ||
                s->height > 16384)
                throw std::runtime_error("secuencia con parámetros no válidos");
            for (auto& tj : q.at("tracks")) {
                auto t = std::make_shared<Track>(tj.get<Track>());
                std::sort(t->clips.begin(), t->clips.end(),
                          [](auto& a, auto& b) { return a.start < b.start; });
                s->tracks.push_back(t);
            }
            p->sequences.push_back(s);
        }
        if (!p->active()) throw std::runtime_error("falta la secuencia activa");
        return p;
    } catch (const json::exception& e) {
        throw std::runtime_error(std::string("proyecto dañado: ") + e.what());
    }
}
static std::filesystem::path u8(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
void saveProject(const Project& p, const std::string& path) {
    const auto dst = u8(path), tmp = u8(path + ".tmp");
    {
        std::ofstream f(tmp, std::ios::binary);
        f << serialize(p);
        f.flush();
        if (!f) throw std::runtime_error("no se pudo escribir " + path);
    }
    std::filesystem::rename(tmp, dst);  // reemplaza de forma atómica en NTFS y POSIX
}
ProjectPtr loadProject(const std::string& path) {
    std::ifstream f(u8(path), std::ios::binary);
    if (!f) throw std::runtime_error("no se pudo abrir " + path);
    std::stringstream ss;
    ss << f.rdbuf();
    return deserialize(ss.str());
}
}  // namespace fg
