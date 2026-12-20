#include "ui_test_support.h"

#include <QMetaProperty>
#include <limits>
#include <future>

#include "ui/settings/preference_bindings.h"
#include "ui/settings/preferences.h"
#include "kit/look/theme_palette.h"
#include "ui/viewer/color_settings.h"
#include "ui/window/display_output.h"
#include "ui/browse/thumbnail_provider.h"

namespace {
struct Choice {
    const char* property;
    const char* key;
    QVariant initial;
    QVariant changed;
};

const QList<Choice> choices{
    {"hue", "Appearance/hue", 150, 231.0},
    {"accentChroma", "Appearance/accentChroma", 0.075, 0.12},
    {"surfaceChroma", "Appearance/surfaceChroma", 0, 0.02},
    {"interfaceBrightness", "Appearance/interfaceBrightness", 0, -20},
    {"keepAutoContrast", "View/keepAutoContrast", false, true},
    {"showHiddenFolders", "View/showHiddenFolders", false, true},
    {"transparency", "View/transparency", QStringLiteral("dark"), QStringLiteral("light")},
    {"colorManaged", "Color/enabled", true, false},
    {"displayProfile", "Color/displayProfile", QString(), QStringLiteral("/test/display.icc")},
    {"sortKey", "Browser/sortKey", 0, 2},
    {"joinRawAndJpeg", "Browser/joinRawAndJpeg", true, false},
    {"sortDescending", "Browser/sortDescending", false, true},
    {"askBeforeEditing", "FileOperations/askBeforeEditing", true, false},
    {"trimEdges", "FileOperations/trimEdges", false, true},
    {"trashAfterJxl", "FileOperations/trashAfterJxl", false, true},
    {"keepOriginals", "FileOperations/keepOriginals", true, false},
    {"confirmExit", "Behaviour/confirmExit", false, true},
    {"panelPinned", "InfoPanel/panelPinned", false, true},
    {"panelAnimated", "InfoPanel/panelAnimated", true, false},
    {"histogramLogScale", "InfoPanel/logScale", false, true},
    {"histogramFitRange", "InfoPanel/fitRange", false, true},
    {"thumbnailCacheMiB", "Thumbnails/cacheMiB", 512, 128},
    {"thumbnailSize", "Thumbnails/imageSize", QSize(160, 160), QSize(320, 320)},
    {"outputBits", "View/outputBits", 8, 10},
};
}

// Why: centralizing preferences must not rename existing keys, change defaults, or
// consume remembered state. Input: an isolated INI file; the truth is the previous
// keys/defaults and the same values read by a new object after the writer is destroyed.
TEST(Preferences, DefaultsAndPersistenceKeepExistingKeysAndRememberedState) {
    QTemporaryDir dir;
    const QString file = dir.filePath("settings.ini");
    {
        QSettings store(file, QSettings::IniFormat);
        store.setValue("Crop/ratioName", "16:9");
        store.setValue("Resize/keepRatio", false);
        store.setValue("FileOperations/recentFolders", QStringList{"/test/recent"});
    }
    {
        iv::Preferences preferences(file);
        for (const Choice& choice : choices) {
            SCOPED_TRACE(choice.property);
            EXPECT_EQ(preferences.property(choice.property), choice.initial);
            EXPECT_TRUE(preferences.setProperty(choice.property, choice.changed));
            EXPECT_EQ(preferences.property(choice.property), choice.changed);
        }
    }
    iv::Preferences reloaded(file);
    QSettings stored(file, QSettings::IniFormat);
    for (const Choice& choice : choices) {
        SCOPED_TRACE(choice.property);
        EXPECT_EQ(reloaded.property(choice.property), choice.changed);
        EXPECT_EQ(stored.value(choice.key), choice.changed);
    }
    EXPECT_EQ(stored.value("Crop/ratioName").toString(), "16:9");
    EXPECT_FALSE(stored.value("Resize/keepRatio").toBool());
    EXPECT_EQ(stored.value("FileOperations/recentFolders").toStringList(), QStringList{"/test/recent"});
}

// Why: installations already have these keys before any Preferences object exists.
// Inputs: non-default values written directly; the first reader must use them without
// migration or writing unrelated defaults back into the file.
TEST(Preferences, ExistingStoredChoicesAreReadWithoutMigration) {
    QTemporaryDir dir;
    const QString file = dir.filePath("settings.ini");
    {
        QSettings store(file, QSettings::IniFormat);
        for (const Choice& choice : choices) store.setValue(choice.key, choice.changed);
    }
    iv::Preferences preferences(file);
    for (const Choice& choice : choices) EXPECT_EQ(preferences.property(choice.property), choice.changed) << choice.property;
}

// Why: UI bindings need one notification per real change, and invalid input must not
// poison persisted settings. Bounds are part of the public preferences interface.
TEST(Preferences, InvalidValuesAndUnchangedWritesDoNotPublishOrPersist) {
    QTemporaryDir dir;
    const QString file = dir.filePath("settings.ini");
    iv::Preferences preferences(file);
    const QList<std::pair<const char*, QVariant>> invalid{
        {"hue", -1.0}, {"hue", 361.0}, {"hue", std::numeric_limits<double>::quiet_NaN()},
        {"accentChroma", -0.1}, {"surfaceChroma", std::numeric_limits<double>::infinity()},
        {"interfaceBrightness", -21}, {"interfaceBrightness", 61},
        {"transparency", QStringLiteral("unknown")}, {"sortKey", -1}, {"sortKey", 4},
        {"thumbnailCacheMiB", 0}, {"thumbnailCacheMiB", 65537}, {"outputBits", 9},
        {"thumbnailSize", QSize(0, 120)}, {"thumbnailSize", QSize(400, -1)}, {"thumbnailSize", QSize(4096, 300)}
    };
    for (const auto& [name, value] : invalid) {
        const QMetaProperty property = preferences.metaObject()->property(preferences.metaObject()->indexOfProperty(name));
        QSignalSpy spy(&preferences, property.notifySignal());
        const QVariant before = preferences.property(name);
        preferences.setProperty(name, value);
        EXPECT_EQ(preferences.property(name), before) << name;
        EXPECT_TRUE(spy.isEmpty()) << name;
    }
    EXPECT_TRUE(QSettings(file, QSettings::IniFormat).allKeys().isEmpty());
    QSignalSpy hidden(&preferences, &iv::Preferences::showHiddenFoldersChanged);
    QSignalSpy hue(&preferences, &iv::Preferences::hueChanged);
    preferences.setShowHiddenFolders(true);
    preferences.setShowHiddenFolders(true);
    EXPECT_EQ(hidden.count(), 1);
    EXPECT_TRUE(hue.isEmpty());
}

// Why: malformed stored values must not reach rendering or cache arithmetic.
// Reading falls back to defaults without silently rewriting the user's file.
TEST(Preferences, InvalidStoredChoicesUseDefaultsWithoutRewritingThem) {
    QTemporaryDir dir;
    const QString file = dir.filePath("settings.ini");
    {
        QSettings stored(file, QSettings::IniFormat);
        stored.setValue("Appearance/hue", -10);
        stored.setValue("Thumbnails/cacheMiB", -1);
        stored.setValue("View/transparency", "unknown");
        stored.setValue("View/outputBits", 12);
    }
    iv::Preferences preferences(file);
    EXPECT_EQ(preferences.hue(), 150);
    EXPECT_EQ(preferences.thumbnailCacheMiB(), 512);
    EXPECT_EQ(preferences.transparency(), "dark");
    EXPECT_EQ(preferences.outputBits(), 8);
    EXPECT_EQ(QSettings(file, QSettings::IniFormat).value("Appearance/hue").toInt(), -10);
}

// Why: two QML engines/windows must see the same preference owner, rather than two
// independent Settings copies; and the program feeds the thumbnail cache's budget from it
// (bindToPreferences, set up by the test runner as by main).
TEST(Preferences, QmlEnginesShareOneOwnerAndTheCacheBudgetFollows) {
    QQmlEngine first;
    QQmlEngine second;
    auto* a = first.singletonInstance<iv::Preferences*>("ImageViewer", "Preferences");
    auto* b = second.singletonInstance<iv::Preferences*>("ImageViewer", "Preferences");
    ASSERT_NE(a, nullptr);
    EXPECT_EQ(a, b);
    EXPECT_EQ(a, iv::Preferences::instance());
    const int original = a->thumbnailCacheMiB();
    a->setThumbnailCacheMiB(64);
    EXPECT_EQ(b->thumbnailCacheMiB(), 64);
    EXPECT_EQ(iv::ThumbnailProvider::cacheBudget(), 64ull * 1024 * 1024);
    a->setThumbnailCacheMiB(original);
    EXPECT_EQ(iv::ThumbnailProvider::cacheBudget(), static_cast<std::uint64_t>(original) * 1024 * 1024);
}

// Why: the thumbnail cache may be reused without this program's preferences, so its budget is
// set on it directly, and workers, which open and trim the cache, must see what was set.
TEST(ThumbnailProvider, WorkersSeeTheCacheBudgetSet) {
    const std::uint64_t original = iv::ThumbnailProvider::cacheBudget();
    iv::ThumbnailProvider::setCacheBudget(32ull * 1024 * 1024);
    EXPECT_EQ(std::async(std::launch::async, [] { return iv::ThumbnailProvider::cacheBudget(); }).get(),
              32ull * 1024 * 1024);
    iv::ThumbnailProvider::setCacheBudget(original);
}

// Why: the palette may be reused without this program's preferences (it goes in the kit), so
// it works by its own setters and saves nothing; and the program feeds it from Preferences,
// the one saved owner, in both directions of a change of theirs. Input: isolated preferences
// and two palettes bound to them. Source of truth: the palettes' choices and colours, and the
// settings file.
TEST(Preferences, ThemePalettesFollowThePreferencesAndSaveNothing) {
    QTemporaryDir dir;
    const QString file = dir.filePath("settings.ini");
    {
        iv::Preferences preferences(file);
        iv::ThemePalette first{iv::PaletteChoices{}};
        iv::ThemePalette second{iv::PaletteChoices{}};
        iv::bindThemeToPreferences(first, preferences);
        iv::bindThemeToPreferences(second, preferences);
        const auto before = first.colours();
        preferences.setHue(250);
        EXPECT_EQ(first.hue(), 250);
        EXPECT_EQ(second.colours(), first.colours());
        EXPECT_NE(first.colours(), before);
        // Set on one palette alone: it changes, and nothing else does.
        second.setSurfaceChroma(0.02);
        EXPECT_EQ(second.surfaceChroma(), 0.02);
        EXPECT_EQ(preferences.surfaceChroma(), 0);
        EXPECT_NE(first.colours(), second.colours());
        // A change of the preferences shows on both again.
        preferences.setSurfaceChroma(0.01);
        EXPECT_EQ(first.colours(), second.colours());
    }
    iv::Preferences reloaded(file);
    EXPECT_EQ(reloaded.hue(), 250);
    EXPECT_EQ(reloaded.surfaceChroma(), 0.01);
    // Isolated palettes also set Qt's application palette; give it the real one back.
    QGuiApplication::setPalette(iv::ThemePalette::instance()->palette());
}

// Why: the Settings dialog previews a palette while it is edited (AppearanceDraft), and the
// palette must show the saved choices again afterwards, including any that changed meanwhile
// (another window may save them). Input: a preview, a change of the preferences under it, then
// the preview cleared. Source of truth: the palette's choices.
TEST(Preferences, ThemePreviewEndsOnTheLatestSavedChoices) {
    QTemporaryDir dir;
    iv::Preferences preferences(dir.filePath("settings.ini"));
    iv::ThemePalette theme{iv::PaletteChoices{}};
    iv::bindThemeToPreferences(theme, preferences);
    theme.preview({.hue = 40, .accentChroma = 0.1, .surfaceChroma = 0.02});
    EXPECT_EQ(theme.hue(), 40);
    preferences.setHue(230);
    EXPECT_EQ(theme.hue(), 40) << "the preview stays while it is on";
    theme.clearPreview();
    EXPECT_EQ(theme.hue(), 230);
    EXPECT_EQ(theme.surfaceChroma(), preferences.surfaceChroma());
    QGuiApplication::setPalette(iv::ThemePalette::instance()->palette());
}

// Why: the colour target may be reused without this program's preferences, so it must work
// by its own setters alone and save nothing. Inputs: on/off and a valid, then a missing,
// display profile. Source of truth: target(), generation() and changed.
TEST(ColorSettings, ChangesByItsOwnSettersAndSavesNothing) {
    const ColorSettingsGuard guard;
    auto* preferences = iv::Preferences::instance();
    auto* color = iv::ColorSettings::instance();
    int changes = 0;
    const QMetaObject::Connection counting = QObject::connect(color, &iv::ColorSettings::changed, [&] { ++changes; });
    const int generation = iv::ColorSettings::generation();
    color->setEnabled(false);
    EXPECT_FALSE(iv::ColorSettings::target().enabled);
    EXPECT_TRUE(preferences->colorManaged());
    EXPECT_GT(iv::ColorSettings::generation(), generation);
    EXPECT_EQ(changes, 1);
    color->setEnabled(false);
    EXPECT_EQ(changes, 1);  // no change, no signal
    QTemporaryDir dir;
    const QString profile = dir.filePath("display.icc");
    iv::test::writeFile(QFileInfo(profile).filesystemFilePath(), iv::adobeRgbProfile());
    EXPECT_TRUE(color->useDisplayProfile(QUrl::fromLocalFile(profile)).isEmpty());
    EXPECT_EQ(color->displayProfileName(), "Adobe RGB (1998)");
    EXPECT_TRUE(preferences->displayProfile().isEmpty());
    // A file that cannot be used is refused and leaves the profile in use.
    EXPECT_FALSE(color->useDisplayProfile(QUrl::fromLocalFile(dir.filePath("missing.icc"))).isEmpty());
    EXPECT_TRUE(color->hasDisplayProfile());
    QObject::disconnect(counting);
}

// Why: Preferences is the one saved owner of colour management, and the program feeds the
// colour target from it (bindToPreferences, set up by the test runner as by main). Inputs:
// the preferences changed; source of truth: the target follows, and a profile path that
// cannot be read gives sRGB rather than a stale profile.
TEST(Preferences, ColorTargetFollowsThePreferences) {
    const ColorSettingsGuard guard;
    auto* preferences = iv::Preferences::instance();
    auto* color = iv::ColorSettings::instance();
    preferences->setColorManaged(false);
    EXPECT_FALSE(iv::ColorSettings::target().enabled);
    preferences->setColorManaged(true);
    EXPECT_TRUE(iv::ColorSettings::target().enabled);
    QTemporaryDir dir;
    const QString profile = dir.filePath("display.icc");
    iv::test::writeFile(QFileInfo(profile).filesystemFilePath(), iv::adobeRgbProfile());
    preferences->setDisplayProfile(profile);
    EXPECT_EQ(color->displayProfileName(), "Adobe RGB (1998)");
    preferences->setDisplayProfile(dir.filePath("missing.icc"));
    EXPECT_FALSE(color->hasDisplayProfile());
    EXPECT_EQ(color->displayProfileName(), "sRGB");
    preferences->setDisplayProfile({});
    EXPECT_FALSE(color->hasDisplayProfile());
}

// Why: a preferred sort is a default for a new browser, not a command to overwrite
// every existing view. Changing that preference leaves both live contexts independent.
TEST(Preferences, DefaultSortDoesNotOverwriteExistingBrowserContexts) {
    auto* preferences = iv::Preferences::instance();
    const int original = preferences->sortKey();
    MainFixture first(1);
    ASSERT_NE(first.window, nullptr);
    first.context->setSortKey(iv::BrowseContext::SortBySize);
    preferences->setSortKey(iv::BrowseContext::SortByDate);
    MainFixture second(1);
    ASSERT_NE(second.window, nullptr);
    EXPECT_EQ(first.context->sortKey(), iv::BrowseContext::SortBySize);
    EXPECT_EQ(second.context->sortKey(), iv::BrowseContext::SortByDate);
    preferences->setSortKey(iv::BrowseContext::SortByType);
    EXPECT_EQ(first.context->sortKey(), iv::BrowseContext::SortBySize);
    EXPECT_EQ(second.context->sortKey(), iv::BrowseContext::SortByDate);
    preferences->setSortKey(original);
}

// Why: output depth is a startup request, not proof of hardware support. The stored
// request must be available before windows are created, without changing actual output.
TEST(Preferences, RequestedOutputDepthIsSeparateFromTheActualOutput) {
    auto* preferences = iv::Preferences::instance();
    const int original = preferences->outputBits();
    preferences->setOutputBits(10);
    EXPECT_EQ(iv::Preferences::savedOutputBits(), 10);
    iv::DisplayOutput output;
    EXPECT_EQ(output.bits(), 8) << "no window has reported a ten-bit buffer";
    preferences->setOutputBits(original);
}
