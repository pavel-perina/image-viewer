#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QStringList>
#include <QtQml/QQmlExtensionPlugin>

#include "build_info.h"
#include "ui/window/app_info.h"
#include "ui/window/display_output.h"
#include "ui/window/program_font.h"
#include "ui/settings/preference_bindings.h"
#include "ui/settings/preferences.h"
#include "ui/settings/retired_settings.h"
#include "ui/browse/thumbnail_provider.h"

Q_IMPORT_QML_PLUGIN(ImageViewerPlugin)
Q_IMPORT_QML_PLUGIN(ImageViewerStylePlugin)
Q_IMPORT_QML_PLUGIN(ImageViewerKitPlugin)

int main(int argc, char* argv[]) {
    QCoreApplication::setApplicationName(QStringLiteral("Image Viewer"));
    QCoreApplication::setOrganizationName(QStringLiteral("ImageViewer"));  // where settings are stored
    iv::requestOutputBits();  // names are set for preferences; still before the application
    QGuiApplication app(argc, argv);
#ifndef Q_OS_WIN
    // The installed desktop entry's name, by which Wayland desktops find its icon and name and
    // the desktop portal knows the program; only when installed, as the portal warns of a name
    // with no entry. And the icon itself, for the rest. Windows takes it from the program file.
    QGuiApplication::setDesktopFileName(iv::AppInfo::installedDesktopEntry());
    QGuiApplication::setWindowIcon(iv::AppInfo::programIcon());
#endif
    QCoreApplication::setApplicationVersion(QStringLiteral(IV_BUILD_COMMIT ", built " IV_BUILD_TIME));
    // Our own style (src/ui/controls), which takes from Fusion what it does not redo, unless
    // another is asked for, to compare: QT_QUICK_CONTROLS_STYLE=Fusion, for one.
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        QQuickStyle::setStyle(QStringLiteral("ImageViewerStyle"));
    }

    iv::useProgramFont();  // at the size the system asks for

    iv::bindToPreferences(*iv::Preferences::instance());  // before anything is decoded, and after the settings have a home
    {
        QSettings settings;
        iv::forgetRetiredSettings(settings);
    }

    const QStringList arguments = QCoreApplication::arguments();

    QQmlApplicationEngine engine;
    engine.addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
    engine.setInitialProperties({{QStringLiteral("initialPath"), arguments.value(1, QDir::homePath())}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("ImageViewer", "Main");
    return QCoreApplication::exec();
}
