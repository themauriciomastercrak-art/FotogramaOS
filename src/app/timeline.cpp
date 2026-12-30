#include "timeline.h"
#include "engine/looks.h"
#include "widgets.h"
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <algorithm>
#include <cmath>
using namespace fg;

Timeline::Timeline(Document& d, QWidget* p)
    : QWidget(p), doc_(d), h_(new QScrollBar(Qt::Horizontal, this)), v_(new QScrollBar(Qt::Vertical, this)) {
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
    setAcceptDrops(true);
    setMinimumHeight(160);
    setAttribute(Qt::WA_OpaquePaintEvent);
    connect(h_, &QScrollBar::valueChanged, this, [this](int v) {
        left_ = v / 100.;
        update();
    });
    connect(v_, &QScrollBar::valueChanged, this, [this](int v) {
        top_ = v;
        update();
    });
    connect(&d, &Document::changed, this, [this] {
        updateBars();
        update();
    });
    connect(&d, &Document::selectionChanged, this, qOverload<>(&QWidget::update));
    connect(&d, &Document::mediaReady, this, qOverload<>(&QWidget::update));
}
std::vector<Timeline::Row> Timeline::rows() const {
    std::vector<Row> r;
    int y = kRuler - top_;
    const auto& t = doc_.seq().tracks;
    for (size_t i = t.size(); i-- > 0;)
        if (t[i]->kind == TrackKind::Video) {
            r.push_back({i, y, kRow});
            y += kRow + 2;
        }
    y += 5;
    for (size_t i = 0; i < t.size(); ++i)
        if (t[i]->kind == TrackKind::Audio) {
            r.push_back({i, y, kRow});
            y += kRow + 2;
        }
    return r;
}
void Timeline::updateBars() {
    const double span = std::max(1., (width() - kHead - kScroll) / pps_),
                 total = toSeconds(doc_.seq().duration()) + span * .5;
    {
        QSignalBlocker b(h_);
        h_->setRange(0, int(std::max(0., total - span * .7) * 100));
        h_->setPageStep(int(span * 100));
        h_->setSingleStep(int(span * 10));
        h_->setValue(int(left_ * 100));
    }
    const auto r = rows();
    const int content = r.empty() ? 0 : r.back().y + r.back().h + top_ - kRuler,
              view = height() - kRuler - kScroll;
    {
        QSignalBlocker b(v_);
        v_->setRange(0, std::max(0, content - view));
        v_->setPageStep(view);
        top_ = std::min(top_, v_->maximum());
        v_->setValue(top_);
    }
}
void Timeline::resizeEvent(QResizeEvent*) {
    h_->setGeometry(kHead, height() - kScroll, width() - kHead - kScroll, kScroll);
    v_->setGeometry(width() - kScroll, kRuler, kScroll, height() - kRuler - kScroll);
    updateBars();
}
void Timeline::zoom(double f, double ax) {
    if (ax < 0) {
        ax = x(head_);
        if (ax < kHead || ax > width()) ax = (width() + kHead) / 2.;
    }
    const double s = (ax - kHead) / pps_ + left_;
    pps_ = std::clamp(pps_ * f, .02, 4000.);
    left_ = std::max(0., s - (ax - kHead) / pps_);
    updateBars();
    update();
}
void Timeline::fit() {
    const double d = toSeconds(doc_.seq().duration());
    if (d > 0) {
        pps_ = std::clamp((width() - kHead - 40) / d, .02, 4000.);
        left_ = 0;
        updateBars();
        update();
    }
}
void Timeline::setTool(Tool t) {
    tool_ = t;
    emit toolChanged();
    updateCursor(hit(mapFromGlobal(QCursor::pos())));
}
void Timeline::setPlayhead(Tick t, bool follow) {
    if (t == head_) return;
    const double a = x(head_);
    head_ = t;
    const double b = x(t);
    if (follow && drag_ == Drag::None && (b > width() - kScroll - 30 || b < kHead)) {
        left_ = std::max(0., toSeconds(t) - (width() - kHead) / pps_ * .1);
        updateBars();
        update();
        return;
    }
    update(QRect(int(a) - 7, 0, 15, height()));
    update(QRect(int(b) - 7, 0, 15, height()));
}
Id Timeline::targetTrack(TrackKind k) const {
    const Id want = k == TrackKind::Video ? targetV_ : targetA_;
    Id first = 0;
    for (auto& t : doc_.seq().tracks)
        if (t->kind == k && !t->locked) {
            if (t->id == want) return want;
            if (!first) first = t->id;
        }
    return first;
}

Timeline::Hit Timeline::hit(QPointF p) const {
    Hit r;
    if (p.y() < kRuler) return r;
    const auto rs = rows();
    for (size_t i = 0; i < rs.size(); ++i)
        if (p.y() >= rs[i].y && p.y() < rs[i].y + rs[i].h) {
            r.row = int(i);
            r.track = doc_.seq().tracks[rs[i].track].get();
            if (p.x() < kHead) return r;
            const Tick t = tick(p.x());
            r.clip = r.track->clipAt(t);
            if (!r.clip) {
                r.clip = r.track->clipAt(tick(p.x() - 5));
                if (!r.clip) r.clip = r.track->clipAt(tick(p.x() + 5));
            }
            if (r.clip) {
                const double a = x(r.clip->start), b = x(r.clip->end()), g = std::min(7., (b - a) / 3);
                r.head = p.x() < a + g;
                r.tail = !r.head && p.x() > b - g;
            }
            return r;
        }
    return r;
}
void Timeline::updateCursor(const Hit& h) {
    if (!h.clip) {
        setCursor(Qt::ArrowCursor);
        return;
    }
    if (tool_ == Tool::Razor)
        setCursor(Qt::CrossCursor);
    else if (tool_ == Tool::Slip || tool_ == Tool::Slide)
        setCursor(Qt::SizeHorCursor);
    else
        setCursor(h.head || h.tail ? (tool_ == Tool::Roll ? Qt::SplitHCursor : Qt::SizeHorCursor)
                                   : Qt::ArrowCursor);
}
void Timeline::buildSnaps(const std::set<Id>& mv) {
    snaps_ = {0, head_};
    for (auto& m : doc_.seq().markers) {
        snaps_.push_back(m.at);
        if (m.duration) snaps_.push_back(m.at + m.duration);
    }
    for (auto& t : doc_.seq().tracks)
        for (auto& c : t->clips)
            if (!mv.count(c.id)) {
                snaps_.push_back(c.start);
                snaps_.push_back(c.end());
            }
    std::sort(snaps_.begin(), snaps_.end());
}
Tick Timeline::snapDelta(const std::vector<Tick>& edges, Tick d) {
    snapLine_ = -1;
    d = snapToFrame(d, doc_.seq().fps);
    if (!snap_) return d;
    const Tick lim = fromSeconds(8 / pps_);
    Tick best = lim + 1, out = d;
    for (Tick e : edges) {
        auto it = std::lower_bound(snaps_.begin(), snaps_.end(), e + d - lim);
        for (; it != snaps_.end() && *it <= e + d + lim; ++it) {
            const Tick k = *it - (e + d);
            if (std::abs(k) < best) {
                best = std::abs(k);
                out = d + k;
                snapLine_ = *it;
            }
        }
    }
    return out;
}
void Timeline::mousePressEvent(QMouseEvent* e) {
    from_ = cur_ = e->position();
    moved_ = false;
    pending_ = {};
    const Hit h = hit(from_);
    if (e->button() == Qt::MiddleButton) {
        drag_ = Drag::Pan;
        panLeft_ = left_;
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    if (from_.x() < kHead) {  // cabecera de pista
        if (!h.track) return;
        const int bx = int(from_.x());
        const auto r = rows()[size_t(h.row)];
        const bool low = from_.y() > r.y + 28;
        const Id id = h.track->id;
        if (low && bx >= 34 && bx < 124) {
            const int b = (bx - 34) / 30;
            doc_.apply(edit::modifyTrack(*doc_.committed(), doc_.seqId(), id,
                                         [&](Track& t) {
                                             if (b == 0)
                                                 t.locked = !t.locked;
                                             else if (t.kind == TrackKind::Video) {
                                                 if (b == 1) t.enabled = !t.enabled;
                                             } else if (b == 1)
                                                 t.strip.mute = !t.strip.mute;
                                             else
                                                 t.strip.solo = !t.strip.solo;
                                         }),
                       tr("Pista"));
        } else {
            (h.track->kind == TrackKind::Video ? targetV_ : targetA_) = id;
            update();
        }
        return;
    }
    if (from_.y() < kRuler) {
        drag_ = Drag::Scrub;
        emit scrubbed(std::max<Tick>(
            0, snapToFrame(tick(from_.x()) - frameDuration(doc_.seq().fps) / 2, doc_.seq().fps)));
        return;
    }
    if (!h.clip) {
        if (!(e->modifiers() & Qt::ControlModifier)) doc_.select({});
        drag_ = Drag::Marquee;
        return;
    }
    clip_ = h.clip->id;
    kind_ = h.track->kind;
    fromRow_ = h.row;
    const bool solo = e->modifiers() & Qt::AltModifier;
    if (tool_ == Tool::Razor) {
        const Tick at = snapToFrame(tick(from_.x()), doc_.seq().fps);
        doc_.apply(edit::split(*doc_.committed(), doc_.seqId(), at,
                               solo ? std::vector<Id>{clip_}
                                    : edit::withLinked(*doc_.project(), doc_.seqId(), {clip_})),
                   tr("Cortar"));
        return;
    }
    auto linked = solo ? std::vector<Id>{clip_} : edit::withLinked(*doc_.project(), doc_.seqId(), {clip_});
    auto sel = doc_.selection();
    if (e->modifiers() & Qt::ControlModifier) {
        const bool on = sel.count(clip_);
        for (Id i : linked) {
            if (on)
                sel.erase(i);
            else
                sel.insert(i);
        }
    } else if (!sel.count(clip_) || solo)
        sel = {linked.begin(), linked.end()};
    const Clip c = *h.clip;
    const bool head = h.head, tail = h.tail;
    edge_ = head ? Edge::Head : Edge::Tail;
    doc_.select(sel);
    moving_ = doc_.selected();
    if (moving_.empty()) return;
    if (tool_ == Tool::Slip)
        drag_ = Drag::Slip;
    else if (tool_ == Tool::Slide)
        drag_ = Drag::Slide;
    else if (head || tail)
        drag_ = tool_ == Tool::Roll ? Drag::Roll : Drag::Trim;
    else if (tool_ == Tool::Select)
        drag_ = Drag::Move;
    else
        drag_ = Drag::None;
    if (drag_ == Drag::Roll && tail) {
        const Track* t = nullptr;
        doc_.project()->findClip(doc_.seqId(), clip_, &t);
        const int i = t->indexOf(clip_);
        if (size_t(i) + 1 < t->clips.size()) clip_ = t->clips[size_t(i) + 1].id;
    }
    edges_.clear();
    if (drag_ == Drag::Move) {
        for (Id i : moving_)
            if (auto* q = doc_.project()->findClip(doc_.seqId(), i)) {
                edges_.push_back(q->start);
                edges_.push_back(q->end());
            }
    } else if (drag_ == Drag::Slide)
        edges_ = {c.start, c.end()};
    else
        edges_ = {head ? c.start : c.end()};
    std::set<Id> ex(moving_.begin(), moving_.end());
    buildSnaps(ex);
}
void Timeline::dragTo(QPointF p, Qt::KeyboardModifiers) {
    const auto& base = *doc_.committed();
    const Id s = doc_.seqId();
    const Tick raw = fromSeconds((p.x() - from_.x()) / pps_),
               d = drag_ == Drag::Slip ? snapToFrame(raw, doc_.seq().fps) : snapDelta(edges_, raw);
    EditResult r;
    switch (drag_) {
        case Drag::Move: {
            const auto rs = rows();
            int row = fromRow_;
            for (size_t i = 0; i < rs.size(); ++i)
                if (p.y() >= rs[i].y && p.y() < rs[i].y + rs[i].h + 1) row = int(i);
            const auto& ts = base.findSequence(s)->tracks;
            const size_t a = rs[size_t(fromRow_)].track, b = rs[size_t(row)].track;
            const int td = ts[b]->kind == ts[a]->kind ? int(b) - int(a) : 0;
            if (d || td)
                r = edit::move(base, s, moving_, d, td, kind_);
            else {
                doc_.cancelPreview();
                pending_ = {};
                return;
            }
            break;
        }
        case Drag::Trim:
            r = edit::trim(base, s, clip_, edge_, d, tool_ == Tool::Ripple);
            break;
        case Drag::Roll:
            r = edit::roll(base, s, clip_, d);
            break;
        case Drag::Slip:
            r = edit::slip(base, s, clip_, -d);
            break;
        case Drag::Slide:
            r = edit::slide(base, s, clip_, d);
            break;
        default:
            return;
    }
    if (r) {
        pending_ = r;
        doc_.setPreview(r);
    } else if (!r.error.empty())
        emit doc_.message(qs(r.error), false);
}
void Timeline::mouseMoveEvent(QMouseEvent* e) {
    cur_ = e->position();
    if (!(e->buttons() & (Qt::LeftButton | Qt::MiddleButton))) {
        updateCursor(hit(cur_));
        return;
    }
    if (drag_ == Drag::Pan) {
        left_ = std::max(0., panLeft_ - (cur_.x() - from_.x()) / pps_);
        updateBars();
        update();
        return;
    }
    if (drag_ == Drag::Scrub) {
        emit scrubbed(std::max<Tick>(
            0, snapToFrame(tick(cur_.x()) - frameDuration(doc_.seq().fps) / 2, doc_.seq().fps)));
        return;
    }
    if (drag_ == Drag::Marquee) {
        const QRectF q = QRectF(from_, cur_).normalized();
        std::set<Id> s;
        for (auto& r : rows())
            if (q.bottom() > r.y && q.top() < r.y + r.h)
                for (auto& c : doc_.seq().tracks[r.track]->clips)
                    if (x(c.end()) > q.left() && x(c.start) < q.right()) s.insert(c.id);
        auto v = edit::withLinked(*doc_.project(), doc_.seqId(), {s.begin(), s.end()});
        doc_.select({v.begin(), v.end()});
        update();
        return;
    }
    if (drag_ == Drag::None) return;
    if (!moved_ && (cur_ - from_).manhattanLength() < 4) return;
    moved_ = true;
    dragTo(cur_, e->modifiers());
}
void Timeline::mouseReleaseEvent(QMouseEvent*) {
    const auto d = std::exchange(drag_, Drag::None);
    snapLine_ = -1;
    if (pending_) {
        static const std::map<Drag, const char*> names{{Drag::Move, "Mover"},
                                                       {Drag::Trim, "Recortar"},
                                                       {Drag::Roll, "Roll"},
                                                       {Drag::Slip, "Slip"},
                                                       {Drag::Slide, "Slide"}};
        auto r = std::exchange(pending_, {});
        if (r.applied || d == Drag::Move)
            doc_.apply(r, tr(names.at(d)));
        else
            doc_.cancelPreview();
    }
    update();
}
void Timeline::mouseDoubleClickEvent(QMouseEvent* e) {
    const Hit h = hit(e->position());
    if (h.clip && h.clip->source == SourceKind::Sequence) emit openNested(h.clip->sourceId);
}
void Timeline::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && drag_ != Drag::None) {
        drag_ = Drag::None;
        pending_ = {};
        snapLine_ = -1;
        doc_.cancelPreview();
        update();
    } else
        QWidget::keyPressEvent(e);
}
void Timeline::wheelEvent(QWheelEvent* e) {
    const QPoint a = e->angleDelta();
    const double d = a.y() ? a.y() : a.x();
    if (e->modifiers() & Qt::ControlModifier)
        zoom(std::pow(1.0015, d), e->position().x());
    else if (e->modifiers() & Qt::AltModifier || a.x()) {
        left_ = std::max(0., left_ - (a.x() ? a.x() : a.y()) * .6 / pps_);
        updateBars();
        update();
    } else if (v_->maximum() > 0 && (e->modifiers() & Qt::ShiftModifier || e->position().x() < kHead))
        v_->setValue(v_->value() - int(d / 3));
    else {
        left_ = std::max(0., left_ - d * .6 / pps_);
        updateBars();
        update();
    }
    e->accept();
}
void Timeline::contextMenuEvent(QContextMenuEvent* e) {
    const Hit h = hit(e->pos());
    QMenu m;
    const Id s = doc_.seqId();
    if (e->pos().x() < kHead || !h.clip) {
        m.addAction(tr("Añadir pista de video"), [&] {
            doc_.apply(edit::addTrack(*doc_.committed(), s, TrackKind::Video), tr("Añadir pista"));
        });
        m.addAction(tr("Añadir pista de audio"), [&] {
            doc_.apply(edit::addTrack(*doc_.committed(), s, TrackKind::Audio), tr("Añadir pista"));
        });
        if (h.track) {
            const Id t = h.track->id;
            m.addAction(tr("Eliminar pista %1").arg(qs(h.track->name)), [&, t] {
                doc_.apply(edit::removeTrack(*doc_.committed(), s, t), tr("Eliminar pista"));
            });
        }
    } else {
        const Id id = h.clip->id;
        if (!doc_.selection().count(id)) {
            auto v = edit::withLinked(*doc_.project(), s, {id});
            doc_.select({v.begin(), v.end()});
        }
        const auto sel = doc_.selected();
        const bool on = h.clip->enabled;
        const Id nested = h.clip->source == SourceKind::Sequence ? h.clip->sourceId : 0;
        m.addAction(on ? tr("Desactivar clip") : tr("Activar clip"), [&] {
            doc_.apply(edit::modifyClips(*doc_.committed(), s, sel, [&](Clip& c) { c.enabled = !on; }),
                       tr("Activar clip"));
        });
        m.addAction(tr("Desenlazar video y audio"), [&] {
            doc_.apply(edit::modifyClips(*doc_.committed(), s, sel, [](Clip& c) { c.linkId = 0; }),
                       tr("Desenlazar"));
        });
        m.addAction(tr("Anidar selección"),
                    [&] { doc_.apply(edit::nest(*doc_.committed(), s, sel), tr("Anidar")); });
        if (nested) m.addAction(tr("Abrir secuencia anidada"), [&] { emit openNested(nested); });
        m.addSeparator();
        m.addAction(tr("Borrar"),
                    [&] { doc_.apply(edit::remove(*doc_.committed(), s, sel, false), tr("Borrar")); });
        m.addAction(tr("Borrar y cerrar hueco"), [&] {
            doc_.apply(edit::remove(*doc_.committed(), s, sel, true), tr("Borrar con ripple"));
        });
    }
    m.exec(e->globalPos());
}
std::pair<std::vector<Id>, bool> Timeline::dropped(const QMimeData* m) const {
    std::vector<Id> v;
    if (m->hasFormat("application/x-fotograma-media"))
        for (auto& s : m->data("application/x-fotograma-media").split(',')) v.push_back(s.toLongLong());
    return {v, m->hasUrls()};
}
void Timeline::dragEnterEvent(QDragEnterEvent* e) {
    if (e->mimeData()->hasFormat("application/x-fotograma-look")) {
        e->acceptProposedAction();
        return;
    }
    auto [v, u] = dropped(e->mimeData());
    if (!v.empty() || u) {
        buildSnaps({});
        e->acceptProposedAction();
    }
}
void Timeline::dragMoveEvent(QDragMoveEvent* e) {
    if (e->mimeData()->hasFormat("application/x-fotograma-look")) {
        const Hit h = hit(e->position());
        lookOver_ = h.clip && h.track->kind == TrackKind::Video ? h.clip->id : 0;
        const bool free =
            e->mimeData()->data("application/x-fotograma-look").startsWith("te") ||
            e->mimeData()->data("application/x-fotograma-look").startsWith("s");  // texto, plantillas, stickers, sonidos
        e->setAccepted(lookOver_ || free);
        update();
        return;
    }
    Tick t = std::max<Tick>(0, tick(e->position().x()));
    dropAt_ = std::max<Tick>(0, snapDelta({0}, t));
    snapLine_ = dropAt_;
    dropRow_ = hit(e->position()).row;
    e->acceptProposedAction();
    update();
}
void Timeline::dragLeaveEvent(QDragLeaveEvent*) {
    dropAt_ = snapLine_ = -1;
    lookOver_ = 0;
    update();
}
void Timeline::dropEvent(QDropEvent* e) {
    if (e->mimeData()->hasFormat("application/x-fotograma-look")) {
        const auto v = QString::fromUtf8(e->mimeData()->data("application/x-fotograma-look")).split('|');
        const Id over = std::exchange(lookOver_, 0);
        e->acceptProposedAction();
        if (v.size() == 2) emit lookDropped(v[0], v[1], over);
        update();
        return;
    }
    auto [ids, urls] = dropped(e->mimeData());
    Tick at = std::exchange(dropAt_, -1);
    snapLine_ = -1;
    const auto rs = rows();
    Id v = targetTrack(TrackKind::Video), a = targetTrack(TrackKind::Audio);
    const bool ins = e->modifiers() & Qt::ControlModifier;
    if (dropRow_ >= 0) {
        auto& t = doc_.seq().tracks[rs[size_t(dropRow_)].track];
        (t->kind == TrackKind::Video ? v : a) = t->id;
    }
    if (ids.empty() && urls) {
        QStringList f;
        for (auto& u : e->mimeData()->urls())
            if (u.isLocalFile()) f << u.toLocalFile();
        ids = doc_.import(f);
    }
    auto p = doc_.committed();
    bool any = false;
    if (at < 0) at = 0;
    for (Id id : ids) {
        auto r =
            edit::placeMedia(*p, doc_.seqId(), id, v, a, at, ins ? PlaceMode::Insert : PlaceMode::Overwrite);
        if (!r) {
            emit doc_.message(qs(r.error), false);
            break;
        }
        p = r.project;
        any = true;
        at = p->findClip(doc_.seqId(), r.ids[0])->end();
    }
    if (any) doc_.apply({p, {}, 0, {}}, tr("Añadir a la secuencia"));
    e->acceptProposedAction();
    update();
}

void Timeline::paintEvent(QPaintEvent* e) {
    QPainter p(this);
    const QRect c = e->rect();
    p.fillRect(c, theme::bg);
    const auto& s = doc_.seq();
    const auto rs = rows();
    const QRect body(kHead, kRuler, width() - kHead, height() - kRuler);
    p.setClipRect(body & c);
    const Tick t0 = tick(std::max(c.left(), kHead) - 2), t1 = tick(c.right() + 2);
    for (auto& r : rs) {
        const auto& t = *s.tracks[r.track];
        p.fillRect(QRect(kHead, r.y, width(), r.h), t.locked ? QColor(0x15, 0x15, 0x18) : theme::panel);
        if (r.y > height() || r.y + r.h < kRuler) continue;
        auto it = std::lower_bound(t.clips.begin(), t.clips.end(), t0,
                                   [](const Clip& q, Tick v) { return q.end() < v; });
        for (; it != t.clips.end() && it->start <= t1; ++it)
            paintClip(p, t, *it,
                      QRectF(x(it->start), r.y + 1, std::max(1.5, (x(it->end()) - x(it->start))), r.h - 2),
                      c);
    }
    if (drag_ == Drag::Marquee) {
        p.setPen(theme::accent);
        p.setBrush(QColor(242, 163, 58, 30));
        p.drawRect(QRectF(from_, cur_).normalized());
    }
    if (snapLine_ >= 0) {
        p.setPen(QPen(theme::accent, 1, Qt::DashLine));
        p.drawLine(QPointF(x(snapLine_), kRuler), QPointF(x(snapLine_), height()));
    }
    p.setClipRect(c);
    paintRuler(p, c);
    if (const double h = x(head_); h >= kHead - 1) {
        p.setClipRect(QRect(kHead - 6, 0, width(), height()) & c);
        p.fillRect(QRectF(std::round(h) - .75, 12, 1.5, height()), theme::playhead);
        p.setPen(Qt::NoPen);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(theme::playhead);
        p.drawPolygon(QPolygonF({{h - 5, 12}, {h + 5, 12}, {h + 5, 18}, {h, 24}, {h - 5, 18}}));
        p.setRenderHint(QPainter::Antialiasing, false);
    }
    p.setClipRect(c);
    if (c.left() < kHead) {
        p.setClipRect(QRect(0, kRuler, kHead, height()));
        p.fillRect(QRect(0, kRuler, kHead, height()), theme::panel);
        for (auto& r : rs) paintHeader(p, r);
        p.setClipRect(c);
        p.fillRect(QRect(0, 0, kHead, kRuler), theme::panel);
        p.setPen(theme::text);
        QFont f = font();
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRect(10, 0, kHead - 16, kRuler), Qt::AlignVCenter, qs(s.name));
        p.setPen(theme::line);
        p.drawLine(kHead - 1, 0, kHead - 1, height());
    }
}
void Timeline::paintRuler(QPainter& p, const QRect& c) {
    const QRect r(kHead, 0, width() - kHead, kRuler);
    if (!r.intersects(c)) return;
    p.fillRect(r & c, theme::panel);
    const auto& s = doc_.seq();
    const double fps = s.fps.value();
    double step = 1 / fps;
    for (double k : {1., 2., 5., 10.})
        if (k / fps * pps_ >= 90) {
            step = k / fps;
            break;
        } else
            step = 0;
    if (step == 0)
        for (double k : {1., 2., 5., 10., 15., 30., 60., 120., 300., 600., 1800., 3600., 7200.}) {
            step = k;
            if (k * pps_ >= 90) break;
        }
    QFont f = font();
    f.setPixelSize(10);
    p.setFont(f);
    p.save();
    p.setClipRect(r & c);
    for (double t = std::floor(left_ / step) * step; x(fromSeconds(t)) < width(); t += step) {
        const double q = x(fromSeconds(t));
        p.setPen(theme::line);
        p.drawLine(QPointF(q, 18), QPointF(q, kRuler));
        for (int i = 1; i < 5; ++i)
            p.drawLine(QPointF(q + i * step * pps_ / 5, 25), QPointF(q + i * step * pps_ / 5, kRuler));
        p.setPen(theme::dim);
        p.drawText(QPointF(q + 4, 11), qs(timecode(fromSeconds(t + .001), s.fps)));
    }
    p.setRenderHint(QPainter::Antialiasing);
    for (auto& m : s.markers) {
        const QColor k(qs(m.color));
        const double q = x(m.at);
        if (m.duration) {
            QColor z = k;
            z.setAlpha(80);
            p.fillRect(QRectF(q, 18, toSeconds(m.duration) * pps_, 12), z);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(k);
        p.drawPolygon(QPolygonF({{q - 4, 17}, {q + 4, 17}, {q + 4, 24}, {q, 29}, {q - 4, 24}}));
        if (!m.name.empty()) {
            p.setPen(k);
            p.drawText(QPointF(q + 7, 27), qs(m.name));
        }
    }
    p.restore();
}
void Timeline::paintHeader(QPainter& p, const Row& r) {
    const auto& t = *doc_.seq().tracks[r.track];
    const bool target = targetTrack(t.kind) == t.id;
    p.fillRect(QRect(0, r.y, kHead - 1, r.h), theme::panel.lighter(112));
    if (target) p.fillRect(QRect(0, r.y, 3, r.h), theme::accent);
    p.setPen(target ? theme::text : theme::dim);
    QFont f = font();
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRect(12, r.y + 7, 120, 18), Qt::AlignVCenter, qs(t.name));
    f.setBold(false);
    f.setPixelSize(10);
    p.setFont(f);
    auto b = [&](int i, const QString& s, bool on, QColor k) {
        QRect q(34 + i * 30, r.y + 31, 26, 19);
        p.setPen(Qt::NoPen);
        p.setBrush(on ? k : theme::raised);
        p.drawRoundedRect(q, 5, 5);
        p.setPen(on ? QColor(Qt::black) : theme::dim);
        p.drawText(q, Qt::AlignCenter, s);
    };
    b(0, tr("Bloq"), t.locked, theme::accent);
    if (t.kind == TrackKind::Video)
        b(1, tr("Ver"), t.enabled, QColor(0x7f, 0xa8, 0xd6));
    else {
        b(1, "M", t.strip.mute, QColor(0xe0, 0x6a, 0x5d));
        b(2, "S", t.strip.solo, QColor(0xe0, 0xc0, 0x4a));
    }
}
void Timeline::paintWave(QPainter& p, const Clip& c, const QRectF& r, const QRect& cl) {
    if (c.source != SourceKind::Media) return;
    auto pk = doc_.peaks(c.sourceId);
    if (!pk || pk->mm.empty()) return;
    const int a = std::max(int(r.left()) + 1, cl.left() - 1), b = std::min(int(r.right()), cl.right() + 1);
    const double mid = r.center().y() + 6, amp = (r.height() - 18) / 2 / 127. * std::pow(10, c.gainDb / 20);
    const auto n = std::int64_t(pk->mm.size() / 2);
    QList<QLineF> ln;
    auto idx = [&](int px) {
        return tickToSample(c.sourceAt(std::clamp<Tick>(tick(px) - c.start, 0, c.duration)), Peaks::kRate) /
               Peaks::kStep;
    };
    for (int q = a; q <= b; ++q) {
        std::int64_t i = idx(q), j = std::max(i + 1, idx(q + 1));
        const std::int64_t hop = std::max<std::int64_t>(1, (j - i) / 64);
        int lo = 0, hi = 0;
        for (; i < j; i += hop)
            if (i >= 0 && i < n) {
                lo = std::min<int>(lo, pk->mm[size_t(i) * 2]);
                hi = std::max<int>(hi, pk->mm[size_t(i) * 2 + 1]);
            }
        const double lim = (r.height() - 16) / 2;
        ln << QLineF(q + .5, mid - std::min(hi * amp, lim), q + .5, mid + std::min(-lo * amp, lim) + .5);
    }
    p.setPen(QColor(0x9d, 0xf0, 0xdc));
    p.drawLines(ln);
}
void Timeline::paintStrip(QPainter& p, const Clip& c, const QRectF& r, const QRect& cl) {
    auto* m = doc_.project()->findMedia(c.sourceId);
    const QImage first = doc_.thumbnail(c.sourceId);
    if (!m || first.isNull()) return;
    const double h = r.height(), w = std::max(8., h * first.width() / first.height());
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const int a = std::max(0, int((cl.left() - r.left()) / w) - 1);
    for (int i = a; r.left() + i * w < std::min<double>(r.right(), cl.right() + 1); ++i) {
        const double x0 = r.left() + i * w;
        const Tick at = m->isImage ? 0 : c.sourceAt(std::min(c.duration, fromSeconds((i + .5) * w / pps_)));
        p.drawImage(QRectF(x0, r.top(), w, h), doc_.frameNear(c.sourceId, at, m->isImage ? 0 : m->duration));
    }
}
void Timeline::paintClip(QPainter& p, const Track& t, const Clip& c, const QRectF& r0, const QRect& cl) {
    const QRectF r = r0.adjusted(.5, 1, -.5, -1);
    const double rad = std::min(6., r.width() / 3);
    QColor k = c.source == SourceKind::Title      ? theme::title
               : c.source == SourceKind::Sequence ? theme::nested
               : t.kind == TrackKind::Video       ? theme::video
                                                  : theme::audio;
    const bool sel = doc_.selection().count(c.id) || lookOver_ == c.id;
    if (!c.enabled || t.locked) k = QColor(0x45, 0x48, 0x4e);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath shape;
    shape.addRoundedRect(r, rad, rad);
    p.setClipPath(shape, Qt::IntersectClip);
    p.fillRect(r, k);
    const double bar = 17;
    const QRectF body(r.left(), r.top() + bar, r.width(), r.height() - bar);
    if (t.kind == TrackKind::Audio)
        paintWave(p, c, r, cl);
    else if (c.source == SourceKind::Media)
        paintStrip(p, c, body, cl);
    if (!c.enabled) p.fillRect(r, QColor(20, 20, 24, 150));
    if (c.transitionIn) {
        const double w = std::max(10., toSeconds(c.transitionIn) * pps_), y = body.center().y();
        const QRectF tr(r.left(), body.top(), std::min(w, r.width()), body.height());
        p.fillRect(tr, QColor(255, 169, 63, 95));
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        const double x = tr.center().x();
        p.drawPolygon(QPolygonF({{x - 7, y - 6}, {x, y}, {x - 7, y + 6}}));
        p.drawPolygon(QPolygonF({{x + 7, y - 6}, {x, y}, {x + 7, y + 6}}));
    }
    auto wedge = [&](const QPolygonF& q) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 130));
        p.drawPolygon(q);
    };
    if (c.fadeIn)
        wedge({{body.topLeft(), QPointF(r.left() + toSeconds(c.fadeIn) * pps_, body.top()),
                body.bottomLeft()}});
    if (c.fadeOut)
        wedge({{body.topRight(), QPointF(r.right() - toSeconds(c.fadeOut) * pps_, body.top()),
                body.bottomRight()}});
    if (r.width() > 24) {
        p.fillRect(QRectF(r.left(), r.top(), r.width(), bar), k.darker(sel ? 105 : 128));
        QString s = qs(c.source == SourceKind::Title ? c.title.text : c.name);
        s.replace('\n', ' ');
        if (!c.speed.keys.empty()) {
            const double v = double(c.sourceAt(c.duration) - c.in) / double(c.duration) * 100;
            s += QString("  %1 %").arg(v, 0, 'f', 0);
        }
        QFont f = font();
        f.setPixelSize(11);
        p.setFont(f);
        double right = r.right() - 4;
        auto chip = [&](const QString& n) {
            const double w = p.fontMetrics().horizontalAdvance(n) + 10;
            if (right - w < std::max(r.left(), double(kHead)) + 60) return;
            const QRectF q(right - w, r.top() + 2, w, 13);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 48));
            p.drawRoundedRect(q, 4, 4);
            p.setPen(Qt::white);
            p.drawText(q, Qt::AlignCenter, n);
            right -= w + 3;
        };
        if (!c.look.effect.empty())
            for (auto& d : effectCatalog())
                if (d.id == c.look.effect) chip(qs(d.name));
        if (auto* d = findFilter(c.look.filter)) chip(qs(d->name));
        if (!c.grade.isIdentity()) chip(tr("Color"));
        if (c.cutout != Cutout::None) chip(c.cutout == Cutout::Blur ? tr("Fondo suave") : tr("Sin fondo"));
        if (c.chroma.on) chip(tr("Croma"));
        p.setPen(QColor(0xf6, 0xf7, 0xf9));
        const double x0 = std::max(r.left(), double(kHead)) + 7;
        p.drawText(QRectF(x0, r.top(), std::max(0., right - x0), bar), Qt::AlignVCenter,
                   p.fontMetrics().elidedText(s, Qt::ElideRight, int(std::max(0., right - x0))));
    }
    if (sel && !c.keys.empty()) {
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.setBrush(theme::accent);
        for (auto& k : c.keys) {
            const double q = x(c.start + k.at - c.curveOffset), y = r.bottom() - 8;
            if (q < r.left() - 5 || q > r.right() + 5) continue;
            p.drawPolygon(QPolygonF({{q, y - 5}, {q + 5, y}, {q, y + 5}, {q - 5, y}}));
        }
    }
    p.restore();
    if (sel) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(theme::accent, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r.adjusted(.5, .5, -.5, -.5), rad, rad);
        p.restore();
    }
}
