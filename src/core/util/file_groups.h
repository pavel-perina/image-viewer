#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace iv {

// Which files of one folder are one photo: a camera's RAW and JPEG, and the sidecars editors
// write beside them. By names alone, without looking at the disk. Letters A to Z match in either
// case; others have to be the same, as they are in files one program named after another.

// A file that means nothing alone and goes with its picture. The extension is in lower case and
// without a dot.
struct CompanionRule {
    std::string extension;
    bool afterStem = true;       // photo.xmp beside photo.rw2
    bool afterName = true;       // photo.rw2.xmp
    bool afterJoined = false;    // photo_rw2.xmp or photo-rw2.xmp
};

struct GroupingOptions {
    std::vector<std::string> readable;  // extensions of the pictures this build can show
    std::vector<CompanionRule> companions = {{"xmp"}, {"pp3"}};
    bool joinRawAndJpeg = true;  // or a JPEG XL, which a JPEG can be converted to
};

// Files are given by their place in the list of names.
struct FileGroup {
    struct Companion {
        std::size_t file = 0;
        // The picture it is named after in full, or nothing when it belongs to the whole group.
        std::optional<std::size_t> picture;
        bool operator==(const Companion&) const = default;
    };
    // At least one. The first is the one to show: one that can be read, a JPEG or
    // JPEG XL before a RAW.
    std::vector<std::size_t> pictures;
    std::vector<Companion> companions;
    bool operator==(const FileGroup&) const = default;
};

// The groups in the order their first pictures have in the list. Files that are neither pictures
// nor companions of one are in none.
std::vector<FileGroup> groupFiles(std::span<const std::string> names, const GroupingOptions& options);

// Camera RAW formats, whether or not this build can show them.
bool isRawFileName(std::string_view name);

// The name up to its last dot; the whole name if it has none, or only one at its start.
std::string_view fileStem(std::string_view name);

// The name a member of a group gets when the group's stem changes: photo.rw2.xmp with the stem
// photo becomes trip.rw2.xmp. Nothing if the name does not start with the stem.
std::optional<std::string> withNewStem(std::string_view name, std::string_view stem, std::string_view newStem);

}  // namespace iv
