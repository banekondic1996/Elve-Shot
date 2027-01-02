#include "editor.h"
#include "icons.h"

#include <QtWidgets>

// Evens out mouse jitter: resample at a fixed spacing, average neighbours a few times,
// then join the points with curves instead of straight segments.
static QPainterPath smoothPath(const QVector<QPointF> &raw) {
    QVector<QPointF> pts{raw.first()};
    for (int i = 1; i < raw.size(); ++i) {
        const QLineF seg(pts.last(), raw[i]);
        const int steps = int(seg.length() / 4.0);
        for (int k = 1; k <= steps; ++k) pts.append(seg.pointAt(k * 4.0 / seg.length()));
    }
    if (pts.last() != raw.last()) pts.append(raw.last());
    for (int pass = 0; pass < 10; ++pass) {
        QPointF prev = pts.first();
        for (int i = 1; i + 1 < pts.size(); ++i) { // the two ends stay where they are
            const QPointF here = pts[i];
            pts[i] = (prev + here * 2 + pts[i + 1]) / 4;
            prev = here;
        }
    }
    QPainterPath path(pts.first());
    for (int i = 1; i + 1 < pts.size(); ++i) path.quadTo(pts[i], (pts[i] + pts[i + 1]) / 2);
    path.lineTo(pts.last());
    return path;
}

Editor::Editor(const QImage &image, bool isOverlay) : base(image), overlay(isOverlay) {
    base.setDevicePixelRatio(1);
    if (base.isNull()) setAttribute(Qt::WA_TranslucentBackground); // invisible until the capture is in
    QSettings prefs("elve", "elve-shot");
    color = QColor(prefs.value("color", "#ff0000").toString());
    if (!color.isValid()) color = Qt::red;
    if (!overlay) { // the overlay always starts by selecting an area
        const int saved = prefs.value("tool", int(Tool::Pencil)).toInt();
        tool = saved > int(Tool::Move) && saved <= int(Tool::Number) ? Tool(saved) : Tool::Pencil;
    }
    brush = qBound(1.0, prefs.value("brush", 4).toDouble(), 40.0);
    strength = qBound(4.0, prefs.value("strength", 12).toDouble(), 60.0);
    textSize = qBound(8.0, prefs.value("textSize", 24).toDouble(), 160.0);
    fontFamily = prefs.value("font", font().family()).toString();
    markerAlpha = qBound(10, prefs.value("markerOpacity", 40).toInt(), 100);
    setWindowTitle("Snapshot Editor");
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_DeleteOnClose);
    if (overlay) setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    else selection = base.rect(); // the editor window starts with the whole image
    if (base.isNull()) setCursor(Qt::CrossCursor);
    buildBars();
    syncSlider();
    updateUi();
}

static QIcon swatch(const QColor &c) {
    QPixmap pm(18, 18);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(c);
    p.setPen(QColor(128, 128, 128));
    p.drawEllipse(1, 1, 16, 16);
    return QIcon(pm);
}

// Overlay: the frame fills the screen. Window: fit between the two toolbars.
qreal Editor::scale() const {
    if (base.isNull()) return 1;
    if (overlay) return qreal(QWidget::width()) / base.width();
    return qMin(1.0, qMin(qreal(QWidget::width() - 40) / base.width(),
                          qreal(height() - 150) / base.height()));
}

QPointF Editor::origin() const {
    if (overlay) return {};
    return {(QWidget::width() - base.width() * scale()) / 2, (height() - base.height() * scale()) / 2};
}

void Editor::buildBars() {
    auto bar = [this] {
        auto *f = new QFrame(this);
        f->setObjectName("bar");
        f->setCursor(Qt::ArrowCursor);
        f->setAttribute(Qt::WA_NoMousePropagation); // clicks between buttons are not drawing
        auto *l = new QHBoxLayout(f);
        l->setContentsMargins(6, 5, 6, 5);
        l->setSpacing(2);
        f->setStyleSheet(
            "QFrame#bar{background:palette(window);border:1px solid palette(mid);border-radius:10px}"
            "QToolButton{border:1px solid transparent;border-radius:6px;padding:5px;background:transparent;color:palette(window-text)}"
            "QToolButton:hover{border-color:palette(highlight)}"
            "QToolButton:checked{background:palette(highlight);color:palette(highlighted-text)}"
            "QToolButton::menu-indicator{image:none}");
        return f;
    };
    auto button = [](QFrame *f, const QString &icon, const QString &tip, const QString &text = {}) {
        auto *b = new QToolButton(f);
        b->setIcon(lineIcon(icon));
        b->setIconSize({20, 20});
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        if (!text.isEmpty()) {
            b->setText(text);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        }
        f->layout()->addWidget(b);
        return b;
    };

    tools = bar();
    undoButton = button(tools, "undo", "Undo (Ctrl+Z)");
    redoButton = button(tools, "redo", "Redo (Ctrl+Shift+Z)");
    connect(undoButton, &QToolButton::clicked, this, &Editor::undo);
    connect(redoButton, &QToolButton::clicked, this, &Editor::redo);
    auto *group = new QButtonGroup(this);
    const struct { Tool t; const char *icon, *tip; } list[] = {
        {Tool::Select, "select", "Select area"}, {Tool::Move, "move", "Move annotation (Del removes)"},
        {Tool::Pencil, "pencil", "Freehand"}, {Tool::Marker, "marker", "Highlighter"},
        {Tool::Line, "line", "Line"}, {Tool::Arrow, "arrow", "Arrow"}, {Tool::Rect, "rect", "Rectangle"},
        {Tool::Ellipse, "ellipse", "Ellipse"}, {Tool::Pixelate, "pixelate", "Pixelate"},
        {Tool::Blur, "blur", "Blur"}, {Tool::Text, "text", "Text"}, {Tool::Number, "number", "Numbered marker"}};
    for (const auto &e : list) {
        const bool crop = !overlay && e.t == Tool::Select;
        auto *b = button(tools, crop ? "crop" : e.icon, crop ? "Crop" : e.tip);
        b->setCheckable(true);
        b->setChecked(e.t == tool);
        group->addButton(b);
        const Tool t = e.t;
        connect(b, &QToolButton::clicked, this, [this, t] {
            commitText();
            if (t != Tool::Select) applyCrop(); // leaving the crop tool applies the crop
            tool = t;
            if (t != Tool::Select && t != Tool::Move) QSettings("elve", "elve-shot").setValue("tool", int(t));
            moving = -1;
            tweaked.clear();
            syncSlider();
            updateUi();
            update();
        });
    }

    // One slider: brush size for drawing tools, strength for pixelate and blur.
    sizeBox = new QWidget(tools);
    auto *sl = new QHBoxLayout(sizeBox);
    sl->setContentsMargins(8, 0, 4, 0);
    sliderLabel = new QLabel(sizeBox);
    sliderLabel->setMinimumWidth(sliderLabel->fontMetrics().horizontalAdvance("Text size 160"));
    slider = new QSlider(Qt::Horizontal, sizeBox);
    slider->setFixedWidth(100);
    slider->setFocusPolicy(Qt::NoFocus);
    sl->addWidget(sliderLabel);
    sl->addWidget(slider);
    tools->layout()->addWidget(sizeBox);
    connect(slider, &QSlider::valueChanged, this, [this](int v) {
        if (hasTarget()) { // resize or restrength the picked shape, leaving the defaults alone
            tweakTarget("size");
            shapes[moving].width = v;
            update();
        } else {
            const char *key = textMode() ? "textSize" : obscures() ? "strength" : "brush";
            (textMode() ? textSize : obscures() ? strength : brush) = v;
            QSettings("elve", "elve-shot").setValue(key, v);
        }
        sliderLabel->setText(QString(textMode() ? "Text size %1" : obscures() ? "Strength %1" : "Size %1").arg(v));
        styleTextEdit();
    });
    connect(slider, &QSlider::sliderReleased, this, [this] { tweaked.clear(); }); // one drag, one undo step
    alphaBox = new QWidget(tools);
    auto *al = new QHBoxLayout(alphaBox);
    al->setContentsMargins(8, 0, 4, 0);
    alphaLabel = new QLabel(alphaBox);
    alphaLabel->setMinimumWidth(alphaLabel->fontMetrics().horizontalAdvance("Opacity 100%"));
    alphaSlider = new QSlider(Qt::Horizontal, alphaBox);
    alphaSlider->setRange(10, 100);
    alphaSlider->setFixedWidth(100);
    alphaSlider->setFocusPolicy(Qt::NoFocus);
    al->addWidget(alphaLabel);
    al->addWidget(alphaSlider);
    tools->layout()->addWidget(alphaBox);
    connect(alphaSlider, &QSlider::sliderReleased, this, [this] { tweaked.clear(); });
    connect(alphaSlider, &QSlider::valueChanged, this, [this](int v) {
        if (hasTarget()) {
            tweakTarget("alpha");
            shapes[moving].alpha = v;
            update();
        } else {
            markerAlpha = v;
            QSettings("elve", "elve-shot").setValue("markerOpacity", v);
        }
        alphaLabel->setText(QString("Opacity %1%").arg(v));
    });
    fontBox = new QFontComboBox(tools);
    fontBox->setFixedWidth(170);
    fontBox->setEditable(false);
    fontBox->setToolTip("Font");
    tools->layout()->addWidget(fontBox);
    connect(fontBox, &QFontComboBox::currentFontChanged, this, [this](const QFont &f) {
        if (hasTarget()) {
            tweakTarget("font");
            shapes[moving].font = f.family();
            update();
            return;
        }
        fontFamily = f.family();
        QSettings("elve", "elve-shot").setValue("font", fontFamily);
        styleTextEdit();
    });
    connect(fontBox, QOverload<int>::of(&QComboBox::activated), this, [this] { if (textEdit) textEdit->setFocus(); });

    // Annotation colour: quick swatches, or any colour from the picker.
    auto *ink = button(tools, "ellipse", "Colour");
    inkButton = ink;
    ink->setIcon(swatch(color));
    auto *menu = new QMenu(ink);
    const QList<QPair<QString, QColor>> inks{{"Red", Qt::red}, {"Accent", palette().color(QPalette::Highlight)},
        {"Yellow", Qt::yellow}, {"Green", Qt::green}, {"Blue", Qt::blue}, {"Black", Qt::black}, {"White", Qt::white}};
    for (const auto &c : inks)
        menu->addAction(swatch(c.second), c.first, this, [this, v = c.second] { setColor(v); });
    menu->addSeparator();
    menu->addAction("More colours…", this, &Editor::showColorPanel);
    ink->setMenu(menu);
    ink->setPopupMode(QToolButton::InstantPopup);

    actions = bar();
    sizeLabel = new QLabel(actions);
    sizeLabel->setContentsMargins(8, 0, 8, 0);
    actions->layout()->addWidget(sizeLabel);
    const struct { Action a; const char *icon, *text, *tip; } acts[] = {
        {Accept, "accept", "Accept", "Enter"}, {Cancel, "cancel", "Cancel", "Esc"},
        {Save, "save", "Save", "Ctrl+S"}, {SaveAs, "saveas", "Save As…", "Ctrl+Shift+S"},
        {Copy, "copy", "Copy", "Ctrl+C"}};
    for (const auto &e : acts) {
        const Action a = e.a;
        connect(button(actions, e.icon, e.tip, e.text), &QToolButton::clicked, this, [this, a] { finish(a); });
    }

    if (!overlay) {
        cropButton = button(actions, "crop", "Crop to the marked area (Enter)", "Apply Crop");
        connect(cropButton, &QToolButton::clicked, this, &Editor::applyCrop);
    }

    extra = bar();
    connect(button(extra, "camera", "Capture again", "New Screenshot"), &QToolButton::clicked, this,
            [this] { finish(NewShot); });
    optionsButton = button(extra, "options", "Screenshot settings", "Options");
    optionsButton->setPopupMode(QToolButton::InstantPopup);

    notice = new QLabel(this);
    notice->setStyleSheet("background:palette(window);color:palette(window-text);border-radius:8px;padding:8px 14px");
    notice->setText("Drag to select an area  ·  Enter accepts  ·  Esc cancels");
    notice->setVisible(overlay && !base.isNull()); // it must not end up in the capture
}

void Editor::tweakTarget(const char *what) {
    const QString key = QString("%1:%2").arg(moving).arg(what);
    if (tweaked == key) return; // a run of slider steps is a single change
    checkpoint();
    tweaked = key;
    updateUi();
}

void Editor::setColor(const QColor &c) {
    if (hasTarget()) {
        tweakTarget("color");
        shapes[moving].color = c;
        inkButton->setIcon(swatch(c));
        update();
        return;
    }
    color = c;
    inkButton->setIcon(swatch(c));
    QSettings("elve", "elve-shot").setValue("color", c.name());
    styleTextEdit();
}

// The picker lives inside the window: a separate dialog could open behind the fullscreen overlay.
void Editor::showColorPanel() {
    if (!colorPanel) {
        colorPanel = new QFrame(this);
        colorPanel->setObjectName("panel");
        colorPanel->setCursor(Qt::ArrowCursor);
        colorPanel->setStyleSheet("QFrame#panel{background:palette(window);border:1px solid palette(mid);border-radius:12px}");
        auto *v = new QVBoxLayout(colorPanel);
        auto *dialog = new QColorDialog(colorPanel);
        dialog->setObjectName("picker");
        dialog->setWindowFlags(Qt::Widget);
        dialog->setOptions(QColorDialog::DontUseNativeDialog | QColorDialog::NoButtons);
        v->addWidget(dialog);
        auto *close = new QPushButton("Done", colorPanel);
        v->addWidget(close, 0, Qt::AlignRight);
        connect(dialog, &QColorDialog::currentColorChanged, this, &Editor::setColor);
        connect(close, &QPushButton::clicked, this, [this] {
            colorPanel->hide();
            if (textEdit) textEdit->setFocus();
        });
        connect(dialog, &QDialog::rejected, colorPanel, &QWidget::hide);
    }
    auto *dialog = colorPanel->findChild<QColorDialog *>("picker");
    const QSignalBlocker block(dialog);
    dialog->setCurrentColor(hasTarget() ? shapes[moving].color : color);
    dialog->show();
    colorPanel->adjustSize();
    colorPanel->move(qMax(0, (QWidget::width() - colorPanel->width()) / 2),
                     qMax(0, (height() - colorPanel->height()) / 2));
    colorPanel->show();
    colorPanel->raise();
}

void Editor::setImage(const QImage &image) {
    base = image;
    base.setDevicePixelRatio(1);
    if (pressedEarly) { // apply a selection the user started before we had the picture
        anchor = toImage(earlyFrom);
        last = toImage(earlyTo);
        selection = QRectF(anchor, last).normalized() & QRectF(base.rect());
        drag = heldEarly ? NewSelection : None;
        if (!heldEarly && (selection.width() < 3 || selection.height() < 3)) selection = {};
        notice->hide();
    } else {
        notice->show();
    }
    updateUi();
    update();
}

void Editor::syncSlider() {
    const bool text = textMode(), target = hasTarget();
    const Tool k = kind();
    sizeBox->setVisible(k != Tool::Select && k != Tool::Move);
    alphaBox->setVisible(k == Tool::Marker);
    fontBox->setVisible(text);
    const QSignalBlocker block(slider), block2(fontBox), block3(alphaSlider);
    slider->setRange(text ? 8 : obscures() ? 4 : 1, text ? 160 : obscures() ? 60 : 40);
    slider->setValue(qRound(toolSize()));
    alphaSlider->setValue(target ? shapes[moving].alpha : markerAlpha);
    const QString family = target && text ? shapes[moving].font : fontFamily;
    fontBox->setCurrentFont(QFont(family));
    if (inkButton) inkButton->setIcon(swatch(target ? shapes[moving].color : color));
    sliderLabel->setText(QString(text ? "Text size %1" : obscures() ? "Strength %1" : "Size %1").arg(qRound(toolSize())));
    alphaLabel->setText(QString("Opacity %1%").arg(alphaSlider->value()));
}

// Boxes and freehand strokes get eight handles, lines their two ends, labels and markers four corners.
QVector<QPointF> Editor::shapeHandles() const {
    if (!hasTarget()) return {};
    const Shape &s = shapes[moving];
    if (s.tool == Tool::Line || s.tool == Tool::Arrow)
        return {toWidget({s.pts.first(), QSizeF()}).topLeft(), toWidget({s.pts.last(), QSizeF()}).topLeft()};
    const QRectF r = toWidget(bounds(s)).adjusted(-4, -4, 4, 4);
    if (s.tool == Tool::Text || s.tool == Tool::Number)
        return {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
    return {r.topLeft(), {r.center().x(), r.top()}, r.topRight(), {r.right(), r.center().y()},
            r.bottomRight(), {r.center().x(), r.bottom()}, r.bottomLeft(), {r.left(), r.center().y()}};
}

int Editor::shapeHandleAt(const QPointF &pos) const {
    const auto h = shapeHandles();
    for (int i = 0; i < h.size(); ++i)
        if (QLineF(h[i], pos).length() <= 10) return i;
    return -1;
}

// Always computed from the shape as it was grabbed, so dragging back and forth loses nothing.
void Editor::resizeShape(const QPointF &delta) {
    Shape s = grabbed;
    if (s.tool == Tool::Line || s.tool == Tool::Arrow) {
        (handle == 0 ? s.pts.first() : s.pts.last()) += delta;
    } else if (s.tool == Tool::Text || s.tool == Tool::Number) {
        // Scale about the opposite corner.
        const QRectF b = bounds(grabbed);
        const QPointF corner[] = {b.topLeft(), b.topRight(), b.bottomRight(), b.bottomLeft()};
        const QPointF fixed = corner[(handle + 2) % 4];
        const qreal before = qMax(1.0, QLineF(fixed, corner[handle]).length());
        const qreal factor = QLineF(fixed, corner[handle] + delta).length() / before;
        const bool text = s.tool == Tool::Text;
        s.width = qBound(text ? 8.0 : 3.0, grabbed.width * factor, text ? 160.0 : 40.0);
        if (text) s.pts[0] = fixed + (grabbed.pts[0] - fixed) * (s.width / grabbed.width);
    } else {
        const QRectF old = bounds(grabbed);
        QRectF r = old;
        if (handle == 0 || handle == 6 || handle == 7) r.setLeft(old.left() + delta.x());
        if (handle >= 2 && handle <= 4) r.setRight(old.right() + delta.x());
        if (handle <= 2) r.setTop(old.top() + delta.y());
        if (handle >= 4 && handle <= 6) r.setBottom(old.bottom() + delta.y());
        for (QPointF &q : s.pts) { // a perfectly straight stroke has no extent to scale: it only moves
            q.setX(old.width() >= 1 ? r.left() + (q.x() - old.left()) / old.width() * r.width() : q.x() + r.left() - old.left());
            q.setY(old.height() >= 1 ? r.top() + (q.y() - old.top()) / old.height() * r.height() : q.y() + r.top() - old.top());
        }
    }
    shapes[moving] = s;
}

void Editor::setOptionsMenu(QMenu *m) {
    m->setParent(optionsButton, m->windowFlags());
    optionsButton->setMenu(m);
}

void Editor::showNotice(const QString &text) {
    notice->setText(text);
    notice->show();
    updateUi();
}

void Editor::updateUi() {
    if (!tools) return;
    const bool show = !overlay || (!selection.isEmpty() && drag != NewSelection);
    if (cropButton) cropButton->setVisible(cropPending());
    tools->setVisible(show);
    actions->setVisible(show);
    extra->setVisible(show && !cropPending()); // makes room for Apply Crop
    undoButton->setEnabled(!undoStack.isEmpty());
    redoButton->setEnabled(!redoStack.isEmpty());
    sizeLabel->setText(QString("%1×%2").arg(qRound(selection.width())).arg(qRound(selection.height())));
    for (QFrame *f : {tools, actions, extra}) f->adjustSize();
    notice->adjustSize();
    notice->move((QWidget::width() - notice->width()) / 2, 24);

    auto clampX = [this](qreal x, QWidget *w) { return qBound(4, int(x), qMax(4, QWidget::width() - w->width() - 4)); };
    if (!overlay) {
        tools->move(clampX((QWidget::width() - tools->width()) / 2, tools), 12);
        const int total = actions->width() + extra->width() + 10;
        const int x = qMax(4, (QWidget::width() - total) / 2);
        actions->move(x, height() - actions->height() - 14);
        extra->move(x + actions->width() + 10, height() - extra->height() - 14);
        return;
    }
    const QRectF s = toWidget(selection);
    const int gap = 16, h = tools->height();
    // Prefer tools above and actions below; move inside the selection when there is no room.
    int top = s.top() - h - gap;
    if (top < 4) top = s.top() + gap;
    int bottom = s.bottom() + gap;
    if (bottom + actions->height() + extra->height() + 10 > height()) {
        bottom = s.top() - gap - h - actions->height() - extra->height() - 16;
        if (bottom < 4) bottom = qMax(int(s.top()) + h + 2 * gap, int(s.bottom()) - actions->height() - extra->height() - 2 * gap);
    }
    tools->move(clampX(s.center().x() - tools->width() / 2.0, tools), top);
    actions->move(clampX(s.left(), actions), bottom);
    extra->move(clampX(actions->x() + actions->width() - extra->width() / 2, extra), bottom + actions->height() + 10);
}

QVector<QPointF> Editor::handles() const {
    const QRectF r = toWidget(selection);
    return {r.topLeft(), {r.center().x(), r.top()}, r.topRight(), {r.right(), r.center().y()},
            r.bottomRight(), {r.center().x(), r.bottom()}, r.bottomLeft(), {r.left(), r.center().y()}};
}

QRectF Editor::bounds(const Shape &s) const {
    if (s.tool == Tool::Text)
        return QFontMetricsF(textFont(s.font, s.width)).boundingRect(s.text).translated(s.pts[0]);
    if (s.tool == Tool::Number) {
        const qreal r = s.width * 3.5;
        return {s.pts[0] - QPointF(r, r), QSizeF(2 * r, 2 * r)};
    }
    return QPolygonF(s.pts).boundingRect();
}

void Editor::draw(QPainter &p, const Shape &s) const {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(s.color, s.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const QPointF a = s.pts.first(), b = s.pts.last();
    const QRectF r = QRectF(a, b).normalized();
    switch (s.tool) {
    case Tool::Pencil:
    case Tool::Marker: {
        if (s.tool == Tool::Marker) {
            QColor c = s.color;
            c.setAlpha(s.alpha * 255 / 100);
            p.setPen(QPen(c, s.width * 5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        }
        p.drawPath(smoothPath(s.pts));
        break;
    }
    case Tool::Line: p.drawLine(a, b); break;
    case Tool::Arrow: {
        const QLineF line(a, b);
        if (line.length() < 1) break;
        const QPointF u = (b - a) / line.length(), n(-u.y(), u.x());
        const qreal len = qMin(line.length(), s.width * 5);
        p.drawLine(a, b - u * len * 0.8);
        p.setPen(Qt::NoPen);
        p.setBrush(s.color);
        p.drawPolygon(QPolygonF{b, b - u * len + n * len * 0.55, b - u * len - n * len * 0.55});
        break;
    }
    case Tool::Rect: p.drawRect(r); break;
    case Tool::Ellipse: p.drawEllipse(r); break;
    case Tool::Pixelate:
    case Tool::Blur: {
        const QRect area = r.toRect().intersected(base.rect());
        if (area.isEmpty()) break;
        const int block = qMax(2, int(s.width));
        const QSize small(qMax(1, area.width() / block), qMax(1, area.height() / block));
        // Averaging down discards the detail before it is scaled back up.
        QImage img = base.copy(area).scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (s.tool == Tool::Blur) { // enlarge in steps, which looks soft instead of blocky
            while (img.width() * 2 < area.width() || img.height() * 2 < area.height())
                img = img.scaled(qMin(area.width(), img.width() * 2), qMin(area.height(), img.height() * 2),
                                 Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        const auto mode = s.tool == Tool::Pixelate ? Qt::FastTransformation : Qt::SmoothTransformation;
        p.drawImage(area.topLeft(), img.scaled(area.size(), Qt::IgnoreAspectRatio, mode));
        break;
    }
    case Tool::Text: {
        p.setFont(textFont(s.font, s.width));
        p.drawText(a, s.text);
        break;
    }
    case Tool::Number: {
        const QRectF c = bounds(s);
        p.setPen(Qt::NoPen);
        p.setBrush(s.color);
        p.drawEllipse(c);
        QFont f = font();
        f.setBold(true);
        f.setPixelSize(int(c.height() * 0.55));
        p.setFont(f);
        p.setPen(s.color.lightness() > 150 ? Qt::black : Qt::white);
        p.drawText(c, Qt::AlignCenter, QString::number(s.number));
        break;
    }
    default: break;
    }
    p.restore();
}

QImage Editor::result() const {
    QImage out = base.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter p(&out);
    for (const Shape &s : shapes) draw(p, s);
    p.end();
    return selection.isEmpty() ? out : out.copy(selection.toAlignedRect().intersected(out.rect()));
}

void Editor::paintEvent(QPaintEvent *) {
    if (base.isNull()) return;
    QPainter p(this);
    if (!overlay) p.fillRect(rect(), palette().window());
    p.save();
    p.translate(origin());
    p.scale(scale(), scale());
    p.setClipRect(base.rect()); // what falls outside the picture is not saved either
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (pixmapKey != base.cacheKey()) {
        pixmapKey = base.cacheKey();
        basePixmap = QPixmap::fromImage(base);
    }
    p.drawPixmap(0, 0, basePixmap);
    for (int i = 0; i < shapes.size(); ++i)
        if (i != editing) draw(p, shapes[i]); // the one being retyped is shown by the text box
    p.restore();
    p.setRenderHint(QPainter::Antialiasing);
    const QColor accent = palette().color(QPalette::Highlight);
    const auto drawTarget = [&] {
        if (!hasTarget()) return;
        const Tool t = shapes[moving].tool;
        p.setPen(QPen(accent, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        if (t != Tool::Line && t != Tool::Arrow) p.drawRect(toWidget(bounds(shapes[moving])).adjusted(-4, -4, 4, 4));
        p.setPen(QPen(Qt::white, 1.5));
        p.setBrush(accent);
        for (const QPointF &h : shapeHandles()) p.drawEllipse(h, 5, 5);
    };
    if (!overlay && tool != Tool::Select) { drawTarget(); return; }
    QPainterPath shade;
    shade.addRect(overlay ? QRectF(rect()) : toWidget(base.rect()));
    if (!selection.isEmpty()) {
        QPainterPath hole;
        hole.addRect(toWidget(selection));
        shade -= hole;
    }
    p.fillPath(shade, QColor(0, 0, 0, 110));
    if (selection.isEmpty()) return;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(accent, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRect(toWidget(selection));
    p.setPen(Qt::NoPen);
    p.setBrush(accent);
    for (const QPointF &h : handles()) p.drawEllipse(h, 8, 8);
    drawTarget();
}

void Editor::resizeEvent(QResizeEvent *) { updateUi(); styleTextEdit(); }

void Editor::applyCrop() {
    const QRect r = selection.toAlignedRect().intersected(base.rect());
    if (overlay || r.isEmpty() || r == base.rect()) return;
    checkpoint();
    for (Shape &s : shapes)
        for (QPointF &q : s.pts) q -= r.topLeft();
    base = base.copy(r);
    selection = base.rect();
    moving = -1;
    updateUi();
    update();
}

void Editor::restore(const State &s) {
    shapes = s.shapes;
    if (!overlay) { // in the overlay, undo leaves the selected area alone
        base = s.base;
        selection = s.selection;
    }
    moving = -1;
    tweaked.clear();
    syncSlider();
    updateUi();
    update();
}

void Editor::checkpoint() {
    // Before a crop is applied the state to return to is the uncropped image.
    undoStack.append({base, shapes, overlay ? selection : QRectF(base.rect())});
    redoStack.clear();
}

void Editor::undo() {
    commitText();
    if (undoStack.isEmpty()) return;
    redoStack.append(state());
    restore(undoStack.takeLast());
}

void Editor::redo() {
    commitText();
    if (redoStack.isEmpty()) return;
    undoStack.append(state());
    restore(redoStack.takeLast());
}

QFont Editor::textFont(const QString &family, qreal pixels) const {
    QFont f = font();
    if (!family.isEmpty()) f.setFamily(family);
    f.setPixelSize(qMax(1, qRound(pixels)));
    return f;
}

// A transparent text box sits exactly where the label will be drawn, in the same font, size and
// colour, so what you type is what you get.
void Editor::beginText(int index, const QPointF &at) {
    editing = index;
    textAnchor = at;
    if (index >= 0) { // pick up the label's own look
        const Shape &s = shapes[index];
        color = s.color;
        textSize = s.width;
        fontFamily = s.font;
        textAnchor = s.pts[0];
        inkButton->setIcon(swatch(color));
    }
    textEdit = new QLineEdit(this);
    textEdit->setFrame(false);
    textEdit->setContextMenuPolicy(Qt::NoContextMenu);
    if (index >= 0) textEdit->setText(shapes[index].text);
    textEdit->installEventFilter(this);
    connect(textEdit, &QLineEdit::textChanged, this, &Editor::styleTextEdit);
    styleTextEdit();
    textEdit->show();
    textEdit->setFocus();
    syncSlider();
    updateUi();
    update();
}

void Editor::styleTextEdit() {
    if (!textEdit) return;
    const QFont f = textFont(fontFamily, textSize * scale());
    const QString style = QString("QLineEdit{background:transparent;border:1px dashed %1;padding:0;"
                                  "color:%2;font-family:\"%3\";font-size:%4px}")
        .arg(palette().color(QPalette::Highlight).name(), color.name(), f.family()).arg(f.pixelSize());
    if (textEdit->styleSheet() != style) textEdit->setStyleSheet(style);
    textEdit->setFont(f);
    const QFontMetrics m(f);
    const QPointF at = textAnchor * scale() + origin(); // left end of the text baseline
    textEdit->setGeometry(qRound(at.x()) - 3, qRound(at.y()) - m.ascent() - 2,
                          m.horizontalAdvance(textEdit->text()) + m.averageCharWidth() * 2 + 10, m.height() + 4);
    textEdit->setCursorPosition(textEdit->cursorPosition()); // keep the start visible after resizing
}

void Editor::commitText(bool keep) {
    if (!textEdit) return;
    QLineEdit *box = textEdit;
    const QString text = box->text();
    const int index = editing;
    textEdit = nullptr;
    editing = -1;
    box->hide();
    box->deleteLater();
    if (keep && index >= 0 && index < shapes.size()) {
        const Shape &old = shapes[index];
        if (text != old.text || color != old.color || textSize != old.width || fontFamily != old.font) {
            checkpoint();
            if (text.isEmpty()) shapes.removeAt(index);
            else shapes[index] = {Tool::Text, shapes[index].pts, color, textSize, text, 0, fontFamily};
        }
        moving = -1;
    } else if (keep && index < 0 && !text.isEmpty()) {
        checkpoint();
        shapes.append({Tool::Text, {textAnchor}, color, textSize, text, 0, fontFamily});
    }
    if (index >= 0) { // go back to the user's own choices
        QSettings prefs("elve", "elve-shot");
        color = QColor(prefs.value("color", "#ff0000").toString());
        textSize = prefs.value("textSize", 24).toDouble();
        fontFamily = prefs.value("font", font().family()).toString();
        inkButton->setIcon(swatch(color));
    }
    setFocus();
    syncSlider();
    updateUi();
    update();
}

void Editor::mouseDoubleClickEvent(QMouseEvent *e) {
    if (tool == Tool::Move && e->button() == Qt::LeftButton && !base.isNull()) {
        commitText();
        const QPointF ip = toImage(e->position());
        for (int i = shapes.size() - 1; i >= 0; --i)
            if (shapes[i].tool == Tool::Text && bounds(shapes[i]).adjusted(-8, -8, 8, 8).contains(ip)) {
                drag = None;
                moving = -1;
                beginText(i, shapes[i].pts[0]);
                return;
            }
    }
    mousePressEvent(e);
}

void Editor::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) return;
    if (base.isNull()) { // remember the drag; setImage() turns it into a selection
        pressedEarly = heldEarly = true;
        earlyFrom = earlyTo = e->position();
        emit selectionStarted();
        return;
    }
    commitText();
    notice->hide();
    const QPointF pos = e->position(), ip = toImage(pos);
    last = anchor = ip;
    tweaked.clear();
    if (const int h = shapeHandleAt(pos); h >= 0) {
        handle = h;
        grabbed = shapes[moving];
        moved = false;
        drag = ResizeShape;
        return;
    }
    if (overlay || tool == Tool::Select) {
        const auto h = handles();
        for (int i = 0; !selection.isEmpty() && i < h.size(); ++i)
            if (QLineF(h[i], pos).length() <= 12) { drag = Handle; handle = i; return; }
        const bool inside = selection.contains(ip);
        if (selection.isEmpty() || !inside || (!overlay && !cropPending()) || (tool == Tool::Select && e->modifiers() & Qt::ShiftModifier)) {
            emit selectionStarted();
            drag = NewSelection;
            selection = QRectF(ip, ip);
            updateUi();
            return;
        }
        if (tool == Tool::Select) { drag = MoveSelection; return; }
    }
    if (tool == Tool::Move) {
        moving = -1;
        for (int i = shapes.size() - 1; i >= 0; --i)
            if (bounds(shapes[i]).adjusted(-8, -8, 8, 8).contains(ip)) { moving = i; break; }
        if (moving >= 0) { moved = false; drag = MoveShape; }
        syncSlider();
        updateUi();
        update();
    } else if (tool == Tool::Text) {
        beginText(-1, ip);
    } else if (tool == Tool::Number) {
        int n = 1;
        for (const Shape &s : shapes) if (s.tool == Tool::Number) n = qMax(n, s.number + 1);
        checkpoint();
        shapes.append({tool, {ip}, color, qMax(3.0, brush), {}, n});
        updateUi();
        update();
    } else if (tool != Tool::Select) {
        checkpoint();
        shapes.append({tool, {ip, ip}, color, toolSize(), {}});
        shapes.last().alpha = markerAlpha;
        drag = Drawing;
    }
}

// Handle Enter here so it finishes the label without also accepting the screenshot.
bool Editor::eventFilter(QObject *o, QEvent *e) {
    if (o == textEdit && e->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(e)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) { commitText(); return true; }
    }
    return QWidget::eventFilter(o, e);
}

void Editor::mouseMoveEvent(QMouseEvent *e) {
    if (base.isNull()) {
        if (heldEarly) earlyTo = e->position();
        return;
    }
    const QPointF pos = e->position();
    const QPointF ip = toImage(pos);
    const QPointF delta = ip - last;
    last = ip;
    switch (drag) {
    case None: {
        Qt::CursorShape c = tool == Tool::Select || tool == Tool::Move ? Qt::ArrowCursor : Qt::CrossCursor;
        if (overlay || tool == Tool::Select) {
            const Qt::CursorShape shapesAt[] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor};
            const auto h = handles();
            if (!selection.contains(ip)) c = Qt::CrossCursor;
            else if (tool == Tool::Select) c = Qt::SizeAllCursor;
            for (int i = 0; !selection.isEmpty() && i < h.size(); ++i)
                if (QLineF(h[i], pos).length() <= 12) c = shapesAt[i % 4];
        }
        if (const int h = shapeHandleAt(pos); h >= 0) {
            const Tool t = shapes[moving].tool;
            const Qt::CursorShape box[] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor};
            c = t == Tool::Line || t == Tool::Arrow ? Qt::SizeAllCursor
                : t == Tool::Text || t == Tool::Number ? (h % 2 ? Qt::SizeBDiagCursor : Qt::SizeFDiagCursor)
                : box[h % 4];
        }
        setCursor(c);
        return;
    }
    case NewSelection: selection = QRectF(anchor, ip).normalized() & QRectF(base.rect()); break;
    case MoveSelection: {
        QRectF r = selection.translated(delta);
        r.moveLeft(qBound(0.0, r.left(), base.width() - r.width()));
        r.moveTop(qBound(0.0, r.top(), base.height() - r.height()));
        selection = r;
        break;
    }
    case Handle: {
        QRectF r = selection;
        if (handle == 0 || handle == 6 || handle == 7) r.setLeft(ip.x());
        if (handle >= 2 && handle <= 4) r.setRight(ip.x());
        if (handle <= 2) r.setTop(ip.y());
        if (handle >= 4 && handle <= 6) r.setBottom(ip.y());
        // Swap handle identity if dragged across the opposite edge.
        if (r.width() < 0) { const int m[] = {2, 1, 0, 7, 6, 5, 4, 3}; handle = m[handle]; }
        if (r.height() < 0) { const int m[] = {6, 5, 4, 3, 2, 1, 0, 7}; handle = m[handle]; }
        selection = r.normalized() & QRectF(base.rect());
        break;
    }
    case Drawing:
        if (tool == Tool::Pencil || tool == Tool::Marker) shapes.last().pts.append(ip);
        else shapes.last().pts.last() = ip;
        break;
    case MoveShape:
        if (!moved && !delta.isNull()) { checkpoint(); moved = true; } // a plain click is not an edit
        for (QPointF &q : shapes[moving].pts) q += delta;
        break;
    case ResizeShape:
        if (!moved && ip != anchor) { checkpoint(); moved = true; }
        resizeShape(ip - anchor);
        syncSlider();
        break;
    }
    updateUi();
    update();
}

void Editor::mouseReleaseEvent(QMouseEvent *e) {
    if (base.isNull()) {
        if (heldEarly) { earlyTo = e->position(); heldEarly = false; }
        return;
    }
    if (drag == NewSelection && (selection.width() < 3 || selection.height() < 3))
        selection = overlay ? QRectF() : QRectF(base.rect());
    drag = None;
    updateUi();
    update();
}

void Editor::wheelEvent(QWheelEvent *e) { // wheel adjusts the same value as the slider
    if (kind() == Tool::Select || kind() == Tool::Move || e->angleDelta().y() == 0) return;
    slider->setValue(slider->value() + (e->angleDelta().y() > 0 ? 1 : -1));
    showNotice(sliderLabel->text());
    QTimer::singleShot(900, notice, &QWidget::hide);
}

void Editor::keyPressEvent(QKeyEvent *e) {
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
    if (colorPanel && colorPanel->isVisible()) { // Enter and Esc only close the colour picker
        if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) colorPanel->hide();
        return;
    }
    if (base.isNull() && e->key() != Qt::Key_Escape) return;
    if (textEdit && e->key() == Qt::Key_Escape) commitText(false);
    else if (e->key() == Qt::Key_Escape) finish(Cancel);
    else if (textEdit) return;
    else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) cropPending() ? applyCrop() : finish(Accept);
    else if (ctrl && e->key() == Qt::Key_C) finish(Copy);
    else if (ctrl && e->key() == Qt::Key_S) finish(shift ? SaveAs : Save);
    else if (ctrl && e->key() == Qt::Key_Z) shift ? redo() : undo();
    else if (ctrl && e->key() == Qt::Key_A) { emit selectionStarted(); selection = base.rect(); notice->hide(); updateUi(); update(); }
    else if (e->key() == Qt::Key_Delete && moving >= 0 && moving < shapes.size()) {
        checkpoint();
        shapes.removeAt(moving);
        moving = -1;
        syncSlider();
        updateUi();
        update();
    }
}

void Editor::finish(Action a) {
    commitText();
    if (done || (selection.isEmpty() && a != Cancel && a != NewShot)) return;
    done = true;
    emit finished(a);
}

void Editor::closeEvent(QCloseEvent *e) {
    if (!done) { done = true; emit finished(Cancel); }
    e->accept();
}
