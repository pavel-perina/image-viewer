find_package(GTest REQUIRED)
find_package(JPEG REQUIRED)
find_package(TIFF REQUIRED)
include(GoogleTest)

# Read only in a build with sanitizers.
set(IV_LSAN "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp")

# Links no Qt, so a Qt dependency creeping into core breaks this build.
add_executable(iv_core_tests
    core/color_tests.cpp
    core/crop_tests.cpp
    core/disk_gate_tests.cpp
    core/document_tests.cpp
    core/probe_tests.cpp
    core/perspective_tests.cpp
    core/gray_tests.cpp
    core/gray_mix_tests.cpp
    core/guided_filter_tests.cpp
    core/haze_tests.cpp
    core/shoulder_tests.cpp
    core/local_tone_tests.cpp
    core/color_edit_tests.cpp
    core/white_balance_tests.cpp
    core/tone_tests.cpp
    core/core_tests.cpp
    core/decompress_tests.cpp
    core/format_tests.cpp
    core/legacy_format_tests.cpp
    core/raw_preview_tests.cpp
    core/info_tests.cpp
    core/jpeg_transform_tests.cpp
    core/writer_tests.cpp
    core/gps_track_tests.cpp
    core/xmp_tests.cpp
    core/save_tests.cpp
    core/shape_tests.cpp
    core/layer_tests.cpp
    core/coverage_tests.cpp
    core/file_groups_tests.cpp
    core/fuzzy_match_tests.cpp
    core/batch_edits_tests.cpp
    core/memory_limits_tests.cpp
    core/output_names_tests.cpp
    core/output_pixels_tests.cpp
    core/palette_tests.cpp
    core/font_families_tests.cpp
    core/strip_layout_tests.cpp
    core/canvas_tests.cpp
    core/color_choice_tests.cpp
    core/source_tier_tests.cpp
    support/test_exif.cpp
    support/test_exif.h
    support/test_jpeg.cpp
    support/test_jpeg.h
    support/test_process.h
    support/test_tiff.cpp
    support/test_tiff.h
    core/tiff_tests.cpp
)
set_target_properties(iv_core_tests PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
# The helpers that make test files, shared by both test programs, are included by their names.
target_include_directories(iv_core_tests PRIVATE support)
# For tests that compare the program with files of the repository, such as the installer's script.
target_compile_definitions(iv_core_tests PRIVATE IV_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
find_package(SQLite3 REQUIRED)
target_link_libraries(iv_core_tests PRIVATE iv_core JPEG::JPEG TIFF::TIFF ${IV_SQLITE} PkgConfig::LCMS2 GTest::gtest GTest::gtest_main)
# The formats' own encoders create the test files.
find_package(PkgConfig REQUIRED)
find_package(PNG REQUIRED)
target_link_libraries(iv_core_tests PRIVATE PNG::PNG)
if(WEBP_FOUND)
    pkg_check_modules(WEBPMUX REQUIRED IMPORTED_TARGET libwebpmux)
    target_link_libraries(iv_core_tests PRIVATE PkgConfig::WEBP PkgConfig::WEBPMUX)
endif()
if(AVIF_FOUND)
    target_link_libraries(iv_core_tests PRIVATE PkgConfig::AVIF)
endif()
if(JXL_FOUND)
    target_link_libraries(iv_core_tests PRIVATE PkgConfig::JXL)
endif()
gtest_discover_tests(iv_core_tests)

find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(iv_ui_tests
    support/test_exif.cpp
    support/test_exif.h
    support/test_jpeg.cpp
    support/test_jpeg.h
    support/test_tiff.cpp
    support/test_tiff.h
    support/ui_test_support.h
    support/url_catcher.h
    ui/ui_test_main.cpp
    ui/ui_browse_tests.cpp
    ui/ui_browser_page_tests.cpp
    ui/ui_image_view_tests.cpp
    ui/ui_tile_store_tests.cpp
    ui/ui_annotate_tests.cpp
    ui/ui_search_combo_tests.cpp
    ui/ui_controls_tests.cpp
    ui/ui_edit_tests.cpp
    ui/ui_file_chooser_tests.cpp
    ui/ui_file_tests.cpp
    ui/ui_gpx_tests.cpp
    ui/ui_window_tests.cpp
    ui/ui_background_save_tests.cpp
    ui/ui_batch_convert_tests.cpp
    ui/ui_strip_tests.cpp
    ui/ui_color_tests.cpp
    ui/ui_preferences_tests.cpp
    ui/ui_settings_tests.cpp
)
target_link_libraries(iv_ui_tests PRIVATE iv_ui iv_uiplugin iv_kit iv_kitplugin iv_style iv_styleplugin Qt6::QuickControls2 iv_core JPEG::JPEG TIFF::TIFF GTest::gtest Qt6::Gui Qt6::Quick Qt6::Test)
# Every UI test file includes the same Qt Quick and GoogleTest headers, which take most of the time.
target_include_directories(iv_ui_tests PRIVATE support)
target_precompile_headers(iv_ui_tests PRIVATE support/ui_test_support.h)
if(NOT WIN32)
    find_program(IV_DBUS_RUN_SESSION dbus-run-session)
    if(IV_DBUS_RUN_SESSION)
        target_sources(iv_ui_tests PRIVATE ui/ui_open_with_tests.cpp)
        target_link_libraries(iv_ui_tests PRIVATE Qt6::DBus)
        add_test(NAME OpenWith.UsesThePickerOnlyWhenTheSessionSupportsIt
            COMMAND ${IV_DBUS_RUN_SESSION} -- $<TARGET_FILE:iv_ui_tests>
                    --gtest_filter=OpenWith.UsesThePickerOnlyWhenTheSessionSupportsIt)
        set_tests_properties(OpenWith.UsesThePickerOnlyWhenTheSessionSupportsIt PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;${IV_LSAN};IV_TEST_PRIVATE_PORTAL_BUS=1")
    endif()
endif()
# The directory tree shows the system's temporary folder, where tests running at the same time make
# their own, which moves the rows between finding one and clicking or dropping on it. So these run
# alone, also as a drop on the wrong row would put files in another test's folder.
set(IV_TREE_TESTS "BrowserPage.Tree*:BrowserPage.ClickingAFolder*:BrowserPage.DoubleClickingAFolder*:Drop.FilesOnAFolderOfTheTree*:Drop.NotOnTheFolder*")
gtest_discover_tests(iv_ui_tests
    TEST_FILTER "-${IV_TREE_TESTS}:OpenWith.*"
    PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;${IV_LSAN};QT_QUICK_CONTROLS_STYLE=Fusion"
    DISCOVERY_MODE PRE_TEST
)
gtest_discover_tests(iv_ui_tests
    TEST_FILTER "${IV_TREE_TESTS}"
    PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;${IV_LSAN};QT_QUICK_CONTROLS_STYLE=Fusion" RUN_SERIAL TRUE
    DISCOVERY_MODE PRE_TEST
)

# The kit alone, as another program would use it: it links iv_kit and not iv_ui, so a part of
# the kit that still needs the program shows here, where the program's tests would hide it.
add_executable(iv_kit_tests kit/kit_tests.cpp kit/command_list_tests.cpp kit/touchpad_inertia_tests.cpp)
target_link_libraries(iv_kit_tests PRIVATE iv_kit iv_kitplugin GTest::gtest Qt6::Gui Qt6::Quick Qt6::QuickControls2 Qt6::Test)
gtest_discover_tests(iv_kit_tests
    PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;${IV_LSAN}"
    DISCOVERY_MODE PRE_TEST
)
