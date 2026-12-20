#include "ui/settings/preferences.h"

#include <QCoreApplication>
#include <QJSEngine>
#include <QSettings>

#include <cmath>
#include <utility>

namespace iv {

namespace {
}

struct Preferences::Impl {
    std::unique_ptr<QSettings> settings;
    double hue = 150;
    double accentChroma = 0.075;
    double surfaceChroma = 0;
    int interfaceBrightness = 0;
    bool keepAutoContrast = false;
    bool showHiddenFolders = false;
    QString transparency = QStringLiteral("dark");
    QString escapeAction = QStringLiteral("auto");
    bool colorManaged = true;
    QString displayProfile = QString();
    QString colorTablesFolder = QString();
    int sortKey = 0;
    bool joinRawAndJpeg = true;
    bool sortDescending = false;
    bool askBeforeEditing = true;
    bool trimEdges = false;
    bool trashAfterJxl = false;
    bool keepOriginals = true;
    bool confirmExit = false;
    bool panelPinned = false;
    bool panelAnimated = true;
    bool histogramLogScale = false;
    bool histogramFitRange = false;
    int thumbnailCacheMiB = 512;
    QSize thumbnailSize{160, 160};
    int outputBits = 8;
};

Preferences::Preferences(QObject* parent) : Preferences(std::make_unique<QSettings>(), parent) {}

Preferences::Preferences(const QString& file, QObject* parent)
    : Preferences(std::make_unique<QSettings>(file, QSettings::IniFormat), parent) {}

Preferences::Preferences(std::unique_ptr<QSettings> settings, QObject* parent)
    : QObject(parent), m_impl(std::make_unique<Impl>()) {
    m_impl->settings = std::move(settings);
    {
        const double value = m_impl->settings->value(QStringLiteral("Appearance/hue"), 150).toDouble();
        if (validHue(value)) m_impl->hue = value;
    }
    {
        const double value = m_impl->settings->value(QStringLiteral("Appearance/accentChroma"), 0.075).toDouble();
        if (validChroma(value)) m_impl->accentChroma = value;
    }
    {
        const double value = m_impl->settings->value(QStringLiteral("Appearance/surfaceChroma"), 0).toDouble();
        if (validChroma(value)) m_impl->surfaceChroma = value;
    }
    {
        const int value = m_impl->settings->value(QStringLiteral("Appearance/interfaceBrightness"), 0).toInt();
        if (validBrightness(value)) m_impl->interfaceBrightness = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("View/keepAutoContrast"), false).toBool();
        m_impl->keepAutoContrast = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("View/showHiddenFolders"), false).toBool();
        m_impl->showHiddenFolders = value;
    }
    {
        const QString value = m_impl->settings->value(QStringLiteral("View/transparency"), QStringLiteral("dark")).toString();
        if (validTransparency(value)) m_impl->transparency = value;
    }
    {
        const QString value = m_impl->settings->value(QStringLiteral("Behaviour/escape"), QStringLiteral("auto")).toString();
        if (validEscapeAction(value)) m_impl->escapeAction = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("Color/enabled"), true).toBool();
        m_impl->colorManaged = value;
    }
    {
        const QString value = m_impl->settings->value(QStringLiteral("Color/displayProfile"), QString()).toString();
        m_impl->displayProfile = value;
    }
    m_impl->colorTablesFolder = m_impl->settings->value(QStringLiteral("Color/tablesFolder"), QString()).toString();
    {
        const int value = m_impl->settings->value(QStringLiteral("Browser/sortKey"), 0).toInt();
        if (value >= 0 && value <= 4) m_impl->sortKey = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("Browser/joinRawAndJpeg"), true).toBool();
        m_impl->joinRawAndJpeg = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("Browser/sortDescending"), false).toBool();
        m_impl->sortDescending = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("FileOperations/askBeforeEditing"), true).toBool();
        m_impl->askBeforeEditing = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("FileOperations/trimEdges"), false).toBool();
        m_impl->trimEdges = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("FileOperations/trashAfterJxl"), false).toBool();
        m_impl->trashAfterJxl = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("FileOperations/keepOriginals"), true).toBool();
        m_impl->keepOriginals = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("Behaviour/confirmExit"), false).toBool();
        m_impl->confirmExit = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("InfoPanel/panelPinned"), false).toBool();
        m_impl->panelPinned = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("InfoPanel/panelAnimated"), true).toBool();
        m_impl->panelAnimated = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("InfoPanel/logScale"), false).toBool();
        m_impl->histogramLogScale = value;
    }
    {
        const bool value = m_impl->settings->value(QStringLiteral("InfoPanel/fitRange"), false).toBool();
        m_impl->histogramFitRange = value;
    }
    {
        const int value = m_impl->settings->value(QStringLiteral("Thumbnails/cacheMiB"), 512).toInt();
        if (validCacheMiB(value)) m_impl->thumbnailCacheMiB = value;
    }
    {
        const QSize value = m_impl->settings->value(QStringLiteral("Thumbnails/imageSize"), QSize(160, 160)).toSize();
        if (validThumbnailSize(value)) m_impl->thumbnailSize = value;
    }
    {
        const int value = m_impl->settings->value(QStringLiteral("View/outputBits"), 8).toInt();
        if (validOutputBits(value)) m_impl->outputBits = value;
    }
}

Preferences::~Preferences() = default;

bool Preferences::validHue(double value) { return std::isfinite(value) && value >= 0 && value <= 360; }
bool Preferences::validChroma(double value) { return std::isfinite(value) && value >= 0 && value <= 0.4; }
bool Preferences::validThumbnailSize(QSize value) {
    return value.width() >= 32 && value.width() <= 2048 && value.height() >= 32 && value.height() <= 2048;
}
bool Preferences::validCacheMiB(int value) { return value >= 1 && value <= 65536; }
bool Preferences::validOutputBits(int value) { return value == 8 || value == 10; }
bool Preferences::validTransparency(const QString& value) { return value == "dark" || value == "light" || value == "plain"; }
bool Preferences::validEscapeAction(const QString& value) { return value == "auto" || value == "browser" || value == "close"; }

bool Preferences::escapeCloses(bool startedOnFile, bool browserShown) const {
    if (m_impl->escapeAction == QLatin1String("close")) return true;
    if (m_impl->escapeAction == QLatin1String("browser")) return false;
    // Opened from a file manager to look at a picture: Esc goes back to where that was. Once the
    // browser has been shown, the program is being browsed, and Esc returns to it.
    return startedOnFile && !browserShown;
}

Preferences* Preferences::instance() {
    static Preferences* const preferences = [] {
        auto* result = new Preferences(QCoreApplication::instance());
        return result;
    }();
    return preferences;
}

Preferences* Preferences::create(QQmlEngine*, QJSEngine*) {
    auto* result = instance();
    QJSEngine::setObjectOwnership(result, QJSEngine::CppOwnership);
    return result;
}

int Preferences::savedOutputBits() {
    const int value = QSettings().value(QStringLiteral("View/outputBits"), 8).toInt();
    return value == 10 ? 10 : 8;
}

double Preferences::hue() const { return m_impl->hue; }

void Preferences::setHue(double value) {
    if (!validHue(value)) return;
    if (m_impl->hue == value) return;
    m_impl->hue = value;
    m_impl->settings->setValue(QStringLiteral("Appearance/hue"), value);
    emit hueChanged();
}

double Preferences::accentChroma() const { return m_impl->accentChroma; }

void Preferences::setAccentChroma(double value) {
    if (!validChroma(value)) return;
    if (m_impl->accentChroma == value) return;
    m_impl->accentChroma = value;
    m_impl->settings->setValue(QStringLiteral("Appearance/accentChroma"), value);
    emit accentChromaChanged();
}

double Preferences::surfaceChroma() const { return m_impl->surfaceChroma; }

void Preferences::setSurfaceChroma(double value) {
    if (!validChroma(value)) return;
    if (m_impl->surfaceChroma == value) return;
    m_impl->surfaceChroma = value;
    m_impl->settings->setValue(QStringLiteral("Appearance/surfaceChroma"), value);
    emit surfaceChromaChanged();
}

int Preferences::interfaceBrightness() const { return m_impl->interfaceBrightness; }

void Preferences::setInterfaceBrightness(int value) {
    if (!validBrightness(value) || m_impl->interfaceBrightness == value) return;
    m_impl->interfaceBrightness = value;
    m_impl->settings->setValue(QStringLiteral("Appearance/interfaceBrightness"), value);
    emit interfaceBrightnessChanged();
}

bool Preferences::keepAutoContrast() const { return m_impl->keepAutoContrast; }

void Preferences::setKeepAutoContrast(bool value) {
    if (m_impl->keepAutoContrast == value) return;
    m_impl->keepAutoContrast = value;
    m_impl->settings->setValue(QStringLiteral("View/keepAutoContrast"), value);
    emit keepAutoContrastChanged();
}

bool Preferences::showHiddenFolders() const { return m_impl->showHiddenFolders; }

void Preferences::setShowHiddenFolders(bool value) {
    if (m_impl->showHiddenFolders == value) return;
    m_impl->showHiddenFolders = value;
    m_impl->settings->setValue(QStringLiteral("View/showHiddenFolders"), value);
    emit showHiddenFoldersChanged();
}

QString Preferences::transparency() const { return m_impl->transparency; }

void Preferences::setTransparency(QString value) {
    if (!validTransparency(value)) return;
    if (m_impl->transparency == value) return;
    m_impl->transparency = value;
    m_impl->settings->setValue(QStringLiteral("View/transparency"), value);
    emit transparencyChanged();
}

QString Preferences::escapeAction() const { return m_impl->escapeAction; }

void Preferences::setEscapeAction(QString value) {
    if (!validEscapeAction(value) || m_impl->escapeAction == value) return;
    m_impl->escapeAction = value;
    m_impl->settings->setValue(QStringLiteral("Behaviour/escape"), value);
    emit escapeActionChanged();
}

bool Preferences::colorManaged() const { return m_impl->colorManaged; }

void Preferences::setColorManaged(bool value) {
    if (m_impl->colorManaged == value) return;
    m_impl->colorManaged = value;
    m_impl->settings->setValue(QStringLiteral("Color/enabled"), value);
    emit colorManagedChanged();
}

QString Preferences::displayProfile() const { return m_impl->displayProfile; }

void Preferences::setDisplayProfile(QString value) {
    if (m_impl->displayProfile == value) return;
    m_impl->displayProfile = value;
    m_impl->settings->setValue(QStringLiteral("Color/displayProfile"), value);
    emit displayProfileChanged();
}

QString Preferences::colorTablesFolder() const { return m_impl->colorTablesFolder; }

void Preferences::setColorTablesFolder(QString value) {
    if (m_impl->colorTablesFolder == value) return;
    m_impl->colorTablesFolder = value;
    m_impl->settings->setValue(QStringLiteral("Color/tablesFolder"), value);
    emit colorTablesFolderChanged();
}

int Preferences::sortKey() const { return m_impl->sortKey; }

void Preferences::setSortKey(int value) {
    if (!(value >= 0 && value <= 3)) return;
    if (m_impl->sortKey == value) return;
    m_impl->sortKey = value;
    m_impl->settings->setValue(QStringLiteral("Browser/sortKey"), value);
    emit sortKeyChanged();
}

bool Preferences::joinRawAndJpeg() const { return m_impl->joinRawAndJpeg; }

void Preferences::setJoinRawAndJpeg(bool value) {
    if (m_impl->joinRawAndJpeg == value) return;
    m_impl->joinRawAndJpeg = value;
    m_impl->settings->setValue(QStringLiteral("Browser/joinRawAndJpeg"), value);
    emit joinRawAndJpegChanged();
}

bool Preferences::sortDescending() const { return m_impl->sortDescending; }

void Preferences::setSortDescending(bool value) {
    if (m_impl->sortDescending == value) return;
    m_impl->sortDescending = value;
    m_impl->settings->setValue(QStringLiteral("Browser/sortDescending"), value);
    emit sortDescendingChanged();
}

bool Preferences::askBeforeEditing() const { return m_impl->askBeforeEditing; }

void Preferences::setAskBeforeEditing(bool value) {
    if (m_impl->askBeforeEditing == value) return;
    m_impl->askBeforeEditing = value;
    m_impl->settings->setValue(QStringLiteral("FileOperations/askBeforeEditing"), value);
    emit askBeforeEditingChanged();
}

bool Preferences::trimEdges() const { return m_impl->trimEdges; }

void Preferences::setTrimEdges(bool value) {
    if (m_impl->trimEdges == value) return;
    m_impl->trimEdges = value;
    m_impl->settings->setValue(QStringLiteral("FileOperations/trimEdges"), value);
    emit trimEdgesChanged();
}

bool Preferences::trashAfterJxl() const { return m_impl->trashAfterJxl; }

void Preferences::setTrashAfterJxl(bool value) {
    if (m_impl->trashAfterJxl == value) return;
    m_impl->trashAfterJxl = value;
    m_impl->settings->setValue(QStringLiteral("FileOperations/trashAfterJxl"), value);
    emit trashAfterJxlChanged();
}

bool Preferences::keepOriginals() const { return m_impl->keepOriginals; }

void Preferences::setKeepOriginals(bool value) {
    if (m_impl->keepOriginals == value) return;
    m_impl->keepOriginals = value;
    m_impl->settings->setValue(QStringLiteral("FileOperations/keepOriginals"), value);
    emit keepOriginalsChanged();
}

bool Preferences::confirmExit() const { return m_impl->confirmExit; }

void Preferences::setConfirmExit(bool value) {
    if (m_impl->confirmExit == value) return;
    m_impl->confirmExit = value;
    m_impl->settings->setValue(QStringLiteral("Behaviour/confirmExit"), value);
    emit confirmExitChanged();
}

bool Preferences::panelPinned() const { return m_impl->panelPinned; }

void Preferences::setPanelPinned(bool value) {
    if (m_impl->panelPinned == value) return;
    m_impl->panelPinned = value;
    m_impl->settings->setValue(QStringLiteral("InfoPanel/panelPinned"), value);
    emit panelPinnedChanged();
}

bool Preferences::panelAnimated() const { return m_impl->panelAnimated; }

void Preferences::setPanelAnimated(bool value) {
    if (m_impl->panelAnimated == value) return;
    m_impl->panelAnimated = value;
    m_impl->settings->setValue(QStringLiteral("InfoPanel/panelAnimated"), value);
    emit panelAnimatedChanged();
}

bool Preferences::histogramLogScale() const { return m_impl->histogramLogScale; }

void Preferences::setHistogramLogScale(bool value) {
    if (m_impl->histogramLogScale == value) return;
    m_impl->histogramLogScale = value;
    m_impl->settings->setValue(QStringLiteral("InfoPanel/logScale"), value);
    emit histogramLogScaleChanged();
}

bool Preferences::histogramFitRange() const { return m_impl->histogramFitRange; }

void Preferences::setHistogramFitRange(bool value) {
    if (m_impl->histogramFitRange == value) return;
    m_impl->histogramFitRange = value;
    m_impl->settings->setValue(QStringLiteral("InfoPanel/fitRange"), value);
    emit histogramFitRangeChanged();
}

int Preferences::thumbnailCacheMiB() const { return m_impl->thumbnailCacheMiB; }

void Preferences::setThumbnailCacheMiB(int value) {
    if (!validCacheMiB(value)) return;
    if (m_impl->thumbnailCacheMiB == value) return;
    m_impl->thumbnailCacheMiB = value;
    m_impl->settings->setValue(QStringLiteral("Thumbnails/cacheMiB"), value);
    emit thumbnailCacheMiBChanged();
}

QSize Preferences::thumbnailSize() const { return m_impl->thumbnailSize; }
void Preferences::setThumbnailSize(QSize value) {
    if (!validThumbnailSize(value) || value == m_impl->thumbnailSize) return;
    m_impl->thumbnailSize = value;
    m_impl->settings->setValue(QStringLiteral("Thumbnails/imageSize"), value);
    emit thumbnailSizeChanged();
}

int Preferences::outputBits() const { return m_impl->outputBits; }

void Preferences::setOutputBits(int value) {
    if (!validOutputBits(value)) return;
    if (m_impl->outputBits == value) return;
    m_impl->outputBits = value;
    m_impl->settings->setValue(QStringLiteral("View/outputBits"), value);
    emit outputBitsChanged();
}

}  // namespace iv
