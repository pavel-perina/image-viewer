#include "ui/files/open_with.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QFile>
#include <QGuiApplication>
#include <QUuid>

#include "core/background/work_queue.h"

namespace iv {

namespace {

const auto portalService = QStringLiteral("org.freedesktop.portal.Desktop");
const auto portalPath = QStringLiteral("/org/freedesktop/portal/desktop");
const auto openUri = QStringLiteral("org.freedesktop.portal.OpenURI");
const auto requestInterface = QStringLiteral("org.freedesktop.portal.Request");
// The portal answers both calls at once; the chooser itself comes later, as a signal. A portal
// that does not answer in time counts as missing, rather than holding the menu item for the
// 25 seconds D-Bus waits by default.
constexpr int portalTimeoutMs = 300;

}  // namespace

class OpenWithPortal : public QObject {
    Q_OBJECT

public:
    explicit OpenWithPortal(OpenWith& action) : QObject(&action), m_action(action) {
        if (!m_bus.connectionCapabilities().testFlag(QDBusConnection::UnixFileDescriptorPassing)) {
            return;
        }
        auto* service = new QDBusServiceWatcher(portalService, m_bus, QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(service, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [this](const QString&, const QString& previous, const QString& owner) {
            if (!previous.isEmpty()) {
                setAvailable(false);
                if (m_action.busy()) {
                    finish(tr("The desktop application chooser became unavailable."));
                }
            }
            ++m_probe;
            if (!owner.isEmpty()) {
                probe();
            }
        });
        probe();
    }

    ~OpenWithPortal() override {
        m_queue.cancelGroup(m_group);
        m_queue.waitGroup(m_group);
        if (!m_requestPath.isEmpty()) {
            auto close = QDBusMessage::createMethodCall(portalService, m_requestPath, requestInterface,
                                                        QStringLiteral("Close"));
            close.setAutoStartService(false);
            m_bus.asyncCall(close);
        }
    }

    void choose(const QString& path, QWindow* window) {
        m_action.m_busy = true;
        emit m_action.busyChanged();

        // Wayland requires an exported surface handle. The portal accepts an empty parent.
        const QString parent = window && QGuiApplication::platformName() == QStringLiteral("xcb")
                                   ? QStringLiteral("x11:%1").arg(window->winId(), 0, 16)
                                   : QString();
        const auto selection = ++m_selection;
        m_queue.submit(m_group, 0, [this, path, parent, selection](std::stop_token stop) {
            QFile file(path);
            QDBusUnixFileDescriptor fd;
            if (!stop.stop_requested() && file.open(QIODevice::ReadOnly)) {
                fd.setFileDescriptor(file.handle());
            }
            QMetaObject::invokeMethod(this, [this, fd, parent, selection] {
                if (m_action.busy() && selection == m_selection) {
                    requestPicker(parent, fd);
                }
            }, Qt::QueuedConnection);
        });
    }

private slots:
    void response(uint result, const QVariantMap&, const QDBusMessage& message) {
        if (message.path() != m_requestPath) {
            return;
        }
        // The response codes are success, user cancellation, and other failure.
        finish(result <= 1 ? QString() : tr("The desktop could not open this file with another application."));
    }

private:
    void probe() {
        auto call = QDBusMessage::createMethodCall(portalService, portalPath,
                                                   QStringLiteral("org.freedesktop.DBus.Properties"),
                                                   QStringLiteral("Get"));
        call << openUri << QStringLiteral("version");
        auto* watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, portalTimeoutMs), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, probe = m_probe] {
            const QDBusPendingReply<QDBusVariant> reply = *watcher;
            watcher->deleteLater();
            if (probe == m_probe) {
                // The portal exports OpenURI when an AppChooser backend is configured.
                // Version 3 introduced the ask option.
                setAvailable(!reply.isError() && reply.value().variant().toUInt() >= 3);
            }
        });
    }

    void setAvailable(bool available) {
        if (m_action.available() != available) {
            m_action.m_available = available;
            emit m_action.availableChanged();
        }
    }

    void requestPicker(const QString& parent, const QDBusUnixFileDescriptor& fd) {
        if (!fd.isValid()) {
            finish(tr("Could not open this file for the application chooser."));
            return;
        }

        // Subscribe before sending OpenFile so a fast portal response cannot be missed.
        const QString token = QStringLiteral("iv_") + QUuid::createUuid().toString(QUuid::Id128);
        QString sender = m_bus.baseService().mid(1);
        sender.replace(u'.', u'_');
        m_requestPath = portalPath + QStringLiteral("/request/") + sender + u'/' + token;
        if (!m_bus.connect(portalService, m_requestPath, requestInterface, QStringLiteral("Response"),
                           this, SLOT(response(uint,QVariantMap,QDBusMessage)))) {
            finish(tr("Could not connect to the desktop application chooser."));
            return;
        }

        auto call = QDBusMessage::createMethodCall(portalService, portalPath, openUri, QStringLiteral("OpenFile"));
        const QVariantMap options{{QStringLiteral("handle_token"), token}, {QStringLiteral("ask"), true}};
        call << parent << QVariant::fromValue(fd) << options;
        auto* watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, portalTimeoutMs), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, request = m_requestPath] {
            const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
            watcher->deleteLater();
            if (request == m_requestPath && (reply.isError() || reply.value().path() != request)) {
                finish(tr("Could not start the desktop application chooser."));
            }
        });
    }

    void finish(const QString& problem) {
        if (!m_requestPath.isEmpty()) {
            m_bus.disconnect(portalService, m_requestPath, requestInterface, QStringLiteral("Response"),
                             this, SLOT(response(uint,QVariantMap,QDBusMessage)));
            m_requestPath.clear();
        }
        m_action.m_busy = false;
        emit m_action.busyChanged();
        if (!problem.isEmpty()) {
            emit m_action.failed(problem);
        }
    }

    OpenWith& m_action;
    QDBusConnection m_bus = QDBusConnection::sessionBus();
    WorkQueue& m_queue = WorkQueue::global();
    WorkQueue::GroupId m_group = m_queue.createGroup();
    unsigned m_probe = 0;
    unsigned m_selection = 0;
    QString m_requestPath;
};

OpenWith::OpenWith(QObject* parent) : QObject(parent), m_portal(new OpenWithPortal(*this)) {}
OpenWith::~OpenWith() { delete m_portal; }

void OpenWith::choose(const QString& path, QWindow* window) {
    if (available() && !busy() && !path.isEmpty()) {
        m_portal->choose(path, window);
    }
}

}  // namespace iv

#include "open_with_linux_xdg.moc"
