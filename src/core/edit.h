// Operaciones de edición no lineal: funciones puras Project -> Project.
// Todos los deltas se ajustan a fotograma y se recortan al rango legal (material disponible,
// vecinos, duración mínima de 1 fotograma); `applied` informa del delta realmente aplicado.
#pragma once
#include "core/model.h"
#include <functional>
#include <vector>

namespace fg {
struct EditResult {
    ProjectPtr project;  // nullptr si falló
    std::string error;
    Tick applied = 0;
    std::vector<Id> ids;  // clips creados
    explicit operator bool() const { return project != nullptr; }
};
enum class Edge { Head, Tail };
enum class PlaceMode { Overwrite, Insert };

namespace edit {
EditResult addMedia(const Project&, MediaItem);
EditResult replaceMedia(const Project&, MediaItem);
EditResult addTrack(const Project&, Id seq, TrackKind);
EditResult removeTrack(const Project&, Id seq, Id track);
EditResult modifyTrack(const Project&, Id seq, Id track, const std::function<void(Track&)>&);
EditResult modifySequence(const Project&, Id seq, const std::function<void(Sequence&)>&);

struct Placement {
    Id track;
    Clip clip;
};
EditResult place(const Project&, Id seq, std::vector<Placement>, PlaceMode);
// Clip de video + audio enlazados a partir de un medio.
EditResult placeMedia(const Project&, Id seq, Id media, Id videoTrack, Id audioTrack, Tick at, PlaceMode,
                      Tick in = 0, Tick duration = 0);

EditResult split(const Project&, Id seq, Tick at, const std::vector<Id>& only = {});
EditResult remove(const Project&, Id seq, const std::vector<Id>& clips, bool ripple);
EditResult move(const Project&, Id seq, const std::vector<Id>& clips, Tick delta, int trackDelta,
                TrackKind trackDeltaKind);
EditResult trim(const Project&, Id seq, Id clip, Edge, Tick delta, bool ripple);
EditResult roll(const Project&, Id seq, Id rightClip,
                Tick delta);  // corte entre rightClip y su vecino izquierdo
EditResult slip(const Project&, Id seq, Id clip, Tick delta);
EditResult slide(const Project&, Id seq, Id clip, Tick delta);
// Cambia la transformación en el instante `at` de la secuencia. Si el clip está animado, crea o mueve el punto de
// ese fotograma en vez de tocar todo el clip.
EditResult transform(const Project&, Id seq, const std::vector<Id>&, Tick at,
                     const std::function<void(Transform&)>&);
EditResult addKey(const Project&, Id seq, const std::vector<Id>&, Tick at);
EditResult removeKey(const Project&, Id seq, const std::vector<Id>&, Tick at);  // el más cercano a `at`
EditResult modifyClips(const Project&, Id seq, const std::vector<Id>&, const std::function<void(Clip&)>&);
// Rampa de velocidad: claves (u en 0..1 del clip, velocidad). Conserva el material usado y recalcula la
// duración.
EditResult setSpeed(const Project&, Id seq, Id clip, std::vector<std::pair<double, double>> keys,
                    bool ripple);
EditResult setTransition(const Project&, Id seq, Id clip, Tick duration);
EditResult nest(const Project&, Id seq, const std::vector<Id>& clips);
EditResult addMarker(const Project&, Id seq, Marker);
EditResult removeMarker(const Project&, Id seq, Id marker);

std::vector<Id> withLinked(const Project&, Id seq, const std::vector<Id>&);
bool sequenceContains(const Project&, Id outer, Id inner);
}  // namespace edit

class History {
public:
    explicit History(ProjectPtr p) { reset(std::move(p)); }
    void reset(ProjectPtr p) {
        items_ = {{"", std::move(p)}};
        pos_ = 0;
        saved_ = 0;
    }
    void push(std::string label, ProjectPtr p);
    bool undo() {
        if (!pos_) return false;
        --pos_;
        return true;
    }
    bool redo() {
        if (pos_ + 1 >= items_.size()) return false;
        ++pos_;
        return true;
    }
    const ProjectPtr& current() const { return items_[pos_].second; }
    std::string undoLabel() const { return pos_ ? items_[pos_].first : ""; }
    std::string redoLabel() const { return pos_ + 1 < items_.size() ? items_[pos_ + 1].first : ""; }
    void amend(ProjectPtr p) { items_[pos_].second = std::move(p); }  // sin paso de deshacer
    void markSaved() { saved_ = pos_; }
    bool dirty() const { return saved_ != pos_; }

private:
    std::vector<std::pair<std::string, ProjectPtr>> items_;
    size_t pos_ = 0, saved_ = 0;
};
}  // namespace fg
