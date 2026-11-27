qt_add_library(iv_ui STATIC
    app_info.cpp
    app_info.h
    appearance_draft.cpp
    appearance_draft.h
    annotate_overlay.cpp
    annotate_overlay.h
    browse_context.cpp
    browse_context.h
    browse_context_files.cpp
    browse_context_p.h
    color_lut.cpp
    color_lut.h
    color_table_list.cpp
    color_table_list.h
    color_settings.cpp
    color_settings.h
    crop_overlay.cpp
    crop_overlay.h
    straighten_overlay.cpp
    straighten_overlay.h
    directory_tree_model.cpp
    directory_tree_model.h
    display_output.cpp
    display_output.h
    edited_image.h
    file_clipboard.cpp
    file_clipboard.h
    file_job_runner.cpp
    file_job_runner.h
    file_list_model.cpp
    file_list_model.h
    file_operations.cpp
    file_operations.h
    folder_listing.cpp
    folder_listing.h
    folder_lists.cpp
    folder_lists.h
    key_hold.cpp
    key_hold.h
    histogram_handle.h
    histogram_view.cpp
    histogram_view.h
    image_overlay.cpp
    image_overlay.h
    overlay_style.h
    probe_overlay.cpp
    probe_overlay.h
    gray_pick_overlay.cpp
    gray_pick_overlay.h
    hidden_folders.h
    program_font.cpp
    program_font.h
    preference_bindings.cpp
    preference_bindings.h
    preferences.cpp
    preferences.h
    retired_settings.cpp
    retired_settings.h
    settings_draft.cpp
    settings_draft.h
    shape_painter.cpp
    shape_painter.h
    strip_builder.cpp
    strip_builder.h
    image_view.cpp
    image_view.h
    subfolder_list.cpp
    subfolder_list.h
    thumbnail_provider.cpp
    thumbnail_provider.h
    thumbnail_store.cpp
    thumbnail_store.h
)

set_source_files_properties(qml/Screens.qml qml/ViewSettings.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(iv_ui
    URI ImageViewer
    VERSION 1.0
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/ImageViewer
    # The kit's types come with this module, so the program's QML imports ImageViewer alone.
    IMPORTS
        ImageViewerKit
    QML_FILES
        qml/AboutDialog.qml
        qml/AdjustPanel.qml
        qml/AnnotatePanel.qml
        qml/BrowserPage.qml
        qml/ColorPreviewEffect.qml
        qml/CompareSplitter.qml
        qml/CropPanel.qml
        qml/FileActions.qml
        qml/FolderMenu.qml
        qml/NameDialog.qml
        qml/FolderButton.qml
        qml/FileChooser.qml
        qml/FileListView.qml
        qml/FolderTree.qml
        qml/FrameDialog.qml
        qml/ImageScrollBars.qml
        qml/ImageSurface.qml
        qml/JpegMenu.qml
        qml/LevelsControl.qml
        qml/InfoPanel.qml
        qml/Main.qml
        qml/PathBar.qml
        qml/PreviewPanel.qml
        qml/ProbePanel.qml
        qml/ResizeDialog.qml
        qml/SettingsDialog.qml
        qml/SettingsPage.qml
        qml/SettingsAppearancePage.qml
        qml/SettingsViewingPage.qml
        qml/SettingsBehaviourPage.qml
        qml/SettingsThumbnailsPage.qml
        qml/ThumbnailCacheDialogs.qml
        qml/StraightenPanel.qml
        qml/StripBuilderDialog.qml
        qml/ResampledView.qml
        qml/SaveOptionsDialog.qml
        qml/ThumbnailCell.qml
        qml/Screens.qml
        qml/ToolPanel.qml
        qml/ToolSection.qml
        qml/ViewSettings.qml
        qml/ViewerPage.qml
)

# Inter 4.1 (SIL Open Font License, assets/fonts/Inter-LICENSE.txt), every weight in the one
# variable file, for useProgramFont. BASE keeps it at :/fonts/.
qt_add_resources(iv_ui "fonts"
    PREFIX "/"
    BASE ${CMAKE_SOURCE_DIR}/assets
    FILES ${CMAKE_SOURCE_DIR}/assets/fonts/InterVariable.ttf
)

# The program's own icon, the one the installers use: in colour, so apart from the themed ones.
set(iv_program_icon ${CMAKE_SOURCE_DIR}/installer/linux/imageviewer.svg)
set_source_files_properties(${iv_program_icon} PROPERTIES QT_RESOURCE_ALIAS icon.svg)
qt_add_resources(iv_ui "program_icon"
    PREFIX "/program"
    FILES ${iv_program_icon}
)

# The shaders live in assets/shaders; BASE keeps them at qrc:/shaders/.
qt_add_shaders(iv_ui "iv_shaders"
    PREFIX "/"
    BASE ${CMAKE_SOURCE_DIR}/assets
    FILES
        ${CMAKE_SOURCE_DIR}/assets/shaders/mks_horizontal.frag
        ${CMAKE_SOURCE_DIR}/assets/shaders/mks_vertical.frag
)

# texelFetch needs GLSL ES 3 or GLSL 1.30.
qt_add_shaders(iv_ui "iv_color_shaders"
    PREFIX "/"
    GLSL "300es,330"
    BASE ${CMAKE_SOURCE_DIR}/assets
    FILES
        ${CMAKE_SOURCE_DIR}/assets/shaders/color_preview.frag
)

# PRIVATE: the generated QML type registrations include each header by its name alone.
target_include_directories(iv_ui
    PUBLIC ${CMAKE_SOURCE_DIR}/src
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(iv_ui
    PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick iv_kit
    PRIVATE iv_core Qt6::Svg  # Svg for the program's own icon, in AppInfo
)
