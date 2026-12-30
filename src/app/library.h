// Biblioteca lateral: medios, texto, filtros, efectos, transiciones y plantillas en una sola columna.
#pragma once
#include "document.h"
#include "engine/looks.h"
#include "engine/templates.h"
#include "panels.h"
#include <QAbstractScrollArea>
#include <QElapsedTimer>
#include <QTimer>
class QButtonGroup;
class QStackedWidget;
class CaptionsPage;
class VoicePage;

// Rejilla de tarjetas con vista previa: quieta normalmente, animada con el mismo código del motor al pasar el
// ratón.
class CardGrid : public QAbstractScrollArea {
    Q_OBJECT
public:
    struct Card {
        QString id, name, category;
    };
    using Render = std::function<QImage(const QString& id, double seconds)>;  // seconds < 0: imagen fija
    CardGrid(const QString& kind, QList<Card>, QSize preview, Render, QWidget* = nullptr);
    void setCategory(const QString& c) {
        cat_ = c;
        layoutCards();
    }
    void setCurrent(const QString& id) {
        if (id != cur_) {
            cur_ = id;
            viewport()->update();
        }
    }
    QString current() const { return cur_; }
    QString nameOf(const QString& id) const {
        for (auto& c : cards_)
            if (c.id == id) return c.name;
        return id;
    }
    void invalidate() {
        still_.clear();
        viewport()->update();
    }
signals:
    void picked(const QString& id);
    void activatedCard(const QString& id);  // doble clic

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override { layoutCards(); }
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    void layoutCards();
    int at(QPoint) const;
    QString kind_;
    QList<Card> cards_;
    QList<QPair<int, QRect>> pos_;
    QSize size_;
    Render render_;
    QHash<QString, QImage> still_;
    QString cat_, cur_;
    int hover_ = -1;
    QPoint press_;
    bool dragging_ = false;
    QTimer anim_;
    QElapsedTimer clock_;
    QImage live_;
};

class Library : public QWidget {
    Q_OBJECT
public:
    Library(Document&, MediaPool*, QWidget* = nullptr);
    void showPage(int);
    // Aplica un filtro, efecto o transición. Sin clips: usa la selección o, si no hay, lo que está bajo el
    // cabezal.
    void applyLook(const QString& kind, const QString& id, std::vector<fg::Id> clips = {});
    bool useTemplate(const QString& id);
    CaptionsPage* captionsPage() const { return captions_; }
    VoicePage* voicePage() const { return voice_; }
    // Páginas, en el orden de la barra.
    enum Page { Media, Text, Captions, Voice, Sounds, Stickers, Filters, Effects, Transitions, Templates };
signals:
    void titleRequested(const fg::TitleSpec&, double y);

private:
    std::vector<fg::Id> targets() const;
    void syncCurrent();
    std::array<QImage, 2> samples() const;
    QList<QImage> photos() const;
    Document& doc_;
    MediaPool* pool_;
    QStackedWidget* stack_;
    QButtonGroup* rail_;
    CardGrid *text_, *filter_, *effect_, *trans_, *tmpl_, *sticker_, *sound_;
    CaptionsPage* captions_;
    VoicePage* voice_;
    QCheckBox* onBeat_;
    Param *fMix_, *eMix_, *tDur_;
    void addAsset(const QString& kind, const QString& id, fg::Tick at = -1);
    QComboBox* aspect_;
    QLabel* tInfo_;
};
