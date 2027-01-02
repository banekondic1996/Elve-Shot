#include <QDBusInterface>
#include <QDBusMessage>
#include "capture.h"
#include "editor.h"
#include "icons.h"
#include "singleinstance.h"

#include <QtWidgets>
#include <QtNetwork>

static QSettings &settings() {
    static QSettings s("elve", "elve-shot");
    return s;
}
static bool opt(const char *key, bool def = false) { return settings().value(key, def).toBool(); }

// KWin fades closed windows out unless they are marked to skip that. A small KWin script marks ours,
// so they vanish at once. It stays loaded for the session and touches no other application.
static bool skipCloseAnimation() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString path = dir + "/kwin-instant-close.js";
    QFile file(path);
    if (!QDir().mkpath(dir) || !file.open(QIODevice::WriteOnly)) return false;
    file.write("function mark(w) { if (w && String(w.resourceClass) == 'elve-shot') w.skipsCloseAnimation = true; }\n"
               "(workspace.windowList ? workspace.windowList() : workspace.clientList()).forEach(mark);\n"
               "(workspace.windowAdded || workspace.clientAdded).connect(mark);\n");
    file.close();
    QDBusInterface scripting("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting");
    const QString name = "elve-shot-instant-close";
    if (scripting.call("isScriptLoaded", name).arguments().value(0).toBool()) return true;
    const QDBusMessage loaded = scripting.call("loadScript", path, name);
    if (loaded.type() == QDBusMessage::ErrorMessage || loaded.arguments().value(0).toInt() < 0) return false;
    return scripting.call("start").type() != QDBusMessage::ErrorMessage;
}

// How long KWin takes to fade a closed window away, following the desktop's animation speed.
// Capturing sooner puts a ghost of our window into the picture.
static int kwinFadeTime() {
    const QSettings kde(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/kdeglobals",
                        QSettings::IniFormat);
    const double speed = qBound(0.0, kde.value("KDE/AnimationDurationFactor", 1.0).toDouble(), 4.0);
    return 150 + int(250 * speed);
}

// The "Screenshot Settings" panel shared by the main window and the overlay.
static QMenu *makeOptionsMenu(QWidget *parent) {
    auto *m = new QMenu(parent);
    m->setWindowFlags(m->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    m->setAttribute(Qt::WA_TranslucentBackground); // lets the corners be round
    m->setStyleSheet(
        "QMenu{background:palette(window);color:palette(window-text);border:1px solid palette(mid);"
        "border-radius:12px;padding:6px}"
        "QMenu::item{padding:6px 24px;border-radius:8px}"
        "QMenu::item:selected{background:palette(highlight);color:palette(highlighted-text)}"
        "QMenu::separator{height:1px;background:palette(mid);margin:4px 8px}");
    auto *title = new QLabel("<b>Screenshot Settings</b>");
    title->setContentsMargins(12, 8, 12, 4);
    auto *ta = new QWidgetAction(m);
    ta->setDefaultWidget(title);
    m->addAction(ta);
    auto check = [m](const QString &text, const char *key, bool supported, const QString &why) {
        auto *box = new QCheckBox(text);
        box->setContentsMargins(12, 0, 12, 0);
        box->setStyleSheet("padding:4px 12px");
        box->setChecked(opt(key));
        box->setEnabled(supported);
        if (!supported) box->setToolTip(why);
        QObject::connect(box, &QCheckBox::toggled, [key](bool v) { settings().setValue(key, v); });
        QObject::connect(m, &QMenu::aboutToShow, box, [box, key] { box->setChecked(opt(key)); });
        auto *a = new QWidgetAction(m);
        a->setDefaultWidget(box);
        m->addAction(a);
    };
    check("Include mouse pointer", "pointer", Capture::supportsPointer(), "Not available on this desktop");
    check("Include window shadow", "shadow", Capture::supportsShadow(), "Only KWin can do this");
    check("Quit after manual Save or Copy", "quitAfter", true, {});
    auto *row = new QWidget;
    auto *l = new QHBoxLayout(row);
    l->setContentsMargins(12, 4, 12, 8);
    l->addWidget(new QLabel("Delay:"));
    auto *spin = new QSpinBox;
    spin->setRange(0, 60);
    spin->setSpecialValueText("No Delay");
    spin->setSuffix(" seconds");
    spin->setValue(settings().value("delay", 0).toInt());
    QObject::connect(spin, &QSpinBox::valueChanged, [](int v) { settings().setValue("delay", v); });
    QObject::connect(m, &QMenu::aboutToShow, spin, [spin] { spin->setValue(settings().value("delay", 0).toInt()); });
    l->addWidget(spin, 1);
    auto *a = new QWidgetAction(m);
    a->setDefaultWidget(row);
    m->addAction(a);
    return m;
}

class Preview : public QWidget {
public:
    QImage image;
    Preview() {
        setMinimumSize(640, 380);
        setMouseTracking(true);
    }
protected:
    void mousePressEvent(QMouseEvent *e) override {
        pressed = e->button() == Qt::LeftButton && shown.contains(e->position());
        pressAt = e->pos();
    }
    void mouseReleaseEvent(QMouseEvent *) override { pressed = false; }
    // The picture can be dragged into other apps, which receive it as a PNG file.
    void mouseMoveEvent(QMouseEvent *e) override {
        if (!e->buttons()) {
            if (shown.contains(e->position())) setCursor(Qt::OpenHandCursor);
            else unsetCursor();
            return;
        }
        if (!pressed || image.isNull() || (e->pos() - pressAt).manhattanLength() < QApplication::startDragDistance()) return;
        pressed = false;
        const QString path = dragFile();
        if (path.isEmpty()) return;
        auto *data = new QMimeData;
        data->setUrls({QUrl::fromLocalFile(path)});
        data->setImageData(image); // for targets that take pictures, not files
        auto *drag = new QDrag(this);
        drag->setMimeData(data);
        const QPixmap thumb = QPixmap::fromImage(image.scaled(180, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        drag->setPixmap(thumb);
        drag->setHotSpot(QPoint(thumb.width() / 2, thumb.height() / 2));
        drag->exec(Qt::CopyAction);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), palette().base());
        if (image.isNull()) {
            p.setPen(palette().color(QPalette::PlaceholderText));
            p.drawText(rect(), Qt::AlignCenter, "No screenshot yet.\nChoose a capture mode below.");
            shown = QRectF();
            return;
        }
        QSizeF s = image.size() / devicePixelRatioF();
        const QSizeF room = size() - QSizeF(24, 24);
        if (s.width() > room.width() || s.height() > room.height()) s.scale(room, Qt::KeepAspectRatio);
        const QRectF r(QPointF((width() - s.width()) / 2, (height() - s.height()) / 2), s);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.setPen(Qt::NoPen);
        for (int i = 6; i > 0; --i) { // soft shadow
            p.setBrush(QColor(0, 0, 0, 10));
            p.drawRoundedRect(r.adjusted(-i, -i + 2, i, i + 2), i + 2, i + 2);
        }
        p.drawImage(r, image);
        shown = r;
    }
private:
    QRectF shown;
    QPoint pressAt;
    bool pressed = false;
    qint64 fileKey = 0;
    QString file;

    // The file stays after the drop because some apps read it later; day-old ones are cleared.
    QString dragFile() {
        if (fileKey == image.cacheKey() && QFile::exists(file)) return file;
        QDir dir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/drag");
        if (!dir.mkpath(".")) return {};
        for (const QFileInfo &f : dir.entryInfoList(QDir::Files))
            if (f.lastModified().secsTo(QDateTime::currentDateTime()) > 86400) dir.remove(f.fileName());
        const QString path = dir.filePath(
            "Screenshot_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz") + ".png");
        if (!image.save(path, "PNG")) return {};
        fileKey = image.cacheKey();
        return file = path;
    }
};

class App : public QMainWindow {
    Q_OBJECT
public:
    App() {
        setWindowTitle("Elve Shot");
        setWindowIcon(QIcon(":/elve-shot-128.png"));
        auto *central = new QWidget;
        auto *v = new QVBoxLayout(central);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);

        // Same buttons as the bottom row, directly on the window with no bar behind them.
        auto *top = new QHBoxLayout;
        top->setContentsMargins(10, 10, 10, 6);
        top->setSpacing(8);
        auto add = [&](const QString &icon, const QString &text, const QKeySequence &key, auto fn) {
            auto *b = new QPushButton(lineIcon(icon), text);
            b->setMinimumHeight(38);
            b->setShortcut(key);
            connect(b, &QPushButton::clicked, this, fn);
            top->addWidget(b, 1);
            return b;
        };
        imageActions << add("save", "Save", QKeySequence::Save, [this] { if (save()) maybeQuit(); })
                     << add("saveas", "Save As…", QKeySequence("Ctrl+Shift+S"), [this] { if (saveAs()) maybeQuit(); })
                     << add("copy", "Copy", QKeySequence::Copy, [this] { copy(); maybeQuit(); })
                     << add("edit", "Edit…", QKeySequence("Ctrl+E"), [this] { edit(); });
        add("configure", "Configure…", QKeySequence::Preferences, [this] { configure(); });
        v->addLayout(top);

        preview = new Preview;
        v->addWidget(preview, 1);
        status = new QLabel;
        status->setContentsMargins(12, 4, 12, 4);
        status->setWordWrap(true);
        status->hide();
        v->addWidget(status);

        auto *buttons = new QHBoxLayout;
        buttons->setContentsMargins(10, 6, 10, 10);
        buttons->setSpacing(8);
        auto push = [&](const QString &icon, const QString &text) {
            auto *b = new QPushButton(lineIcon(icon), text);
            b->setMinimumHeight(38);
            buttons->addWidget(b, 1);
            return b;
        };
        connect(push("region", "Rectangular Region"), &QPushButton::clicked, this, [this] { take(Mode::Region); });
        connect(push("screen", "Full Screen"), &QPushButton::clicked, this, [this] { take(Mode::FullScreen); });
        auto *win = push("window", "Active Window");
        connect(win, &QPushButton::clicked, this, [this] { take(Mode::ActiveWindow); });
        if (!Capture::supportsActiveWindow()) {
            win->setEnabled(false);
            win->setToolTip("This compositor does not expose window positions. Use Rectangular Region.");
        }
        auto *menuButton = push("menu", "Menu");
        menu = makeOptionsMenu(this);
        menu->addSeparator();
        menu->addAction("Open screenshot folder", this, [this] {
            qunsetenv("QT_WAYLAND_CLIENT_BUFFER_INTEGRATION"); // do not pass our tweak to other apps
            QDesktopServices::openUrl(QUrl::fromLocalFile(folder()));
        });
        menu->addAction("Quit", QKeySequence::Quit, qApp, &QApplication::quit);
        menuButton->setMenu(menu);
        v->addLayout(buttons);
        setCentralWidget(central);
        // Rounded, flat controls. Only palette roles, so they follow the system colours.
        setStyleSheet(
            "QMainWindow{background:palette(base)}"
            "QPushButton{background:palette(button);color:palette(button-text);border:1px solid palette(mid);"
            "border-radius:12px;padding:8px 14px}"
            "QPushButton:hover{border-color:palette(highlight)}"
            "QPushButton:pressed,QPushButton:open{background:palette(highlight);color:palette(highlighted-text)}"
            "QPushButton:disabled{color:palette(placeholder-text);border-color:palette(midlight)}"
            "QPushButton::menu-indicator{subcontrol-position:right center;subcontrol-origin:padding;right:10px}");
        resize(840, 620);
        setImage({});

        connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
            if (waitingOnClipboard && !opt("background") && !QGuiApplication::clipboard()->ownsClipboard()) qApp->quit();
        });
    }

    void command(const QByteArray &cmd) {
        // "Launching" includes a hidden instance that only stayed around to serve the clipboard.
        if (cmd == "ping") return;
        const bool launching = !started || waitingOnClipboard;
        started = true;
        if (cmd == "quit") qApp->quit();
        else if (!overlays.isEmpty() || busy) return; // already capturing
        else if (cmd == "daemon") { started = false; waitingOnClipboard = true; }
        else if (cmd == "launch") {
            const QString onLaunch = settings().value("onLaunch", "full").toString();
            const QString onKey = settings().value("onKey", "new").toString();
            if (launching) perform(onLaunch);
            else if (onKey == "region") take(Mode::Region);
            else if (onKey == "show") present();
            else perform(onLaunch == "none" ? "full" : onLaunch);
        }
        else if (cmd == "ping") return;
        else if (cmd == "region") take(Mode::Region);
        else if (cmd == "full") take(Mode::FullScreen);
        else if (cmd == "window") take(Mode::ActiveWindow);
        else present();
    }

protected:
    void closeEvent(QCloseEvent *e) override {
        e->ignore();
        maybeQuit(true);
    }

private:
    Preview *preview;
    QLabel *status;
    QMenu *menu;
    QList<QPushButton *> imageActions;
    QList<QPointer<Editor>> overlays;
    const bool instantClose = Capture::backend() == Capture::Backend::KWin && skipCloseAnimation();
    bool busy = false, waitingOnClipboard = false, ownsCopy = false, started = false;
    int captureSerial = 0;

    void perform(const QString &action) {
        if (action == "region") take(Mode::Region);
        else if (action == "window") take(Mode::ActiveWindow);
        else if (action == "none") present();
        else take(Mode::FullScreen);
    }

    void whenActive(std::function<void()> fn, int tries = 30) {
        QTimer::singleShot(100, this, [this, fn, tries] {
            if (isActiveWindow() || tries <= 0) fn();
            else whenActive(fn, tries - 1);
        });
    }

    QByteArray pngData() const {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        preview->image.save(&buffer, "PNG");
        return data;
    }

    static bool wlCopy(const QStringList &args, const QByteArray &data) {
        const QString exe = QStandardPaths::findExecutable("wl-copy");
        if (exe.isEmpty() || !QGuiApplication::platformName().startsWith("wayland")) return false;
        QProcess p;
        p.setStandardOutputFile(QProcess::nullDevice()); // it forks and keeps running to serve the data
        p.setStandardErrorFile(QProcess::nullDevice());
        p.start(exe, args);
        p.write(data);
        p.closeWriteChannel();
        return p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    }

    // Shows a freshly captured image and runs the configured "after taking a screenshot" steps.
    void captured(const QImage &img) {
        setImage(img);
        present();
        const bool autoSave = opt("autoSave");
        const QString clip = settings().value("autoCopy", "none").toString();
        QString path;
        if (autoSave || clip == "path") path = newPath();
        if (!path.isEmpty() && !write(path)) return;
        if (clip == "none") return;
        // Wayland only lets the focused window set the clipboard, so wait until we have it.
        // A window opened by a shortcut has had no input yet, so Wayland may ignore its clipboard
        // request. wl-copy does not have that limit; use it when it is installed.
        if (clip == "image" ? wlCopy({"-t", "image/png"}, pngData()) : wlCopy({}, path.toUtf8())) {
            message(clip == "image" ? "Copied to the clipboard" : "Saved, and copied the location: " + path);
            return;
        }
        whenActive([this, clip, path] {
            if (clip == "image") copy();
            else {
                QGuiApplication::clipboard()->setText(path);
                ownsCopy = true;
                message("Saved, and copied the location: " + path);
            }
        });
    }

    void present() {
        waitingOnClipboard = false;
        showNormal();
        raise();
        activateWindow();
    }

    void message(const QString &text) {
        status->setText(text);
        status->setVisible(!text.isEmpty());
    }

    void setImage(const QImage &img) {
        preview->image = img;
        preview->update();
        for (QPushButton *a : imageActions) a->setEnabled(!img.isNull());
    }

    // Closes the app, but stays hidden while it still has to serve the clipboard.
    void maybeQuit(bool closing = false) {
        if (!closing && !opt("quitAfter")) return;
        hide();
        if (opt("background")) waitingOnClipboard = true; // stay loaded so the next capture is instant
        else if (ownsCopy && QGuiApplication::clipboard()->ownsClipboard()) waitingOnClipboard = true;
        else qApp->quit();
    }

    // windowClosing: another of our windows (the editor) has only just been closed.
    void take(Mode mode, bool windowClosing = false) {
        busy = true;
        waitingOnClipboard = false;
        message({});
        // Always get out of the picture first, and wait until the window is really gone.
        const bool wait = isVisible() || windowClosing;
        hide();
        const Capture::Backend b = Capture::backend();
        const bool kwin = b == Capture::Backend::KWin;
        const int hideTime = !wait ? 0 : kwin ? (instantClose ? 80 : kwinFadeTime()) : b == Capture::Backend::Portal ? 300 : 90;
        const int seconds = settings().value("delay", 0).toInt();
        // KWin keeps panels visible under a transparent fullscreen window, so the user can start
        // dragging straight away. The overlay paints nothing until the picture has arrived.
        if (mode == Mode::Region && seconds == 0 && (kwin || qEnvironmentVariableIsSet("ELVE_EARLY_OVERLAY"))) {
            openOverlays({}, {});
            const int serial = ++captureSerial;
            QTimer::singleShot(qMax(60, hideTime), this, [this, serial] { fillOverlays(serial); });
            return;
        }
        QTimer::singleShot(seconds * 1000 + hideTime, this, [this, mode] { grab(mode); });
    }

    void grab(Mode mode) {
        QString note;
        if (mode == Mode::ActiveWindow && !Capture::supportsActiveWindow()) {
            mode = Mode::Region;
            note = "Active window capture is not available here. Drag to select an area.";
        }
        const CaptureResult r = Capture::grab(mode, opt("pointer"), opt("shadow"));
        busy = false;
        if (r.image.isNull()) {
            present();
            message(r.error);
            return;
        }
        if (mode == Mode::Region && !r.alreadyCropped) openOverlays(r.image, note);
        else captured(r.image);
    }

    void fillOverlays(int serial) {
        if (serial != captureSerial || overlays.isEmpty()) return; // cancelled meanwhile
        const CaptureResult r = Capture::grab(Mode::Region, opt("pointer"), opt("shadow"));
        busy = false;
        if (r.image.isNull()) {
            closeOverlays();
            present();
            message(r.error);
            return;
        }
        for (int i = 0; i < overlays.size(); ++i)
            if (overlays[i]) overlays[i]->setImage(crops(r.image).value(i));
    }

    // The part of the desktop picture that belongs to each monitor.
    static QList<QImage> crops(const QImage &image) {
        QRect all;
        for (QScreen *s : QGuiApplication::screens()) all |= s->geometry();
        const qreal factor = qreal(image.width()) / all.width();
        QList<QImage> out;
        for (QScreen *s : QGuiApplication::screens()) {
            const QRect g = s->geometry().translated(-all.topLeft());
            out << image.copy(QRect(g.topLeft() * factor, g.size() * factor) & image.rect());
        }
        return out;
    }

    // One overlay per monitor, each showing its part of the frozen desktop.
    void openOverlays(const QImage &image, const QString &note) {
        const QList<QImage> parts = image.isNull() ? QList<QImage>() : crops(image);
        int index = 0;
        for (QScreen *s : QGuiApplication::screens()) {
            auto *o = new Editor(parts.value(index++), true);
            overlays.append(o);
            o->setOptionsMenu(makeOptionsMenu(o));
            if (!note.isEmpty()) o->showNotice(note);
            connect(o, &Editor::selectionStarted, this, [this, o] { // only one monitor can hold the selection
                for (const auto &other : std::as_const(overlays))
                    if (other && other != o) other->setEnabled(false);
            });
            connect(o, &Editor::finished, this, [this, o](Editor::Action a) { done(o, a); });
            o->setScreen(s);
            o->setGeometry(s->geometry());
            o->showFullScreen();
            o->activateWindow();
            o->setFocus();
        }
    }

    void closeOverlays() {
        ++captureSerial;
        busy = false;
        for (const auto &o : std::as_const(overlays))
            if (o) { o->hide(); o->deleteLater(); }
        overlays.clear();
    }

    void done(Editor *o, Editor::Action a) {
        const QImage img = o->hasSelection() ? o->result() : QImage();
        if (a == Editor::Copy) { // Wayland needs the window focused while we take the clipboard
            setImage(img);
            copy();
        }
        closeOverlays();
        switch (a) {
        case Editor::Cancel:
            if (preview->image.isNull()) maybeQuit(true); else present();
            break;
        case Editor::NewShot: take(Mode::Region); break;
        case Editor::Accept: captured(img); break;
        case Editor::Copy: afterQuickAction("Copied to the clipboard"); break;
        case Editor::Save: setImage(img); if (save()) afterQuickAction(status->text()); else present(); break;
        case Editor::SaveAs: setImage(img); present(); if (saveAs()) maybeQuit(); break;
        }
    }

    void afterQuickAction(const QString &text) {
        if (opt("quitAfter")) maybeQuit();
        else { present(); message(text); }
    }

    void edit() {
        if (preview->image.isNull()) return;
        auto *e = new Editor(preview->image, false);
        e->setOptionsMenu(makeOptionsMenu(e));
        connect(e, &Editor::finished, this, [this, e](Editor::Action a) {
            if (a != Editor::Cancel && a != Editor::NewShot) {
                setImage(e->result());
                if (a == Editor::Copy) copy();
            }
            e->hide();
            e->deleteLater();
            if (a == Editor::NewShot) take(Mode::Region, true);
            else {
                present();
                if (a == Editor::Save) save();
                if (a == Editor::SaveAs) saveAs();
            }
        });
        hide();
        e->resize(1000, 720);
        e->show();
    }

    QString folder() const {
        const QString def = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/Screenshots";
        const QString dir = settings().value("folder", def).toString();
        QDir().mkpath(dir);
        return dir;
    }

    QString newPath() const {
        const QString pattern = settings().value("pattern", "'Screenshot_'yyyyMMdd_HHmmss").toString();
        const QString stem = folder() + '/' + QDateTime::currentDateTime().toString(pattern).replace('/', '-');
        QString path = stem + ".png";
        for (int i = 2; QFile::exists(path); ++i) path = stem + '_' + QString::number(i) + ".png";
        return path;
    }

    bool write(const QString &path) {
        const bool ok = preview->image.save(path);
        message(ok ? "Saved to " + path : "Could not save to " + path);
        return ok;
    }
    bool save() { return !preview->image.isNull() && write(newPath()); }
    bool saveAs() {
        const QString path = QFileDialog::getSaveFileName(this, "Save Screenshot", newPath(),
                                                          "Images (*.png *.jpg *.webp)");
        return !path.isEmpty() && write(QFileInfo(path).suffix().isEmpty() ? path + ".png" : path);
    }

    void copy() {
        if (preview->image.isNull()) return;
        QGuiApplication::clipboard()->setImage(preview->image);
        ownsCopy = true;
        message("Copied to the clipboard");
    }

    static void setAutostart(bool on) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/autostart";
        QFile f(dir + "/elve-shot-background.desktop");
        if (!on) { f.remove(); return; }
        QDir().mkpath(dir);
        if (f.open(QIODevice::WriteOnly))
            f.write("[Desktop Entry]\nType=Application\nName=Elve Shot (background)\n"
                    "Exec=/usr/bin/elve-shot --daemon\nNoDisplay=true\n");
    }

    void configure() {
        QDialog d(this);
        d.setWindowTitle("Configure Elve Shot");
        auto *f = new QFormLayout(&d);
        f->setVerticalSpacing(8);
        auto heading = [&](const QString &text) {
            auto *l = new QLabel(text);
            QFont big = l->font();
            big.setPointSizeF(big.pointSizeF() * 1.2);
            l->setFont(big);
            f->addRow(l);
        };
        auto combo = [](const char *key, const QString &def, const QList<QPair<QString, QString>> &items) {
            auto *c = new QComboBox;
            for (const auto &i : items) c->addItem(i.first, i.second);
            c->setCurrentIndex(qMax(0, c->findData(settings().value(key, def).toString())));
            return c;
        };

        heading("General");
        auto *onLaunch = combo("onLaunch", "full", {{"Take full screen screenshot", "full"},
            {"Select a rectangular region", "region"}, {"Capture the active window", "window"},
            {"Do not take a screenshot", "none"}});
        f->addRow("When launching Elve Shot:", onLaunch);
        auto *autoSave = new QCheckBox("Save file to default folder");
        autoSave->setChecked(opt("autoSave"));
        f->addRow("After taking a screenshot:", autoSave);
        auto *autoCopy = combo("autoCopy", "none", {{"Do not copy anything", "none"},
            {"Copy image to clipboard", "image"}, {"Copy file location (saves the file)", "path"}});
        f->addRow("", autoCopy);

        heading("While Elve Shot is running");
        auto *onKey = combo("onKey", "new", {{"Take a new screenshot", "new"},
            {"Select a rectangular region", "region"}, {"Only show the window", "show"}});
        f->addRow("Press screenshot key to:", onKey);

        heading("Speed");
        auto *background = new QCheckBox("Keep running in the background (faster launch, uses memory)");
        background->setChecked(opt("background"));
        f->addRow("Background:", background);

        heading("Saving");
        auto *dir = new QLineEdit(folder());
        dir->setCursorPosition(0);
        auto *browse = new QPushButton("Browse…");
        auto *row = new QHBoxLayout;
        row->addWidget(dir, 1);
        row->addWidget(browse);
        f->addRow("Save folder:", row);
        auto *pattern = new QLineEdit(settings().value("pattern", "'Screenshot_'yyyyMMdd_HHmmss").toString());
        pattern->setMinimumWidth(320);
        f->addRow("File name:", pattern);

        auto *bind = new QPushButton("Use the Print key for Elve Shot");
        f->addRow("Shortcut:", bind);
        connect(bind, &QPushButton::clicked, &d, [&] {
            const QString script = QStandardPaths::findExecutable("elve-shot-keys");
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            if (!script.isEmpty()) p.start(script, {"add"});
            const bool ran = !script.isEmpty() && p.waitForFinished(15000);
            QMessageBox::information(&d, "Print key", ran ? QString::fromUtf8(p.readAll()).trimmed()
                                                          : "elve-shot-keys was not found. Install the .deb package.");
        });

        auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        f->addRow(bb);
        connect(browse, &QPushButton::clicked, &d, [&] {
            const QString p = QFileDialog::getExistingDirectory(&d, "Save folder", dir->text());
            if (!p.isEmpty()) dir->setText(p);
        });
        connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        if (d.exec() != QDialog::Accepted) return;
        settings().setValue("onLaunch", onLaunch->currentData());
        settings().setValue("autoSave", autoSave->isChecked());
        settings().setValue("autoCopy", autoCopy->currentData());
        settings().setValue("onKey", onKey->currentData());
        settings().setValue("background", background->isChecked());
        setAutostart(background->isChecked());
        settings().setValue("folder", dir->text());
        settings().setValue("pattern", pattern->text());
    }
};

int main(int argc, char **argv) {
    // Plain widgets need no GPU. Not loading Mesa/LLVM roughly halves the memory use on Wayland.
    if (!qEnvironmentVariableIsSet("QT_WAYLAND_CLIENT_BUFFER_INTEGRATION"))
    {
        qputenv("QT_WAYLAND_CLIENT_BUFFER_INTEGRATION", "none");
        QLoggingCategory::setFilterRules("qt.qpa.wayland.warning=false"); // it warns about "none"
    }
    if (!qEnvironmentVariableIsSet("QT_XCB_GL_INTEGRATION")) qputenv("QT_XCB_GL_INTEGRATION", "none");
    QApplication app(argc, argv);
    app.setOrganizationName("elve");
    app.setApplicationName("elve-shot");
    app.setDesktopFileName("elve-shot"); // must match elve-shot.desktop for KWin's permission check
    app.setQuitOnLastWindowClosed(false);

    QByteArray cmd = "launch"; // what the Print key runs
    for (const QString &a : app.arguments().mid(1)) {
        if (a == "--region") cmd = "region";
        else if (a == "--full") cmd = "full";
        else if (a == "--window") cmd = "window";
        else if (a == "--quit") cmd = "quit";
        else if (a == "--gui") cmd = "gui";
        else if (a == "--daemon") cmd = "daemon";
        else {
            fprintf(stderr, "usage: elve-shot [--region|--full|--window|--gui|--daemon|--quit]\n");
            return a == "--help" ? 0 : 2;
        }
    }
    if (forwardToRunning("elve-shot", cmd == "daemon" ? QByteArray("ping") : cmd) || cmd == "quit") return 0;

    App window;
    listenForCommands("elve-shot", [&](const QByteArray &c) { window.command(c); });
    QTimer::singleShot(0, &window, [&] { window.command(cmd); });
    return app.exec();
}

#include "main.moc"
