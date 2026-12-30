#pragma once
#include "document.h"
#include <QWidget>
class QMimeData;
class QScrollBar;
enum class Tool { Select, Ripple, Roll, Slip, Slide, Razor };
// Timeline dibujado a mano: solo pinta los clips visibles (búsqueda binaria por pista) y, al reproducir, solo
// la franja del cabezal.
class Timeline : public QWidget {
    Q_OBJECT
public:
    explicit Timeline(Document&, QWidget* parent = nullptr);
    void setTool(Tool);
    Tool tool() const { return tool_; }
    void setSnap(bool s) { snap_ = s; }
    bool snap() const { return snap_; }
    void setPlayhead(fg::Tick, bool follow);
    fg::Tick playhead() const { return head_; }
    void zoom(double factor, double anchorX = -1);
    void fit();
    fg::Id targetTrack(fg::TrackKind) const;  // pista de destino para insertar
    QSize sizeHint() const override { return {1000, 340}; }
signals:
    void scrubbed(fg::Tick);
    void toolChanged();
    void openNested(fg::Id);
    void lookDropped(const QString& kind, const QString& id, fg::Id clip);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dragLeaveEvent(QDragLeaveEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    static constexpr int kHead = 148, kRow = 58, kRuler = 30, kScroll = 11;
    struct Row {
        size_t track;
        int y, h;
    };
    struct Hit {
        const fg::Track* track = nullptr;
        const fg::Clip* clip = nullptr;
        int row = -1;
        bool head = false, tail = false;
    };
    enum class Drag { None, Scrub, Move, Trim, Roll, Slip, Slide, Marquee, Pan };
    std::vector<Row> rows() const;
    Hit hit(QPointF) const;
    double x(fg::Tick t) const { return kHead + (fg::toSeconds(t) - left_) * pps_; }
    fg::Tick tick(double px) const { return fg::fromSeconds((px - kHead) / pps_ + left_); }
    void paintRuler(QPainter&, const QRect&);
    void paintHeader(QPainter&, const Row&);
    void paintClip(QPainter&, const fg::Track&, const fg::Clip&, const QRectF&, const QRect& clip);
    void paintWave(QPainter&, const fg::Clip&, const QRectF&, const QRect& clip);
    void updateBars();
    void paintStrip(QPainter&, const fg::Clip&, const QRectF&, const QRect& clip);
    fg::Id lookOver_ = 0;
    fg::Tick snapDelta(const std::vector<fg::Tick>& edges, fg::Tick delta);
    void buildSnaps(const std::set<fg::Id>& moving);
    void updateCursor(const Hit&);
    void dragTo(QPointF, Qt::KeyboardModifiers);
    std::pair<std::vector<fg::Id>, bool> dropped(const QMimeData*) const;
    Document& doc_;
    Tool tool_ = Tool::Select;
    bool snap_ = true;
    double pps_ = 60, left_ = 0;
    int top_ = 0;
    fg::Tick head_ = 0, snapLine_ = -1, dropAt_ = -1;
    int dropRow_ = -1;
    QScrollBar *h_, *v_;
    Drag drag_ = Drag::None;
    QPointF from_, cur_;
    fg::Id clip_ = 0, targetV_ = 0, targetA_ = 0;
    fg::Edge edge_ = fg::Edge::Head;
    std::vector<fg::Tick> snaps_, edges_;
    std::vector<fg::Id> moving_;
    bool moved_ = false, trackLocked_ = false;
    fg::TrackKind kind_ = fg::TrackKind::Video;
    int fromRow_ = -1;
    double panLeft_ = 0;
    fg::EditResult pending_;
};
