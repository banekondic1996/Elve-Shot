#pragma once
// Line icons drawn in the system text colour, so they work without any icon theme.
#include <QApplication>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>

inline QPixmap drawIcon(const QString &n, const QColor &c, int size = 22) {
    const qreal dpr = qApp->devicePixelRatio();
    QPixmap pm(QSize(size, size) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 24.0, size / 24.0);
    QPen pen(c, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    auto line = [&](qreal a, qreal b, qreal x, qreal y) { p.drawLine(QPointF(a, b), QPointF(x, y)); };
    auto poly = [&](std::initializer_list<QPointF> pts, bool fill = false) {
        QPainterPath path;
        bool first = true;
        for (const QPointF &q : pts) { first ? path.moveTo(q) : path.lineTo(q); first = false; }
        if (fill) { path.closeSubpath(); p.fillPath(path, c); }
        p.drawPath(path);
    };
    auto dot = [&](qreal x, qreal y, qreal r) {
        p.save(); p.setPen(Qt::NoPen); p.setBrush(c); p.drawEllipse(QPointF(x, y), r, r); p.restore();
    };
    // emoji categories
    if (n == "recent") { dot(12, 12, 10); p.setPen(QPen(qApp->palette().window().color(), 2.2, Qt::SolidLine, Qt::RoundCap)); line(12, 6.5, 12, 12); line(12, 12, 16, 14); }
    else if (n == "favorite") { QPainterPath h(QPointF(12, 21)); h.cubicTo(-5, 10, 5, -2, 12, 7); h.cubicTo(19, -2, 29, 10, 12, 21); p.fillPath(h, c); }
    else if (n == "smileys") { dot(12, 12, 10); p.setPen(QPen(qApp->palette().window().color(), 1.8, Qt::SolidLine, Qt::RoundCap)); p.drawPoint(QPointF(8.5, 9.5)); p.drawPoint(QPointF(15.5, 9.5)); p.drawArc(QRectF(7, 8, 10, 10), 200 * 16, 140 * 16); }
    else if (n == "animals") { poly({{4, 9}, {4, 13}, {14, 13}, {14, 5}, {17, 3}, {18, 6}, {22, 7}, {21, 10}, {18, 10}, {18, 21}}); poly({{14, 13}, {14, 21}}); poly({{6, 13}, {5, 21}}); line(10, 14, 10, 21); }
    else if (n == "food") { p.drawChord(QRectF(3, 3, 18, 14), 0, 180 * 16); line(3, 13.5, 21, 13.5); p.drawRoundedRect(QRectF(3, 17, 18, 4), 2, 2); }
    else if (n == "activity") { p.translate(12, 12); p.rotate(-45); p.drawEllipse(QPointF(0, 0), 11, 7.5); line(-4, 0, 4, 0); line(-2, -2, -2, 2); line(2, -2, 2, 2); }
    else if (n == "travel") { p.drawRoundedRect(QRectF(3, 11, 18, 7), 2, 2); poly({{5, 11}, {7, 5}, {17, 5}, {19, 11}}); line(6, 18, 6, 21); line(18, 18, 18, 21); dot(7, 14.5, 1.3); dot(17, 14.5, 1.3); }
    else if (n == "objects") { p.drawEllipse(QRectF(5, 2, 14, 14)); line(9, 18, 15, 18); line(10, 21.5, 14, 21.5); }
    else if (n == "symbols") { p.setFont(QFont(p.font().family(), 8, QFont::Bold)); p.drawText(QRectF(0, 0, 12, 12), Qt::AlignCenter, "♥"); p.drawText(QRectF(12, 0, 12, 12), Qt::AlignCenter, "♫"); p.drawText(QRectF(0, 12, 12, 12), Qt::AlignCenter, "&"); poly({{19, 13}, {15, 18}, {20, 18}, {16, 23}}); }
    else if (n == "flags") { line(5, 3, 5, 22); poly({{5, 4}, {12, 6}, {20, 4}, {20, 14}, {12, 16}, {5, 14}}, true); }
    else if (n == "search") { p.drawEllipse(QPointF(10, 10), 7, 7); line(15.5, 15.5, 21, 21); }
    // screenshot tools
    else if (n == "undo" || n == "redo") { if (n == "redo") { p.translate(24, 0); p.scale(-1, 1); } poly({{8, 5}, {4, 9}, {8, 13}}); QPainterPath a(QPointF(4, 9)); a.lineTo(15, 9); a.cubicTo(22, 9, 22, 19, 15, 19); a.lineTo(11, 19); p.drawPath(a); }
    else if (n == "select") { pen.setStyle(Qt::DashLine); p.setPen(pen); p.drawRect(QRectF(4, 5, 16, 14)); }
    else if (n == "move") { poly({{7, 3}, {7, 19}, {11, 15}, {14, 21}, {17, 19.5}, {14, 14}, {19, 14}}, true); }
    else if (n == "pencil") { poly({{4, 20}, {5, 15}, {16, 4}, {20, 8}, {9, 19}, {4, 20}}); line(13, 20, 20, 20); }
    else if (n == "marker") { poly({{6, 14}, {15, 4}, {20, 9}, {11, 18}}, true); line(3, 21, 21, 21); }
    else if (n == "line") { line(5, 19, 19, 5); dot(5, 19, 2); dot(19, 5, 2); }
    else if (n == "arrow") { line(5, 19, 19, 5); poly({{10, 5}, {19, 5}, {19, 14}}); }
    else if (n == "rect") p.drawRect(QRectF(4, 5, 16, 14));
    else if (n == "ellipse") p.drawEllipse(QRectF(3, 5, 18, 14));
    else if (n == "pixelate") { for (int x = 0; x < 4; ++x) for (int y = 0; y < 4; ++y) if ((x + y) % 2 == 0) p.fillRect(QRectF(4 + x * 4, 4 + y * 4, 4, 4), c); p.drawRect(QRectF(4, 4, 16, 16)); }
    else if (n == "blur") { for (int x = 0; x < 5; ++x) for (int y = 0; y < 5; ++y) dot(4 + x * 4, 4 + y * 4, (x == 2 && y == 2) ? 2 : (x == 0 || y == 0 || x == 4 || y == 4) ? .7 : 1.4); }
    else if (n == "text") { p.drawRect(QRectF(3, 3, 18, 18)); line(8, 8, 16, 8); line(12, 8, 12, 17); }
    else if (n == "number") { p.drawEllipse(QRectF(3, 3, 18, 18)); poly({{10, 9}, {12.5, 7}, {12.5, 17}}); }
    // actions
    else if (n == "crop") { poly({{7, 2}, {7, 17}, {22, 17}}); poly({{2, 7}, {17, 7}, {17, 22}}); }
    else if (n == "accept") poly({{4, 13}, {9, 18}, {20, 6}});
    else if (n == "cancel") { p.drawEllipse(QRectF(3, 3, 18, 18)); line(6, 6, 18, 18); }
    else if (n == "save" || n == "saveas") { poly({{4, 4}, {16, 4}, {20, 8}, {20, 20}, {4, 20}, {4, 4}}); p.drawRect(QRectF(8, 13, 8, 7)); line(8, 8, 14, 8); if (n == "saveas") dot(19, 19, 3.5); }
    else if (n == "copy") { p.drawRoundedRect(QRectF(8, 8, 12, 13), 2, 2); poly({{5, 16}, {4, 16}, {4, 3}, {15, 3}, {15, 5}}); }
    else if (n == "edit") { p.drawRoundedRect(QRectF(3, 5, 14, 15), 2, 2); poly({{10, 14}, {19, 4}, {22, 7}, {13, 16}, {9, 17}, {10, 14}}); }
    else if (n == "configure") { p.drawEllipse(QPointF(12, 12), 3.5, 3.5); p.drawEllipse(QPointF(12, 12), 7.5, 7.5); for (int i = 0; i < 8; ++i) { p.save(); p.translate(12, 12); p.rotate(i * 45); line(0, -7.5, 0, -10.5); p.restore(); } }
    else if (n == "camera") { p.drawRoundedRect(QRectF(3, 6, 18, 14), 2, 2); p.drawEllipse(QPointF(12, 13), 4, 4); line(8, 4, 12, 4); }
    else if (n == "options") { line(3, 7, 21, 7); line(3, 17, 21, 17); dot(9, 7, 3); dot(15, 17, 3); }
    else if (n == "region") { pen.setStyle(Qt::DotLine); p.setPen(pen); p.drawRect(QRectF(4, 5, 16, 14)); }
    else if (n == "screen") { p.drawRoundedRect(QRectF(3, 4, 18, 13), 2, 2); line(8, 21, 16, 21); line(12, 17, 12, 21); }
    else if (n == "window") { p.drawRoundedRect(QRectF(3, 4, 18, 16), 2, 2); line(3, 9, 21, 9); }
    else if (n == "menu") { line(4, 7, 20, 7); line(4, 12, 20, 12); line(4, 17, 20, 17); }
    return pm;
}

inline QIcon lineIcon(const QString &name) {
    const QPalette pal = qApp->palette();
    QIcon icon(drawIcon(name, pal.windowText().color()));
    icon.addPixmap(drawIcon(name, pal.color(QPalette::Disabled, QPalette::WindowText)), QIcon::Disabled);
    return icon;
}
