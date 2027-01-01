#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <functional>
#include <unistd.h>

// First process becomes the server; later launches forward their command to it.
inline QString instanceName(const QString &app) {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) dir = QDir::tempPath();
    return dir + '/' + app + '-' + QString::number(getuid()) + '-' +
           qEnvironmentVariable("WAYLAND_DISPLAY", qEnvironmentVariable("DISPLAY")).section('/', -1);
}

inline bool forwardToRunning(const QString &app, const QByteArray &cmd) {
    QLocalSocket s;
    s.connectToServer(instanceName(app));
    if (!s.waitForConnected(300)) return false;
    s.write(cmd);
    s.waitForBytesWritten(500);
    s.disconnectFromServer();
    return true;
}

inline void listenForCommands(const QString &app, std::function<void(const QByteArray &)> handler) {
    auto *server = new QLocalServer(qApp);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(instanceName(app)); // stale socket after a crash
    server->listen(instanceName(app));
    QObject::connect(server, &QLocalServer::newConnection, server, [server, handler] {
        QLocalSocket *c = server->nextPendingConnection();
        QObject::connect(c, &QLocalSocket::disconnected, c, [c, handler] {
            handler(c->readAll());
            c->deleteLater();
        });
    });
}
