import QtQuick
import ImageViewer

// The file chooser as the program uses it: hidden folders by the program's one switch, which
// Ctrl+H and the list's menu in the chooser turn. FileChooser itself reads no preference, so
// that it can be used without them.
FileChooser {
    showHidden: Preferences.showHiddenFolders
    onShowHiddenRequested: (show) => Preferences.showHiddenFolders = show
}
