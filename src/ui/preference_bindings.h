#pragma once

namespace iv {

class Preferences;

// Gives the parts of the program that may be reused elsewhere their settings from the user's
// preferences, now and on every change, so that those parts never read Preferences
// themselves. Called once at start, before anything is decoded, by the program and the tests.
void bindToPreferences(Preferences& preferences);

}  // namespace iv
