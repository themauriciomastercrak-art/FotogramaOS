#pragma once
#include "document.h"
#include "engine/scopes.h"
#include "widgets.h"
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <future>

class Viewer : public QWidget {
    Q_OBJECT
public:
    explicit Viewer(QWidget* p = nullptr) : QWidget(p) {
        wheel_.setSingleShot(true);
        wheel_.setInterval(350);
        connect(&wheel_, &QTimer::timeout, this, [this] { apply(true); });
        setMouseTracking(true);
        setMinimumSize(320, 180);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAcceptDrops(true);
    }
    void setFrame(fg::ViewFramePtr f) {
        if (f != f_) {
            f_ = std::move(f);
            update();
        }
    }
    void setGuides(bool g) {
        guides_ = g;
        update();
    }
    void setDocument(Document* d) { doc_ = d; }
    void setOverlay(const QString& s) {
        if (s != overlay_) {
            overlay_ = s;
            update();
        }
    }

    void setEmpty(bool e) {
        if (e != empty_) {
            empty_ = e;
            setCursor(e ? Qt::PointingHandCursor : Qt::ArrowCursor);
            update();
        }
    }
signals:
    void importRequested();
    void filesDropped(const QStringList&);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    bool empty_ = false;
    fg::ViewFramePtr f_;
    bool guides_ = false;
    QString overlay_;
    // Mover y agrandar el clip seleccionado con el ratón, como en el móvil.
    enum class Grab { None, Move, Scale };
    QRectF picture() const;                                              // dónde se pinta el fotograma
    QPolygonF outline(const fg::Clip&) const;                            // contorno del clip, girado
    const fg::Clip* under(QPointF) const;                                // el de más arriba bajo el ratón
    void apply(bool commit);
    Document* doc_ = nullptr;
    Grab grab_ = Grab::None;
    QPointF from_;
    fg::Transform start_, now_;
    bool snapX_ = false, snapY_ = false, moved_ = false;
    QTimer wheel_;
};
class MediaPool : public QWidget {
    Q_OBJECT
public:
    explicit MediaPool(Document&, QWidget* = nullptr);
    std::vector<fg::Id> selected() const;  // en el orden de la lista
    std::vector<fg::Id> ordered() const;
    void setSort(int);
signals:
    void importRequested();
    void insertRequested(fg::Id media, bool insert);
    void sequenceRequested(fg::Id);

private:
    void refresh();
    Document& doc_;
    QListWidget* list_;
    QComboBox *seqs_, *sort_;
    QLineEdit* find_;
    QLabel* empty_;
};
class Inspector : public QWidget {
    Q_OBJECT
public:
    explicit Inspector(Document&, QWidget* = nullptr);
    void followPlayhead(fg::Tick);  // con animación, los valores son los de ese instante
    void setSimple(bool);

private:
    void refresh();
    Param* add(QWidget* sec, const QString&, double lo, double hi, double def, int dec, const QString& suf,
               fg::TrackKind, std::function<void(fg::Clip&, double)>, std::function<double(const fg::Clip&)>);
    Document& doc_;
    QLabel* empty_;
    void addXf(QWidget*, const QString&, double lo, double hi, double def, int dec, const QString& suf,
               double fg::Transform::* field, double factor);
    QWidget *video_, *title_, *speed_, *audio_, *anim2_, *back_;
    QList<QWidget*> pro_;  // se ocultan en el modo simple
    bool simple_ = false;
    fg::Tick at_ = 0;
    QLabel* keyInfo_;
    QPushButton *keyAdd_, *keyDel_, *chromaColor_;
    QComboBox* cut_;
    QCheckBox *chroma_, *pitch_;
    QList<Param*> chromaParams_;
    std::vector<std::pair<Param*, std::pair<fg::TrackKind, std::function<double(const fg::Clip&)>>>> params_;
    QComboBox* blend_;
    Param *s0_, *s1_;
    QCheckBox* ripple_;
    QPlainTextEdit* text_;
    QLineEdit* font_;
    QPushButton *color_, *boxColor_;
    QComboBox* anim_;
    QCheckBox *box_, *outline_;
    fg::Id typing_ = 0;
    std::string typed_;
    bool quiet_ = false;
};
class ColorPanel : public QWidget {
    Q_OBJECT
public:
    explicit ColorPanel(Document&, QWidget* = nullptr);

private:
    void refresh();
    void push(bool commit);
    Document& doc_;
    ColorWheel *lift_, *gamma_, *gain_;
    Param *exp_, *con_, *sat_, *temp_, *tint_, *mix_;
    QLabel* lut_;
    QLabel* hint_;
    std::string lutPath_;
    std::optional<fg::Grade> clip_;
};
class Scopes : public QWidget {
    Q_OBJECT
public:
    explicit Scopes(QWidget* = nullptr);
    ~Scopes() override;
    void feed(const fg::ViewFramePtr&);  // calcula en otro hilo; descarta si aún está ocupado
private:
    struct View;
    std::vector<View*> v_;
    std::future<void> job_;
    fg::Tick last_ = -1;
    const void* lastFrame_ = nullptr;
};
class Mixer : public QWidget {
    Q_OBJECT
public:
    explicit Mixer(Document&, QWidget* = nullptr);
    void setMeters(const std::map<fg::Id, fg::Meter>&);

private:
    void rebuild();
    void editFx(fg::Id);
    Document& doc_;
    std::map<fg::Id, MeterBar*> bars_;
    std::vector<std::function<void()>> sync_;
    std::vector<fg::Id> shape_;
    QWidget* host_ = nullptr;
};
class Deliver : public QWidget {
    Q_OBJECT
public:
    explicit Deliver(Document&, QWidget* = nullptr);
    void refreshQueue();
    void add();
    void setOutput(const QString& s) { path_->setText(s); }

private:
    void refresh();
    Document& doc_;
    QComboBox *preset_, *range_;
    QLineEdit* path_;
    QCheckBox *hw_, *fill_;
    QLabel* info_;
    QTableWidget* table_;
    Param* rate_;
};
