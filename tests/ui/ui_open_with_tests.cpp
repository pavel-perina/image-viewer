#include "ui_test_support.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>

#include "ui/files/open_with.h"

namespace {

const auto serviceName = QStringLiteral("org.freedesktop.portal.Desktop");
const auto servicePath = QStringLiteral("/org/freedesktop/portal/desktop");

class TestPortal : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.OpenURI")
    Q_PROPERTY(uint version READ version)

public:
    uint apiVersion = 2;
    mutable int probes = 0;
    uint result = 1;
    bool asked = false;
    bool silent = false;
    QByteArray openedBytes;

    uint version() const {
        ++probes;
        return apiVersion;
    }

public slots:
    QDBusObjectPath OpenFile(const QString&, const QDBusUnixFileDescriptor& fd, const QVariantMap& options) {
        asked = options.value(QStringLiteral("ask")).toBool();
        if (silent) {
            setDelayedReply(true);  // and never reply: a portal that hangs
            return {};
        }
        QFile file;
        if (fd.isValid() && file.open(fd.fileDescriptor(), QIODevice::ReadOnly)) {
            openedBytes = file.readAll();
        }

        QString sender = message().service().mid(1);
        sender.replace(u'.', u'_');
        const QString request = servicePath + QStringLiteral("/request/") + sender + u'/' +
                                options.value(QStringLiteral("handle_token")).toString();
        auto response = QDBusMessage::createSignal(request, QStringLiteral("org.freedesktop.portal.Request"),
                                                    QStringLiteral("Response"));
        response << result << QVariantMap{};
        connection().send(response);
        return QDBusObjectPath(request);
    }
};

}  // namespace

// A fake OpenURI service on a private session bus drives the actual menus. Its version says
// whether the chooser is supported, and the bytes read from the passed descriptor identify
// the selected file. Responding before the method returns exercises a fast cancellation.
TEST(OpenWith, UsesThePickerOnlyWhenTheSessionSupportsIt) {
    if (!qEnvironmentVariableIsSet("IV_TEST_PRIVATE_PORTAL_BUS")) {
        GTEST_SKIP() << "Run with CTest to use an isolated D-Bus session.";
    }
    auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("iv-test-portal"));
    TestPortal portal;
    ASSERT_TRUE(bus.registerObject(servicePath, &portal, QDBusConnection::ExportAllContents));
    ASSERT_TRUE(bus.registerService(serviceName));

    MainFixture fixture([](const QTemporaryDir& dir) {
        writeJpeg(dir.filePath(QStringLiteral("a.jpg")));
        JpegOptions other;
        other.width = 127;
        writeJpeg(dir.filePath(QStringLiteral("b.jpg")), other);
        for (const char* name : {"b.rw2", "b.rw2.xmp"}) {
            QFile file(dir.filePath(QString::fromLatin1(name)));
            ASSERT_TRUE(file.open(QIODevice::WriteOnly));
            file.write(name);
        }
    }, QString());
    ASSERT_NE(fixture.window, nullptr);
    ASSERT_NE(fixture.context, nullptr);
    // The file actions' own; each file chooser has another.
    auto* chooser = fixture.window->findChild<iv::OpenWith*>(QStringLiteral("fileOpenWith"));
    ASSERT_NE(chooser, nullptr);
    auto* actions = fixture.find(QStringLiteral("fileActions"));
    ASSERT_NE(actions, nullptr);
    auto* action = actions->property("openWithAction").value<QObject*>();
    ASSERT_NE(action, nullptr);

    const auto checkMenus = [&](bool expected) {
        for (const auto& [menuName, itemName] : {
                 std::pair{"mainFileMenu", "openWithFileItem"},
                 std::pair{"imageContextMenu", "openWithContextItem"}}) {
            auto* menu = fixture.find(QString::fromLatin1(menuName));
            auto* item = fixture.find(QString::fromLatin1(itemName));
            ASSERT_NE(menu, nullptr);
            ASSERT_NE(item, nullptr);
            ASSERT_TRUE(QMetaObject::invokeMethod(menu, "open"));
            ASSERT_TRUE(waitUntil([&] { return menu->property("opened").toBool(); }));
            EXPECT_EQ(item->property("visible").toBool(), expected) << itemName;
            ASSERT_TRUE(QMetaObject::invokeMethod(menu, "close"));
            ASSERT_TRUE(waitUntil([&] { return !menu->property("visible").toBool(); }));
        }
    };
    ASSERT_TRUE(waitUntil([&] { return portal.probes > 0 && fixture.context->fileCount() == 2; }));
    EXPECT_FALSE(chooser->available());
    checkMenus(false);

    ASSERT_TRUE(bus.unregisterService(serviceName));
    portal.apiVersion = 3;
    ASSERT_TRUE(bus.registerService(serviceName));
    ASSERT_TRUE(waitUntil([&] { return chooser->available(); }));
    checkMenus(true);
    fixture.context->clickFile(0);
    fixture.context->clickFile(1, Qt::ControlModifier);
    EXPECT_FALSE(action->property("enabled").toBool());
    fixture.context->clickFile(1);
    ASSERT_TRUE(action->property("enabled").toBool());

    QFile selected(fixture.context->currentPath());
    ASSERT_TRUE(selected.open(QIODevice::ReadOnly));
    const auto expectedBytes = selected.readAll();
    ASSERT_FALSE(expectedBytes.isEmpty());
    QSignalSpy failures(chooser, &iv::OpenWith::failed);
    ASSERT_TRUE(QMetaObject::invokeMethod(action, "trigger"));
    ASSERT_TRUE(waitUntil([&] { return !chooser->busy(); }));
    EXPECT_TRUE(portal.asked);
    EXPECT_EQ(portal.openedBytes, expectedBytes);
    EXPECT_EQ(failures.count(), 0);

    // RAW Only > Open With passes the RAW of the pair, neither its JPEG nor its sidecar.
    ASSERT_TRUE(actions->property("canOpenRawWith").toBool());
    ASSERT_TRUE(QMetaObject::invokeMethod(actions, "openRawWith"));
    ASSERT_TRUE(waitUntil([&] { return !chooser->busy(); }));
    EXPECT_EQ(portal.openedBytes, "b.rw2");
    EXPECT_EQ(failures.count(), 0);

    auto* rotate = fixture.find(QStringLiteral("rotateClockwiseAction"));
    ASSERT_NE(rotate, nullptr);
    ASSERT_TRUE(QMetaObject::invokeMethod(rotate, "trigger"));
    ASSERT_TRUE(waitUntil([&] { return fixture.window->property("edited").toBool(); }));
    portal.asked = false;
    ASSERT_TRUE(QMetaObject::invokeMethod(action, "trigger"));
    auto* unsaved = fixture.find(QStringLiteral("unsavedDialog"));
    ASSERT_NE(unsaved, nullptr);
    ASSERT_TRUE(waitUntil([&] { return unsaved->property("opened").toBool(); }));
    EXPECT_FALSE(chooser->busy());
    EXPECT_FALSE(portal.asked);
    ASSERT_TRUE(QMetaObject::invokeMethod(unsaved, "reject"));
    ASSERT_TRUE(waitUntil([&] { return !unsaved->property("visible").toBool(); }));
    EXPECT_TRUE(fixture.window->property("edited").toBool());

    portal.result = 2;
    ASSERT_TRUE(QMetaObject::invokeMethod(action, "trigger"));
    ASSERT_TRUE(waitUntil([&] { return unsaved->property("opened").toBool(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(unsaved, "discarded"));
    ASSERT_TRUE(waitUntil([&] { return failures.count() == 1; }));
    EXPECT_FALSE(chooser->busy());
    auto* problem = fixture.action(QStringLiteral("openWithProblem"));
    ASSERT_NE(problem, nullptr);
    ASSERT_TRUE(waitUntil([&] { return problem->property("opened").toBool(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(problem, "close"));
    ASSERT_TRUE(waitUntil([&] { return !problem->property("visible").toBool(); }));

    // A portal that takes the call but never answers fails it within a moment, instead of
    // leaving the chooser busy for the 25 seconds D-Bus waits by default.
    portal.silent = true;
    QElapsedTimer hung;
    hung.start();
    chooser->choose(fixture.context->currentPath(), nullptr);
    ASSERT_TRUE(chooser->busy());
    ASSERT_TRUE(waitUntil([&] { return failures.count() == 2; }));
    EXPECT_LT(hung.elapsed(), 5000);
    EXPECT_FALSE(chooser->busy());
    EXPECT_TRUE(chooser->available());
    ASSERT_TRUE(waitUntil([&] { return problem->property("opened").toBool(); }));
    ASSERT_TRUE(QMetaObject::invokeMethod(problem, "close"));
    ASSERT_TRUE(waitUntil([&] { return !problem->property("visible").toBool(); }));

    ASSERT_TRUE(bus.unregisterService(serviceName));
    ASSERT_TRUE(waitUntil([&] { return !chooser->available(); }));
    checkMenus(false);
    bus.unregisterObject(servicePath);
    QDBusConnection::disconnectFromBus(QStringLiteral("iv-test-portal"));
    EXPECT_TRUE(fixture.warnings.isEmpty()) << fixture.warnings.join(u'\n').toStdString();
}

#include "ui_open_with_tests.moc"
