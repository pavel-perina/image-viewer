#pragma once

#include <QObject>
#include <QPalette>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <optional>
#include "core/util/palette.h"

class QQmlEngine;
class QJSEngine;

namespace iv {

// The choices a palette is worked out from (core/palette.h), and the colours they give, for
// Theme to bind to. Changing a choice changes every colour bound to it, at once. The roles Qt's
// controls draw with are set as the application's palette, so that every window has them,
// the main one and dialogs alike, without each giving them again. It keeps no settings of its
// own: whoever owns the user's choices sets them here (the program does it from Preferences,
// in bindToPreferences) and saves them.
class ThemePalette : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(double hue READ hue WRITE setHue NOTIFY changed)
    Q_PROPERTY(double accentChroma READ accentChroma WRITE setAccentChroma NOTIFY changed)
    Q_PROPERTY(double surfaceChroma READ surfaceChroma WRITE setSurfaceChroma NOTIFY changed)
    // Every role by name: "window", "accent", ...
    Q_PROPERTY(QVariantMap colours READ colours NOTIFY changed)

public:
    // No default constructor: QML would make one per engine with it, rather than ask create().
    explicit ThemePalette(const PaletteChoices& choices, QObject* parent = nullptr);
    static ThemePalette* instance();
    static ThemePalette* create(QQmlEngine*, QJSEngine*);

    // The choices set, which show unless a preview is on.
    PaletteChoices choices() const { return m_choices; }
    void setChoices(const PaletteChoices& choices);
    // Choices shown instead for a while, as while they are being edited; the choices set stay,
    // and changes to them show again once the preview is cleared.
    void preview(const PaletteChoices& choices);
    void clearPreview();

    double hue() const;
    void setHue(double hue);
    double accentChroma() const;
    void setAccentChroma(double chroma);
    double surfaceChroma() const;
    void setSurfaceChroma(double chroma);
    QVariantMap colours() const { return m_colours; }
    // The palette of Qt's roles (window, base, highlight, ...) from the colours.
    QPalette palette() const;

signals:
    void changed();

private:
    void update();

    PaletteChoices m_choices;
    QVariantMap m_colours;
    std::optional<PaletteChoices> m_preview;
};

}  // namespace iv
