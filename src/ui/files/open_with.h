#pragma once

#include <QObject>
#include <QString>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

namespace iv {

class OpenWithPortal;

// Shows the system's application chooser for one local file.
class OpenWith : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit OpenWith(QObject* parent = nullptr);
    ~OpenWith() override;

    bool available() const { return m_available; }
    bool busy() const { return m_busy; }
    Q_INVOKABLE void choose(const QString& path, QWindow* window);

signals:
    void availableChanged();
    void busyChanged();
    void failed(const QString& message);

private:
    friend class OpenWithPortal;
    bool m_available = false;
    bool m_busy = false;
    OpenWithPortal* m_portal = nullptr;
};

}  // namespace iv
