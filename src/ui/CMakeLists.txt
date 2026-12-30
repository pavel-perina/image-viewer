qt_add_library(iv_ui STATIC
    window/app_info.cpp
    window/app_info.h
    settings/appearance_draft.cpp
    settings/appearance_draft.h
    tools/annotate/annotate_overlay.cpp
    tools/annotate/annotate_overlay.h
    browse/browse_context.cpp
    browse/browse_context.h
    browse/browse_context_files.cpp
    browse/browse_context_p.h
    viewer/color_lut.cpp
    viewer/color_lut.h
    tools/adjust/color_table_list.cpp
    tools/adjust/color_table_list.h
    viewer/color_settings.cpp
    viewer/color_settings.h
    viewer/compare_set.cpp
    viewer/compare_set.h
    tools/crop/crop_overlay.cpp
    tools/crop/crop_overlay.h
    tools/straighten/straighten_overlay.cpp
    tools/straighten/straighten_overlay.h
    browse/directory_tree_model.cpp
    browse/directory_tree_model.h
    window/display_output.cpp
    window/display_output.h
    viewer/edited_image.h
    files/batch_convert.cpp
    files/batch_convert.h
    files/batch_plan.cpp
    files/batch_plan.h
    files/file_clipboard.cpp
    files/file_clipboard.h
    files/file_job_runner.cpp
    files/file_job_runner.h
    browse/file_list_model.cpp
    browse/file_list_model.h
    files/file_operations.cpp
    files/file_operations.h
    files/gpx_reader.cpp
    files/gpx_reader.h
    files/metadata_jobs.cpp
    files/track_view.cpp
    files/track_view.h
    files/metadata_jobs.h
    files/open_with.h
    browse/folder_listing.cpp
    browse/folder_listing.h
    browse/folder_lists.cpp
    browse/folder_lists.h
    window/key_hold.cpp
    window/key_hold.h
    viewer/histogram_handle.h
    viewer/histogram_view.cpp
    viewer/histogram_view.h
    viewer/graph_axis.cpp
    viewer/graph_axis.h
    tools/image_overlay.cpp
    tools/image_overlay.h
    tools/overlay_style.h
    tools/probe/probe_overlay.cpp
    tools/probe/probe_overlay.h
    tools/adjust/gray_mix_overlay.cpp
    tools/adjust/gray_mix_overlay.h
    tools/adjust/gray_mixer.cpp
    tools/adjust/gray_mixer.h
    tools/adjust/gray_pick_overlay.cpp
    tools/adjust/gray_pick_overlay.h
    tools/adjust/tone_graph_view.cpp
    tools/adjust/tone_graph_view.h
    tools/adjust/white_balance_ramps.cpp
    tools/adjust/white_balance_ramps.h
    browse/hidden_folders.h
    window/program_font.cpp
    window/program_font.h
    settings/preference_bindings.cpp
    settings/preference_bindings.h
    settings/preferences.cpp
    settings/preferences.h
    settings/retired_settings.cpp
    settings/retired_settings.h
    settings/settings_draft.cpp
    settings/settings_draft.h
    tools/annotate/shape_painter.cpp
    tools/annotate/shape_painter.h
    files/strip_builder.cpp
    files/strip_builder.h
    viewer/frame_look.cpp
    viewer/frame_look.h
    viewer/image_view.cpp
    viewer/image_view.h
    viewer/picture_edge.cpp
    viewer/picture_edge.h
    viewer/tile_store.cpp
    viewer/tile_store.h
    browse/subfolder_list.cpp
    browse/subfolder_list.h
    browse/thumbnail_provider.cpp
    browse/thumbnail_provider.h
    browse/thumbnail_store.cpp
    browse/thumbnail_store.h
)

set_source_files_properties(window/Screens.qml window/ViewSettings.qml files/FrameSettings.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(iv_ui
    URI ImageViewer
    VERSION 1.0
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/ImageViewer
    # The kit's types come with this module, so the program's QML imports ImageViewer alone.
    IMPORTS
        ImageViewerKit
    QML_FILES
        window/AboutDialog.qml
        tools/adjust/AdjustPanel.qml
        tools/adjust/BlackWhitePanel.qml
        tools/adjust/ToneSection.qml
        tools/annotate/AnnotatePanel.qml
        window/BrowserPage.qml
        viewer/ColorPreviewEffect.qml
        viewer/CompareSplitter.qml
        viewer/ComparisonView.qml
        viewer/CompareModeButtons.qml
        viewer/SurroundButtons.qml
        tools/crop/CropPanel.qml
        window/FileActions.qml
        browse/FolderMenu.qml
        browse/NameDialog.qml
        browse/FolderButton.qml
        browse/AppFileChooser.qml
        browse/ChooserEntryMenu.qml
        browse/FileChooser.qml
        browse/FileListView.qml
        browse/FolderTree.qml
        browse/TransferDialog.qml
        files/BatchConvertDialog.qml
        files/FrameDialog.qml
        files/FrameSettings.qml
        viewer/ImageScrollBars.qml
        viewer/ImageSurface.qml
        window/JpegMenu.qml
        window/PhotoPartMenu.qml
        files/MetadataDialog.qml
        viewer/InfoPanel.qml
        window/Main.qml
        browse/PathBar.qml
        viewer/PreviewPanel.qml
        tools/probe/ProbePanel.qml
        files/ResizeDialog.qml
        settings/SettingsDialog.qml
        settings/SettingsPage.qml
        settings/SettingsAppearancePage.qml
        settings/SettingsViewingPage.qml
        settings/SettingsBehaviourPage.qml
        settings/SettingsThumbnailsPage.qml
        files/ThumbnailCacheDialogs.qml
        tools/straighten/StraightenPanel.qml
        files/StripBuilderDialog.qml
        viewer/ResampledView.qml
        files/SaveOptionsDialog.qml
        files/SaveOptionsPanel.qml
        browse/ThumbnailCell.qml
        window/Screens.qml
        tools/ToolPanel.qml
        tools/ToolSection.qml
        window/ViewSettings.qml
        window/ViewerPage.qml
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
        ${CMAKE_SOURCE_DIR}/assets/shaders/mks_filter.frag
        ${CMAKE_SOURCE_DIR}/assets/shaders/mks_sharpen.frag
)

# texelFetch needs GLSL ES 3 or GLSL 1.30.
qt_add_shaders(iv_ui "iv_color_shaders"
    PREFIX "/"
    GLSL "300es,330"
    BASE ${CMAKE_SOURCE_DIR}/assets
    FILES
        ${CMAKE_SOURCE_DIR}/assets/shaders/color_preview.frag
)

# PRIVATE: the generated QML type registrations include each header by its name alone, so
# every folder holding a QML_ELEMENT class is listed.
target_include_directories(iv_ui
    PUBLIC ${CMAKE_SOURCE_DIR}/src
    PRIVATE browse viewer tools tools/crop tools/straighten tools/probe tools/annotate
            tools/adjust window files settings
)

target_link_libraries(iv_ui
    PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick iv_kit
    PRIVATE iv_core Qt6::Svg  # Svg for the program's own icon, in AppInfo
)

if(WIN32)
    target_sources(iv_ui PRIVATE files/open_with_windows.cpp)
    target_link_libraries(iv_ui PRIVATE shell32)
else()
    target_sources(iv_ui PRIVATE files/open_with_linux_xdg.cpp)
    target_link_libraries(iv_ui PRIVATE Qt6::DBus)
endif()
