# Pure C++ on purpose: nothing in this library may depend on Qt.
find_package(JPEG REQUIRED)
find_package(TIFF REQUIRED)
find_package(SQLite3 REQUIRED)
# CMake 4 renamed the target of its FindSQLite3 and warns at the old name; Conan's package and
# older CMake give only the old one. The tests link it too.
if(TARGET SQLite3::SQLite3)
    set(IV_SQLITE SQLite3::SQLite3)
else()
    set(IV_SQLITE SQLite::SQLite3)
endif()
set(IV_SQLITE ${IV_SQLITE} PARENT_SCOPE)
find_package(PNG REQUIRED)
# Used directly too, for PNG's compressed metadata chunks, not only through libpng.
find_package(ZLIB REQUIRED)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LCMS2 REQUIRED IMPORTED_TARGET GLOBAL lcms2)

add_library(iv_core STATIC
    model/bands.h
    formats/legacy/bmp_source.cpp
    formats/legacy/bmp_source.h
    model/canvas.cpp
    model/canvas.h
    color/color.cpp
    color/color.h
    util/color_choice.cpp
    util/color_choice.h
    color/color_edit.cpp
    color/gray_mix.cpp
    color/gray_mix.h
    color/haze.cpp
    color/haze.h
    color/shoulder.cpp
    color/shoulder.h
    color/local_tone.cpp
    color/local_tone.h
    color/white_balance.cpp
    color/color_edit.h
    edit/batch_edits.cpp
    edit/batch_edits.h
    edit/crop.cpp
    edit/crop.h
    formats/legacy/decompress.cpp
    formats/legacy/decompress.h
    formats/legacy/byte_reader.h
    background/disk_gate.cpp
    background/disk_gate.h
    edit/document.cpp
    edit/document.h
    metadata/exif.cpp
    metadata/exif.h
    metadata/exif_directories.cpp
    metadata/exif_directories.h
    metadata/gps_track.cpp
    metadata/gps_track.h
    metadata/metadata_edit.cpp
    metadata/metadata_edit.h
    save/file_io.cpp
    save/file_io.h
    formats/raw_canon.cpp
    formats/raw_container.cpp
    formats/raw_container.h
    formats/raw_preview.cpp
    formats/raw_preview.h
    formats/raw_tiff.cpp
    util/file_groups.cpp
    util/file_groups.h
    util/font_families.cpp
    util/font_families.h
    util/fuzzy_match.cpp
    util/fuzzy_match.h
    util/memory_limits.cpp
    util/memory_limits.h
    util/output_names.cpp
    util/output_names.h
    model/geometry.cpp
    model/geometry.h
    formats/legacy/gif_source.cpp
    formats/legacy/gif_source.h
    color/histogram.cpp
    color/histogram.h
    model/image_buffer.cpp
    model/image_buffer.h
    metadata/image_details.cpp
    metadata/image_details.h
    edit/coverage.cpp
    edit/image_layer.cpp
    edit/image_layer.h
    edit/guided_filter.cpp
    edit/guided_filter.h
    edit/image_ops.cpp
    edit/image_ops.h
    model/image_source.cpp
    model/image_source.h
    save/image_writer.cpp
    save/image_writer.h
    formats/jpeg_source.cpp
    formats/jpeg_source.h
    save/jpeg_transform.cpp
    save/jpeg_transform.h
    formats/libraries.cpp
    formats/libraries.h
    formats/legacy/netpbm_source.cpp
    formats/legacy/netpbm_source.h
    formats/legacy/tga_source.cpp
    formats/legacy/tga_source.h
    metadata/xmp.cpp
    metadata/xmp.h
    model/overview_source.cpp
    model/overview_source.h
    util/palette.cpp
    util/palette.h
    color/oklab.h
    edit/perspective.cpp
    edit/perspective.h
    color/pixel_probe.cpp
    color/pixel_probe.h
    save/output_pixels.cpp
    save/output_pixels.h
    save/save_image.cpp
    color/rgba.h
    edit/shapes.cpp
    edit/shapes.h
    save/save_image.h
    model/shared_image.cpp
    model/shared_image.h
    model/strip_layout.cpp
    model/strip_layout.h
    background/thumbnail.cpp
    background/thumbnail.h
    background/thumbnail_cache.cpp
    background/thumbnail_cache.h
    formats/png_source.cpp
    formats/png_source.h
    formats/tiff_source.cpp
    formats/tiff_source.h
    model/viewport.cpp
    model/viewport.h
    model/whole_image_source.cpp
    model/whole_image_source.h
    background/work_queue.cpp
    background/work_queue.h
)

target_include_directories(iv_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(iv_core PRIVATE JPEG::JPEG TIFF::TIFF PNG::PNG ZLIB::ZLIB ${IV_SQLITE} PkgConfig::LCMS2)

# Optional formats: the viewer builds without them and simply does not list them.
pkg_check_modules(WEBP IMPORTED_TARGET GLOBAL libwebp libwebpdemux libwebpmux)
if(WEBP_FOUND)
    target_sources(iv_core PRIVATE formats/webp_source.cpp formats/webp_source.h)
    target_link_libraries(iv_core PRIVATE PkgConfig::WEBP)
    target_compile_definitions(iv_core PUBLIC IV_HAVE_WEBP)
endif()
pkg_check_modules(AVIF IMPORTED_TARGET GLOBAL libavif)
if(AVIF_FOUND)
    target_sources(iv_core PRIVATE formats/avif_source.cpp formats/avif_source.h)
    target_link_libraries(iv_core PRIVATE PkgConfig::AVIF)
    target_compile_definitions(iv_core PUBLIC IV_HAVE_AVIF)
endif()
pkg_check_modules(JXL IMPORTED_TARGET GLOBAL libjxl libjxl_threads)
if(JXL_FOUND)
    target_sources(iv_core PRIVATE formats/jxl_source.cpp formats/jxl_source.h save/jxl_transcode.cpp save/jxl_transcode.h)
    target_link_libraries(iv_core PRIVATE PkgConfig::JXL)
    target_compile_definitions(iv_core PUBLIC IV_HAVE_JXL)
endif()
message(STATUS "Optional formats: WebP=${WEBP_FOUND} AVIF=${AVIF_FOUND} JPEG XL=${JXL_FOUND}")
if(IV_REQUIRE_ALL_FORMATS AND NOT (WEBP_FOUND AND AVIF_FOUND AND JXL_FOUND))
    message(FATAL_ERROR "IV_REQUIRE_ALL_FORMATS is on, and a format's library was not found")
endif()
