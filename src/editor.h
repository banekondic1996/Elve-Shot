#pragma once
#include <QImage>
#include <QPainterPath>
#include <QWidget>

class QFrame;
class QLabel;
class QLineEdit;
class QMenu;
class QSlider;
class QToolButton;

enum class Tool { Select, Move, Pencil, Marker, Line, Arrow, Rect, Ellipse, Pixelate, Blur, Text, Number };

struct Shape { // all coordinates are image pixels
    Tool tool;
    QVector<QPointF> pts;
    QColor color;
    qreal width;
    QString text;
    int number = 0;
};

// Region selector (fullscreen over a frozen frame) and annotation editor (normal window).
class Editor : public QWidget {
    Q_OBJECT
public:
    enum Action { Accept, Cancel, Save, SaveAs, Copy, NewShot };
    Editor(const QImage &image, bool overlay);
    QImage result() const;
    void setImage(const QImage &image); // for an overlay that was opened before the capture finished
    bool hasSelection() const { return !selection.isEmpty(); }
    void setOptionsMenu(QMenu *menu);
    void showNotice(const QString &text);

signals:
    void finished(Editor::Action action);
    void selectionStarted();

protected:
    bool eventFilter(QObject *, QEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void closeEvent(QCloseEvent *) override;

private:
    enum Drag { None, NewSelection, MoveSelection, Handle, Drawing, MoveShape };
    QImage base;
    bool overlay;
    bool done = false;
    bool pressedEarly = false, heldEarly = false; // mouse use before the image arrived
    QPointF earlyFrom, earlyTo;
    QFrame *colorPanel = nullptr;
    QToolButton *inkButton = nullptr;
    void setColor(const QColor &c);
    void showColorPanel();
    QRectF selection; // image pixels
    QVector<Shape> shapes;
    struct State { QImage base; QVector<Shape> shapes; QRectF selection; };
    QVector<State> undoStack, redoStack;
    QToolButton *cropButton = nullptr;
    Tool tool = Tool::Select;
    QColor color;
    qreal brush = 4, strength = 12; // remembered between screenshots
    QWidget *sizeBox = nullptr;
    QSlider *slider = nullptr;
    QLabel *sliderLabel = nullptr;
    QPixmap basePixmap;
    qint64 pixmapKey = 0;
    bool obscures() const { return tool == Tool::Pixelate || tool == Tool::Blur; }
    qreal toolSize() const { return obscures() ? strength : brush; }
    void syncSlider();
    Drag drag = None;
    int handle = -1, moving = -1;
    QPointF last, anchor;

    QFrame *tools = nullptr, *actions = nullptr, *extra = nullptr;
    QLabel *sizeLabel = nullptr, *notice = nullptr;
    QToolButton *undoButton = nullptr, *redoButton = nullptr, *optionsButton = nullptr;
    QLineEdit *textEdit = nullptr;

    qreal scale() const;
    QPointF origin() const;
    QPointF toImage(const QPointF &p) const { return (p - origin()) / scale(); }
    QRectF toWidget(const QRectF &r) const { return {r.topLeft() * scale() + origin(), r.size() * scale()}; }
    QVector<QPointF> handles() const;
    QRectF bounds(const Shape &s) const;
    void draw(QPainter &p, const Shape &s) const;
    void buildBars();
    void updateUi();
    void checkpoint();
    State state() const { return {base, shapes, selection}; }
    void restore(const State &s);
    bool cropPending() const { return !overlay && selection.toAlignedRect() != base.rect(); }
    void applyCrop();
    void undo();
    void redo();
    void commitText();
    void finish(Action a);
};
