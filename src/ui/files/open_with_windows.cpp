#include "ui/files/open_with.h"

#include <QDir>

#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

namespace iv {

OpenWith::OpenWith(QObject* parent) : QObject(parent), m_available(true) {}
OpenWith::~OpenWith() = default;

void OpenWith::choose(const QString& path, QWindow* window) {
    if (path.isEmpty() || m_busy) {
        return;
    }
    m_busy = true;
    emit busyChanged();
    const std::wstring nativePath = QDir::toNativeSeparators(path).toStdWString();
    const OPENASINFO info{nativePath.c_str(), nullptr, OAIF_EXEC};
    const auto owner = window ? reinterpret_cast<HWND>(window->winId()) : nullptr;
    const HRESULT result = SHOpenWithDialog(owner, &info);
    m_busy = false;
    emit busyChanged();
    if (FAILED(result) && result != E_ABORT && result != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        emit failed(tr("Windows could not open this file with another application."));
    }
}

}  // namespace iv
