#pragma once
#include <QDoubleSpinBox>
#include <QIcon>
#include <QLabel>
#include <QSlider>
#include <QWidget>
#include <array>
#include <functional>
namespace theme {
inline const QColor bg{0x12, 0x13, 0x17}, panel{0x1a, 0x1c, 0x21}, raised{0x27, 0x2a, 0x32},
    line{0x33, 0x37, 0x41}, text{0xe9, 0xeb, 0xf0}, dim{0x92, 0x99, 0xa6}, accent{0xff, 0xa9, 0x3f};
inline const QColor video{0x3b, 0x62, 0x9e}, audio{0x22, 0x7d, 0x6e}, title{0x85, 0x55, 0xa8},
    nested{0x96, 0x6c, 0x2c}, playhead{0xff, 0x5c, 0x5c};
void apply();
QIcon icon(const QString& name);
}  // namespace theme
// Etiqueta + deslizador + número. `live` mientras se arrastra, `commit` al soltar o teclear. Doble clic en la
// etiqueta: valor inicial.
class Param : public QWidget {
    Q_OBJECT
public:
    Param(const QString& label, double lo, double hi, double def, int decimals = 2,
          const QString& suffix = {}, QWidget* parent = nullptr);
    void setValue(double);
    double value() const { return spin_->value(); }
signals:
    void live(double);
    void commit(double);

protected:
    bool eventFilter(QObject*, QEvent*) override;

private:
    QLabel* label_;
    QSlider* slider_;
    QDoubleSpinBox* spin_;
    double lo_, hi_, def_;
    bool quiet_ = false;
};
// Rueda de color: el punto reparte el matiz entre R, G y B sin cambiar la media; el aro inferior mueve la
// media.
class ColorWheel : public QWidget {
    Q_OBJECT
public:
    ColorWheel(const QString& name, double neutral, double range, QWidget* parent = nullptr);
    void setValue(const std::array<double, 3>&);
    std::array<double, 3> value() const;
    QSize sizeHint() const override { return {150, 190}; }
    QSize minimumSizeHint() const override { return {110, 150}; }
signals:
    void live();
    void commit();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;

private:
    QRectF disc() const;
    QRectF bar() const;
    QString name_;
    double neutral_, range_, master_;
    QPointF p_;
    QPointF last_;
    int mode_ = 0;
};
class MeterBar : public QWidget {
public:
    explicit MeterBar(QWidget* p = nullptr) : QWidget(p) {
        setFixedWidth(16);
        setMinimumHeight(90);
    }
    void set(float l, float r);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    float v_[2] = {-90, -90}, hold_[2] = {-90, -90};
};
