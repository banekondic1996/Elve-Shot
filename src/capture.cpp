#include "capture.h"

#include <QtDBus>
#include <QGuiApplication>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#include <fcntl.h>
#include <unistd.h>

namespace {

// KWin only allows this for apps whose .desktop file lists the ScreenShot2 interface.
CaptureResult kwin(Mode mode, bool pointer, bool shadow) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return {{}, "Could not create a pipe"};

    QVariantMap options{{"include-cursor", pointer}, {"include-decoration", true},
                        {"include-shadow", shadow}, {"native-resolution", true},
                        {"hide-caller-windows", true}};
    const QString method = mode == Mode::ActiveWindow ? "CaptureActiveWindow" : "CaptureWorkspace";
    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.kde.KWin", "/org/kde/KWin/ScreenShot2", "org.kde.KWin.ScreenShot2", method);
    msg << options << QVariant::fromValue(QDBusUnixFileDescriptor(fds[1]));
    QDBusMessage reply = QDBusConnection::sessionBus().call(msg, QDBus::Block, 10000);
    msg = QDBusMessage(); // drop our copies of the write end so we get EOF
    ::close(fds[1]);

    if (reply.type() == QDBusMessage::ErrorMessage) {
        ::close(fds[0]);
        return {{}, "KWin: " + reply.errorMessage()};
    }
    const QVariantMap info = qdbus_cast<QVariantMap>(reply.arguments().value(0));
    QByteArray data;
    char buf[1 << 16];
    ssize_t n;
    while ((n = ::read(fds[0], buf, sizeof buf)) > 0) data.append(buf, n);
    ::close(fds[0]);

    const int w = info["width"].toInt(), h = info["height"].toInt(), stride = info["stride"].toInt();
    if (w <= 0 || h <= 0 || data.size() < qsizetype(stride) * h)
        return {{}, "KWin returned incomplete image data"};
    const QImage img(reinterpret_cast<const uchar *>(data.constData()), w, h, stride,
                     QImage::Format(info["format"].toInt()));
    return {img.copy(), {}};
}

CaptureResult grim(bool pointer) {
    QProcess p;
    QStringList args{"-t", "ppm"};
    if (pointer) args << "-c";
    args << "-";
    p.start("grim", args);
    if (!p.waitForFinished(15000) || p.exitCode() != 0)
        return {{}, "grim failed: " + QString::fromUtf8(p.readAllStandardError()).trimmed()};
    QImage img = QImage::fromData(p.readAllStandardOutput(), "PPM");
    return {img, img.isNull() ? "grim returned no image" : ""};
}

} // namespace

class PortalReply : public QObject {
    Q_OBJECT
public:
    uint code = 2;
    QVariantMap results;
    QEventLoop loop;
public slots:
    void response(uint c, const QVariantMap &r) { code = c; results = r; loop.quit(); }
};

namespace {

CaptureResult portal(bool interactive) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    static int serial = 0;
    const QString token = QString("snapshot_%1_%2").arg(getpid()).arg(++serial);
    const QString sender = bus.baseService().mid(1).replace('.', '_');
    const QString path = "/org/freedesktop/portal/desktop/request/" + sender + '/' + token;

    PortalReply reply; // subscribe before calling so the answer cannot be missed
    bus.connect("org.freedesktop.portal.Desktop", path, "org.freedesktop.portal.Request",
                "Response", &reply, SLOT(response(uint,QVariantMap)));

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Screenshot", "Screenshot");
    msg << QString() << QVariantMap{{"handle_token", token}, {"interactive", interactive}};
    const QDBusMessage r = bus.call(msg);
    if (r.type() == QDBusMessage::ErrorMessage) return {{}, "Screenshot portal: " + r.errorMessage()};

    QTimer::singleShot(120000, &reply.loop, &QEventLoop::quit);
    reply.loop.exec();
    if (reply.code == 1) return {{}, ""}; // cancelled by the user
    if (reply.code != 0) return {{}, "The screenshot portal refused the request or timed out"};

    const QString file = QUrl(reply.results["uri"].toString()).toLocalFile();
    CaptureResult out{QImage(file), {}, interactive};
    if (out.image.isNull()) out.error = "Could not read the portal's image";
    // Only tidy up temporary files, never anything in the user's folders.
    else if (file.startsWith(QDir::tempPath() + '/')) QFile::remove(file);
    return out;
}

CaptureResult x11(Mode mode) {
    if (mode == Mode::ActiveWindow) {
        QProcess p;
        p.start("xdotool", {"getactivewindow"});
        p.waitForFinished(3000);
        const WId id = p.readAllStandardOutput().trimmed().toULongLong();
        if (id) return {QGuiApplication::primaryScreen()->grabWindow(id).toImage(), {}};
        return {{}, "Could not find the active window (is xdotool installed?)"};
    }
    QRect all;
    qreal dpr = 1;
    for (QScreen *s : QGuiApplication::screens()) {
        all |= s->geometry();
        dpr = qMax(dpr, s->devicePixelRatio());
    }
    QImage img(all.size() * dpr, QImage::Format_RGB32);
    img.fill(Qt::black);
    QPainter painter(&img);
    for (QScreen *s : QGuiApplication::screens())
        painter.drawPixmap(QRectF((s->geometry().topLeft() - all.topLeft()) * dpr, s->geometry().size() * dpr),
                           s->grabWindow(0), QRectF());
    return {img, {}};
}

} // namespace

namespace Capture {

Backend backend() {
    const QString forced = qEnvironmentVariable("SNAPSHOT_BACKEND");
    if (forced == "kwin") return Backend::KWin;
    if (forced == "grim") return Backend::Grim;
    if (forced == "portal") return Backend::Portal;
    if (!QGuiApplication::platformName().startsWith("wayland")) return Backend::X11;
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toUpper();
    if (desktop.contains("KDE")) return Backend::KWin;
    if (!desktop.contains("GNOME") && !QStandardPaths::findExecutable("grim").isEmpty())
        return Backend::Grim; // labwc, sway, Hyprland and other wlroots compositors
    return Backend::Portal;
}

bool supportsPointer() { return backend() == Backend::KWin || backend() == Backend::Grim; }
bool supportsShadow() { return backend() == Backend::KWin; }
bool supportsActiveWindow() { return backend() != Backend::Grim; }

CaptureResult grab(Mode mode, bool pointer, bool shadow) {
    switch (backend()) {
    case Backend::KWin: return kwin(mode, pointer, shadow);
    case Backend::Grim: return grim(pointer);
    case Backend::Portal: return portal(mode == Mode::ActiveWindow); // GNOME's UI picks the window
    case Backend::X11: return x11(mode);
    }
    return {{}, "No capture method"};
}

} // namespace Capture

#include "capture.moc"
