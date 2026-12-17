#include "ui/settings/preference_bindings.h"

#include <QObject>

#include <cstdint>

#include "ui/viewer/color_settings.h"
#include "ui/settings/preferences.h"
#include "kit/look/theme_palette.h"
#include "ui/browse/thumbnail_provider.h"

namespace iv {

void bindThemeToPreferences(ThemePalette& theme, Preferences& preferences) {
    const auto feed = [&preferences, &theme] {
        theme.setChoices({.hue = preferences.hue(), .accentChroma = preferences.accentChroma(),
                          .surfaceChroma = preferences.surfaceChroma(), .interfaceBrightness = preferences.interfaceBrightness()});
    };
    QObject::connect(&preferences, &Preferences::hueChanged, &theme, feed);
    QObject::connect(&preferences, &Preferences::accentChromaChanged, &theme, feed);
    QObject::connect(&preferences, &Preferences::surfaceChromaChanged, &theme, feed);
    QObject::connect(&preferences, &Preferences::interfaceBrightnessChanged, &theme, feed);
    feed();
}

void bindToPreferences(Preferences& preferences) {
    bindThemeToPreferences(*ThemePalette::instance(), preferences);

    auto* color = ColorSettings::instance();
    const auto feedColor = [&preferences, color] {
        color->setEnabled(preferences.colorManaged());
        color->setDisplayProfilePath(preferences.displayProfile());
    };
    QObject::connect(&preferences, &Preferences::colorManagedChanged, color, feedColor);
    QObject::connect(&preferences, &Preferences::displayProfileChanged, color, feedColor);
    feedColor();

    // The cache takes it on its next use, on a worker; the Settings dialog measures it again.
    const auto feedThumbnailBudget = [&preferences] {
        ThumbnailProvider::setCacheBudget(static_cast<std::uint64_t>(preferences.thumbnailCacheMiB()) * 1024 * 1024);
    };
    QObject::connect(&preferences, &Preferences::thumbnailCacheMiBChanged, &preferences, feedThumbnailBudget);
    feedThumbnailBudget();
}

}  // namespace iv
