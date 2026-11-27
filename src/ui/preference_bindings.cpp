#include "ui/preference_bindings.h"

#include <QObject>

#include <cstdint>

#include "ui/color_settings.h"
#include "ui/preferences.h"
#include "ui/thumbnail_provider.h"

namespace iv {

void bindToPreferences(Preferences& preferences) {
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
