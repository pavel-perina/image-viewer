# The kit: controls, the palette and searching, for any Qt program. Library iv_kit, QML module
# ImageViewerKit. It uses Qt, core's small helpers (util) and nothing of iv_ui, which the
# build enforces, as this library does not link it; tests/core/source_tier_tests.cpp checks the rest.
qt_add_library(iv_kit STATIC
    color/color_choice_model.cpp
    color/color_choice_model.h
    controls/color_ramp.cpp
    controls/color_ramp.h
    controls/key_names.cpp
    controls/key_names.h
    controls/slider_scale.cpp
    controls/slider_scale.h
    controls/touchpad_inertia.cpp
    controls/touchpad_inertia.h
    look/theme_palette.cpp
    look/theme_palette.h
    look/themed_icon.cpp
    look/themed_icon.h
    search/command_list.cpp
    search/command_list.h
    search/fuzzy_list_model.cpp
    search/fuzzy_list_model.h
    search/fuzzy_marks.cpp
    search/fuzzy_marks.h
)

set_source_files_properties(look/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(iv_kit
    URI ImageViewerKit
    VERSION 1.0
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/ImageViewerKit
    QML_FILES
        color/ColorChooser.qml
        color/ColorChooserDialog.qml
        color/ColorField.qml
        color/ColorSwatches.qml
        controls/AppDialog.qml
        controls/AppMenu.qml
        controls/AppMenuItem.qml
        controls/AppScrollArea.qml
        controls/AppScrollBar.qml
        controls/BarButton.qml
        controls/Caret.qml
        controls/ColorTrack.qml
        controls/DecimalSpinBox.qml
        controls/DialogWindow.qml
        controls/GradientSlider.qml
        controls/IconButton.qml
        controls/ListFrame.qml
        controls/MessageBox.qml
        controls/Notice.qml
        controls/NumberCombo.qml
        controls/NumberRow.qml
        controls/PaneHeader.qml
        controls/SelectionBackground.qml
        controls/SliderGroove.qml
        controls/SliderRow.qml
        look/Theme.qml
        search/CommandPalette.qml
        search/FilterField.qml
        search/MatchList.qml
        search/SearchCombo.qml
        search/SuggestField.qml
)

# The icons, at qrc:/icons/<name>.svg for ThemedIcon. They are named by meaning, following the
# freedesktop icon naming spec where it has a name, while the files keep the names of the set
# they come from (assets/icons/<set>/, each with its licence).
set(iv_icons
    "tabler/brush.svg=preferences-desktop-theme"
    "tabler/zoom-in.svg=zoom-in"
    "tabler/zoom-out.svg=zoom-out"
    "tabler/zoom-scan.svg=zoom-fit-best"
    "tabler/zoom-reset.svg=zoom-original"
    "tabler/info-circle.svg=dialog-information"
    "tabler/arrows-maximize.svg=view-fullscreen"
    "tabler/refresh.svg=view-refresh"
    "tabler/arrow-left.svg=go-previous"
    "tabler/arrow-right.svg=go-next"
    "tabler/arrow-up.svg=go-up"
    "tabler/star.svg=non-starred"
    "tabler/star-filled.svg=starred"
    "tabler/search.svg=edit-find"
    "tabler/sort-descending.svg=view-sort"
    "tabler/current-location.svg=position"
    "tabler/photo.svg=view-image"
    "tabler/layout-grid.svg=view-browser"
    "tabler/chevron-left.svg=image-previous"
    "tabler/chevron-right.svg=image-next"
    "tabler/file-arrow-left.svg=page-previous"
    "tabler/file-arrow-right.svg=page-next"
    "tabler/contrast.svg=auto-contrast"
    "tabler/crop.svg=transform-crop"
    "tabler/perspective.svg=straighten"
    "tabler/rotate.svg=object-rotate-left"
    "tabler/rotate-clockwise.svg=object-rotate-right"
    "tabler/arrow-back-up.svg=edit-reset"
    "tabler/pencil.svg=annotate"
    "tabler/dimensions.svg=image-resize"
    "tabler/adjustments-horizontal.svg=adjust-colours"
    "tabler/square-half.svg=before-after"
    "tabler/eye.svg=show-original"
    "tabler/color-picker.svg=color-picker"
    "tabler/folder-plus.svg=folder-new"
    "tabler/list.svg=view-list-brief"
    "tabler/list-details.svg=view-list-details"
    "tabler/info-circle-filled.svg=message-info"
    "tabler/help-circle-filled.svg=message-question"
    "tabler/alert-triangle-filled.svg=message-warning"
    "tabler/circle-x-filled.svg=message-error"
    "tabler/x.svg=leave-out"
    "tabler/layout-columns.svg=side-by-side"
    "tabler/link.svg=line-up"
    "tabler/bulb.svg=surround"
    "tabler/border-outer.svg=picture-line"
    "tabler/shadow.svg=picture-shadow"
)
set(iv_icon_files)
foreach(entry IN LISTS iv_icons)
    string(REPLACE "=" ";" parts "${entry}")
    list(GET parts 0 file)
    list(GET parts 1 name)
    set(path ${CMAKE_SOURCE_DIR}/assets/icons/${file})
    set_source_files_properties(${path} PROPERTIES QT_RESOURCE_ALIAS ${name}.svg)
    list(APPEND iv_icon_files ${path})
endforeach()
qt_add_resources(iv_kit "icons"
    PREFIX "/icons"
    FILES ${iv_icon_files}
)
# PRIVATE: the generated QML type registrations include each header by its name alone.
target_include_directories(iv_kit
    PUBLIC ${CMAKE_SOURCE_DIR}/src
    PRIVATE look controls search color
)

target_link_libraries(iv_kit
    PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick iv_core
    PRIVATE Qt6::Svg
)
