// Modelo del proyecto: valores inmutables compartidos. Editar = construir un Project nuevo que
// comparte (shared_ptr<const>) todo lo que no cambió. El motor lee su snapshot sin locks y
// deshacer es volver a un puntero anterior.
#pragma once
#include "core/time.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace fg {
using Id = std::int64_t;

struct MediaItem {
    Id id = 0;
    std::string path, name, proxyPath;  // UTF-8
    Tick duration = 0;
    bool hasVideo = false, hasAudio = false, isImage = false;
    int width = 0, height = 0, rotation = 0;
    Rational fps{25, 1};
    std::string videoCodec, pixelFormat, audioCodec;
    int sampleRate = 0, channels = 0, bitDepth = 8;
    bool longGop = false;
    // Silueta de las personas (video en grises), calculada para el tramo [matteFrom, matteTo] del medio.
    std::string mattePath;
    Tick matteFrom = 0, matteTo = 0;
};

struct SpeedKey {
    Tick at = 0;
    double speed = 1.0;
    bool operator==(const SpeedKey&) const = default;
};
// Velocidad(t) lineal a trozos. La posición en la fuente es su integral, así que una rampa
// nunca produce saltos: es continua por construcción.
struct SpeedCurve {
    std::vector<SpeedKey> keys;  // ordenadas; vacío = 1x
    bool operator==(const SpeedCurve&) const = default;
    double speedAt(double t) const;
    double integral(double t) const;  // ∫0..t
    bool isUnity() const;
};

struct Grade {
    std::array<double, 3> lift{0, 0, 0}, gamma{1, 1, 1}, gain{1, 1, 1};
    double exposure = 0, contrast = 1, saturation = 1, temperature = 0, tint = 0;
    std::string lutPath;
    double lutMix = 1;
    bool operator==(const Grade&) const = default;
    bool isIdentity() const { return *this == Grade{}; }
};
enum class BlendMode { Normal, Add, Multiply, Screen };
struct Transform {
    double x = 0, y = 0, scale = 1, rotation = 0, opacity = 1;  // x,y en fracción del lienzo
    BlendMode blend = BlendMode::Normal;
    bool operator==(const Transform&) const = default;
};
// Punto de animación. `at` va en el tiempo propio del clip (local + curveOffset), así que cortar o recortar
// no lo mueve respecto a la imagen.
struct XfKey {
    Tick at = 0;
    double x = 0, y = 0, scale = 1, rotation = 0, opacity = 1;
    bool operator==(const XfKey&) const = default;
};
struct ChromaKey {
    bool on = false;
    std::string color = "#00d000";
    double tolerance = .3, softness = .15, spill = .6;  // 0..1
    bool operator==(const ChromaKey&) const = default;
};
enum class Cutout { None, Remove, Blur };  // fondo detrás de las personas: tal cual, fuera o desenfocado
struct TitleSpec {
    std::string text = "Título", font = "Segoe UI", color = "#ffffff";
    double size = 0.09;  // fracción de la altura
    bool bold = true, shadow = true, outline = false, box = false;
    std::string boxColor = "#000000";
    std::string anim;  // "", pop, slide_up, typewriter, bounce, fade
    // Subtítulos: instante de cada palabra (segundos, en el tiempo propio del clip) y cómo se marca la que suena.
    bool caption = false;
    std::vector<double> words;
    std::string wordMode;  // "", color, box, single (solo la palabra que suena), build (se van sumando)
    std::string wordColor = "#ffd23f";
    int active = -1;  // palabra que suena; lo rellena el compositor (no se guarda)
    int visible = -1;  // letras visibles; lo rellena el compositor para la máquina de escribir (no se guarda)
    bool operator==(const TitleSpec&) const = default;
};

// Aspecto elegido del catálogo (engine/looks.h). Un id desconocido se ignora: el proyecto abre igual.
struct Look {
    std::string filter, effect;
    double filterMix = 1, effectMix = 1;
    bool operator==(const Look&) const = default;
};

enum class SourceKind { Media, Title, Sequence };
struct Clip {
    Id id = 0, linkId = 0;
    SourceKind source = SourceKind::Media;
    Id sourceId = 0;  // MediaItem o Sequence
    TitleSpec title;
    std::string name;
    Tick start = 0, duration = 0, in = 0;
    SpeedCurve speed;
    Tick curveOffset = 0;
    Transform xf;
    std::vector<XfKey> keys;  // vacío: sin animar. Ordenados por `at`
    ChromaKey chroma;
    Cutout cutout = Cutout::None;
    bool keepPitch = true;  // al cambiar la velocidad, la voz conserva su tono
    Grade grade;
    double gainDb = 0, pan = 0;
    Tick fadeIn = 0, fadeOut = 0;
    Look look;
    std::string transition;  // "" = disolvencia
    Tick transitionIn = 0;   // disolvencia desde el clip anterior, empieza en el corte
    bool enabled = true;

    Tick end() const { return start + duration; }
    Transform xfAt(Tick local) const;  // transformación con la animación aplicada
    Tick sourceAt(Tick local) const;  // tiempo local del clip -> tiempo de la fuente
};

struct EqBand {
    double freq = 1000, gainDb = 0, q = 0.9;
    bool operator==(const EqBand&) const = default;
};
struct ChannelStrip {
    double gainDb = 0, pan = 0;
    bool mute = false, solo = false;
    std::array<EqBand, 3> eq{EqBand{120, 0, 0.7}, EqBand{1500, 0, 0.9},
                             EqBand{8000, 0, 0.7}};  // shelf, campana, shelf
    bool comp = false;
    double threshold = -18, ratio = 3, attackMs = 10, releaseMs = 120, makeup = 0;
    bool operator==(const ChannelStrip&) const = default;
};

enum class TrackKind { Video, Audio };
struct Track {
    Id id = 0;
    TrackKind kind = TrackKind::Video;
    std::string name;
    bool locked = false, enabled = true;
    ChannelStrip strip;
    std::vector<Clip> clips;           // ordenados por start, sin solapes
    const Clip* clipAt(Tick t) const;  // O(log n)
    int indexOf(Id clip) const;
};
using TrackPtr = std::shared_ptr<const Track>;

struct Marker {
    Id id = 0;
    Tick at = 0, duration = 0;
    std::string name, color = "#e0a030";
};  // duration>0 = región
struct Sequence {
    Id id = 0;
    std::string name;
    Rational fps{25, 1};
    int width = 1920, height = 1080, sampleRate = 48000;
    std::vector<TrackPtr> tracks;  // video de abajo arriba, luego audio
    std::vector<Marker> markers;
    double masterGainDb = 0;
    Tick duration() const;
};
using SequencePtr = std::shared_ptr<const Sequence>;
using MediaPtr = std::shared_ptr<const MediaItem>;

struct Project {
    std::vector<MediaPtr> media;
    std::vector<SequencePtr> sequences;
    Id activeSequence = 0, nextId = 1;
    const MediaItem* findMedia(Id) const;
    const Sequence* findSequence(Id) const;
    const Sequence* active() const { return findSequence(activeSequence); }
    const Clip* findClip(Id seq, Id clip, const Track** track = nullptr) const;
};
using ProjectPtr = std::shared_ptr<const Project>;
ProjectPtr newProject(Rational fps = {25, 1}, int width = 1920, int height = 1080);
}  // namespace fg
