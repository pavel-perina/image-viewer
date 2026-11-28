#pragma once

namespace iv {

class Preferences;
class ThemePalette;

// Gives the parts of the program that may be reused elsewhere their settings from the user's
// preferences, now and on every change, so that those parts never read Preferences
// themselves. Called once at start, before anything is decoded, by the program and the tests.
void bindToPreferences(Preferences& preferences);

// The palette's part of it, for a palette and preferences of their own, as in tests: the
// palette shows the saved choices, now and on every change.
void bindThemeToPreferences(ThemePalette& theme, Preferences& preferences);

}  // namespace iv
