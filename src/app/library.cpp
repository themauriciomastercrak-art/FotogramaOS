#include "library.h"
#include "creator.h"
#include "models.h"
#include "winshell.h"
#include <QFile>
#include <QScrollArea>
#include <QApplication>
#include <QButtonGroup>
#include <QDrag>
#include <QHBoxLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStackedWidget>
#include <QToolButton>
#include <algorithm>
#include <cmath>
#include <cstring>
using namespace fg;

namespace {
ImagePtr toImage(const QImage& in) {
    const QImage q = in.convertToFormat(QImage::Format_RGBA64_Premultiplied);
    auto o = std::make_shared<Image>(q.width(), q.height());
    o->premultiplied = true;
    o->opaque = !in.hasAlphaChannel();
    for (int y = 0; y < q.height(); ++y) std::memcpy(o->row(y), q.constScanLine(y), size_t(q.width()) * 8);
    return o;
}
QImage fromImage(const Image& i) {
    QImage q(i.w, i.h, QImage::Format_RGBA64_Premultiplied);
    for (int y = 0; y < i.h; ++y) std::memcpy(q.scanLine(y), i.row(y), size_t(i.w) * 8);
    return q.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}
QImage cover(const QImage& s, QSize z) {
    const QImage q = s.scaled(z, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    return q.copy((q.width() - z.width()) / 2, (q.height() - z.height()) / 2, z.width(), z.height())
        .convertToFormat(QImage::Format_RGB32);
}
// Escenas de muestra dibujadas, para cuando aún no hay medios.
QImage scene(int n, QSize z) {
    QImage q(z, QImage::Format_RGB32);
    QPainter p(&q);
    p.setRenderHint(QPainter::Antialiasing);
    const double w = z.width(), h = z.height();
    const QColor sky[3][2] = {{{0x3f, 0x7f, 0xc4}, {0xff, 0xc9, 0x8f}},
                              {{0x2b, 0x1f, 0x55}, {0xf0, 0x7c, 0x6c}},
                              {{0x7c, 0xc7, 0xe8}, {0xe9, 0xf6, 0xf2}}};
    const QColor hill[3][2] = {{{0x5a, 0x7a, 0x6a}, {0x2c, 0x4a, 0x42}},
                               {{0x5b, 0x33, 0x66}, {0x26, 0x1a, 0x3d}},
                               {{0x3f, 0xa3, 0x8c}, {0x1f, 0x6f, 0x68}}};
    n %= 3;
    QLinearGradient g(0, 0, 0, h * .75);
    g.setColorAt(0, sky[n][0]);
    g.setColorAt(1, sky[n][1]);
    p.fillRect(q.rect(), g);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xff, 0xf1, 0xd0));
    p.drawEllipse(QPointF(w * (n == 1 ? .3 : .68), h * .4), h * .11, h * .11);
    for (int k = 0; k < 2; ++k) {
        QPainterPath a(QPointF(0, h));
        for (int i = 0; i <= 40; ++i)
            a.lineTo(w * i / 40,
                     h * (.62 + .16 * k) + h * .09 * std::sin(i * (.21 + .1 * k) + n * 1.9 + k * 2));
        a.lineTo(w, h);
        p.fillPath(a, hill[n][k]);
    }
    return q;
}
QImage filtered(const QImage& s, const QString& id, double mix, std::uint32_t seed) {
    auto* d = findFilter(u8(id));
    if (!d) return s;
    FilterKernel k(*d, mix);
    QImage o = s.convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < o.height(); ++y) {
        auto* r = reinterpret_cast<QRgb*>(o.scanLine(y));
        for (int x = 0; x < o.width(); ++x) {
            float c[3] = {float(qRed(r[x])) / 255, float(qGreen(r[x])) / 255, float(qBlue(r[x])) / 255};
            k.apply(c, float(x) / float(o.width()), float(y) / float(o.height()), std::uint32_t(x),
                    std::uint32_t(y), seed);
            auto v = [](float f) { return int(std::clamp(f, 0.f, 1.f) * 255 + .5f); };
            r[x] = qRgb(v(c[0]), v(c[1]), v(c[2]));
        }
    }
    return o;
}
QImage withEffect(const QImage& s, const std::string& id, double t, double dur) {
    const QImage st = fromImage(*stylize(toImage(s), id, 1, t));
    const Pose q = effectPose(id, 1, t, dur);
    QImage o(s.size(), QImage::Format_RGB32);
    o.fill(Qt::black);
    QPainter p(&o);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.translate(s.width() * (.5 + q.dx), s.height() * (.5 + q.dy));
    p.rotate(q.rotation);
    p.scale(q.scale, q.scale);
    p.drawImage(QPointF(-s.width() / 2., -s.height() / 2.), st);
    return o;
}
void paintTitle(QImage& on, const TitleSpec& spec, double y, double t, double dur) {
    TitleSpec s = spec;
    if (s.anim == "typewriter") s.visible = typewriterLetters(s.text, t);
    const Pose q = titlePose(s.anim, t, dur);
    const QImage im = fromImage(*rasterizeTitle(s, on.width() * 2, on.height() * 2));
    QPainter p(&on);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setOpacity(q.opacity);
    p.translate(on.width() * (.5 + q.dx), on.height() * (.5 + y + q.dy));
    p.scale(q.scale * .5, q.scale * .5);
    p.drawImage(QPointF(-im.width() / 2., -im.height() / 2.), im);
}
struct TextStyle {
    const char *id, *name;
    TitleSpec spec;
    double y;
};
const std::vector<TextStyle>& textStyles() {
    static const std::vector<TextStyle> v = [] {
        auto s = [](const char* text, double size, const char* color, const char* anim, bool outline,
                    const char* box) {
            TitleSpec t;
            t.text = text;
            t.size = size;
            t.color = color;
            t.anim = anim;
            t.outline = outline;
            t.box = *box;
            if (*box) t.boxColor = box;
            t.shadow = !outline && !*box;
            return t;
        };
        return std::vector<TextStyle>{
            {"titulo", "Título", s("Título", .11, "#ffffff", "fade", false, ""), 0},
            {"rebote", "Entrada con rebote", s("¡Mira esto!", .1, "#ffffff", "pop", true, ""), 0},
            {"subtitulo", "Subtítulo", s("Escribe tu subtítulo", .055, "#ffffff", "", false, "#16171b"), .36},
            {"etiqueta", "Etiqueta", s("NUEVO", .075, "#1c1205", "pop", false, "#ffb03a"), -.3},
            {"maquina", "Máquina de escribir", s("Érase una vez…", .075, "#ffffff", "typewriter", false, ""),
             0},
            {"sube", "Sube y aparece", s("Capítulo 1", .09, "#ffd9a0", "slide_up", false, ""), 0},
            {"contorno", "Contorno grueso", s("WOW", .17, "#ffe14d", "bounce", true, ""), 0},
            {"cinta", "Rótulo claro", s("Lugar, ciudad", .055, "#16171b", "slide_up", false, "#ffffff"),
             .32}};
    }();
    return v;
}
}  // namespace

CardGrid::CardGrid(const QString& kind, QList<Card> c, QSize z, Render r, QWidget* p)
    : QAbstractScrollArea(p), kind_(kind), cards_(std::move(c)), size_(z), render_(std::move(r)) {
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setMouseTracking(true);
    verticalScrollBar()->setSingleStep(24);
    connect(&anim_, &QTimer::timeout, this, [this] {
        if (hover_ < 0) return;
        live_ = render_(cards_[pos_[hover_].first].id, double(clock_.elapsed()) / 1000);
        viewport()->update(pos_[hover_].second.translated(0, -verticalScrollBar()->value()));
    });
}
void CardGrid::layoutCards() {
    pos_.clear();
    hover_ = -1;
    const int gap = 10, w = viewport()->width() - 4, minW = size_.width() < size_.height() ? 88 : 100,
              cols = std::max(1, (w + gap) / (minW + gap)), cw = (w - gap * (cols - 1)) / cols,
              ch = cw * size_.height() / size_.width() + 24;
    int n = 0;
    for (int i = 0; i < cards_.size(); ++i)
        if (cat_.isEmpty() || cards_[i].category.isEmpty() || cards_[i].category == cat_) {
            pos_ << qMakePair(i, QRect(2 + n % cols * (cw + gap), 2 + n / cols * (ch + 8), cw, ch));
            ++n;
        }
    const int total = pos_.isEmpty() ? 0 : pos_.last().second.bottom() + 6;
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setRange(0, std::max(0, total - viewport()->height()));
    viewport()->update();
}
int CardGrid::at(QPoint p) const {
    p.ry() += verticalScrollBar()->value();
    for (int i = 0; i < pos_.size(); ++i)
        if (pos_[i].second.contains(p)) return i;
    return -1;
}
void CardGrid::paintEvent(QPaintEvent* e) {
    QPainter p(viewport());
    p.fillRect(e->rect(), theme::panel);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    for (int i = 0; i < pos_.size(); ++i) {
        const QRect r = pos_[i].second.translated(0, -verticalScrollBar()->value());
        if (!r.intersects(e->rect())) continue;
        const Card& c = cards_[pos_[i].first];
        const QRectF im(r.x(), r.y(), r.width(), r.height() - 24);
        QPainterPath clip;
        clip.addRoundedRect(im, 7, 7);
        if (c.id.isEmpty()) {
            p.fillPath(clip, theme::raised);
            p.setPen(QPen(theme::dim, 1.6));
            p.drawEllipse(im.center(), 11, 11);
            p.drawLine(im.center() + QPointF(-7.6, 7.6), im.center() + QPointF(7.6, -7.6));
        } else {
            if (!still_.contains(c.id)) still_[c.id] = render_(c.id, -1);
            p.save();
            p.setClipPath(clip);
            p.drawImage(im, i == hover_ && !live_.isNull() ? live_ : still_[c.id]);
            p.restore();
        }
        const bool on = c.id == cur_, hov = i == hover_;
        if (on || hov) {
            p.setPen(QPen(on ? theme::accent : QColor(255, 255, 255, 90), on ? 2 : 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(im.adjusted(1, 1, -1, -1), 6.5, 6.5);
        }
        p.setPen(on ? theme::accent : hov ? theme::text : theme::dim);
        p.drawText(QRectF(r.x(), im.bottom() + 3, r.width(), 18), Qt::AlignHCenter | Qt::AlignTop,
                   p.fontMetrics().elidedText(c.name, Qt::ElideRight, r.width()));
    }
}
void CardGrid::mouseMoveEvent(QMouseEvent* e) {
    if ((e->buttons() & Qt::LeftButton) && hover_ >= 0 && !dragging_ &&
        (e->pos() - press_).manhattanLength() > QApplication::startDragDistance()) {
        dragging_ = true;
        const Card c = cards_[pos_[hover_].first];
        auto* m = new QMimeData;
        m->setData("application/x-fotograma-look", (kind_ + "|" + c.id).toUtf8());
        auto* d = new QDrag(this);
        d->setMimeData(m);
        if (still_.contains(c.id))
            d->setPixmap(QPixmap::fromImage(still_[c.id].scaledToWidth(90, Qt::SmoothTransformation)));
        d->exec(Qt::CopyAction);
        return;
    }
    const int i = at(e->pos());
    if (i == hover_) return;
    hover_ = i;
    live_ = {};
    viewport()->setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (i >= 0 && !cards_[pos_[i].first].id.isEmpty()) {
        clock_.start();
        anim_.start(40);
    } else
        anim_.stop();
    viewport()->update();
}
void CardGrid::mousePressEvent(QMouseEvent* e) {
    press_ = e->pos();
    dragging_ = false;
}
void CardGrid::mouseReleaseEvent(QMouseEvent* e) {
    const int i = at(e->pos());
    if (e->button() == Qt::LeftButton && !dragging_ && i >= 0 && i == at(press_))
        emit picked(cards_[pos_[i].first].id);
    dragging_ = false;
}
void CardGrid::mouseDoubleClickEvent(QMouseEvent* e) {
    if (const int i = at(e->pos()); i >= 0) emit activatedCard(cards_[pos_[i].first].id);
    press_ = {-1, -1};
}
void CardGrid::leaveEvent(QEvent*) {
    hover_ = -1;
    live_ = {};
    anim_.stop();
    viewport()->update();
}

std::array<QImage, 2> Library::samples() const {
    const QSize z(160, 90);
    std::array<QImage, 2> s;
    int n = 0;
    if (auto* c = doc_.primary(TrackKind::Video); c && c->source == SourceKind::Media)
        if (const auto t = doc_.thumbnail(c->sourceId); !t.isNull()) s[size_t(n++)] = cover(t, z);
    for (auto& m : doc_.project()->media)
        if (n < 2)
            if (const auto t = doc_.thumbnail(m->id); !t.isNull()) {
                const auto q = cover(t, z);
                if (n == 0 || q != s[0]) s[size_t(n++)] = q;
            }
    for (; n < 2; ++n) s[size_t(n)] = scene(n, z);
    return s;
}
QList<QImage> Library::photos() const {
    QList<QImage> v;
    for (auto& m : doc_.project()->media)
        if (v.size() < 6)
            if (const auto t = doc_.thumbnail(m->id); !t.isNull()) v << cover(t, {108, 192});
    for (int i = 0; v.size() < 3; ++i) v << scene(i, {108, 192});
    return v;
}
Library::Library(Document& d, MediaPool* pool, QWidget* p)
    : QWidget(p), doc_(d), pool_(pool), stack_(new QStackedWidget), rail_(new QButtonGroup(this)) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);
    auto* rail = new QWidget;
    rail->setObjectName("rail");
    rail->setAttribute(Qt::WA_StyledBackground);
    auto* rv = new QVBoxLayout(rail);
    rv->setContentsMargins(4, 4, 4, 4);
    rv->setSpacing(1);
    // En pantallas bajas la barra se desplaza con la rueda.
    auto* rs = new QScrollArea;
    rs->setObjectName("rail");
    rs->setFrameShape(QFrame::NoFrame);
    rs->setWidgetResizable(true);
    rs->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rs->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rs->setFixedWidth(86);
    rs->setWidget(rail);
    h->addWidget(rs);
    h->addWidget(stack_, 1);
    auto page = [&](const char* ic, const QString& name, QWidget* w) {
        auto* b = new QToolButton;
        b->setObjectName("railButton");
        b->setIcon(theme::icon(ic));
        b->setIconSize({20, 20});
        b->setText(name);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setFixedSize(78, 43);
        rail_->addButton(b, stack_->addWidget(w));
        rv->addWidget(b);
    };
    auto tr2 = [](const auto& cat) {
        QList<CardGrid::Card> v;
        for (auto& x : cat) v << CardGrid::Card{qs(x.id), qs(x.name), qs(x.category)};
        return v;
    };
    auto grid = [&](CardGrid* g, QList<QWidget*> foot) {
        auto* w = new QWidget;
        auto* v = new QVBoxLayout(w);
        v->setContentsMargins(10, 10, 8, 10);
        v->setSpacing(8);
        QStringList cats;
        for (auto& c : g->property("cats").toStringList())
            if (!c.isEmpty() && !cats.contains(c)) cats << c;
        if (cats.size() > 1) {
            auto* row = new QHBoxLayout;
            row->setSpacing(4);
            auto* bg = new QButtonGroup(w);
            cats.prepend(tr("Todo"));
            for (int i = 0; i < cats.size(); ++i) {
                auto* b = new QPushButton(cats[i]);
                b->setObjectName("chip");
                b->setCheckable(true);
                b->setChecked(i == 0);
                b->setFocusPolicy(Qt::NoFocus);
                bg->addButton(b, i);
                row->addWidget(b);
            }
            row->addStretch();
            v->addLayout(row);
            connect(bg, &QButtonGroup::idClicked, g,
                    [g, cats](int i) { g->setCategory(i ? cats[i] : QString()); });
        }
        v->addWidget(g, 1);
        for (auto* f : foot) v->addWidget(f);
        return w;
    };
    auto withNone = [&](QList<CardGrid::Card> v) {
        v.prepend({"", tr("Ninguno"), ""});
        return v;
    };
    auto cats = [](CardGrid* g, const auto& cat) {
        QStringList l;
        for (auto& x : cat) l << qs(x.category);
        g->setProperty("cats", l);
    };

    QList<CardGrid::Card> tc;
    for (auto& t : textStyles()) tc << CardGrid::Card{t.id, tr(t.name), ""};
    text_ = new CardGrid("text", tc, {160, 90}, [this](const QString& id, double t) {
        QImage o = samples()[0];
        {
            QPainter q(&o);
            q.fillRect(o.rect(), QColor(0, 0, 0, 90));
        }
        for (auto& s : textStyles())
            if (id == s.id) {
                TitleSpec z = s.spec;
                z.size *= 1.5;
                paintTitle(o, z, s.y * .75, t < 0 ? 1.5 : std::fmod(t, 2.6), 2.6);
            }
        return o;
    });
    filter_ = new CardGrid("filter", withNone(tr2(filterCatalog())), {160, 90},
                           [this](const QString& id, double t) {
                               return filtered(samples()[0], id, 1, std::uint32_t(std::max(0., t) * 24));
                           });
    cats(filter_, filterCatalog());
    effect_ = new CardGrid("effect", withNone(tr2(effectCatalog())), {160, 90},
                           [this](const QString& id, double t) {
                               return withEffect(samples()[0], u8(id),
                                                 t < 0 ? (id == "focus_in" ? .25
                                                          : id == "pulse"  ? .02
                                                                           : .3)
                                                       : std::fmod(t, 2.2),
                                                 2.2);
                           });
    cats(effect_, effectCatalog());
    trans_ = new CardGrid(
        "transition", withNone(tr2(transitionCatalog())), {160, 90}, [this](const QString& id, double t) {
            const auto s = samples();
            const double c = t < 0 ? .45 : std::clamp((std::fmod(t, 1.7) - .3) / .9, 0., 1.);
            return fromImage(*mixTransition(toImage(s[0]), toImage(s[1]), u8(id), c, std::uint32_t(c * 20)));
        });
    cats(trans_, transitionCatalog());
    QList<CardGrid::Card> pc;
    for (auto& t : templateCatalog()) pc << CardGrid::Card{qs(t.id), qs(t.name), ""};
    tmpl_ = new CardGrid("template", pc, {108, 192}, [this](const QString& id, double t) {
        const auto ph = photos();
        const Template* k = nullptr;
        for (auto& x : templateCatalog())
            if (qs(x.id) == id) k = &x;
        double total = 0;
        QList<double> st;
        for (auto& s : k->takes) {
            st << total;
            total += s.seconds;
        }
        st << total;
        t = t < 0 ? st[k->texts.empty() ? 0 : k->texts[0].slot] + .9 * std::min(1., k->takes[0].seconds / 1.2)
                  : std::fmod(t, total);
        int i = 0;
        while (i + 1 < int(k->takes.size()) && st[i + 1] <= t) ++i;
        auto side = [&](int n) {
            return filtered(withEffect(ph[n % ph.size()], k->takes[size_t(n)].effect, t - st[n],
                                       k->takes[size_t(n)].seconds),
                            qs(k->filter), k->filterMix, std::uint32_t(t * 24));
        };
        QImage o = side(i);
        const auto& s = k->takes[size_t(i)];
        if (i && !s.transition.empty() && t - st[i] < s.transitionSeconds)
            o = fromImage(*mixTransition(toImage(side(i - 1)), toImage(o), s.transition,
                                         (t - st[i]) / s.transitionSeconds, std::uint32_t(t * 30)));
        for (auto& x : k->texts) {
            const double a = st[x.slot], b = st[std::min<int>(int(st.size()) - 1, x.slot + x.span)];
            if (t < a || t >= b) continue;
            TitleSpec z;
            z.text = x.text;
            z.size = x.size;
            z.color = x.color;
            z.anim = x.anim;
            z.outline = x.outline;
            z.box = !x.boxColor.empty();
            if (z.box) z.boxColor = x.boxColor;
            z.shadow = !z.box && !z.outline;
            paintTitle(o, z, x.y, t - a, b - a);
        }
        return o;
    });
    fMix_ = new Param(tr("Intensidad"), 0, 100, 100, 0, " %");
    eMix_ = new Param(tr("Intensidad"), 0, 100, 100, 0, " %");
    tDur_ = new Param(tr("Duración"), .1, 3, .6, 2, " s");
    auto all = [&](const QString& s, std::function<void()> f) {
        auto* b = new QPushButton(s);
        connect(b, &QPushButton::clicked, this, f);
        return b;
    };
    auto everyClip = [this](bool titles) {
        std::vector<Id> v;
        for (auto& t : doc_.committed()->findSequence(doc_.seqId())->tracks)
            if (t->kind == TrackKind::Video && !t->locked)
                for (auto& c : t->clips)
                    if (titles || c.source != SourceKind::Title) v.push_back(c.id);
        return v;
    };
    aspect_ = new QComboBox;
    aspect_->addItems(
        {tr("Vertical 9:16 · TikTok, Reels, Shorts"), tr("Cuadrado 1:1"), tr("Horizontal 16:9")});
    onBeat_ = new QCheckBox(tr("Cortar al ritmo de la música"));
    onBeat_->setChecked(true);
    onBeat_->setToolTip(tr("Si entre los medios hay una canción, los cortes caen en sus golpes"));
    tInfo_ = new QLabel;
    tInfo_->setWordWrap(true);
    tInfo_->setProperty("dim", true);
    auto* use = new QPushButton(tr("Usar plantilla"));
    use->setProperty("primary", true);
    connect(use, &QPushButton::clicked, this, [this] { useTemplate(tmpl_->current()); });
    page("media", tr("Medios"), pool);
    page("title", tr("Texto"), grid(text_, {}));
    captions_ = new CaptionsPage(d);
    voice_ = new VoicePage(d);
    page("captions", tr("Subtítulos"), captions_);
    page("mic", tr("Voz"), voice_);
    auto assets = [&](const char* dir) {
        QList<CardGrid::Card> v;
        QFile f(assetDir() + "/" + dir + "/lista.txt");
        if (f.open(QIODevice::ReadOnly))
            for (auto& l : QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts))
                if (const auto p = l.trimmed().split('|'); p.size() == 2) v << CardGrid::Card{p[0], p[1], ""};
        return v;
    };
    sound_ = new CardGrid("sound", assets("sonidos"), {160, 70}, [](const QString& id, double) {
        QImage o(160, 70, QImage::Format_RGB32);
        o.fill(QColor(0x1d, 0x33, 0x32));
        QFile f(assetDir() + "/sonidos/" + id + ".wav");
        if (!f.open(QIODevice::ReadOnly)) return o;
        const QByteArray b = f.readAll().mid(44);
        const auto* s = reinterpret_cast<const qint16*>(b.constData());
        const qsizetype n = b.size() / 2;
        QPainter p(&o);
        p.setPen(QPen(QColor(0x7f, 0xe6, 0xcf), 2, Qt::SolidLine, Qt::RoundCap));
        for (int x = 0; x < 38; ++x) {
            int pk = 0;
            for (qsizetype i = n * x / 38; i < n * (x + 1) / 38; ++i) pk = std::max(pk, std::abs(int(s[i])));
            const double h = 1 + 27. * pk / 24000;
            p.drawLine(QPointF(6 + x * 4, 35 - h), QPointF(6 + x * 4, 35 + h));
        }
        return o;
    });
    sticker_ = new CardGrid("sticker", assets("stickers"), {100, 100}, [](const QString& id, double t) {
        QImage o(200, 200, QImage::Format_RGB32);
        o.fill(theme::raised);
        QPainter p(&o);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const double k = t < 0 ? 150 : 150 + 12 * std::sin(t * 6);
        p.drawImage(QRectF(100 - k / 2, 100 - k / 2, k, k), QImage(assetDir() + "/stickers/" + id + ".png"));
        return o;
    });
    auto hint = [](const QString& s) {
        auto* l = new QLabel(s);
        l->setProperty("dim", true);
        l->setWordWrap(true);
        return l;
    };
    page("sound", tr("Sonidos"),
         grid(sound_, {hint(tr("Un clic para escucharlo, doble clic para añadirlo en el cabezal.")),
                       all(tr("Añadir en el cabezal"), [this] { addAsset("sound", sound_->current()); })}));
    page("sticker", tr("Stickers"),
         grid(sticker_, {hint(tr("Un clic lo añade. Después muévelo y agrándalo en la imagen."))}));
    connect(sound_, &CardGrid::picked, this, [this](const QString& id) {
        sound_->setCurrent(id);
        winshell::playSound(assetDir() + "/sonidos/" + id + ".wav");
    });
    connect(sound_, &CardGrid::activatedCard, this, [this](const QString& id) { addAsset("sound", id); });
    connect(sticker_, &CardGrid::picked, this, [this](const QString& id) { addAsset("sticker", id); });
    page("filter", tr("Filtros"), grid(filter_, {fMix_, all(tr("Aplicar a todos los clips"), [=, this] {
                                                     applyLook("filter", filter_->current(),
                                                               everyClip(false));
                                                 })}));
    page("fx", tr("Efectos"), grid(effect_, {eMix_, all(tr("Aplicar a todos los clips"), [=, this] {
                                                 applyLook("effect", effect_->current(), everyClip(false));
                                             })}));
    page("transition", tr("Transiciones"),
         grid(trans_, {tDur_, all(tr("Aplicar a todos los cortes"), [=, this] {
                           applyLook("transition", trans_->current(), everyClip(false));
                       })}));
    page("template", tr("Plantillas"), grid(tmpl_, {tInfo_, aspect_, onBeat_, use}));
    rv->addStretch();
    connect(rail_, &QButtonGroup::idClicked, stack_, &QStackedWidget::setCurrentIndex);
    showPage(0);
    connect(filter_, &CardGrid::picked, this, [this](const QString& id) { applyLook("filter", id); });
    connect(effect_, &CardGrid::picked, this, [this](const QString& id) { applyLook("effect", id); });
    connect(trans_, &CardGrid::picked, this, [this](const QString& id) { applyLook("transition", id); });
    connect(text_, &CardGrid::picked, this, [this](const QString& id) {
        for (auto& s : textStyles())
            if (id == s.id) emit titleRequested(s.spec, s.y);
    });
    auto info = [this](const QString& id) {
        tmpl_->setCurrent(id);
        for (auto& t : templateCatalog())
            if (qs(t.id) == id) {
                double s = 0;
                for (auto& x : t.takes) s += x.seconds;
                tInfo_->setText(tr("%1. %2 tomas, %3 s. Usa los medios seleccionados o, si no hay, todos en "
                                   "el orden de la lista.")
                                    .arg(qs(t.description))
                                    .arg(t.takes.size())
                                    .arg(s, 0, 'f', 0));
            }
    };
    connect(tmpl_, &CardGrid::picked, this, info);
    connect(tmpl_, &CardGrid::activatedCard, this, &Library::useTemplate);
    info(qs(templateCatalog()[0].id));
    auto mix = [this](Param* q, double Look::* m, const QString& n) {
        auto set = [=, this](double v, bool commit) {
            auto t = targets();
            if (t.empty()) return;
            auto r =
                edit::modifyClips(*doc_.committed(), doc_.seqId(), t, [&](Clip& c) { c.look.*m = v / 100; });
            if (commit)
                doc_.apply(r, n);
            else
                doc_.setPreview(r);
        };
        connect(q, &Param::live, this, [=](double v) { set(v, false); });
        connect(q, &Param::commit, this, [=](double v) { set(v, true); });
    };
    mix(fMix_, &Look::filterMix, tr("Intensidad del filtro"));
    mix(eMix_, &Look::effectMix, tr("Intensidad del efecto"));
    connect(tDur_, &Param::commit, this, [this](double) {
        if (auto* c = doc_.primary(TrackKind::Video); c && c->transitionIn)
            applyLook("transition", c->transition.empty() ? "dissolve" : qs(c->transition), {c->id});
    });
    connect(&d, &Document::selectionChanged, this, &Library::syncCurrent);
    connect(&d, &Document::changed, this, &Library::syncCurrent);
    connect(&d, &Document::mediaReady, this, [this] {
        for (auto* g : {text_, filter_, effect_, trans_, tmpl_}) g->invalidate();
    });
}
void Library::showPage(int i) {
    rail_->button(i)->setChecked(true);
    stack_->setCurrentIndex(i);
}
void Library::syncCurrent() {
    auto* c = doc_.primary(TrackKind::Video);
    filter_->setCurrent(c ? qs(c->look.filter) : "-");
    effect_->setCurrent(c ? qs(c->look.effect) : "-");
    trans_->setCurrent(!c                      ? "-"
                       : !c->transitionIn      ? ""
                       : c->transition.empty() ? "dissolve"
                                               : qs(c->transition));
    if (!c) return;
    fMix_->setValue(c->look.filterMix * 100);
    eMix_->setValue(c->look.effectMix * 100);
    if (c->transitionIn) tDur_->setValue(toSeconds(c->transitionIn));
}
std::vector<Id> Library::targets() const {
    std::vector<Id> v;
    const auto& s = *doc_.committed()->findSequence(doc_.seqId());
    for (auto& t : s.tracks)
        if (t->kind == TrackKind::Video)
            for (auto& c : t->clips)
                if (doc_.selection().count(c.id)) v.push_back(c.id);
    if (!v.empty()) return v;
    const Tick at = doc_.engine.position();
    for (auto it = s.tracks.rbegin(); it != s.tracks.rend(); ++it)
        if ((*it)->kind == TrackKind::Video && !(*it)->locked)
            if (auto* c = (*it)->clipAt(at); c && c->source != SourceKind::Title) return {c->id};
    return {};
}
void Library::applyLook(const QString& kind, const QString& id, std::vector<Id> clips) {
    if (kind == "sticker" || kind == "sound") {
        addAsset(kind, id);
        return;
    }
    if (kind == "text") {
        for (auto& s : textStyles())
            if (id == s.id) emit titleRequested(s.spec, s.y);
        return;
    }
    if (id == "-") {
        emit doc_.message(tr("Elige primero una tarjeta"), false);
        return;
    }
    const bool explicitClips = !clips.empty();
    const auto base = doc_.committed();
    const auto& s = *base->findSequence(doc_.seqId());
    if (kind != "transition") {
        if (!explicitClips) clips = targets();
        if (clips.empty()) {
            emit doc_.message(tr("Selecciona un clip del timeline o coloca el cabezal sobre uno"), false);
            return;
        }
        const bool f = kind == "filter";
        if (doc_.apply(edit::modifyClips(*base, doc_.seqId(), clips,
                                         [&](Clip& c) {
                                             if (f) {
                                                 if (c.look.filter.empty()) c.look.filterMix = 1;
                                                 c.look.filter = u8(id);
                                             } else {
                                                 if (c.look.effect.empty()) c.look.effectMix = 1;
                                                 c.look.effect = u8(id);
                                             }
                                         }),
                       f ? tr("Filtro") : tr("Efecto")) &&
            doc_.selection().empty() && clips.size() == 1) {
            const auto l = edit::withLinked(*doc_.committed(), doc_.seqId(), clips);
            doc_.select({l.begin(), l.end()});
        }
        return;
    }
    // Transición: va en el corte que abre cada clip. Un único clip sin vecino a la izquierda usa el corte de
    // su derecha.
    std::vector<Id> cuts;
    const Clip* nearest = nullptr;
    const Tick at = doc_.engine.position();
    if (!explicitClips)
        for (Id i : doc_.selected()) clips.push_back(i);
    for (auto& t : s.tracks) {
        if (t->kind != TrackKind::Video || t->locked) continue;
        for (size_t i = 0; i < t->clips.size(); ++i) {
            const bool joined = i && t->clips[i - 1].end() == t->clips[i].start;
            if (joined && (!nearest || std::abs(t->clips[i].start - at) < std::abs(nearest->start - at)))
                nearest = &t->clips[i];
            if (std::find(clips.begin(), clips.end(), t->clips[i].id) == clips.end()) continue;
            if (joined)
                cuts.push_back(t->clips[i].id);
            else if (clips.size() <= 2 && i + 1 < t->clips.size() &&
                     t->clips[i + 1].start == t->clips[i].end())
                cuts.push_back(t->clips[i + 1].id);
        }
    }
    if (cuts.empty() && clips.empty() && nearest) cuts.push_back(nearest->id);
    if (cuts.empty()) {
        emit doc_.message(tr("Las transiciones van entre dos clips pegados: corta un clip o junta dos"),
                          false);
        return;
    }
    auto p = base;
    const Tick dur = id.isEmpty() ? 0 : fromSeconds(tDur_->value());
    for (Id i : cuts)
        for (Id l : edit::withLinked(*base, doc_.seqId(), {i}))
            if (auto r = edit::setTransition(*p, doc_.seqId(), l, dur)) p = r.project;
    auto r = edit::modifyClips(*p, doc_.seqId(), cuts,
                               [&](Clip& c) { c.transition = id == "dissolve" ? "" : u8(id); });
    if (!doc_.apply(r, tr("Transición")) || cuts.size() != 1) return;
    const auto l = edit::withLinked(*doc_.committed(), doc_.seqId(), cuts);
    doc_.select({l.begin(), l.end()});
    auto* c = doc_.project()->findClip(doc_.seqId(), cuts[0]);
    if (!doc_.engine.playing()) doc_.engine.seek(snapToFrame(c->start + c->transitionIn / 2, s.fps));
}
bool Library::useTemplate(const QString& id) {
    auto ids = pool_->selected();
    if (ids.empty()) ids = pool_->ordered();
    const int wh[3][2] = {{1080, 1920}, {1080, 1080}, {1920, 1080}};
    const int* z = wh[std::max(0, aspect_->currentIndex())];
    for (auto& t : templateCatalog())
        if (qs(t.id) == id) {
            auto run = [=, this, tpl = &t, w = z[0], h = z[1]](const std::vector<Tick>& beats) {
                auto r = applyTemplate(*doc_.committed(), *tpl, ids, w, h, beats);
                if (!doc_.apply(r, tr("Plantilla «%1»").arg(qs(tpl->name)))) return false;
                doc_.openSequence(r.ids[0]);
                doc_.engine.seek(0);
                doc_.engine.play();
                emit doc_.message(
                    beats.empty() ? tr("Plantilla lista en una secuencia nueva. Selecciona un texto para cambiarlo.")
                                  : tr("Plantilla lista, con los cortes al ritmo de la música."),
                    false);
                return true;
            };
            if (onBeat_->isChecked())
                for (Id i : ids)
                    if (auto* m = doc_.committed()->findMedia(i); m && !m->hasVideo && m->duration > 5 * kTicksPerSecond) {
                        doc_.beatsOf(i, [run](const Beats& b) {
                            run(b.confidence >= .08 && b.at.size() > 3 ? b.at : std::vector<Tick>{});
                        });
                        return true;
                    }
            return run({});
        }
    return false;
}

void Library::addAsset(const QString& kind, const QString& id, Tick at) {
    const bool snd = kind == "sound";
    auto* g = snd ? sound_ : sticker_;
    if (id.isEmpty() || id == "-") {
        emit doc_.message(tr("Elige primero una tarjeta"), false);
        return;
    }
    const QString file = keepAsset((snd ? "sonidos/" : "stickers/") + id + (snd ? ".wav" : ".png"));
    if (snd)
        doc_.placeAudio(file, at < 0 ? doc_.engine.position() : at, tr("Sonidos"), g->nameOf(id));
    else
        doc_.addSticker(file, g->nameOf(id));
}
