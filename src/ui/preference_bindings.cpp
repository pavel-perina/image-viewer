#include "ui/preference_bindings.h"

#include <QObject>

#include "ui/color_settings.h"
#include "ui/preferences.h"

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
}

}  // namespace iv
