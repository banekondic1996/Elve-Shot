#pragma once
#include <QImage>
#include <QString>

enum class Mode { Region, FullScreen, ActiveWindow };

struct CaptureResult {
    QImage image;
    QString error;
    bool alreadyCropped = false; // the desktop's own UI did the selection
};

namespace Capture {
enum class Backend { KWin, Grim, Portal, X11 };
Backend backend();
bool supportsPointer();
bool supportsShadow();
bool supportsActiveWindow();
CaptureResult grab(Mode mode, bool pointer, bool shadow);
}
