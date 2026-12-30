// Estado de la aplicación: historial, selección, motor y trabajos en segundo plano. Único punto por el que la
// UI edita.
#pragma once
#include "ai/speech.h"
#include "core/edit.h"
#include "engine/exporter.h"
#include "engine/playback.h"
#include "media/analysis.h"
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSettings>
#include <QThreadPool>
#include <QVector>
#include <set>

inline std::string u8(const QString& s) { return s.toUtf8().toStdString(); }
inline QString qs(const std::string& s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
fg::ImagePtr rasterizeTitle(const fg::TitleSpec&, int w, int h);

class Document : public QObject {
    Q_OBJECT
public:
    explicit Document(QObject* parent = nullptr);
    ~Document() override;
    const fg::ProjectPtr& project() const { return preview_ ? preview_ : history_.current(); }
    fg::Id seqId() const { return seq_; }
    const fg::Sequence& seq() const { return *project()->findSequence(seq_); }
    void openSequence(fg::Id);

    bool apply(const fg::EditResult&, const QString& label);  // confirma y añade al historial
    void setPreview(const fg::EditResult&);  // durante un arrastre: se ve y se reproduce, no se guarda
    void cancelPreview();
    const fg::ProjectPtr& committed() const { return history_.current(); }
    // Modifica los clips seleccionados del tipo dado; commit=false mientras se arrastra el control.
    void editSelection(const QString& label, bool commit, const std::function<void(fg::Clip&)>&,
                       std::optional<fg::TrackKind> kind = {});

    // Posición, tamaño, giro y opacidad de lo seleccionado, en el instante del cabezal (crea puntos si hay animación).
    void editTransform(const QString& label, bool commit, const std::function<void(fg::Transform&)>&);

    const std::set<fg::Id>& selection() const { return sel_; }
    void select(std::set<fg::Id>);
    std::vector<fg::Id> selected() const { return {sel_.begin(), sel_.end()}; }
    const fg::Clip* primary(fg::TrackKind) const;  // clip que muestran inspector y color

    void newProject(fg::Rational fps, int w, int h);
    bool open(const QString& path);
    bool save(const QString& path);
    const QString& path() const { return path_; }
    bool dirty() const { return history_.dirty(); }
    void undo();
    void redo();
    QString undoLabel() const { return qs(history_.undoLabel()); }
    QString redoLabel() const { return qs(history_.redoLabel()); }
    QString autosavePath() const;
    void autosave();
    bool restoreAutosave();

    std::vector<fg::Id> import(const QStringList& files);
    void makeProxies(const std::vector<fg::Id>& media);
    void syncByAudio(const std::vector<fg::Id>& media);  // coloca los medios en pistas distintas, alineados
    QImage thumbnail(fg::Id media) const { return thumbs_.value(media); }
    static constexpr int kStrip = 10;
    // Fotograma representativo del medio cerca de t (o la miniatura si la tira aún no está).
    QImage frameNear(fg::Id media, fg::Tick t, fg::Tick duration) const {
        const auto it = strips_.constFind(media);
        if (it == strips_.constEnd() || duration <= 0) return thumbs_.value(media);
        return it->at(int(std::clamp<fg::Tick>(t * kStrip / duration, 0, kStrip - 1)));
    }
    // Trabajo largo en segundo plano, de uno en uno. `work` devuelve lo que hay que hacer al terminar, en el hilo de
    // la interfaz.
    using Finish = std::function<void()>;
    using Work = std::function<Finish(const std::atomic<bool>&, const fg::ai::Progress&)>;
    bool startTask(const QString& label, Work);
    void cancelTask() { taskCancel_ = true; }
    bool taskBusy() const { return !taskLabel_.isEmpty(); }
    const QString& taskLabel() const { return taskLabel_; }
    double taskProgress() const { return taskProgress_; }

    void makeCaptions(const QString& modelDir, fg::Id track, const fg::ai::CaptionOptions&, const fg::TitleSpec& style,
                      double y);
    std::vector<fg::Clip> captions() const;  // en orden
    bool mattesPending() const;
    void ensureMattes();
    void cutout(fg::Cutout);                 // fondo de los clips seleccionados
    void speak(const QString& text, const QString& voiceDir, double speed, bool asText);
    void withBeats(const std::function<void(const std::vector<fg::Tick>&, double bpm)>&);  // golpes de la música de la secuencia
    void beatsOf(fg::Id media, const std::function<void(const fg::Beats&)>&);
    fg::Id musicMedia() const;  // el medio de solo audio más largo del proyecto
    bool placeAudio(const QString& file, fg::Tick at, const QString& track, const QString& label);
    bool addSticker(const QString& file, const QString& name);
    // Primera pista libre entre a y b que quede por encima de lo que hay; si no existe, la crea.
    fg::ProjectPtr freeTrack(fg::ProjectPtr, fg::TrackKind, fg::Tick a, fg::Tick b, fg::Id& track,
                             const QString& name = {}) const;

    fg::PeaksPtr peaks(fg::Id media) const { return peaks_.value(media); }
    double proxyProgress(fg::Id media) const { return proxying_.value(media, -1); }

    fg::PlaybackEngine engine;
    fg::RenderQueue queue;
signals:
    void changed();
    void selectionChanged();
    void mediaReady();
    void message(const QString&, bool error);
    void taskChanged();

private:
    void sync();
    void analyse(const fg::MediaItem&);
    static fg::EditResult withMatte(const fg::Project&, fg::Id media, const std::string&, fg::Tick, fg::Tick);
    QHash<fg::Id, fg::Beats> beats_;
    QString taskLabel_;
    std::atomic<double> taskProgress_{0};
    std::atomic<bool> taskCancel_{false};
    std::set<std::string> matteFailed_;
    fg::History history_{fg::newProject()};
    fg::ProjectPtr preview_;
    fg::Id seq_;
    std::set<fg::Id> sel_;
    QString path_;
    QHash<fg::Id, QImage> thumbs_;
    QHash<fg::Id, QVector<QImage>> strips_;
    QHash<fg::Id, fg::PeaksPtr> peaks_;
    QHash<fg::Id, double> proxying_;
    QThreadPool analysis_, proxies_, task_;
    std::atomic<bool> cancel_{false};
};
QString cacheDir();
void retimeWords(fg::Clip&);  // reparte los tiempos si cambió el número de palabras
