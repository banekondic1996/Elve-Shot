#pragma once
#include <QImage>
#include <QPainterPath>
#include <QWidget>

class QFontComboBox;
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
    QString font; // text only; for text, width is the font size in pixels
    int alpha = 40; // highlighter only: opacity in percent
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
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void closeEvent(QCloseEvent *) override;

private:
    enum Drag { None, NewSelection, MoveSelection, Handle, Drawing, MoveShape, ResizeShape };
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
    // The shape picked with the move tool; the toolbar controls then edit it instead of the defaults.
    bool hasTarget() const { return tool == Tool::Move && !textEdit && moving >= 0 && moving < shapes.size(); }
    Tool kind() const { return textEdit ? Tool::Text : hasTarget() ? shapes[moving].tool : tool; }
    bool obscures() const { return kind() == Tool::Pixelate || kind() == Tool::Blur; }
    bool textMode() const { return kind() == Tool::Text; }
    qreal toolSize() const { return hasTarget() ? shapes[moving].width : textMode() ? textSize : obscures() ? strength : brush; }
    int markerAlpha = 40;
    QWidget *alphaBox = nullptr;
    QSlider *alphaSlider = nullptr;
    QLabel *alphaLabel = nullptr;
    QString tweaked; // which property of which shape already has its undo step
    void tweakTarget(const char *what);
    Shape grabbed; // the shape as it was when a resize started
    QVector<QPointF> shapeHandles() const;
    int shapeHandleAt(const QPointF &widgetPos) const;
    void resizeShape(const QPointF &delta);
    qreal textSize = 24;
    QString fontFamily;
    QFontComboBox *fontBox = nullptr;
    QPointF textAnchor;
    int editing = -1; // shape being retyped, or -1 for a new label
    bool moved = false;
    QFont textFont(const QString &family, qreal pixels) const;
    void beginText(int index, const QPointF &at);
    void styleTextEdit();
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
    void commitText(bool keep = true);
    void finish(Action a);
};
