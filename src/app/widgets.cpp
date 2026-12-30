#include "widgets.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QStyleFactory>
#include <cmath>
#include <numbers>
namespace theme {
void apply() {
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QPalette p;
    p.setColor(QPalette::Window, panel);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, bg);
    p.setColor(QPalette::AlternateBase, panel);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, raised);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, Qt::black);
    p.setColor(QPalette::ToolTipBase, raised);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, dim);
    for (auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, r, QColor(0x5d, 0x63, 0x6c));
    QApplication::setPalette(p);
    QFont f("Segoe UI");
    f.setStyleStrategy(QFont::PreferAntialias);
    f.setPixelSize(12);
    QApplication::setFont(f);
    qApp->setStyleSheet(R"(
QWidget{font-size:12px}
QMainWindow{background:#121317} QMainWindow::separator{background:#121317;width:6px;height:6px} QMainWindow::separator:hover{background:#ffa93f}
QDockWidget{titlebar-close-icon:none;titlebar-normal-icon:none;font-weight:600} QDockWidget::title{background:#1a1c21;padding:8px 12px;color:#9299a6;border-top-left-radius:8px;border-top-right-radius:8px}
#header{background:#121317} #rail{background:#15171b} #transport{background:#1a1c21}
#railButton{background:transparent;border:0;border-radius:8px;color:#9299a6;font-size:11px;padding:4px 0} #railButton:hover{background:#22252c;color:#e9ebf0} #railButton:checked{background:#2b2620;color:#ffa93f}
#segment{background:transparent;border:0;border-radius:7px;color:#9299a6;padding:6px 16px;font-weight:600} #segment:hover{color:#e9ebf0} #segment:checked{background:#2f333c;color:#ffffff}
#segments{background:#1d1f25;border-radius:9px} #project{font-weight:600;font-size:13px;color:#e9ebf0}
#record{background:#7a2430;border-color:#a33544;font-weight:700;color:#ffffff} #record:hover{background:#94303d} #record[on="true"]{background:#e03a4c;border-color:#ff7a86}
#task{background:#2b2620} #task QLabel{color:#ffc983}
#chip{background:#22252c;border:0;border-radius:11px;padding:4px 9px;color:#9299a6;font-size:11px} #chip:hover{color:#e9ebf0} #chip:checked{background:#ffa93f;color:#1c1205}
QPushButton,QToolButton,QComboBox,QLineEdit,QPlainTextEdit,QAbstractSpinBox{background:#272a32;border:1px solid #333741;border-radius:6px;padding:5px 10px;color:#e9ebf0;selection-background-color:#ffa93f;selection-color:#1c1205}
QToolButton{padding:4px;border-color:transparent;background:transparent}
QPushButton:hover,QToolButton:hover,QComboBox:hover{background:#30343d} QPushButton:pressed,QToolButton:pressed{background:#1d1f25} QPushButton:checked,QToolButton:checked{background:#3a2f20;border-color:#ffa93f;color:#ffc983}
QPushButton:disabled{color:#5f6571;background:#1f2127}
QPushButton[primary="true"]{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #ffb84d,stop:1 #ff7a4d);border:0;color:#231204;font-weight:700;padding:6px 14px} QPushButton[primary="true"]:hover{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #ffc76f,stop:1 #ff8f68)}
QLineEdit:focus,QPlainTextEdit:focus,QAbstractSpinBox:focus,QComboBox:focus{border-color:#ffa93f} QAbstractSpinBox{padding:2px 4px;background:#1f2127}
QComboBox::drop-down{border:0;width:22px} QComboBox::down-arrow{image:url(:/flecha.png);width:10px;height:10px} QComboBox QAbstractItemView{background:#22252c;border:1px solid #333741;padding:4px;outline:0}
QMenuBar{background:#121317;padding:2px 6px} QMenuBar::item{padding:5px 10px;border-radius:5px;color:#c4c9d3} QStatusBar{background:#121317;color:#9299a6} QStatusBar QLabel{color:#6f7683} QStatusBar::item{border:0}
QMenu{background:#22252c;border:1px solid #333741;border-radius:8px;padding:6px} QMenu::item{padding:6px 28px 6px 14px;border-radius:5px} QMenu::item:selected,QMenuBar::item:selected{background:#343944} QMenu::item:disabled{color:#5f6571} QMenu::separator{height:1px;background:#333741;margin:5px 8px}
QToolTip{background:#22252c;color:#e9ebf0;border:1px solid #333741;padding:4px}
QToolBar{background:#1a1c21;border:0;padding:4px 8px;spacing:4px}
QSlider::groove:horizontal{height:4px;background:#333741;border-radius:2px} QSlider::sub-page:horizontal{background:#7a5a30;border-radius:2px} QSlider::handle:horizontal{width:12px;margin:-4px 0;border-radius:6px;background:#dfe3ea} QSlider::handle:horizontal:hover{background:#ffa93f}
QSlider::groove:vertical{width:4px;background:#333741;border-radius:2px} QSlider::handle:vertical{height:20px;margin:0 -9px;border-radius:4px;background:#dfe3ea} QSlider::handle:vertical:hover{background:#ffa93f}
QScrollBar{background:transparent;border:0} QScrollBar:horizontal{height:10px} QScrollBar:vertical{width:10px}
QScrollBar::handle{background:#3a3f4a;border-radius:3px;min-width:28px;min-height:28px;margin:2px} QScrollBar::handle:hover{background:#565d6b} QScrollBar::add-line,QScrollBar::sub-line{width:0;height:0} QScrollBar::add-page,QScrollBar::sub-page{background:transparent}
QHeaderView::section{background:#1a1c21;border:0;border-bottom:1px solid #333741;padding:7px;color:#9299a6} QTableWidget,QListWidget{border:0;background:#1a1c21;gridline-color:#272a32;outline:0}
QListWidget::item{border-radius:8px;color:#c4c9d3;padding-top:4px} QListWidget::item:hover{background:#22252c} QListWidget::item:selected{background:#3a2f20;color:#ffc983}
QTabBar::tab{background:transparent;padding:7px 14px;color:#9299a6} QTabBar::tab:selected{color:#e9ebf0;border-bottom:2px solid #ffa93f}
QProgressBar{background:#272a32;border:0;border-radius:4px;text-align:center;height:16px} QProgressBar::chunk{background:#a0692c;border-radius:4px}
QCheckBox{spacing:7px} QCheckBox::indicator{width:14px;height:14px;border:1px solid #5f6571;border-radius:4px;background:#15171b} QCheckBox::indicator:checked{background:#ffa93f;border-color:#ffa93f;image:url(:/marca.png)}
QLabel[head="true"]{color:#e9ebf0;font-weight:600;padding:12px 0 4px 0} QLabel[dim="true"]{color:#9299a6}
)");
}
QIcon icon(const QString& n) {
    QIcon ic;
    for (int pass = 0; pass < 2; ++pass) {
        QPixmap px(40, 40);
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(2, 2);
        const QColor c = pass ? accent : text;
        p.setPen(QPen(c, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        auto fill = [&](std::initializer_list<QPointF> v) {
            p.setBrush(c);
            p.drawPolygon(QPolygonF(QList<QPointF>(v)));
            p.setBrush(Qt::NoBrush);
        };
        if (n == "play")
            fill({{6, 4}, {16, 10}, {6, 16}});
        else if (n == "pause") {
            p.fillRect(QRectF(5, 4, 3.5, 12), c);
            p.fillRect(QRectF(11.5, 4, 3.5, 12), c);
        } else if (n == "start") {
            p.fillRect(QRectF(4, 4, 2, 12), c);
            fill({{16, 4}, {8, 10}, {16, 16}});
        } else if (n == "end") {
            p.fillRect(QRectF(14, 4, 2, 12), c);
            fill({{4, 4}, {12, 10}, {4, 16}});
        } else if (n == "back") {
            p.drawLine(QPointF(12, 5), QPointF(7, 10));
            p.drawLine(QPointF(7, 10), QPointF(12, 15));
        } else if (n == "fwd") {
            p.drawLine(QPointF(8, 5), QPointF(13, 10));
            p.drawLine(QPointF(13, 10), QPointF(8, 15));
        } else if (n == "select")
            fill({{5, 3}, {15, 11}, {10.5, 11.5}, {8, 16}});
        else if (n == "razor") {
            p.drawLine(QPointF(10, 2), QPointF(10, 18));
            p.drawRect(QRectF(2, 7, 5, 6));
            p.drawRect(QRectF(13, 7, 5, 6));
        } else if (n == "ripple") {
            p.drawLine(QPointF(4, 4), QPointF(4, 16));
            p.drawLine(QPointF(4, 10), QPointF(15, 10));
            p.drawLine(QPointF(11, 6), QPointF(15, 10));
            p.drawLine(QPointF(11, 14), QPointF(15, 10));
        } else if (n == "roll") {
            p.drawLine(QPointF(10, 3), QPointF(10, 17));
            p.drawLine(QPointF(7, 10), QPointF(2, 10));
            p.drawLine(QPointF(4, 8), QPointF(2, 10));
            p.drawLine(QPointF(4, 12), QPointF(2, 10));
            p.drawLine(QPointF(13, 10), QPointF(18, 10));
            p.drawLine(QPointF(16, 8), QPointF(18, 10));
            p.drawLine(QPointF(16, 12), QPointF(18, 10));
        } else if (n == "slip") {
            p.drawRect(QRectF(3, 5, 14, 10));
            p.drawLine(QPointF(6, 10), QPointF(14, 10));
            p.drawLine(QPointF(8, 8), QPointF(6, 10));
            p.drawLine(QPointF(12, 12), QPointF(14, 10));
        } else if (n == "slide") {
            p.drawRect(QRectF(6, 5, 8, 10));
            p.drawLine(QPointF(3, 10), QPointF(1, 10));
            p.drawLine(QPointF(17, 10), QPointF(19, 10));
            p.drawLine(QPointF(2, 5), QPointF(2, 15));
            p.drawLine(QPointF(18, 5), QPointF(18, 15));
        } else if (n == "snap") {
            QPainterPath a;
            a.moveTo(5, 4);
            a.lineTo(5, 11);
            a.arcTo(QRectF(5, 6, 10, 10), 180, 180);
            a.lineTo(15, 4);
            p.drawPath(a);
        } else if (n == "title") {
            p.drawLine(QPointF(4, 4), QPointF(16, 4));
            p.drawLine(QPointF(10, 4), QPointF(10, 16));
        } else if (n == "media") {
            p.drawRoundedRect(QRectF(2.5, 4, 15, 12), 2, 2);
            fill({{8.5, 7.3}, {12.5, 10}, {8.5, 12.7}});
        } else if (n == "captions") {
            p.drawRoundedRect(QRectF(2.5, 4, 15, 12), 2, 2);
            p.drawLine(QPointF(5.5, 10), QPointF(9, 10));
            p.drawLine(QPointF(11.5, 10), QPointF(14.5, 10));
            p.drawLine(QPointF(5.5, 13), QPointF(12, 13));
        } else if (n == "mic") {
            p.drawRoundedRect(QRectF(7.3, 2.5, 5.4, 9), 2.7, 2.7);
            p.drawArc(QRectF(4.5, 5, 11, 9.5), 180 * 16, 180 * 16);
            p.drawLine(QPointF(10, 14.5), QPointF(10, 17.5));
        } else if (n == "sound") {
            fill({{3, 7.5}, {6, 7.5}, {10, 4}, {10, 16}, {6, 12.5}, {3, 12.5}});
            p.drawArc(QRectF(9.5, 6.5, 5, 7), -70 * 16, 140 * 16);
            p.drawArc(QRectF(10, 4, 8, 12), -60 * 16, 120 * 16);
        } else if (n == "beat") {
            const double y[] = {3, 7, 4.5, 8.5, 5.5};
            for (int i = 0; i < 5; ++i) p.drawLine(QPointF(3 + i * 3.5, y[i]), QPointF(3 + i * 3.5, 20 - y[i]));
        } else if (n == "sticker") {
            p.drawEllipse(QPointF(10, 10), 7.2, 7.2);
            p.drawArc(QRectF(6.3, 6.5, 7.4, 7), -160 * 16, 140 * 16);
            p.setBrush(c);
            p.drawEllipse(QPointF(7.6, 8), .8, .8);
            p.drawEllipse(QPointF(12.4, 8), .8, .8);
        } else if (n == "filter") {
            p.drawEllipse(QPointF(10, 7.2), 4.3, 4.3);
            p.drawEllipse(QPointF(7.2, 12.2), 4.3, 4.3);
            p.drawEllipse(QPointF(12.8, 12.2), 4.3, 4.3);
        } else if (n == "fx") {
            p.setBrush(c);
            for (auto [x, y, r] : {std::tuple{8., 11., 6.}, std::tuple{15., 5., 3.2}}) {
                QPainterPath s;
                s.moveTo(x, y - r);
                s.quadTo(x, y, x + r, y);
                s.quadTo(x, y, x, y + r);
                s.quadTo(x, y, x - r, y);
                s.quadTo(x, y, x, y - r);
                p.setPen(Qt::NoPen);
                p.drawPath(s);
            }
        } else if (n == "transition") {
            fill({{3, 4.5}, {10, 10}, {3, 15.5}});
            p.drawPolygon(QPolygonF({{17, 4.5}, {10, 10}, {17, 15.5}}));
        } else if (n == "template") {
            p.drawRoundedRect(QRectF(2.5, 3, 6.5, 14), 1.6, 1.6);
            p.drawRoundedRect(QRectF(11.5, 3, 6, 6), 1.6, 1.6);
            p.drawRoundedRect(QRectF(11.5, 11.5, 6, 5.5), 1.6, 1.6);
        } else if (n == "undo" || n == "redo") {
            if (n == "redo") {
                p.translate(20, 0);
                p.scale(-1, 1);
            }
            QPainterPath a(QPointF(4, 8));
            a.lineTo(12, 8);
            a.arcTo(QRectF(8, 8, 8, 8), 90, -180);
            a.lineTo(7, 16);
            p.drawPath(a);
            p.drawPolyline(QPolygonF({{7.5, 4.5}, {4, 8}, {7.5, 11.5}}));
        }
        ic.addPixmap(px, QIcon::Normal, pass ? QIcon::On : QIcon::Off);
    }
    return ic;
}
}  // namespace theme

Param::Param(const QString& l, double lo, double hi, double def, int dec, const QString& suf, QWidget* p)
    : QWidget(p),
      label_(new QLabel(l)),
      slider_(new QSlider(Qt::Horizontal)),
      spin_(new QDoubleSpinBox),
      lo_(lo),
      hi_(hi),
      def_(def) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 1, 0, 1);
    label_->setFixedWidth(100);
    label_->setToolTip(tr("Doble clic: restablecer"));
    label_->installEventFilter(this);
    slider_->setRange(0, 1000);
    slider_->setMinimumWidth(50);
    spin_->setRange(lo, hi);
    spin_->setDecimals(dec);
    spin_->setSuffix(suf);
    spin_->setSingleStep((hi - lo) / 100);
    spin_->setFixedWidth(76);
    spin_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spin_->setKeyboardTracking(false);
    h->addWidget(label_);
    h->addWidget(slider_, 1);
    h->addWidget(spin_);
    setValue(def);
    connect(slider_, &QSlider::valueChanged, this, [this](int v) {
        if (quiet_) return;
        quiet_ = true;
        spin_->setValue(lo_ + (hi_ - lo_) * v / 1000);
        quiet_ = false;
        if (slider_->isSliderDown())
            emit live(spin_->value());
        else
            emit commit(spin_->value());
    });
    connect(slider_, &QSlider::sliderReleased, this, [this] { emit commit(spin_->value()); });
    connect(spin_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!quiet_) {
            setValue(v);
            emit commit(v);
        }
    });
}
void Param::setValue(double v) {
    if (slider_->isSliderDown()) return;
    quiet_ = true;
    spin_->setValue(v);
    slider_->setValue(int(std::lround((v - lo_) / (hi_ - lo_) * 1000)));
    quiet_ = false;
}
bool Param::eventFilter(QObject* o, QEvent* e) {
    if (o == label_ && e->type() == QEvent::MouseButtonDblClick) {
        setValue(def_);
        emit commit(def_);
        return true;
    }
    return QWidget::eventFilter(o, e);
}

static constexpr double kAng[3] = {103, 223, 343};  // como en el vectorscopio
ColorWheel::ColorWheel(const QString& n, double neutral, double range, QWidget* p)
    : QWidget(p), name_(n), neutral_(neutral), range_(range), master_(neutral) {}
QRectF ColorWheel::disc() const {
    const double s = std::min<double>(width() - 8, height() - 60);
    return {(width() - s) / 2, 20, s, s};
}
QRectF ColorWheel::bar() const {
    auto d = disc();
    return {d.left(), d.bottom() + 9, d.width(), 8};
}
void ColorWheel::setValue(const std::array<double, 3>& v) {
    if (mode_) return;
    master_ = (v[0] + v[1] + v[2]) / 3;
    double x = 0, y = 0;
    for (int i = 0; i < 3; ++i) {
        const double a = kAng[i] * std::numbers::pi / 180, d = (v[size_t(i)] - master_) / range_;
        x += d * std::cos(a) * 2 / 3;
        y += d * std::sin(a) * 2 / 3;
    }
    p_ = {x, y};
    update();
}
std::array<double, 3> ColorWheel::value() const {
    std::array<double, 3> v{};
    for (int i = 0; i < 3; ++i) {
        const double a = kAng[i] * std::numbers::pi / 180;
        v[size_t(i)] = master_ + range_ * (p_.x() * std::cos(a) + p_.y() * std::sin(a));
    }
    return v;
}
void ColorWheel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    auto d = disc();
    p.setPen(theme::dim);
    p.drawText(QRectF(0, 0, width(), 18), Qt::AlignCenter, name_);
    QConicalGradient g(d.center(), 0);
    for (int i = 0; i <= 12; ++i)
        g.setColorAt(i / 12., QColor::fromHsvF(std::fmod(i / 12. + (360 - 103) / 360., 1.), .75, .8));
    p.setPen(QPen(QBrush(g), 5));
    p.setBrush(theme::bg);
    p.drawEllipse(d.adjusted(3, 3, -3, -3));
    p.setPen(QPen(theme::line, 1));
    p.drawLine(QPointF(d.center().x(), d.top() + 8), QPointF(d.center().x(), d.bottom() - 8));
    p.drawLine(QPointF(d.left() + 8, d.center().y()), QPointF(d.right() - 8, d.center().y()));
    const double r = d.width() / 2 - 10;
    const QPointF k = d.center() + QPointF(p_.x(), -p_.y()) * r;
    p.setPen(QPen(Qt::white, 1.5));
    p.setBrush(theme::raised);
    p.drawEllipse(k, 5, 5);
    auto b = bar();
    p.setPen(Qt::NoPen);
    p.setBrush(theme::raised);
    p.drawRoundedRect(b, 4, 4);
    const double x = b.center().x() + (master_ - neutral_) / range_ / 2 * b.width() / 2;
    p.setBrush(theme::text);
    p.drawRoundedRect(QRectF(std::clamp(x, b.left(), b.right()) - 3, b.top() - 2, 6, 12), 2, 2);
    auto v = value();
    for (auto& c : v) c = std::round(c * 100) / 100 + 0.0;  // sin «-0.00»
    p.setPen(theme::dim);
    p.drawText(QRectF(0, b.bottom() + 2, width(), 16), Qt::AlignCenter,
               QString("%1  %2  %3").arg(v[0], 0, 'f', 2).arg(v[1], 0, 'f', 2).arg(v[2], 0, 'f', 2));
}
void ColorWheel::mousePressEvent(QMouseEvent* e) {
    last_ = e->position();
    mode_ = bar().adjusted(-6, -5, 6, 5).contains(last_) ? 2 : 1;
}
void ColorWheel::mouseMoveEvent(QMouseEvent* e) {  // relativo y con Mayús fino: el punto no salta al pinchar
    if (!mode_) return;
    const QPointF d = (e->position() - last_) * (e->modifiers() & Qt::ShiftModifier ? .08 : .35);
    last_ = e->position();
    if (mode_ == 2)
        master_ = std::clamp(master_ + d.x() * 3 / bar().width() * 4 * range_, neutral_ - 2 * range_,
                             neutral_ + 2 * range_);
    else {
        p_ += QPointF(d.x(), -d.y()) / (disc().width() / 2 - 10);
        if (const double l = std::hypot(p_.x(), p_.y()); l > 1) p_ /= l;
    }
    update();
    emit live();
}
void ColorWheel::mouseReleaseEvent(QMouseEvent*) {
    if (mode_) {
        mode_ = 0;
        emit commit();
    }
}
void ColorWheel::mouseDoubleClickEvent(QMouseEvent*) {
    mode_ = 0;
    p_ = {};
    master_ = neutral_;
    update();
    emit commit();
}

void MeterBar::set(float l, float r) {
    const float in[2] = {l, r};
    bool dirty = false;
    for (int i = 0; i < 2; ++i) {
        const float d = in[i] > 1e-5f ? 20 * std::log10(in[i]) : -90;
        const float n = std::max(d, v_[i] - 1.2f), h = std::max(d, hold_[i] - .25f);
        dirty |= n != v_[i] || h != hold_[i];
        v_[i] = std::max(n, -90.f);
        hold_[i] = std::max(h, -90.f);
    }
    if (dirty) update();
}
void MeterBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    auto y = [&](double d) { return height() * (1 - std::clamp((d + 60) / 63, 0., 1.)); };
    QLinearGradient g(0, 0, 0, height());
    g.setColorAt(0, QColor(0xe0, 0x4a, 0x3d));
    g.setColorAt(y(-6) / height(), QColor(0xe0, 0xb0, 0x3a));
    g.setColorAt(y(-18) / height(), QColor(0x4c, 0xb0, 0x7a));
    g.setColorAt(1, QColor(0x2f, 0x74, 0x58));
    for (int i = 0; i < 2; ++i) {
        QRectF r(1 + i * 7.5, 0, 6, height());
        p.fillRect(r, theme::bg);
        r.setTop(y(v_[i]));
        p.fillRect(r, g);
        if (hold_[i] > -60) p.fillRect(QRectF(r.left(), y(hold_[i]), 6, 1.5), theme::text);
    }
}
