#include "kit/look/theme_palette.h"

#include <QColor>
#include <QGuiApplication>
#include <QJSEngine>

#include "core/util/palette.h"

namespace iv {

ThemePalette* ThemePalette::instance() {
    static auto* theme = new ThemePalette(PaletteChoices{}, QCoreApplication::instance());
    return theme;
}

ThemePalette* ThemePalette::create(QQmlEngine*, QJSEngine*) {
    auto* theme = instance();
    QJSEngine::setObjectOwnership(theme, QJSEngine::CppOwnership);
    return theme;
}

void ThemePalette::preview(const PaletteChoices& choices) {
    m_preview = choices;
    update();
}

void ThemePalette::clearPreview() {
    m_preview.reset();
    update();
}

ThemePalette::ThemePalette(const PaletteChoices& choices, QObject* parent) : QObject(parent), m_choices(choices) { update(); }

double ThemePalette::hue() const { return m_preview ? m_preview->hue : m_choices.hue; }
double ThemePalette::accentChroma() const { return m_preview ? m_preview->accentChroma : m_choices.accentChroma; }
double ThemePalette::surfaceChroma() const { return m_preview ? m_preview->surfaceChroma : m_choices.surfaceChroma; }

void ThemePalette::setChoices(const PaletteChoices& choices) {
    if (choices.hue == m_choices.hue && choices.accentChroma == m_choices.accentChroma
        && choices.surfaceChroma == m_choices.surfaceChroma) {
        return;
    }
    m_choices = choices;
    update();
}

void ThemePalette::setHue(double hue) {
    PaletteChoices next = m_choices;
    next.hue = hue;
    setChoices(next);
}

void ThemePalette::setAccentChroma(double chroma) {
    PaletteChoices next = m_choices;
    next.accentChroma = chroma;
    setChoices(next);
}

void ThemePalette::setSurfaceChroma(double chroma) {
    PaletteChoices next = m_choices;
    next.surfaceChroma = chroma;
    setChoices(next);
}

void ThemePalette::update() {
    m_colours.clear();
    for (const PaletteRole& role : derivePalette({.hue = hue(), .accentChroma = accentChroma(), .surfaceChroma = surfaceChroma()})) {
        m_colours.insert(QString::fromUtf8(role.name.data(), static_cast<qsizetype>(role.name.size())),
                         QColor(role.colour.r, role.colour.g, role.colour.b, role.colour.a));
    }
    QGuiApplication::setPalette(palette());
    emit changed();
}

QPalette ThemePalette::palette() const {
    const auto colour = [this](const char* name) { return m_colours.value(QLatin1StringView(name)).value<QColor>(); };
    QPalette result;
    const auto both = [&result](QPalette::ColorRole role, const QColor& value) {
        result.setColor(QPalette::Active, role, value);
        result.setColor(QPalette::Inactive, role, value);
        result.setColor(QPalette::Disabled, role, value);
    };
    both(QPalette::Window, colour("window"));
    both(QPalette::WindowText, colour("text"));
    both(QPalette::Base, colour("base"));
    both(QPalette::AlternateBase, colour("alternateBase"));
    both(QPalette::Text, colour("text"));
    both(QPalette::Button, colour("button"));
    both(QPalette::ButtonText, colour("text"));
    both(QPalette::BrightText, colour("highlightedText"));
    both(QPalette::Highlight, colour("highlight"));
    both(QPalette::HighlightedText, colour("highlightedText"));
    both(QPalette::Accent, colour("accent"));
    both(QPalette::Light, colour("light"));
    both(QPalette::Midlight, colour("midlight"));
    both(QPalette::Mid, colour("mid"));
    both(QPalette::Dark, colour("dark"));
    both(QPalette::Shadow, colour("shadow"));
    both(QPalette::Link, colour("link"));
    both(QPalette::LinkVisited, colour("linkVisited"));
    both(QPalette::ToolTipBase, colour("toolTip"));
    both(QPalette::ToolTipText, colour("text"));
    both(QPalette::PlaceholderText, colour("placeholderText"));
    // Disabled, the words and the selection are dimmed.
    result.setColor(QPalette::Disabled, QPalette::WindowText, colour("textDisabled"));
    result.setColor(QPalette::Disabled, QPalette::Text, colour("textDisabled"));
    result.setColor(QPalette::Disabled, QPalette::ButtonText, colour("textDisabled"));
    result.setColor(QPalette::Disabled, QPalette::Button, colour("buttonDisabled"));
    result.setColor(QPalette::Disabled, QPalette::Highlight, colour("highlightDisabled"));
    result.setColor(QPalette::Disabled, QPalette::HighlightedText, colour("textMuted"));
    return result;
}

}  // namespace iv
