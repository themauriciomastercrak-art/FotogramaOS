#include "document.h"
#include "ai/matte.h"
#include "ai/runtime.h"
#include "models.h"
#include "core/project_io.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QStandardPaths>
#include <cstring>
using namespace fg;

QString cacheDir() {
    const QString d = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(d);
    return d;
}

ImagePtr rasterizeTitle(const TitleSpec& t, int w, int h) {
    QImage q(w, h, QImage::Format_RGBA64_Premultiplied);
    q.fill(Qt::transparent);
    {
        QPainter p(&q);
        p.setRenderHint(QPainter::Antialiasing);
        QFont f(qs(t.font));
        f.setPixelSize(std::max(4, int(t.size * h)));
        f.setBold(t.bold);
        const QString mode = t.active >= 0 ? qs(t.wordMode) : QString();
        QStringList lines = qs(t.text).split('\n');
        if (mode == "single") {  // solo la palabra que suena
            const auto all = qs(t.text).split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
            lines = {all.isEmpty() ? QString() : all[std::min(int(all.size()) - 1, t.active)]};
        }
        const double room = w * (t.box ? .84 : .92);
        if (t.caption && lines.size() == 1 && QFontMetricsF(f).horizontalAdvance(lines[0]) > room) {
            // Dos renglones parejos antes que letra pequeña.
            int best = -1;
            double diff = 1e18;
            for (int i = 0; i < lines[0].size(); ++i)
                if (lines[0][i] == ' ') {
                    const double d = std::abs(QFontMetricsF(f).horizontalAdvance(lines[0].left(i)) -
                                              QFontMetricsF(f).horizontalAdvance(lines[0].mid(i + 1)));
                    if (d < diff) {
                        diff = d;
                        best = i;
                    }
                }
            if (best > 0) lines = {lines[0].left(best), lines[0].mid(best + 1)};
        }
        double widest = 0;
        for (auto& l : lines) widest = std::max(widest, QFontMetricsF(f).horizontalAdvance(l));
        if (widest > room) f.setPixelSize(std::max(4, int(f.pixelSize() * room / widest)));  // cabe siempre
        const QFontMetricsF fm(f);
        const double px = f.pixelSize();
        double y = h / 2. - fm.lineSpacing() * double(lines.size()) / 2;
        int left = t.visible < 0 ? 1 << 20 : t.visible;  // se maqueta entero: el texto no baila al escribirse
        QPainterPath path, boxes, marked, chip;
        int word = 0;
        for (auto& l : lines) {
            const double lw = fm.horizontalAdvance(l), x = (w - lw) / 2;
            if (t.box && !l.isEmpty()) {
                QPainterPath b;
                b.addRoundedRect(
                    QRectF(x - px * .38, y - px * .08, lw + px * .76, fm.lineSpacing() + px * .16), px * .22,
                    px * .22);
                boxes = boxes.united(b);
            }
            if (mode.isEmpty() || mode == "single") {
                const QString part = l.left(std::max(0, left));
                left -= int(l.size()) + 1;
                (mode.isEmpty() ? path : marked).addText(x, y + fm.ascent(), f, part);
            } else
                for (int i = 0; i < l.size();) {
                    if (l[i].isSpace()) {
                        ++i;
                        continue;
                    }
                    int j = i;
                    while (j < l.size() && !l[j].isSpace()) ++j;
                    const double wx = x + fm.horizontalAdvance(l.left(i)), ww = fm.horizontalAdvance(l.mid(i, j - i));
                    const bool on = word == t.active;
                    if (on && mode == "box")
                        chip.addRoundedRect(
                            QRectF(wx - px * .14, y + px * .02, ww + px * .28, fm.lineSpacing() - px * .04), px * .18,
                            px * .18);
                    if (mode != "build" || word <= t.active)
                        (on ? marked : path).addText(wx, y + fm.ascent(), f, l.mid(i, j - i));
                    ++word;
                    i = j;
                }
            y += fm.lineSpacing();
        }
        QPainterPath all = path;
        all.addPath(marked);
        const QColor accent(qs(t.wordColor)), fill(qs(t.color));
        if (t.box) p.fillPath(boxes, QColor(qs(t.boxColor)));
        if (t.shadow) p.fillPath(all.translated(px * .04, px * .05), QColor(0, 0, 0, 150));
        if (t.outline)
            p.strokePath(all, QPen(QColor(12, 12, 16), px * .16, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.fillPath(chip, accent);
        p.fillPath(path, fill);
        p.fillPath(marked, mode == "box" ? (accent.lightnessF() > .62 ? QColor(0x16, 0x17, 0x1b) : QColor(Qt::white))
                                         : accent);
    }
    auto im = std::make_shared<Image>(w, h);
    im->premultiplied = true;
    im->opaque = false;
    for (int y = 0; y < h; ++y) std::memcpy(im->row(y), q.constScanLine(y), size_t(w) * 8);
    return im;
}
static PlaybackEngine::Config engineConfig() {
    PlaybackEngine::Config c;
    c.titles = rasterizeTitle;
    QSettings s;
    c.cacheBytes = size_t(s.value("cacheMB", 1536).toInt()) << 20;
    if (s.value("hwDecode", true).toBool() == false) c.hw = HwDecode::Off;
    return c;
}
Document::Document(QObject* p)
    : QObject(p), engine(engineConfig()), queue(rasterizeTitle), seq_(history_.current()->activeSequence) {
    analysis_.setMaxThreadCount(2);
    proxies_.setMaxThreadCount(1);
    task_.setMaxThreadCount(1);
    sync();
}
Document::~Document() {
    cancel_ = true;
    taskCancel_ = true;
    task_.waitForDone();
    analysis_.waitForDone();
    proxies_.waitForDone();
}

void Document::sync() {
    if (!project()->findSequence(seq_)) seq_ = project()->activeSequence;
    std::set<Id> alive;
    for (auto& t : seq().tracks)
        for (auto& c : t->clips)
            if (sel_.count(c.id)) alive.insert(c.id);
    const bool lost = alive.size() != sel_.size();
    sel_ = std::move(alive);
    engine.setProject(project(), seq_);
    emit changed();
    if (lost) emit selectionChanged();
    if (!preview_) ensureMattes();
}
void Document::openSequence(Id id) {
    if (!project()->findSequence(id)) return;
    preview_.reset();
    seq_ = id;
    sel_.clear();
    sync();
    emit selectionChanged();
}
bool Document::apply(const EditResult& r, const QString& label) {
    preview_.reset();
    if (!r) {
        sync();
        emit message(qs(r.error), false);
        return false;
    }
    history_.push(u8(label), r.project);
    sync();
    emit selectionChanged();
    return true;
}
void Document::setPreview(const EditResult& r) {
    if (r) {
        preview_ = r.project;
        engine.setProject(preview_, seq_);
        emit changed();
    }
}
void Document::cancelPreview() {
    if (preview_) {
        preview_.reset();
        sync();
    }
}
void Document::editSelection(const QString& label, bool commit, const std::function<void(Clip&)>& f,
                             std::optional<TrackKind> kind) {
    std::vector<Id> ids;
    for (auto& t : committed()->findSequence(seq_)->tracks)
        if (!kind || t->kind == *kind)
            for (auto& c : t->clips)
                if (sel_.count(c.id)) ids.push_back(c.id);
    if (ids.empty()) return;
    auto r = edit::modifyClips(*committed(), seq_, ids, f);
    if (commit)
        apply(r, label);
    else
        setPreview(r);
}
void Document::select(std::set<Id> s) {
    if (s == sel_) return;
    sel_ = std::move(s);
    emit selectionChanged();
}
const Clip* Document::primary(TrackKind k) const {
    for (auto& t : seq().tracks)
        if (t->kind == k)
            for (auto& c : t->clips)
                if (sel_.count(c.id)) return &c;
    return nullptr;
}
void Document::newProject(Rational fps, int w, int h) {
    history_.reset(fg::newProject(fps, w, h));
    preview_.reset();
    path_.clear();
    sel_.clear();
    thumbs_.clear();
    strips_.clear();
    peaks_.clear();
    beats_.clear();
    matteFailed_.clear();
    seq_ = history_.current()->activeSequence;
    sync();
    engine.seek(0);
    emit selectionChanged();
    emit mediaReady();
}
bool Document::open(const QString& f) {
    try {
        auto p = loadProject(u8(f));
        newProject({25, 1}, 1920, 1080);
        history_.reset(p);
        seq_ = p->activeSequence;
        path_ = f;
        sync();
        engine.seek(0);
        for (auto& m : p->media) analyse(*m);
        emit mediaReady();
        return true;
    } catch (const std::exception& e) {
        emit message(QString::fromUtf8(e.what()), true);
        return false;
    }
}
bool Document::save(const QString& f) {
    try {
        saveProject(*committed(), u8(f));
        path_ = f;
        history_.markSaved();
        QFile::remove(autosavePath());
        emit changed();
        return true;
    } catch (const std::exception& e) {
        emit message(QString::fromUtf8(e.what()), true);
        return false;
    }
}
QString Document::autosavePath() const { return cacheDir() + "/autosave.fgproj"; }
void Document::autosave() {
    if (dirty()) try {
            saveProject(*committed(), u8(autosavePath()));
        } catch (const std::exception& e) {
            emit message(tr("Autoguardado: ") + QString::fromUtf8(e.what()), true);
        }
}
bool Document::restoreAutosave() {
    if (!open(autosavePath())) return false;
    path_.clear();
    auto p = committed();
    history_.reset(fg::newProject());
    history_.push("Recuperado", p);
    sync();
    return true;
}
void Document::undo() {
    cancelPreview();
    if (history_.undo()) {
        sync();
        emit selectionChanged();
        emit mediaReady();
    }
}
void Document::redo() {
    cancelPreview();
    if (history_.redo()) {
        sync();
        emit selectionChanged();
        emit mediaReady();
    }
}

std::vector<Id> Document::import(const QStringList& files) {
    std::vector<Id> ids, heavy;
    auto p = committed();
    for (auto& f : files) try {
            auto m = probeMedia(u8(QFileInfo(f).absoluteFilePath()));
            if (p->media.empty() && p->sequences.size() == 1 && p->active()->duration() == 0 && m.hasVideo &&
                !m.isImage)  // la primera toma define la secuencia
                p = edit::modifySequence(*p, p->activeSequence, [&](Sequence& s) {
                        s.fps = m.fps;
                        s.width = m.width & ~1;
                        s.height = m.height & ~1;
                    }).project;
            auto r = edit::addMedia(*p, m);
            p = r.project;
            ids.push_back(r.ids[0]);
            if (shouldProxy(m)) heavy.push_back(r.ids[0]);
        } catch (const std::exception& e) {
            emit message(QFileInfo(f).fileName() + ": " + QString::fromUtf8(e.what()), true);
        }
    if (ids.empty()) return ids;
    apply({p, {}, 0, {}}, tr("Importar"));
    for (Id id : ids) analyse(*p->findMedia(id));
    emit mediaReady();
    if (!heavy.empty() && QSettings().value("autoProxy", true).toBool()) makeProxies(heavy);
    return ids;
}
void Document::analyse(const MediaItem& m) {
    analysis_.start([this, m] {
        try {
            if (m.hasVideo) {
                VideoReader r(m.path, HwDecode::Off, 1);
                const int h = 90, w = std::max(2, m.width * h / std::max(1, m.height));
                if (auto im = r.frameAt(m.isImage ? 0 : m.duration / 10, w, h)) {
                    QImage q(w, h, QImage::Format_RGBA64);
                    for (int y = 0; y < h; ++y) std::memcpy(q.scanLine(y), im->row(y), size_t(w) * 8);
                    q = q.convertToFormat(QImage::Format_RGB32);
                    QMetaObject::invokeMethod(this, [this, id = m.id, q] {
                        thumbs_[id] = q;
                        emit mediaReady();
                    });
                }
            }
            if (m.hasVideo && !m.isImage && m.duration > kTicksPerSecond) {  // tira para el timeline
                VideoReader r(m.path, HwDecode::Off, 1);
                QVector<QImage> strip;
                const int h = 60, w = std::max(2, m.width * h / std::max(1, m.height));
                for (int k = 0; k < kStrip && !cancel_; ++k)
                    if (auto im = r.frameAt(m.duration * (2 * k + 1) / (2 * kStrip), w, h)) {
                        QImage q(w, h, QImage::Format_RGBA64);
                        for (int y = 0; y < h; ++y) std::memcpy(q.scanLine(y), im->row(y), size_t(w) * 8);
                        strip << q.convertToFormat(QImage::Format_RGB32);
                    }
                if (strip.size() == kStrip)
                    QMetaObject::invokeMethod(this, [this, id = m.id, strip] {
                        strips_[id] = strip;
                        emit changed();
                    });
            }
            if (m.hasAudio) {
                auto p = computePeaks(m.path, m.duration, cancel_);
                if (!cancel_)
                    QMetaObject::invokeMethod(this, [this, id = m.id, p] {
                        peaks_[id] = p;
                        emit mediaReady();
                    });
            }
        } catch (const std::exception& e) {
            QMetaObject::invokeMethod(
                this, [this, s = qs(m.name) + ": " + QString::fromUtf8(e.what())] { emit message(s, true); });
        }
    });
}
void Document::makeProxies(const std::vector<Id>& ids) {
    for (Id id : ids) {
        auto* m = committed()->findMedia(id);
        if (!m || !m->hasVideo || m->isImage || proxying_.contains(id)) continue;
        proxying_[id] = 0;
        emit mediaReady();
        proxies_.start([this, m = *m] {
            QString err;
            std::string out;
            int last = 0;
            try {
                out = makeProxy(m, u8(cacheDir() + "/proxies"), cancel_, [&](double f) {
                    if (int(f * 50) != last) {
                        last = int(f * 50);
                        QMetaObject::invokeMethod(this, [this, id = m.id, f] {
                            if (proxying_.contains(id)) {
                                proxying_[id] = f;
                                emit mediaReady();
                            }
                        });
                    }
                });
            } catch (const std::exception& e) {
                err = QString::fromUtf8(e.what());
            }
            QMetaObject::invokeMethod(this, [this, m, out, err] {
                proxying_.remove(m.id);
                if (!err.isEmpty()) emit message(tr("Proxy de ") + qs(m.name) + ": " + err, true);
                if (!out.empty())
                    if (auto* cur = committed()->findMedia(m.id)) {
                        MediaItem n = *cur;
                        n.proxyPath = out;
                        apply(edit::replaceMedia(*committed(), n), tr("Proxy"));
                    }
                emit mediaReady();
            });
        });
    }
}
void Document::syncByAudio(const std::vector<Id>& ids) {
    std::vector<MediaItem> ms;
    for (Id id : ids)
        if (auto* m = committed()->findMedia(id); m && m->hasAudio) ms.push_back(*m);
    if (ms.size() < 2) {
        emit message(tr("Selecciona al menos dos medios con audio"), false);
        return;
    }
    emit message(tr("Analizando audio…"), false);
    analysis_.start([this, ms] {
        std::vector<SyncResult> off(ms.size());
        QString err;
        try {
            for (size_t i = 1; i < ms.size(); ++i)
                off[i] = findSyncOffset(ms[0].path, ms[0].duration, ms[i].path, ms[i].duration);
        } catch (const std::exception& e) {
            err = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, ms, off, err] {
            if (!err.isEmpty()) {
                emit message(err, true);
                return;
            }
            Tick lo = 0;
            for (auto& o : off) lo = std::min(lo, o.offset);
            auto p = committed();
            const Tick base = p->findSequence(seq_)->duration();
            QStringList weak;
            for (size_t i = 0; i < ms.size(); ++i) {
                auto nth = [&](TrackKind k) {
                    size_t n = 0;
                    for (auto& t : p->findSequence(seq_)->tracks)
                        if (t->kind == k && n++ == i) return t->id;
                    auto r = edit::addTrack(*p, seq_, k);
                    p = r.project;
                    return r.ids[0];
                };
                const Id v = nth(TrackKind::Video), a = nth(TrackKind::Audio);
                auto r = edit::placeMedia(*p, seq_, ms[i].id, v, a, base + off[i].offset - lo,
                                          PlaceMode::Overwrite);
                if (!r) {
                    emit message(qs(r.error), true);
                    return;
                }
                p = r.project;
                if (i && off[i].confidence < .3) weak << qs(ms[i].name);
            }
            apply({p, {}, 0, {}}, tr("Sincronizar por audio"));
            emit message(weak.isEmpty() ? tr("%1 medios sincronizados").arg(ms.size())
                                        : tr("Coincidencia débil, revisa: ") + weak.join(", "),
                         !weak.isEmpty());
        });
    });
}

namespace {
// Tramo del medio que usa el clip, con un poco de margen para recortar después.
std::pair<Tick, Tick> used(const MediaItem& m, const Clip& c, Tick margin) {
    if (m.isImage) return {0, 0};
    return {std::max<Tick>(0, c.in - margin), std::min(m.duration, c.sourceAt(c.duration) + margin)};
}
bool covered(const MediaItem& m, const Clip& c) {
    const auto [a, b] = used(m, c, 0);
    const Tick tol = frameDuration(m.fps) * 2;
    return !m.mattePath.empty() && (m.isImage || (m.matteFrom <= a + tol && m.matteTo >= b - tol));
}
}  // namespace
void Document::editTransform(const QString& label, bool commit, const std::function<void(Transform&)>& f) {
    std::vector<Id> ids;
    for (auto& t : committed()->findSequence(seq_)->tracks)
        if (t->kind == TrackKind::Video)
            for (auto& c : t->clips)
                if (sel_.count(c.id)) ids.push_back(c.id);
    if (ids.empty()) return;
    auto r = edit::transform(*committed(), seq_, ids, engine.position(), f);
    if (commit)
        apply(r, label);
    else
        setPreview(r);
}
void retimeWords(Clip& c) {
    if (c.title.words.empty()) return;
    const int n = int(qs(c.title.text).split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).size());
    if (!n || n == int(c.title.words.size())) return;
    c.title.words.clear();
    for (int i = 0; i < n; ++i)
        c.title.words.push_back(toSeconds(c.curveOffset) + toSeconds(c.duration) * i / n);
}
bool Document::mattesPending() const {
    for (auto& t : seq().tracks)
        for (auto& c : t->clips)
            if (c.cutout != Cutout::None && c.source == SourceKind::Media)
                if (auto* m = committed()->findMedia(c.sourceId); m && !covered(*m, c) && !matteFailed_.count(m->path))
                    return true;
    return false;
}
bool Document::startTask(const QString& label, Work work) {
    if (taskBusy()) {
        emit message(tr("Espera a que termine: %1").arg(taskLabel_), false);
        return false;
    }
    taskLabel_ = label;
    taskProgress_ = 0;
    taskCancel_ = false;
    emit taskChanged();
    task_.start([this, work = std::move(work)] {
        Finish done;
        QString err;
        try {
            done = work(taskCancel_, [this](double f) { taskProgress_ = f; });
        } catch (const std::exception& e) {
            err = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, done, err] {
            taskLabel_.clear();
            emit taskChanged();
            QMetaObject::invokeMethod(this, &Document::ensureMattes, Qt::QueuedConnection);
            if (taskCancel_)
                emit message(tr("Cancelado"), false);
            else if (!err.isEmpty())
                emit message(err, true);
            else if (done)
                done();
        });
    });
    return true;
}
void Document::makeCaptions(const QString& dir, Id track, const ai::CaptionOptions& o, const TitleSpec& style, double y) {
    startTask(tr("Escuchando y escribiendo los subtítulos"),
              [=, this, p = committed(), seq = seq_](const std::atomic<bool>& c, const ai::Progress& f) -> Finish {
                  const auto pcm = ai::speechAudio(*p, seq, track, c, [&](double q) { f(q * .1); });
                  const auto words = ai::transcribe(pcm, u8(dir), c, [&](double q) { f(.1 + q * .9); });
                  const auto caps = ai::groupCaptions(words, o);
                  return [=, this] {
                      if (caps.empty()) {
                          emit message(tr("No se oyó ninguna voz en la secuencia"), false);
                          return;
                      }
                      if (apply(ai::placeCaptions(*committed(), seq, caps, style, y), tr("Subtítulos automáticos")))
                          emit message(tr("%1 subtítulos listos. Revisa el texto en la lista.").arg(caps.size()), false);
                  };
              });
}
std::vector<Clip> Document::captions() const {
    std::vector<Clip> v;
    for (auto& t : seq().tracks)
        for (auto& c : t->clips)
            if (c.source == SourceKind::Title && c.title.caption) v.push_back(c);
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.start < b.start; });
    return v;
}

EditResult Document::withMatte(const Project& p, Id media, const std::string& path, Tick from, Tick to) {
    auto* m = p.findMedia(media);
    if (!m) return {nullptr, "El medio ya no está en el proyecto", 0, {}};
    MediaItem n = *m;
    n.mattePath = path;
    n.matteFrom = from;
    n.matteTo = to;
    return edit::replaceMedia(p, n);
}
void Document::cutout(Cutout mode) {
    std::vector<Id> ids;
    const auto p = committed();
    for (auto& t : p->findSequence(seq_)->tracks)
        if (t->kind == TrackKind::Video)
            for (auto& c : t->clips)
                if (sel_.count(c.id) && c.source == SourceKind::Media) {
                    ids.push_back(c.id);
                }
    if (ids.empty()) {
        emit message(tr("Selecciona un clip de video o una foto"), false);
        return;
    }
    if (mode != Cutout::None && !ai::available()) {
        emit message(tr("Falta la carpeta «motor» o está incompleta. Vuelve a instalar Fotograma"), true);
        return;
    }
    matteFailed_.clear();
    // Se marca ya: el recorte aparece solo cuando la silueta termina de calcularse (ensureMattes).
    apply(edit::modifyClips(*p, seq_, ids, [&](Clip& c) { c.cutout = mode; }), tr("Fondo"));
}
void Document::ensureMattes() {
    if (taskBusy()) return;
    const auto p = committed();
    for (auto& s : p->sequences)
        for (auto& t : s->tracks)
            for (auto& c : t->clips) {
                if (c.cutout == Cutout::None || c.source != SourceKind::Media) continue;
                auto* m = p->findMedia(c.sourceId);
                if (!m || covered(*m, c) || matteFailed_.count(m->path)) continue;
                auto [a, b] = used(*m, c, kTicksPerSecond);
                if (!m->mattePath.empty()) {  // amplía lo que ya había
                    a = std::min(a, m->matteFrom);
                    b = std::max(b, m->matteTo);
                }
                startTask(tr("Separando a la persona del fondo · %1").arg(qs(m->name)),
                          [this, m = *m, a = a, b = b](const std::atomic<bool>& cancel, const ai::Progress& f) -> Finish {
                              ai::MatteResult r;
                              QString err;
                              try {
                                  r = ai::makeMatte(m, a, b, u8(cacheDir() + "/siluetas"), cancel, f);
                              } catch (const std::exception& e) {
                                  err = QString::fromUtf8(e.what());
                              }
                              if (r.path.empty())  // cancelado o con error: no se reintenta solo
                                  QMetaObject::invokeMethod(this, [this, m] { matteFailed_.insert(m.path); });
                              if (!err.isEmpty()) throw std::runtime_error(u8(err));
                              return [this, r, m] {
                                  // No es una edición del usuario: se incorpora al estado actual sin paso de deshacer.
                                  auto q = withMatte(*committed(), m.id, r.path, r.from, r.to);
                                  if (!q) return;
                                  history_.amend(q.project);
                                  sync();
                                  emit message(tr("Fondo separado"), false);
                              };
                          });
                return;
            }
}
Id Document::musicMedia() const {
    const MediaItem* best = nullptr;
    // Primero lo que suena en la secuencia; si no, lo importado.
    for (auto& t : seq().tracks)
        if (t->kind == TrackKind::Audio)
            for (auto& c : t->clips)
                if (auto* m = project()->findMedia(c.sourceId);
                    c.source == SourceKind::Media && m && !m->hasVideo && (!best || m->duration > best->duration))
                    best = m;
    if (!best)
        for (auto& m : project()->media)
            if (!m->hasVideo && m->hasAudio && (!best || m->duration > best->duration)) best = m.get();
    return best && best->duration > 5 * kTicksPerSecond ? best->id : 0;
}
void Document::beatsOf(Id media, const std::function<void(const Beats&)>& f) {
    if (beats_.contains(media)) {
        f(beats_[media]);
        return;
    }
    auto* m = committed()->findMedia(media);
    if (!m) return;
    startTask(tr("Buscando el ritmo de %1").arg(qs(m->name)),
              [=, this, m = *m](const std::atomic<bool>& c, const ai::Progress&) -> Finish {
                  const Beats b = findBeats(m.path, m.duration, c);
                  return [=, this] {
                      beats_[media] = b;
                      f(b);
                  };
              });
}
void Document::withBeats(const std::function<void(const std::vector<Tick>&, double)>& f) {
    const Id id = musicMedia();
    const Clip* c = nullptr;
    for (auto& t : seq().tracks)
        if (t->kind == TrackKind::Audio)
            for (auto& k : t->clips)
                if (!c && k.source == SourceKind::Media && k.sourceId == id) c = &k;
    if (!id || !c) {
        emit message(tr("Pon primero una música en el timeline"), false);
        return;
    }
    beatsOf(id, [=, this, clip = *c](const Beats& b) {
        if (b.at.size() < 4 || b.confidence < .08) {
            emit message(tr("Esa música no tiene un ritmo claro"), false);
            return;
        }
        std::vector<Tick> v;  // del archivo a la secuencia
        for (Tick t : b.at) {
            const Tick local = Tick(double(t - clip.in) / std::max(.05, clip.speed.isUnity() ? 1. : clip.speed.speedAt(0)));
            if (local >= 0 && local <= clip.duration) v.push_back(clip.start + local);
        }
        f(v, b.bpm);
    });
}
ProjectPtr Document::freeTrack(ProjectPtr p, TrackKind k, Tick a, Tick b, Id& track, const QString& name) const {
    track = 0;
    const auto& ts = p->findSequence(seq_)->tracks;
    auto busy = [&](const Track& t) {
        return std::any_of(t.clips.begin(), t.clips.end(), [&](const Clip& c) { return c.end() > a && c.start < b; });
    };
    if (k == TrackKind::Video) {  // de arriba abajo, hasta la última pista libre sin nada encima
        for (auto it = ts.rbegin(); it != ts.rend(); ++it) {
            if ((*it)->kind != k || (*it)->name == "Subtítulos") continue;
            if (busy(**it)) break;
            if (!(*it)->locked) track = (*it)->id;
        }
        // Una secuencia vacía no pone texto ni stickers en la pista principal.
        if (track && track == ts.front()->id && p->findSequence(seq_)->duration() > 0) track = 0;
    } else
        for (auto& t : ts)
            if (t->kind == k && !t->locked && !busy(*t) && (name.isEmpty() || t->name == u8(name))) {
                track = t->id;
                break;
            }
    if (track) return p;
    auto r = edit::addTrack(*p, seq_, k);
    track = r.ids[0];
    if (!name.isEmpty())
        r = edit::modifyTrack(*r.project, seq_, track, [&](Track& t) { t.name = u8(name); });
    return r.project;
}
bool Document::placeAudio(const QString& file, Tick at, const QString& trackName, const QString& label) {
    try {
        auto p = committed();
        Id media = 0;
        for (auto& m : p->media)
            if (qs(m->path) == QFileInfo(file).absoluteFilePath()) media = m->id;
        MediaItem m;
        if (!media) {
            m = probeMedia(u8(QFileInfo(file).absoluteFilePath()));
            auto r = edit::addMedia(*p, m);
            if (!r) throw std::runtime_error(r.error);
            p = r.project;
            media = r.ids[0];
        }
        m = *p->findMedia(media);
        at = snapToFrame(at, seq().fps);
        const Tick fr = frameDuration(seq().fps);
        Clip c;
        c.sourceId = media;
        c.name = u8(label);
        c.start = at;
        c.duration = std::max(fr, m.duration / fr * fr);
        Id track;
        p = freeTrack(p, TrackKind::Audio, c.start, c.end(), track, trackName);
        auto r = edit::place(*p, seq_, {{track, c}}, PlaceMode::Overwrite);
        if (!apply(r, label)) return false;
        analyse(m);
        select({r.ids[0]});
        emit mediaReady();
        return true;
    } catch (const std::exception& e) {
        emit message(QString::fromUtf8(e.what()), true);
        return false;
    }
}
bool Document::addSticker(const QString& file, const QString& name) {
    try {
        auto p = committed();
        Id media = 0;
        for (auto& m : p->media)
            if (qs(m->path) == QFileInfo(file).absoluteFilePath()) media = m->id;
        if (!media) {
            auto m = probeMedia(u8(QFileInfo(file).absoluteFilePath()));
            m.name = u8(name);
            auto r = edit::addMedia(*p, m);
            if (!r) throw std::runtime_error(r.error);
            p = r.project;
            media = r.ids[0];
        }
        Clip c;
        c.sourceId = media;
        c.name = u8(name);
        c.start = snapToFrame(engine.position(), seq().fps);
        c.duration = snapToFrame(3 * kTicksPerSecond, seq().fps);
        c.xf.scale = .3;
        c.xf.y = -.18;
        Id track;
        p = freeTrack(p, TrackKind::Video, c.start, c.end(), track);
        auto r = edit::place(*p, seq_, {{track, c}}, PlaceMode::Overwrite);
        if (!apply(r, tr("Sticker"))) return false;
        analyse(*committed()->findMedia(media));
        select({r.ids[0]});
        return true;
    } catch (const std::exception& e) {
        emit message(QString::fromUtf8(e.what()), true);
        return false;
    }
}
void Document::speak(const QString& text, const QString& dir, double speed, bool asText) {
    const Tick at = engine.position();
    startTask(tr("Leyendo el texto"),
              [=, this](const std::atomic<bool>& c, const ai::Progress& f) -> Finish {
                  f(.2);
                  const auto s = ai::speak(u8(text), u8(dir), speed, c);
                  const QString file =
                      recordingsDir() + "/" + tr("Lectura %1.wav").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH.mm.ss.zzz"));
                  writeWav(u8(file), s.samples.data(), s.samples.size(), 1, s.rate);
                  return [=, this] {
                      if (!placeAudio(file, at, tr("Voz"), tr("Lectura: %1").arg(text.left(24)))) return;
                      if (!asText) return;
                      const Tick dur = snapToFrame(sampleToTick(std::int64_t(s.samples.size()), s.rate), seq().fps);
                      Clip t;
                      t.source = SourceKind::Title;
                      t.name = "Texto";
                      t.title.text = u8(text);
                      t.title.caption = false;
                      t.title.size = .045;
                      t.title.outline = true;
                      t.title.shadow = false;
                      t.xf.y = .25;
                      t.start = snapToFrame(at, seq().fps);
                      t.duration = dur;
                      Id track;
                      auto p = freeTrack(committed(), TrackKind::Video, t.start, t.end(), track);
                      apply(edit::place(*p, seq_, {{track, t}}, PlaceMode::Overwrite), tr("Texto de la lectura"));
                  };
              });
}
