#include "panels.h"
#include <QCollator>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QMimeData>
#include <QPainterPath>
#include <QPainter>
#include <QProgressBar>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTimer>
#include <cmath>
using namespace fg;
static constexpr auto V = TrackKind::Video, A = TrackKind::Audio;
static QLabel* head(const QString& s) {
    auto* l = new QLabel(s);
    l->setProperty("head", true);
    return l;
}

void Viewer::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(0x0b, 0x0c, 0x0f));
    if (empty_) {
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QPointF c = QRectF(rect()).center();
        const QRectF box(c.x() - 210, c.y() - 105, 420, 210);
        p.setPen(QPen(theme::line, 1.6, Qt::DashLine));
        p.setBrush(theme::panel);
        p.drawRoundedRect(box, 16, 16);
        p.drawPixmap(QRectF(c.x() - 28, box.top() + 26, 56, 56), QPixmap(":/icono.png"),
                     QRectF(0, 0, 256, 256));
        QFont f = font();
        f.setPixelSize(17);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(theme::text);
        p.drawText(QRectF(box.left(), box.top() + 96, box.width(), 26), Qt::AlignCenter,
                   tr("Arrastra aquí tus videos y fotos"));
        f.setPixelSize(12);
        f.setWeight(QFont::Normal);
        p.setFont(f);
        p.setPen(theme::dim);
        p.drawText(QRectF(box.left() + 30, box.top() + 126, box.width() - 60, 50),
                   Qt::AlignHCenter | Qt::TextWordWrap,
                   tr("o haz clic para buscarlos. Después puedes montarlos a mano o elegir una plantilla."));
        return;
    }
    if (!f_) return;
    const QImage im(f_->rgba.data(), f_->w, f_->h, f_->w * 4, QImage::Format_RGBX8888);
    const QRectF r = picture();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(r, im);
    if (guides_) {
        p.setPen(QColor(255, 255, 255, 110));
        for (double k : {.05, .1})
            p.drawRect(r.adjusted(r.width() * k, r.height() * k, -r.width() * k, -r.height() * k));
        p.drawLine(QPointF(r.center().x() - 10, r.center().y()),
                   QPointF(r.center().x() + 10, r.center().y()));
        p.drawLine(QPointF(r.center().x(), r.center().y() - 10),
                   QPointF(r.center().x(), r.center().y() + 10));
    }
    if (doc_ && !doc_->engine.playing())
        if (auto* c = doc_->primary(TrackKind::Video)) {
            const Tick at = doc_->engine.position();
            if (at >= c->start && at < c->end()) {
                p.setRenderHint(QPainter::Antialiasing);
                p.setClipRect(rect());
                const QPolygonF o = outline(*c);
                p.setPen(QPen(theme::accent, 1.6));
                p.setBrush(Qt::NoBrush);
                p.drawPolygon(o);
                p.setPen(QPen(theme::accent, 1.6));
                p.setBrush(Qt::white);
                for (auto& q : o) p.drawEllipse(q, 5, 5);
                p.setPen(QPen(QColor(0x5a, 0xd1, 0xff), 1, Qt::DashLine));
                if (snapX_) p.drawLine(QPointF(r.center().x(), r.top()), QPointF(r.center().x(), r.bottom()));
                if (snapY_) p.drawLine(QPointF(r.left(), r.center().y()), QPointF(r.right(), r.center().y()));
            }
        }
    if (!overlay_.isEmpty()) {
        const QRectF b = p.fontMetrics().boundingRect(overlay_).adjusted(-6, -3, 6, 3);
        QRectF q(8, 8, b.width(), b.height());
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 160));
        p.drawRoundedRect(q, 3, 3);
        p.setPen(theme::text);
        p.drawText(q, Qt::AlignCenter, overlay_);
    }
}

QRectF Viewer::picture() const {
    if (!f_) return {};
    QSizeF s(f_->w, f_->h);
    s.scale(size(), Qt::KeepAspectRatio);
    return {std::round((width() - s.width()) / 2), std::round((height() - s.height()) / 2), std::round(s.width()),
            std::round(s.height())};
}
QPolygonF Viewer::outline(const Clip& c) const {
    const QRectF r = picture();
    const Transform t = c.xfAt(doc_->engine.position() - c.start);
    double w = r.width(), h = r.height();
    if (c.source == SourceKind::Title) {
        QFont f(qs(c.title.font));
        f.setPixelSize(std::max(4, int(c.title.size * r.height())));
        f.setBold(c.title.bold);
        const QFontMetricsF fm(f);
        const auto lines = qs(c.title.text).split('\n');
        double tw = 0;
        for (auto& l : lines) tw = std::max(tw, fm.horizontalAdvance(l));
        const bool wrap = c.title.caption && tw > r.width() * .92;
        w = std::min(wrap ? tw * .6 : tw, r.width() * .92) + f.pixelSize() * .7;
        h = fm.lineSpacing() * double(lines.size() + wrap) + f.pixelSize() * .3;
    } else if (c.source == SourceKind::Media) {
        if (auto* m = doc_->project()->findMedia(c.sourceId); m && m->width > 0 && m->height > 0) {
            const double k = std::min(r.width() / m->width, r.height() / m->height);
            w = m->width * k;
            h = m->height * k;
        }
    }
    QTransform x;
    x.translate(r.left() + r.width() * (.5 + t.x), r.top() + r.height() * (.5 + t.y));
    x.rotate(t.rotation);
    x.scale(t.scale, t.scale);
    QPolygonF o;
    o << QPointF(-w / 2, -h / 2) << QPointF(w / 2, -h / 2) << QPointF(w / 2, h / 2) << QPointF(-w / 2, h / 2);
    return x.map(o);
}
const Clip* Viewer::under(QPointF p) const {
    const auto& ts = doc_->seq().tracks;
    for (auto it = ts.rbegin(); it != ts.rend(); ++it)
        if ((*it)->kind == TrackKind::Video && (*it)->enabled && !(*it)->locked)
            if (auto* c = (*it)->clipAt(doc_->engine.position()); c && outline(*c).containsPoint(p, Qt::OddEvenFill))
                return c;
    return nullptr;
}
void Viewer::apply(bool commit) {
    doc_->editTransform(tr("Mover en la imagen"), commit, [this](Transform& t) {
        t.x = now_.x;
        t.y = now_.y;
        t.scale = now_.scale;
    });
}
void Viewer::mousePressEvent(QMouseEvent* e) {
    if (empty_ || !doc_ || !f_ || e->button() != Qt::LeftButton) return;
    doc_->engine.pause();
    from_ = e->position();
    moved_ = false;
    grab_ = Grab::None;
    auto* c = doc_->primary(TrackKind::Video);
    const Tick at = doc_->engine.position();
    if (c && (at < c->start || at >= c->end())) c = nullptr;
    if (c)
        for (auto& q : outline(*c))
            if (QLineF(q, from_).length() < 11) grab_ = Grab::Scale;
    if (grab_ == Grab::None) {
        // Lo seleccionado tiene preferencia, salvo que haya algo más pequeño encima.
        if (auto* u = under(from_); u && u != c) {
            const auto l = edit::withLinked(*doc_->project(), doc_->seqId(), {u->id});
            doc_->select({l.begin(), l.end()});
            c = doc_->primary(TrackKind::Video);
        } else if (!u) {
            doc_->select({});
            update();
            return;
        }
        grab_ = Grab::Move;
    }
    if (c) start_ = now_ = c->xfAt(at - c->start);
    update();
}
void Viewer::mouseMoveEvent(QMouseEvent* e) {
    if (empty_ || !doc_ || !f_) return;
    if (grab_ == Grab::None) {
        auto* c = doc_->primary(TrackKind::Video);
        bool corner = false;
        if (c && doc_->engine.position() >= c->start && doc_->engine.position() < c->end())
            for (auto& q : outline(*c)) corner |= QLineF(q, e->position()).length() < 11;
        setCursor(corner ? Qt::SizeFDiagCursor : under(e->position()) ? Qt::SizeAllCursor : Qt::ArrowCursor);
        return;
    }
    if (!moved_ && (e->position() - from_).manhattanLength() < 4) return;
    moved_ = true;
    const QRectF r = picture();
    now_ = start_;
    if (grab_ == Grab::Move) {
        now_.x = start_.x + (e->position().x() - from_.x()) / r.width();
        now_.y = start_.y + (e->position().y() - from_.y()) / r.height();
        snapX_ = std::abs(now_.x) * r.width() < 7;
        snapY_ = std::abs(now_.y) * r.height() < 7;
        if (snapX_) now_.x = 0;
        if (snapY_) now_.y = 0;
    } else {
        const QPointF o(r.left() + r.width() * (.5 + start_.x), r.top() + r.height() * (.5 + start_.y));
        now_.scale = std::clamp(start_.scale * QLineF(o, e->position()).length() / std::max(1., QLineF(o, from_).length()),
                                .02, 8.);
    }
    apply(false);
}
void Viewer::mouseReleaseEvent(QMouseEvent*) {
    if (empty_) {
        emit importRequested();
        return;
    }
    if (grab_ != Grab::None && moved_) apply(true);
    grab_ = Grab::None;
    snapX_ = snapY_ = false;
    update();
}
void Viewer::wheelEvent(QWheelEvent* e) {
    auto* c = doc_ && f_ && !empty_ ? doc_->primary(TrackKind::Video) : nullptr;
    const Tick at = doc_ ? doc_->engine.position() : 0;
    if (!c || at < c->start || at >= c->end() || !e->angleDelta().y()) return;
    if (!wheel_.isActive()) now_ = c->xfAt(at - c->start);
    now_.scale = std::clamp(now_.scale * std::pow(1.0008, e->angleDelta().y()), .02, 8.);
    apply(false);
    wheel_.start();
}
void Viewer::dragEnterEvent(QDragEnterEvent* e) {
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}
void Viewer::dropEvent(QDropEvent* e) {
    QStringList f;
    for (auto& u : e->mimeData()->urls())
        if (u.isLocalFile()) f << u.toLocalFile();
    e->acceptProposedAction();
    if (!f.isEmpty()) emit filesDropped(f);
}

namespace {
class PoolList : public QListWidget {
public:
    using QListWidget::QListWidget;

protected:
    QMimeData* mimeData(const QList<QListWidgetItem*>& it) const override {
        QByteArrayList b;
        QList<QListWidgetItem*> o = it;  // se colocan en el orden que se ve, no en el que se seleccionó
        std::sort(o.begin(), o.end(), [this](auto* a, auto* z) { return row(a) < row(z); });
        for (auto* i : o) b << i->data(Qt::UserRole).toByteArray();
        auto* m = new QMimeData;
        m->setData("application/x-fotograma-media", b.join(','));
        return m;
    }
};
}  // namespace
MediaPool::MediaPool(Document& d, QWidget* p)
    : QWidget(p), doc_(d), list_(new PoolList), seqs_(new QComboBox) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 10, 8, 10);
    v->setSpacing(8);
    auto* h = new QHBoxLayout;
    auto* imp = new QPushButton(tr("Importar…"));
    h->addWidget(imp);
    h->addWidget(seqs_, 1);
    imp->setProperty("primary", true);
    v->addLayout(h);
    auto* h2 = new QHBoxLayout;
    find_ = new QLineEdit;
    find_->setPlaceholderText(tr("Buscar"));
    find_->setClearButtonEnabled(true);
    sort_ = new QComboBox;
    sort_->addItems({tr("Nombre A–Z"), tr("Nombre Z–A"), tr("Más recientes"), tr("Más antiguos"),
                     tr("Más largos"), tr("Más cortos"), tr("Por tipo")});
    sort_->setToolTip(tr("Ordenar los medios importados"));
    sort_->setCurrentIndex(QSettings().value("mediaSort", 0).toInt());
    h2->addWidget(find_, 1);
    h2->addWidget(sort_);
    v->addLayout(h2);
    connect(find_, &QLineEdit::textChanged, this, &MediaPool::refresh);
    connect(sort_, &QComboBox::activated, this, &MediaPool::setSort);
    empty_ = new QLabel(tr("Aún no hay medios.\nImporta videos, fotos o música."));
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setProperty("dim", true);
    v->addWidget(empty_, 1);
    v->addWidget(list_, 1);
    auto* note = new QLabel(tr("Arrastra al timeline · Ctrl para insertar"));
    note->setProperty("dim", true);
    note->setWordWrap(true);
    v->addWidget(note);
    list_->setViewMode(QListView::IconMode);
    list_->setIconSize({128, 72});
    list_->setGridSize({142, 112});
    list_->setResizeMode(QListView::Adjust);
    list_->setMovement(QListView::Snap);
    list_->setDragEnabled(true);
    list_->setDragDropMode(QAbstractItemView::DragOnly);
    list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list_->setWordWrap(true);
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    list_->setTextElideMode(Qt::ElideMiddle);
    connect(imp, &QPushButton::clicked, this, &MediaPool::importRequested);
    connect(list_, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem* i) { emit insertRequested(i->data(Qt::UserRole).toLongLong(), false); });
    connect(&d, &Document::mediaReady, this, &MediaPool::refresh);
    connect(seqs_, &QComboBox::activated, this,
            [this](int i) { emit sequenceRequested(seqs_->itemData(i).toLongLong()); });
    connect(&d, &Document::changed, this, [this] {
        QSignalBlocker b(seqs_);
        seqs_->clear();
        for (auto& s : doc_.project()->sequences) {
            seqs_->addItem(qs(s->name), qlonglong(s->id));
            if (s->id == doc_.seqId()) seqs_->setCurrentIndex(seqs_->count() - 1);
        }
    });
    connect(list_, &QWidget::customContextMenuRequested, this, [this](QPoint q) {
        auto ids = selected();
        if (ids.empty()) return;
        QMenu m;
        m.addAction(tr("Insertar en el cabezal"), [&] { emit insertRequested(ids[0], true); });
        m.addAction(tr("Sobrescribir en el cabezal"), [&] { emit insertRequested(ids[0], false); });
        m.addSeparator();
        m.addAction(tr("Generar proxy"), [&] { doc_.makeProxies(ids); });
        m.addAction(tr("Sincronizar por audio"), [&] { doc_.syncByAudio(ids); })->setEnabled(ids.size() > 1);
        m.exec(list_->mapToGlobal(q));
    });
    emit d.changed();
    refresh();
}
void MediaPool::setSort(int i) {
    sort_->setCurrentIndex(i);
    QSettings().setValue("mediaSort", i);
    refresh();
}
std::vector<Id> MediaPool::ordered() const {
    std::vector<Id> v;
    for (int i = 0; i < list_->count(); ++i) v.push_back(list_->item(i)->data(Qt::UserRole).toLongLong());
    return v;
}
std::vector<Id> MediaPool::selected() const {
    std::vector<Id> v;
    for (int i = 0; i < list_->count(); ++i)
        if (list_->item(i)->isSelected()) v.push_back(list_->item(i)->data(Qt::UserRole).toLongLong());
    return v;
}
void MediaPool::refresh() {
    const auto sel = selected();
    const int scroll = list_->verticalScrollBar()->value();
    QCollator col{QLocale(QLocale::Spanish)};  // la ñ y las tildes en su sitio
    col.setNumericMode(true);                  // toma 2 antes que toma 10
    col.setCaseSensitivity(Qt::CaseInsensitive);
    struct Row {
        const MediaItem* m;
        QString name;
    };
    std::vector<Row> rows;
    for (auto& m : doc_.project()->media)
        if (find_->text().isEmpty() || qs(m->name).contains(find_->text(), Qt::CaseInsensitive))
            rows.push_back({m.get(), qs(m->name)});
    auto kind = [](const MediaItem* m) { return !m->hasVideo ? 2 : m->isImage ? 1 : 0; };
    const int by = sort_->currentIndex();
    std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
        const int n = col.compare(a.name, b.name);
        switch (by) {
            case 1:
                return n > 0;
            case 2:
                return a.m->id > b.m->id;
            case 3:
                return a.m->id < b.m->id;
            case 4:
                return a.m->duration != b.m->duration ? a.m->duration > b.m->duration : n < 0;
            case 5:
                return a.m->duration != b.m->duration ? a.m->duration < b.m->duration : n < 0;
            case 6:
                return kind(a.m) != kind(b.m) ? kind(a.m) < kind(b.m) : n < 0;
            default:
                return n < 0;
        }
    });
    empty_->setVisible(rows.empty());
    empty_->setText(doc_.project()->media.empty() ? tr("Aún no hay medios.\nImporta videos, fotos o música.")
                                                  : tr("Ningún medio coincide con la búsqueda."));
    list_->setVisible(!rows.empty());
    list_->clear();
    for (auto& [m, name] : rows) {
        const QSize z(128, 72);
        const qreal dpr = devicePixelRatioF();
        QPixmap px(z * dpr);
        px.setDevicePixelRatio(dpr);
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(0, 0, 128, 72), 7, 7);
        p.fillPath(clip, theme::raised);
        p.setClipPath(clip);
        const QImage t = doc_.thumbnail(m->id);
        QFont f = p.font();
        f.setPixelSize(10);
        p.setFont(f);
        if (!t.isNull()) {
            QSizeF s = t.size();
            s.scale(128, 72, Qt::KeepAspectRatio);
            p.drawImage(QRectF((128 - s.width()) / 2, (72 - s.height()) / 2, s.width(), s.height()), t);
        } else if (!m->hasVideo) {
            p.setPen(QPen(QColor(0x6f, 0xd8, 0xbd), 2, Qt::SolidLine, Qt::RoundCap));
            for (int k = 0; k < 15; ++k) {
                const double a = 5 + 17 * std::abs(std::sin(k * 1.7 + double(m->id)));
                p.drawLine(QPointF(22 + k * 6, 36 - a), QPointF(22 + k * 6, 36 + a));
            }
        }
        auto badge = [&](const QString& s, QRectF r, QColor bg, QColor fg) {
            p.setPen(Qt::NoPen);
            p.setBrush(bg);
            p.drawRoundedRect(r, 3, 3);
            p.setPen(fg);
            p.drawText(r, Qt::AlignCenter, s);
        };
        if (m->isImage)
            badge(tr("FOTO"), {92, 54, 32, 14}, QColor(0, 0, 0, 165), Qt::white);
        else {
            const int sec = int(toSeconds(m->duration) + .5);
            badge(QString("%1:%2").arg(sec / 60).arg(sec % 60, 2, 10, QChar('0')), {92, 54, 32, 14},
                  QColor(0, 0, 0, 165), Qt::white);
        }
        const double pr = doc_.proxyProgress(m->id);
        if (pr >= 0) {
            p.fillRect(QRectF(0, 69, 128, 3), theme::line);
            p.fillRect(QRectF(0, 69, 128 * pr, 3), theme::accent);
        } else if (!m->proxyPath.empty())
            badge("PROXY", {4, 4, 36, 14}, theme::accent, Qt::black);
        p.end();
        auto* i = new QListWidgetItem(QIcon(px), name, list_);
        i->setData(Qt::UserRole, QByteArray::number(qlonglong(m->id)));
        i->setToolTip(m->hasVideo
                          ? QString("%1\n%2×%3 · %4 fps · %5 %6\n%7")
                                .arg(qs(m->path))
                                .arg(m->width)
                                .arg(m->height)
                                .arg(m->fps.value(), 0, 'f', 3)
                                .arg(qs(m->videoCodec), qs(m->pixelFormat), qs(timecode(m->duration, m->fps)))
                          : qs(m->path));
        if (std::find(sel.begin(), sel.end(), m->id) != sel.end()) i->setSelected(true);
    }
    list_->verticalScrollBar()->setValue(scroll);
}

Param* Inspector::add(QWidget* sec, const QString& l, double lo, double hi, double def, int dec,
                      const QString& suf, TrackKind k, std::function<void(Clip&, double)> set,
                      std::function<double(const Clip&)> get) {
    auto* w = new Param(l, lo, hi, def, dec, suf);
    sec->layout()->addWidget(w);
    params_.push_back({w, {k, std::move(get)}});
    connect(w, &Param::live, this,
            [=, this](double v) { doc_.editSelection(l, false, [&](Clip& c) { set(c, v); }, k); });
    connect(w, &Param::commit, this,
            [=, this](double v) { doc_.editSelection(l, true, [&](Clip& c) { set(c, v); }, k); });
    return w;
}
void Inspector::addXf(QWidget* sec, const QString& l, double lo, double hi, double def, int dec, const QString& suf,
                      double Transform::* field, double k) {
    auto* w = new Param(l, lo, hi, def, dec, suf);
    sec->layout()->addWidget(w);
    params_.push_back({w, {TrackKind::Video, [=, this](const Clip& c) { return c.xfAt(at_ - c.start).*field * k; }}});
    connect(w, &Param::live, this,
            [=, this](double v) { doc_.editTransform(l, false, [&](Transform& t) { t.*field = v / k; }); });
    connect(w, &Param::commit, this,
            [=, this](double v) { doc_.editTransform(l, true, [&](Transform& t) { t.*field = v / k; }); });
}
void Inspector::followPlayhead(Tick t) {
    if (t == at_) return;
    at_ = t;
    if (auto* c = doc_.primary(TrackKind::Video); c && !c->keys.empty()) refresh();
}
void Inspector::setSimple(bool on) {
    simple_ = on;
    refresh();
}
Inspector::Inspector(Document& d, QWidget* p) : QWidget(p), doc_(d) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* sa = new QScrollArea;
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);
    sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* in = new QWidget;
    auto* v = new QVBoxLayout(in);
    v->setContentsMargins(10, 6, 10, 10);
    sa->setWidget(in);
    outer->addWidget(sa);
    auto section = [&](const QString& t) {
        auto* w = new QWidget;
        auto* l = new QVBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(2);
        l->addWidget(head(t));
        v->addWidget(w);
        return w;
    };
    empty_ = new QLabel(tr("Selecciona un clip del timeline para ver sus propiedades."));
    empty_->setWordWrap(true);
    empty_->setStyleSheet("color:#8b929c;padding-top:12px");
    v->addWidget(empty_);
    title_ = section(tr("Título"));
    text_ = new QPlainTextEdit;
    text_->setFixedHeight(58);
    title_->layout()->addWidget(text_);
    auto* fr = new QWidget;
    auto* fh = new QHBoxLayout(fr);
    fh->setContentsMargins(0, 0, 0, 0);
    font_ = new QLineEdit;
    color_ = new QPushButton;
    color_->setFixedWidth(44);
    fh->addWidget(new QLabel(tr("Fuente")));
    fh->addWidget(font_, 1);
    fh->addWidget(color_);
    title_->layout()->addWidget(fr);
    add(
        title_, tr("Tamaño"), 1, 50, 9, 1, " %", V, [](Clip& c, double x) { c.title.size = x / 100; },
        [](const Clip& c) { return c.title.size * 100; });
    // Se ve al teclear; se confirma en el historial tras una pausa, no con cada letra.
    auto* idle = new QTimer(this);
    idle->setSingleShot(true);
    idle->setInterval(600);
    connect(idle, &QTimer::timeout, this, [this] {  // por id: la selección puede haber cambiado
        doc_.apply(edit::modifyClips(*doc_.committed(), doc_.seqId(), {typing_},
                                     [&](Clip& c) {
                                         c.title.text = typed_;
                                         retimeWords(c);
                                     }),
                   tr("Texto"));
    });
    connect(text_, &QPlainTextEdit::textChanged, this, [=, this] {
        auto* c = quiet_ ? nullptr : doc_.primary(V);
        if (!c) return;
        typing_ = c->id;
        typed_ = u8(text_->toPlainText());
        doc_.setPreview(edit::modifyClips(*doc_.committed(), doc_.seqId(), {typing_},
                                          [&](Clip& k) { k.title.text = typed_; }));
        idle->start();
    });
    anim_ = new QComboBox;
    const QStringList an{"", "fade", "pop", "slide_up", "bounce", "typewriter"};
    anim_->addItems({tr("Sin animación"), tr("Fundido"), tr("Rebote de entrada"), tr("Subir"), tr("Botar"),
                     tr("Máquina de escribir")});
    title_->layout()->addWidget(anim_);
    connect(anim_, &QComboBox::activated, this, [=, this](int i) {
        doc_.editSelection(tr("Animación"), true, [&](Clip& c) { c.title.anim = u8(an[i]); }, V);
    });
    auto* br = new QWidget;
    auto* bh = new QHBoxLayout(br);
    bh->setContentsMargins(0, 0, 0, 0);
    box_ = new QCheckBox(tr("Fondo"));
    outline_ = new QCheckBox(tr("Contorno"));
    boxColor_ = new QPushButton;
    boxColor_->setFixedWidth(44);
    bh->addWidget(outline_);
    bh->addStretch();
    bh->addWidget(box_);
    bh->addWidget(boxColor_);
    title_->layout()->addWidget(br);
    connect(box_, &QCheckBox::clicked, this, [this](bool on) {
        doc_.editSelection(tr("Fondo del título"), true, [&](Clip& c) { c.title.box = on; }, V);
    });
    connect(outline_, &QCheckBox::clicked, this, [this](bool on) {
        doc_.editSelection(tr("Contorno"), true, [&](Clip& c) { c.title.outline = on; }, V);
    });
    connect(boxColor_, &QPushButton::clicked, this, [this] {
        auto* c = doc_.primary(V);
        if (!c) return;
        const QColor k = QColorDialog::getColor(QColor(qs(c->title.boxColor)), this);
        if (k.isValid())
            doc_.editSelection(
                tr("Color de fondo"), true,
                [&](Clip& q) {
                    q.title.boxColor = u8(k.name());
                    q.title.box = true;
                },
                V);
    });
    connect(font_, &QLineEdit::editingFinished, this, [this] {
        if (!quiet_)
            doc_.editSelection(tr("Fuente"), true, [&](Clip& c) { c.title.font = u8(font_->text()); }, V);
    });
    connect(color_, &QPushButton::clicked, this, [this] {
        auto* c = doc_.primary(V);
        if (!c) return;
        const QColor k = QColorDialog::getColor(QColor(qs(c->title.color)), this);
        if (k.isValid())
            doc_.editSelection(
                tr("Color del título"), true, [&](Clip& q) { q.title.color = u8(k.name()); }, V);
    });
    video_ = section(tr("Transformación"));
    addXf(video_, tr("Posición X"), -100, 100, 0, 1, " %", &Transform::x, 100);
    addXf(video_, tr("Posición Y"), -100, 100, 0, 1, " %", &Transform::y, 100);
    addXf(video_, tr("Tamaño"), 1, 400, 100, 1, " %", &Transform::scale, 100);
    addXf(video_, tr("Rotación"), -180, 180, 0, 1, "°", &Transform::rotation, 1);
    addXf(video_, tr("Opacidad"), 0, 100, 100, 0, " %", &Transform::opacity, 100);
    auto* fit = new QPushButton(tr("Llenar la pantalla"));
    video_->layout()->addWidget(fit);
    connect(fit, &QPushButton::clicked, this, [this] {
        auto* c = doc_.primary(V);
        auto* m = c ? doc_.project()->findMedia(c->sourceId) : nullptr;
        if (!m || c->source != SourceKind::Media || !m->width || !m->height) return;
        const double fx = double(doc_.seq().width) / m->width, fy = double(doc_.seq().height) / m->height;
        doc_.editTransform(tr("Llenar la pantalla"), true, [&](Transform& t) {
            t.x = t.y = t.rotation = 0;
            t.scale = std::max(fx, fy) / std::min(fx, fy);
        });
    });
    // Animación: puntos en el instante del cabezal.
    anim2_ = section(tr("Animación"));
    keyInfo_ = new QLabel;
    keyInfo_->setWordWrap(true);
    keyInfo_->setProperty("dim", true);
    anim2_->layout()->addWidget(keyInfo_);
    auto* kr = new QWidget;
    auto* kh = new QHBoxLayout(kr);
    kh->setContentsMargins(0, 0, 0, 0);
    auto* kp = new QPushButton("‹");
    auto* kn = new QPushButton("›");
    for (auto* q : {kp, kn}) q->setFixedWidth(30);
    kp->setToolTip(tr("Punto anterior"));
    kn->setToolTip(tr("Punto siguiente"));
    keyAdd_ = new QPushButton(tr("Marcar punto"));
    keyDel_ = new QPushButton(tr("Quitar"));
    for (auto* q : {kp, keyAdd_, keyDel_, kn}) kh->addWidget(q, q == keyAdd_ ? 1 : 0);
    anim2_->layout()->addWidget(kr);
    auto ids = [this] {
        std::vector<Id> v;
        for (Id i : doc_.selected()) {
            const Track* t = nullptr;
            if (doc_.project()->findClip(doc_.seqId(), i, &t) && t->kind == V) v.push_back(i);
        }
        return v;
    };
    connect(keyAdd_, &QPushButton::clicked, this, [=, this] {
        doc_.apply(edit::addKey(*doc_.committed(), doc_.seqId(), ids(), doc_.engine.position()), tr("Marcar punto"));
    });
    connect(keyDel_, &QPushButton::clicked, this, [=, this] {
        doc_.apply(edit::removeKey(*doc_.committed(), doc_.seqId(), ids(), doc_.engine.position()), tr("Quitar punto"));
    });
    auto jump = [this](int dir) {
        auto* c = doc_.primary(V);
        if (!c) return;
        const Tick now = doc_.engine.position(), fr = frameDuration(doc_.seq().fps);
        Tick best = -1;
        for (auto& k : c->keys) {
            const Tick t = c->start + k.at - c->curveOffset;
            if (dir > 0 ? t > now + fr / 2 && (best < 0 || t < best) : t < now - fr / 2 && t > best) best = t;
        }
        if (best >= 0) doc_.engine.seek(snapToFrame(best, doc_.seq().fps));
    };
    connect(kp, &QPushButton::clicked, this, [=] { jump(-1); });
    connect(kn, &QPushButton::clicked, this, [=] { jump(1); });
    // Fondo: personas y pantalla de color.
    back_ = section(tr("Fondo"));
    cut_ = new QComboBox;
    cut_->addItems({tr("Fondo original"), tr("Quitar el fondo (personas)"), tr("Desenfocar el fondo (personas)")});
    back_->layout()->addWidget(cut_);
    connect(cut_, &QComboBox::activated, this, [this](int i) { doc_.cutout(Cutout(i)); });
    auto* cr = new QWidget;
    auto* ch = new QHBoxLayout(cr);
    ch->setContentsMargins(0, 0, 0, 0);
    chroma_ = new QCheckBox(tr("Quitar un color (pantalla verde)"));
    chromaColor_ = new QPushButton;
    chromaColor_->setFixedWidth(44);
    ch->addWidget(chroma_, 1);
    ch->addWidget(chromaColor_);
    back_->layout()->addWidget(cr);
    connect(chroma_, &QCheckBox::clicked, this, [this](bool on) {
        // Toma el color de los bordes de la imagen, donde suele verse la pantalla.
        std::string color;
        if (auto* c = doc_.primary(V); on && c) {
            const QImage t = doc_.thumbnail(c->sourceId);
            QMap<int, QList<QRgb>> bins;
            for (int y = 0; y < t.height() * 2 / 3; ++y)
                for (int x : {1, 2, 3, t.width() - 4, t.width() - 3, t.width() - 2})
                    if (x >= 0 && x < t.width()) {
                        const QColor k(t.pixel(x, y));
                        if (k.saturation() > 70) bins[k.hue() / 20] << k.rgb();
                    }
            QList<QRgb> best;
            for (auto& b : bins)
                if (b.size() > best.size()) best = b;
            if (!best.isEmpty()) {
                long long a[3] = {};
                for (QRgb k : best) {
                    a[0] += qRed(k);
                    a[1] += qGreen(k);
                    a[2] += qBlue(k);
                }
                const int n = int(best.size());
                color = u8(QColor(int(a[0] / n), int(a[1] / n), int(a[2] / n)).name());
            }
        }
        doc_.editSelection(
            tr("Quitar un color"), true,
            [&](Clip& c) {
                c.chroma.on = on;
                if (!color.empty()) c.chroma.color = color;
            },
            V);
    });
    connect(chromaColor_, &QPushButton::clicked, this, [this] {
        auto* c = doc_.primary(V);
        if (!c) return;
        const QColor k = QColorDialog::getColor(QColor(qs(c->chroma.color)), this, tr("Color que se quita"));
        if (k.isValid())
            doc_.editSelection(
                tr("Color que se quita"), true, [&](Clip& q) { q.chroma.color = u8(k.name()); }, V);
    });
    for (auto [name, f, def] : {std::tuple{tr("Alcance"), &ChromaKey::tolerance, 30.},
                                std::tuple{tr("Suavidad"), &ChromaKey::softness, 15.},
                                std::tuple{tr("Limpiar reflejo"), &ChromaKey::spill, 60.}})
        chromaParams_ << add(
            back_, name, 0, 100, def, 0, " %", V, [f = f](Clip& c, double x) { c.chroma.*f = x / 100; },
            [f = f](const Clip& c) { return c.chroma.*f * 100; });
    blend_ = new QComboBox;
    blend_->addItems({tr("Normal"), tr("Sumar"), tr("Multiplicar"), tr("Trama")});
    video_->layout()->addWidget(blend_);
    pro_ << blend_;
    connect(blend_, &QComboBox::activated, this, [this](int i) {
        doc_.editSelection(tr("Fusión"), true, [&](Clip& c) { c.xf.blend = BlendMode(i); }, V);
    });
    add(
        video_, tr("Transición"), 0, 5, 0, 2, " s", V,
        [](Clip& c, double x) { c.transitionIn = std::min(c.duration, fromSeconds(x)); },
        [](const Clip& c) { return toSeconds(c.transitionIn); });
    add(
        video_, tr("Fundido entrada"), 0, 5, 0, 2, " s", V,
        [](Clip& c, double x) { c.fadeIn = std::min(c.duration, fromSeconds(x)); },
        [](const Clip& c) { return toSeconds(c.fadeIn); });
    add(
        video_, tr("Fundido salida"), 0, 5, 0, 2, " s", V,
        [](Clip& c, double x) { c.fadeOut = std::min(c.duration, fromSeconds(x)); },
        [](const Clip& c) { return toSeconds(c.fadeOut); });
    speed_ = section(tr("Velocidad"));
    s0_ = new Param(tr("Al inicio"), 5, 800, 100, 0, " %");
    s1_ = new Param(tr("Al final"), 5, 800, 100, 0, " %");
    ripple_ = new QCheckBox(tr("Desplazar los clips siguientes"));
    ripple_->setChecked(true);
    speed_->layout()->addWidget(s0_);
    speed_->layout()->addWidget(s1_);
    speed_->layout()->addWidget(ripple_);
    pitch_ = new QCheckBox(tr("Mantener el tono de la voz"));
    speed_->layout()->addWidget(pitch_);
    pro_ << s1_ << ripple_;
    connect(pitch_, &QCheckBox::clicked, this, [this](bool on) {
        doc_.editSelection(tr("Tono de la voz"), true, [&](Clip& c) { c.keepPitch = on; }, A);
    });
    auto spd = [this] {
        auto* c = doc_.primary(V);
        if (!c) c = doc_.primary(A);
        if (c)
            doc_.apply(
                edit::setSpeed(*doc_.committed(), doc_.seqId(), c->id,
                               {{0, s0_->value() / 100}, {1, (simple_ ? s0_ : s1_)->value() / 100}}, ripple_->isChecked()),
                tr("Velocidad"));
    };
    connect(s0_, &Param::commit, this, spd);
    connect(s1_, &Param::commit, this, spd);
    audio_ = section(tr("Audio"));
    add(
        audio_, tr("Ganancia"), -60, 24, 0, 1, " dB", A, [](Clip& c, double x) { c.gainDb = x; },
        [](const Clip& c) { return c.gainDb; });
    add(
        audio_, tr("Paneo"), -100, 100, 0, 0, "", A, [](Clip& c, double x) { c.pan = x / 100; },
        [](const Clip& c) { return c.pan * 100; });
    add(
        audio_, tr("Fundido entrada"), 0, 5, 0, 2, " s", A,
        [](Clip& c, double x) { c.fadeIn = std::min(c.duration, fromSeconds(x)); },
        [](const Clip& c) { return toSeconds(c.fadeIn); });
    add(
        audio_, tr("Fundido salida"), 0, 5, 0, 2, " s", A,
        [](Clip& c, double x) { c.fadeOut = std::min(c.duration, fromSeconds(x)); },
        [](const Clip& c) { return toSeconds(c.fadeOut); });
    add(
        audio_, tr("Fundido cruzado"), 0, 5, 0, 2, " s", A,
        [](Clip& c, double x) { c.transitionIn = std::min(c.duration, fromSeconds(x)); },
        [](const Clip& c) { return toSeconds(c.transitionIn); });
    v->addStretch();
    connect(&d, &Document::selectionChanged, this, &Inspector::refresh);
    connect(&d, &Document::changed, this, &Inspector::refresh);
    refresh();
}
void Inspector::refresh() {
    if (quiet_) return;
    quiet_ = true;
    const Clip *v = doc_.primary(TrackKind::Video), *a = doc_.primary(TrackKind::Audio);
    empty_->setVisible(!v && !a);
    video_->setVisible(v);
    audio_->setVisible(a);
    const bool t = v && v->source == SourceKind::Title;
    title_->setVisible(t);
    anim2_->setVisible(v);
    back_->setVisible(v && v->source == SourceKind::Media);
    for (auto* w : pro_) w->setVisible(!simple_);
    pitch_->setVisible(a);
    if (a) pitch_->setChecked(a->keepPitch);
    if (v) {
        const Tick fr = frameDuration(doc_.seq().fps);
        const bool here = std::any_of(v->keys.begin(), v->keys.end(), [&](auto& k) {
            return std::abs(v->start + k.at - v->curveOffset - at_) < fr;
        });
        keyInfo_->setText(v->keys.empty()
                              ? tr("Marca un punto, mueve el cabezal y cambia posición, tamaño, giro u opacidad: se anima solo.")
                              : tr("%1 puntos. %2").arg(v->keys.size()).arg(here ? tr("El cabezal está en uno.") : tr("Cualquier cambio crea otro aquí.")));
        keyDel_->setEnabled(!v->keys.empty());
        cut_->setCurrentIndex(int(v->cutout));
        chroma_->setChecked(v->chroma.on);
        chromaColor_->setStyleSheet("background:" + qs(v->chroma.color));
        chromaColor_->setVisible(v->chroma.on);
        for (auto* q : chromaParams_) q->setVisible(v->chroma.on);
    }
    speed_->setVisible((v && !t) || (!v && a));
    for (auto& [w, g] : params_)
        if (auto* c = g.first == TrackKind::Video ? v : a) w->setValue(g.second(*c));
    if (v) blend_->setCurrentIndex(int(v->xf.blend));
    if (t) {
        if (u8(text_->toPlainText()) != v->title.text) text_->setPlainText(qs(v->title.text));
        if (!font_->hasFocus()) font_->setText(qs(v->title.font));
        color_->setStyleSheet("background:" + qs(v->title.color));
        const QStringList an{"", "fade", "pop", "slide_up", "bounce", "typewriter"};
        anim_->setCurrentIndex(std::max(0, int(an.indexOf(qs(v->title.anim)))));
        box_->setChecked(v->title.box);
        outline_->setChecked(v->title.outline);
        boxColor_->setStyleSheet("background:" + qs(v->title.boxColor));
    }
    if (auto* c = v ? v : a) {
        s0_->setValue(c->speed.speedAt(double(c->curveOffset)) * 100);
        s1_->setValue(c->speed.speedAt(double(c->curveOffset + c->duration)) * 100);
    }
    quiet_ = false;
}

ColorPanel::ColorPanel(Document& d, QWidget* p) : QWidget(p), doc_(d) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(10, 6, 10, 6);
    lift_ = new ColorWheel(tr("Sombras (lift)"), 0, .25);
    gamma_ = new ColorWheel(tr("Medios (gamma)"), 1, .5);
    gain_ = new ColorWheel(tr("Luces (gain)"), 1, .5);
    for (auto* w : {lift_, gamma_, gain_}) {
        h->addWidget(w, 2);
        connect(w, &ColorWheel::live, this, [this] { push(false); });
        connect(w, &ColorWheel::commit, this, [this] { push(true); });
    }
    auto* v = new QVBoxLayout;
    hint_ = new QLabel;
    hint_->setProperty("dim", true);
    v->addWidget(hint_);
    exp_ = new Param(tr("Exposición"), -4, 4, 0, 2, " EV");
    con_ = new Param(tr("Contraste"), 0, 2, 1);
    sat_ = new Param(tr("Saturación"), 0, 2, 1);
    temp_ = new Param(tr("Temperatura"), -1, 1, 0);
    tint_ = new Param(tr("Matiz"), -1, 1, 0);
    mix_ = new Param(tr("Mezcla LUT"), 0, 1, 1);
    for (auto* w : {exp_, con_, sat_, temp_, tint_, mix_}) {
        v->addWidget(w);
        connect(w, &Param::live, this, [this] { push(false); });
        connect(w, &Param::commit, this, [this] { push(true); });
    }
    auto* b = new QHBoxLayout;
    auto* load = new QPushButton(tr("LUT…"));
    auto* none = new QPushButton(tr("Quitar"));
    auto* copy = new QPushButton(tr("Copiar"));
    auto* paste = new QPushButton(tr("Pegar"));
    auto* reset = new QPushButton(tr("Restablecer"));
    lut_ = new QLabel;
    for (QWidget* w : {static_cast<QWidget*>(load), static_cast<QWidget*>(none), static_cast<QWidget*>(copy),
                       static_cast<QWidget*>(paste), static_cast<QWidget*>(reset)})
        b->addWidget(w);
    v->addLayout(b);
    v->addWidget(lut_);
    v->addStretch();
    h->addLayout(v, 4);
    connect(load, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Elegir LUT"), {}, tr("LUT 3D (*.cube)"));
        if (f.isEmpty()) return;
        try {
            Lut3D::load(u8(f));
        } catch (const std::exception& e) {
            emit doc_.message(QString::fromUtf8(e.what()), true);
            return;
        }
        lutPath_ = u8(f);
        push(true);
    });
    connect(none, &QPushButton::clicked, this, [this] {
        lutPath_.clear();
        push(true);
    });
    connect(copy, &QPushButton::clicked, this, [this] {
        if (auto* c = doc_.primary(TrackKind::Video)) clip_ = c->grade;
    });
    auto set = [this](const Grade& g) {
        doc_.editSelection(tr("Etalonaje"), true, [&](Clip& c) { c.grade = g; }, TrackKind::Video);
    };
    connect(paste, &QPushButton::clicked, this, [=, this] {
        if (clip_) set(*clip_);
    });
    connect(reset, &QPushButton::clicked, this, [=] { set({}); });
    connect(&d, &Document::selectionChanged, this, &ColorPanel::refresh);
    connect(&d, &Document::changed, this, &ColorPanel::refresh);
    refresh();
}
void ColorPanel::push(bool commit) {
    Grade g;
    g.lift = lift_->value();
    g.gamma = gamma_->value();
    g.gain = gain_->value();
    g.exposure = exp_->value();
    g.contrast = con_->value();
    g.saturation = sat_->value();
    g.temperature = temp_->value();
    g.tint = tint_->value();
    g.lutPath = lutPath_;
    g.lutMix = mix_->value();
    auto snap = [](std::array<double, 3>& v, double n) {
        for (auto& x : v)
            if (std::abs(x - n) < 1e-9) x = n;
    };
    snap(g.lift, 0);
    snap(g.gamma, 1);
    snap(g.gain, 1);
    doc_.editSelection(tr("Etalonaje"), commit, [&](Clip& c) { c.grade = g; }, TrackKind::Video);
}
void ColorPanel::refresh() {
    auto* c = doc_.primary(TrackKind::Video);
    setEnabled(c);
    hint_->setText(c ? tr("Clip: %1").arg(qs(c->name)) : tr("Selecciona un clip de video para etalonarlo"));
    const Grade g = c ? c->grade : Grade{};
    lift_->setValue(g.lift);
    gamma_->setValue(g.gamma);
    gain_->setValue(g.gain);
    exp_->setValue(g.exposure);
    con_->setValue(g.contrast);
    sat_->setValue(g.saturation);
    temp_->setValue(g.temperature);
    tint_->setValue(g.tint);
    mix_->setValue(g.lutMix);
    lutPath_ = g.lutPath;
    lut_->setText(lutPath_.empty() ? tr("Sin LUT") : QFileInfo(qs(lutPath_)).fileName());
}

struct Scopes::View : QWidget {
    int kind = 0;
    QString name;
    QImage img;
    std::array<std::array<std::uint32_t, 256>, 4> hist{};
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), theme::bg);
        QRectF r = QRectF(rect()).adjusted(28, 18, -6, -6);
        if (kind == 2) {
            const double s = std::min(r.width(), r.height());
            r = QRectF(r.center().x() - s / 2, r.top(), s, s);
        }
        p.setPen(theme::dim);
        p.drawText(QPointF(8, 13), name);
        QFont f = font();
        f.setPixelSize(9);
        p.setFont(f);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (kind < 2) {
            if (!img.isNull()) p.drawImage(r, img);
            for (int k = 0; k <= 4; ++k) {
                const double y = r.bottom() - r.height() * k / 4;
                p.setPen(QColor(255, 255, 255, 30));
                p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
                p.setPen(theme::dim);
                p.drawText(QPointF(4, y + 4), QString::number(k * 25));
            }
        } else if (kind == 2) {
            if (!img.isNull()) p.drawImage(r, img);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QColor(255, 255, 255, 40));
            p.drawEllipse(r);
            p.drawLine(QPointF(r.center().x(), r.top()), QPointF(r.center().x(), r.bottom()));
            p.drawLine(QPointF(r.left(), r.center().y()), QPointF(r.right(), r.center().y()));
            const struct {
                const char* n;
                float r, g, b;
            } t[] = {{"R", .75f, 0, 0},     {"Mg", .75f, 0, .75f}, {"B", 0, 0, .75f},
                     {"Cy", 0, .75f, .75f}, {"G", 0, .75f, 0},     {"Yl", .75f, .75f, 0}};
            for (auto& c : t) {
                const double y = .2126 * c.r + .7152 * c.g + .0722 * c.b, cb = (c.b - y) / 1.8556,
                             cr = (c.r - y) / 1.5748;
                const QPointF q(r.center().x() + cb * r.width(), r.center().y() - cr * r.height());
                p.setPen(QColor(255, 255, 255, 110));
                p.drawRect(QRectF(q.x() - 4, q.y() - 4, 8, 8));
                p.drawText(q + QPointF(6, 3), c.n);
            }
            p.setPen(QColor(242, 163, 58, 150));
            p.drawLine(r.center(),
                       r.center() + QPointF(-std::cos(123 * 3.14159265358979 / 180) * -r.width() / 2,
                                            -std::sin(123 * 3.14159265358979 / 180) * r.height() / 2));
        } else {
            double mx = 1;
            for (int c = 0; c < 3; ++c)
                for (int i = 1; i < 255; ++i)
                    mx = std::max(mx, std::sqrt(double(hist[size_t(c)][size_t(i)])));
            p.setCompositionMode(QPainter::CompositionMode_Plus);
            const QColor k[3] = {{190, 60, 50, 190}, {60, 160, 80, 190}, {60, 90, 200, 190}};
            for (int c = 0; c < 3; ++c) {
                QPolygonF q;
                q << r.bottomLeft();
                for (int i = 0; i < 256; ++i)
                    q << QPointF(
                        r.left() + r.width() * i / 255,
                        r.bottom() -
                            r.height() * std::min(1., std::sqrt(double(hist[size_t(c)][size_t(i)])) / mx));
                q << r.bottomRight();
                p.setPen(Qt::NoPen);
                p.setBrush(k[c]);
                p.drawPolygon(q);
            }
        }
    }
};
Scopes::Scopes(QWidget* p) : QWidget(p) {
    auto* g = new QGridLayout(this);
    g->setContentsMargins(4, 4, 4, 4);
    g->setSpacing(4);
    const QString n[] = {tr("Forma de onda"), tr("Parade RGB"), tr("Vectorscopio"), tr("Histograma")};
    for (int i = 0; i < 4; ++i) {
        auto* v = new View;
        v->kind = i;
        v->name = n[i];
        v->setMinimumSize(150, 110);
        v_.push_back(v);
        g->addWidget(v, i / 2, i % 2);
    }
}
Scopes::~Scopes() {
    if (job_.valid()) job_.wait();
}
void Scopes::feed(const ViewFramePtr& f) {
    if (!isVisible() || !f || f.get() == lastFrame_ ||
        (job_.valid() && job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready))
        return;
    lastFrame_ = f.get();
    job_ = std::async(std::launch::async, [this, f] {
        auto s = computeScopes(*f->image);
        constexpr int W = ScopeData::W, H = ScopeData::H;
        auto lvl = [](std::uint32_t n, double k) {
            return n ? int(std::min(255., 40 + 215 * (1 - std::exp(-double(n) * k)))) : 0;
        };
        QImage a(W, H, QImage::Format_RGB32), b(W, H, QImage::Format_RGB32), c(H, H, QImage::Format_RGB32);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const int l = lvl(s.luma[size_t(y * W + x)], .12);
                reinterpret_cast<QRgb*>(a.scanLine(y))[x] = qRgb(l * 3 / 4, l, l * 4 / 5);
                const int ch = x * 3 / W, sx = (x * 3 % W);
                const int q = lvl(s.parade[ch][size_t(y * W + sx)] +
                                      s.parade[ch][size_t(y * W + std::min(W - 1, sx + 1))] +
                                      s.parade[ch][size_t(y * W + std::min(W - 1, sx + 2))],
                                  .05);
                reinterpret_cast<QRgb*>(b.scanLine(y))[x] =
                    qRgb(ch == 0 ? q : q / 4, ch == 1 ? q : q / 4, ch == 2 ? q : q / 4);
            }
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < H; ++x) {
                const int l = lvl(s.vector[size_t(y * H + x)], .15);
                reinterpret_cast<QRgb*>(c.scanLine(y))[x] = qRgb(l, l, l);
            }
        QMetaObject::invokeMethod(this, [this, a, b, c, h = s.hist] {
            v_[0]->img = a;
            v_[1]->img = b;
            v_[2]->img = c;
            v_[3]->hist = h;
            for (auto* v : v_) v->update();
        });
    });
}

Mixer::Mixer(Document& d, QWidget* p) : QWidget(p), doc_(d) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    auto* sa = new QScrollArea;
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);
    v->addWidget(sa);
    connect(&d, &Document::changed, this, &Mixer::rebuild);
    rebuild();
}
void Mixer::rebuild() {
    std::vector<Id> shape{doc_.seqId()};
    for (auto& t : doc_.seq().tracks)
        if (t->kind == TrackKind::Audio) shape.push_back(t->id);
    if (shape == shape_) {
        for (auto& f : sync_) f();
        return;
    }
    shape_ = shape;
    bars_.clear();
    sync_.clear();
    auto* host = new QWidget;
    auto* h = new QHBoxLayout(host);
    h->setContentsMargins(8, 8, 8, 8);
    h->setSpacing(6);
    auto strip = [&](Id id, const QString& name) {
        auto* w = new QFrame;
        w->setFixedWidth(96);
        w->setStyleSheet("QFrame{background:#22252c;border-radius:8px}");
        auto* v = new QVBoxLayout(w);
        v->setContentsMargins(6, 6, 6, 6);
        v->setSpacing(4);
        auto* fader = new QSlider(Qt::Vertical);
        fader->setRange(-600, 120);
        auto* db = new QLabel;
        db->setAlignment(Qt::AlignCenter);
        auto* bar = new MeterBar;
        bars_[id] = bar;
        const bool master = !id;
        auto strp = [this, id]() -> const ChannelStrip* {
            for (auto& t : doc_.seq().tracks)
                if (t->id == id) return &t->strip;
            return nullptr;
        };
        auto edit = [this, id, master](const QString& l, bool commit, std::function<void(ChannelStrip&)> f,
                                       double g = 0) {
            auto r = master ? edit::modifySequence(*doc_.committed(), doc_.seqId(),
                                                   [&](Sequence& s) { s.masterGainDb = g; })
                            : edit::modifyTrack(*doc_.committed(), doc_.seqId(), id,
                                                [&](Track& t) { f(t.strip); });
            if (commit)
                doc_.apply(r, l);
            else
                doc_.setPreview(r);
        };
        if (!master) {
            auto* fx = new QPushButton(tr("EQ · Comp"));
            v->addWidget(fx);
            connect(fx, &QPushButton::clicked, this, [this, id] { editFx(id); });
            auto* pan = new QSlider(Qt::Horizontal);
            pan->setRange(-100, 100);
            pan->setToolTip(tr("Paneo"));
            v->addWidget(pan);
            auto* ms = new QHBoxLayout;
            auto* m = new QPushButton("M");
            auto* s = new QPushButton("S");
            for (auto* b : {m, s}) {
                b->setCheckable(true);
                b->setFocusPolicy(Qt::NoFocus);
                ms->addWidget(b);
            }
            v->addLayout(ms);
            connect(m, &QPushButton::clicked, this, [=](bool on) {
                edit(QObject::tr("Silenciar"), true, [=](ChannelStrip& c) { c.mute = on; }, 0);
            });
            connect(s, &QPushButton::clicked, this, [=](bool on) {
                edit(QObject::tr("Solo"), true, [=](ChannelStrip& c) { c.solo = on; }, 0);
            });
            connect(pan, &QSlider::valueChanged, this, [=](int x) {
                edit(
                    QObject::tr("Paneo"), !pan->isSliderDown(), [=](ChannelStrip& c) { c.pan = x / 100.; },
                    0);
            });
            connect(pan, &QSlider::sliderReleased, this, [=] {
                edit(QObject::tr("Paneo"), true, [=](ChannelStrip& c) { c.pan = pan->value() / 100.; }, 0);
            });
            sync_.push_back([=] {
                if (auto* c = strp()) {
                    QSignalBlocker a(pan), b(m), e(s);
                    if (!pan->isSliderDown()) pan->setValue(int(std::lround(c->pan * 100)));
                    m->setChecked(c->mute);
                    s->setChecked(c->solo);
                    bool on = c->comp;
                    for (auto& q : c->eq) on |= q.gainDb != 0;
                    fx->setStyleSheet(on ? "color:#ffc97d" : "");
                }
            });
        } else
            v->addStretch(0);
        auto* row = new QHBoxLayout;
        row->addStretch();
        row->addWidget(fader);
        row->addWidget(bar);
        row->addStretch();
        v->addLayout(row, 1);
        v->addWidget(db);
        auto* n = new QLabel(name);
        n->setAlignment(Qt::AlignCenter);
        v->addWidget(n);
        auto val = [fader] { return fader->value() / 10.; };
        connect(fader, &QSlider::valueChanged, this, [=](int) {
            db->setText(QString("%1 dB").arg(val(), 0, 'f', 1));
            edit(
                QObject::tr("Fader"), !fader->isSliderDown(), [=](ChannelStrip& c) { c.gainDb = val(); },
                val());
        });
        connect(fader, &QSlider::sliderReleased, this,
                [=] { edit(QObject::tr("Fader"), true, [=](ChannelStrip& c) { c.gainDb = val(); }, val()); });
        sync_.push_back([=, this] {
            auto* c = strp();
            const double g = master ? doc_.seq().masterGainDb : c ? c->gainDb : 0;
            if (!fader->isSliderDown()) {
                QSignalBlocker b(fader);
                fader->setValue(int(std::lround(g * 10)));
                db->setText(QString("%1 dB").arg(g, 0, 'f', 1));
            }
        });
        h->addWidget(w);
    };
    for (auto& t : doc_.seq().tracks)
        if (t->kind == TrackKind::Audio) strip(t->id, qs(t->name));
    strip(0, tr("Máster"));
    h->addStretch();
    auto* sa = findChild<QScrollArea*>();
    if (host_) host_->deleteLater();
    sa->takeWidget();
    sa->setWidget(host);
    host_ = host;
    for (auto& f : sync_) f();
}
void Mixer::setMeters(const std::map<Id, Meter>& m) {
    for (auto& [id, b] : bars_) {
        auto it = m.find(id);
        b->set(it == m.end() ? 0 : it->second.l, it == m.end() ? 0 : it->second.r);
    }
}
void Mixer::editFx(Id id) {
    const Track* t = nullptr;
    for (auto& q : doc_.seq().tracks)
        if (q->id == id) t = q.get();
    if (!t) return;
    auto cur = std::make_shared<ChannelStrip>(t->strip);
    auto* d = new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("Efectos de %1").arg(qs(t->name)));
    d->setMinimumWidth(380);
    auto* v = new QVBoxLayout(d);
    auto push = [this, cur, id](bool c) {
        auto r = edit::modifyTrack(*doc_.committed(), doc_.seqId(), id, [&](Track& q) {
            q.strip.eq = cur->eq;
            q.strip.comp = cur->comp;
            q.strip.threshold = cur->threshold;
            q.strip.ratio = cur->ratio;
            q.strip.attackMs = cur->attackMs;
            q.strip.releaseMs = cur->releaseMs;
            q.strip.makeup = cur->makeup;
        });
        if (c)
            doc_.apply(r, tr("Efectos de audio"));
        else
            doc_.setPreview(r);
    };
    auto p = [&](const QString& l, double* x, double lo, double hi, double def, int dec, const QString& s) {
        auto* w = new Param(l, lo, hi, def, dec, s);
        w->setValue(*x);
        v->addWidget(w);
        connect(w, &Param::live, this, [=](double q) {
            *x = q;
            push(false);
        });
        connect(w, &Param::commit, this, [=](double q) {
            *x = q;
            push(true);
        });
    };
    const QString bn[] = {tr("Graves (shelf)"), tr("Medios (campana)"), tr("Agudos (shelf)")};
    const double lo[] = {30, 200, 2000}, hi[] = {600, 6000, 16000};
    for (int i = 0; i < 3; ++i) {
        v->addWidget(head(bn[i]));
        auto& e = cur->eq[size_t(i)];
        p(tr("Ganancia"), &e.gainDb, -18, 18, 0, 1, " dB");
        p(tr("Frecuencia"), &e.freq, lo[i], hi[i], EqBand{}.freq, 0, " Hz");
        if (i == 1) p("Q", &e.q, .2, 8, .9, 2, "");
    }
    auto* c = new QCheckBox(tr("Compresor"));
    c->setChecked(cur->comp);
    v->addWidget(c);
    connect(c, &QCheckBox::toggled, this, [=](bool on) {
        cur->comp = on;
        push(true);
    });
    p(tr("Umbral"), &cur->threshold, -60, 0, -18, 1, " dB");
    p(tr("Ratio"), &cur->ratio, 1, 20, 3, 1, ":1");
    p(tr("Ataque"), &cur->attackMs, .1, 200, 10, 1, " ms");
    p(tr("Relajación"), &cur->releaseMs, 10, 1000, 120, 0, " ms");
    p(tr("Compensación"), &cur->makeup, 0, 24, 0, 1, " dB");
    d->show();
}

Deliver::Deliver(Document& d, QWidget* p) : QWidget(p), doc_(d) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(10, 8, 10, 8);
    auto* l = new QVBoxLayout;
    preset_ = new QComboBox;
    for (auto& x : exportPresets()) preset_->addItem(qs(x.name));
    range_ = new QComboBox;
    path_ = new QLineEdit;
    auto* br = new QPushButton(tr("Elegir…"));
    hw_ = new QCheckBox(tr("Codificar por hardware si está disponible"));
    hw_->setChecked(true);
    fill_ = new QCheckBox(tr("Rellenar el encuadre (recorta los lados)"));
    rate_ = new Param(tr("Tasa de bits"), 1, 200, 20, 0, " Mb/s");
    info_ = new QLabel;
    info_->setWordWrap(true);
    info_->setProperty("dim", true);
    auto* add = new QPushButton(tr("Añadir a la cola"));
    add->setProperty("primary", true);
    l->addWidget(head(tr("Preset")));
    l->addWidget(preset_);
    l->addWidget(head(tr("Rango")));
    l->addWidget(range_);
    l->addWidget(head(tr("Archivo")));
    auto* r = new QHBoxLayout;
    r->addWidget(path_, 1);
    r->addWidget(br);
    l->addLayout(r);
    l->addWidget(rate_);
    l->addWidget(hw_);
    l->addWidget(fill_);
    l->addWidget(info_);
    l->addStretch();
    l->addWidget(add);
    auto* lw = new QWidget;
    lw->setLayout(l);
    lw->setMaximumWidth(420);
    h->addWidget(lw, 2);
    auto* v = new QVBoxLayout;
    table_ = new QTableWidget(0, 4);
    table_->setHorizontalHeaderLabels({tr("Trabajo"), tr("Progreso"), tr("Detalle"), ""});
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table_->setColumnWidth(0, 240);
    table_->setColumnWidth(1, 160);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionMode(QAbstractItemView::NoSelection);
    v->addWidget(table_);
    auto* cl = new QPushButton(tr("Limpiar terminados"));
    v->addWidget(cl, 0, Qt::AlignRight);
    h->addLayout(v, 3);
    connect(cl, &QPushButton::clicked, this, [this] {
        doc_.queue.clearFinished();
        refreshQueue();
    });
    connect(add, &QPushButton::clicked, this, &Deliver::add);
    connect(preset_, &QComboBox::currentIndexChanged, this, [this](int i) {
        auto& x = exportPresets()[size_t(i)];
        fill_->setChecked(x.fill);
        if (x.spec.videoBitrate) rate_->setValue(double(x.spec.videoBitrate) / 1e6);
        rate_->setEnabled(x.spec.videoBitrate);
        if (!path_->text().isEmpty()) {
            QFileInfo f(path_->text());
            path_->setText(f.path() + "/" + f.completeBaseName() + "." + qs(x.spec.container));
        }
        refresh();
    });
    connect(br, &QPushButton::clicked, this, [this] {
        const QString ext = qs(exportPresets()[size_t(preset_->currentIndex())].spec.container);
        QString f = QFileDialog::getSaveFileName(this, tr("Exportar"), path_->text(), "*." + ext);
        if (!f.isEmpty()) {
            if (!f.endsWith("." + ext)) f += "." + ext;
            path_->setText(f);
        }
    });
    connect(&d, &Document::changed, this, &Deliver::refresh);
    refresh();
}
void Deliver::refresh() {
    const auto& s = doc_.seq();
    const int keep = range_->currentIndex();
    range_->clear();
    range_->addItem(tr("Toda la secuencia (%1)").arg(qs(timecode(s.duration(), s.fps))));
    for (auto& m : s.markers)
        if (m.duration > 0)
            range_->addItem(tr("Región: %1").arg(qs(m.name)),
                            QVariantList{qlonglong(m.at), qlonglong(m.at + m.duration)});
    range_->setCurrentIndex(std::clamp(keep, 0, range_->count() - 1));
    auto& x = exportPresets()[size_t(preset_->currentIndex())];
    const int w = x.spec.width ? x.spec.width : s.width, h = x.spec.height ? x.spec.height : s.height;
    info_->setText(QString("%1×%2 · %3 fps · %4")
                       .arg(w)
                       .arg(h)
                       .arg(s.fps.value(), 0, 'f', 3)
                       .arg(x.spec.pcm ? "PCM 24 bits" : "AAC 320 kb/s"));
    if (path_->text().isEmpty())
        path_->setText(
            QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/" +
            (doc_.path().isEmpty() ? tr("exportacion") : QFileInfo(doc_.path()).completeBaseName()) + ".mp4");
}
void Deliver::add() {
    if (doc_.mattesPending()) {
        emit doc_.message(tr("Espera a que termine de separarse el fondo antes de exportar"), false);
        return;
    }
    if (doc_.seq().duration() <= 0) {
        emit doc_.message(tr("La secuencia está vacía"), false);
        return;
    }
    auto x = exportPresets()[size_t(preset_->currentIndex())];
    ExportJob j;
    j.project = doc_.committed();
    j.seq = doc_.seqId();
    j.spec = x.spec;
    j.spec.path = u8(QDir::cleanPath(path_->text()));
    j.spec.hardware = hw_->isChecked();
    if (x.spec.videoBitrate) j.spec.videoBitrate = std::int64_t(rate_->value() * 1e6);
    j.fill = fill_->isChecked();
    if (const auto v = range_->currentData().toList(); v.size() == 2) {
        j.from = v[0].toLongLong();
        j.to = v[1].toLongLong();
    }
    for (auto& m : doc_.committed()->media)
        if (QFileInfo(qs(m->path)) == QFileInfo(path_->text())) {
            emit doc_.message(tr("Ese archivo es un medio del proyecto: elige otro nombre"), true);
            return;
        }
    j.label = u8(QFileInfo(path_->text()).fileName() + " · " + qs(x.name));
    QDir().mkpath(QFileInfo(path_->text()).path());
    doc_.queue.add(std::move(j));
    refreshQueue();
}
void Deliver::refreshQueue() {
    const auto v = doc_.queue.items();
    if (table_->rowCount() != int(v.size())) {
        table_->setRowCount(0);
        table_->setRowCount(int(v.size()));
    }
    using S = RenderQueue::State;
    for (int i = 0; i < int(v.size()); ++i) {
        auto& q = v[size_t(i)];
        if (!table_->item(i, 0)) {
            table_->setItem(i, 0, new QTableWidgetItem);
            table_->setItem(i, 2, new QTableWidgetItem);
            auto* b = new QProgressBar;
            b->setRange(0, 1000);
            table_->setCellWidget(i, 1, b);
            auto* c = new QPushButton(tr("Cancelar"));
            table_->setCellWidget(i, 3, c);
            connect(c, &QPushButton::clicked, this, [this, id = q.id] { doc_.queue.cancel(id); });
        }
        table_->item(i, 0)->setText(qs(q.label));
        const char* st[] = {"En cola", "", "Terminado", "Error", "Cancelado"};
        table_->item(i, 2)->setText(
            q.state == S::Running ? QString("%1 fps").arg(q.fps, 0, 'f', 1)
                                  : tr(st[int(q.state)]) + (q.message.empty() ? "" : " · " + qs(q.message)));
        table_->item(i, 2)->setForeground(q.state == S::Failed ? QColor(0xe0, 0x6a, 0x5d) : theme::text);
        static_cast<QProgressBar*>(table_->cellWidget(i, 1))
            ->setValue(q.state == S::Done ? 1000 : int(q.progress * 1000));
        table_->cellWidget(i, 3)->setEnabled(q.state == S::Pending || q.state == S::Running);
    }
}
