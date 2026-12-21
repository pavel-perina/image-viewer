#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/util/file_groups.h"

// The rules for which files of a folder are one photo. File operations will move and trash what
// these say belongs together, so a wrong match loses someone's file and a missed one leaves a
// sidecar behind. The truth is what doc/design/browsing.md promises, under File operations.

namespace iv {
namespace {

GroupingOptions options() {
    GroupingOptions result;
    result.readable = {"jpg", "jpeg", "png", "tif", "jxl"};
    return result;
}

// One line per group: its pictures, then its companions, each with the picture it is named after.
std::vector<std::string> grouped(const std::vector<std::string>& names, const GroupingOptions& with = options()) {
    std::vector<std::string> result;
    for (const FileGroup& group : groupFiles(names, with)) {
        std::string line;
        for (const std::size_t picture : group.pictures) {
            line += (line.empty() ? "" : " + ") + names[picture];
        }
        for (const FileGroup::Companion& companion : group.companions) {
            line += " | " + names[companion.file];
            if (companion.picture) {
                line += " of " + names[*companion.picture];
            }
        }
        result.push_back(line);
    }
    return result;
}

using Lines = std::vector<std::string>;

TEST(FileGroups, JoinsARawWithItsJpegAndShowsTheJpeg) {
    EXPECT_EQ(grouped({"P1.RW2", "P1.JPG", "P2.JPG"}), (Lines{"P1.JPG + P1.RW2", "P2.JPG"}));
    // Cameras and card readers disagree about case.
    EXPECT_EQ(grouped({"p1.jpg", "P1.RW2"}), (Lines{"p1.jpg + P1.RW2"}));
    // A RAW alone is a photo too, and so is one with a DNG made from it.
    EXPECT_EQ(grouped({"P1.RW2"}), (Lines{"P1.RW2"}));
    EXPECT_EQ(grouped({"P1.RW2", "P1.dng", "P1.jpg"}), (Lines{"P1.jpg + P1.dng + P1.RW2"}));
    // Olympus in high resolution: the result, and the first shot it was made from.
    EXPECT_EQ(grouped({"P1.ORF", "P1.ORI", "P1.JPG"}), (Lines{"P1.JPG + P1.ORF + P1.ORI"}));
}

// Why: converting the JPEG to JPEG XL and trashing it must not split the pair. With both there, only
// the JPEG joins, as two JPEGs do not either.
TEST(FileGroups, JoinsARawWithAJpegXlInPlaceOfTheJpeg) {
    EXPECT_EQ(grouped({"P1.RW2", "P1.jxl", "P1.xmp"}), (Lines{"P1.jxl + P1.RW2 | P1.xmp"}));
    EXPECT_EQ(grouped({"P1.RW2", "P1.jxl", "P1.jpg"}), (Lines{"P1.jxl", "P1.jpg + P1.RW2"}));
    EXPECT_EQ(grouped({"P1.jxl", "P1.jpg"}), (Lines{"P1.jxl", "P1.jpg"}));
}

// With the joining turned off, each picture is moved alone, and a sidecar must still go somewhere:
// with the RAW, as editors write photo.xmp for that.
TEST(FileGroups, KeepsRawAndJpegApartWhenAsked) {
    GroupingOptions apart = options();
    apart.joinRawAndJpeg = false;
    EXPECT_EQ(grouped({"P1.JPG", "P1.RW2", "P1.xmp", "P1.JPG.xmp"}, apart),
              (Lines{"P1.JPG | P1.JPG.xmp of P1.JPG", "P1.RW2 | P1.xmp"}));
}

// Pictures of one name in different formats may be different pictures; hiding one would look as if
// it was lost.
TEST(FileGroups, DoesNotJoinOtherPicturesOfTheSameName) {
    EXPECT_EQ(grouped({"trip.png", "trip.tif", "trip.jpg"}), (Lines{"trip.png", "trip.tif", "trip.jpg"}));
    EXPECT_EQ(grouped({"P1.RW2", "P1.jpg", "P1.png"}), (Lines{"P1.jpg + P1.RW2", "P1.png"}));
    EXPECT_EQ(grouped({"P1.RW2", "P1.jpeg", "P1.jpg"}), (Lines{"P1.jpeg + P1.RW2", "P1.jpg"}));
    EXPECT_EQ(grouped({"P1.RW2", "P1_edit.jpg"}), (Lines{"P1.RW2", "P1_edit.jpg"}));
}

TEST(FileGroups, GivesSidecarsToThePictureTheyAreNamedAfter) {
    EXPECT_EQ(grouped({"P1.JPG", "P1.RW2", "P1.RW2.pp3", "P1.xmp"}),
              (Lines{"P1.JPG + P1.RW2 | P1.RW2.pp3 of P1.RW2 | P1.xmp"}));
    EXPECT_EQ(grouped({"a.png", "A.XMP"}), (Lines{"a.png | A.XMP"}));
    // The whole name decides before the stem, which here is another picture's.
    EXPECT_EQ(grouped({"P1.RW2.jpg", "P1.RW2", "P1.RW2.xmp"}), (Lines{"P1.RW2.jpg", "P1.RW2 | P1.RW2.xmp of P1.RW2"}));
}

// A sidecar whose picture is elsewhere, and files of no concern to a viewer, are in no group, so
// nothing is done to them.
TEST(FileGroups, LeavesOutWhatHasNoPicture) {
    EXPECT_EQ(grouped({"lost.xmp", "notes.txt", "README", ".jpg", ""}), (Lines{}));
    EXPECT_EQ(grouped({"a.jpg", "ab.xmp", "a b.xmp"}), (Lines{"a.jpg"}));
}

// Rules a user adds. The extension may also be one of a picture, as .hdr is, so it counts as a
// companion only beside the picture it is named after.
TEST(FileGroups, FollowsAddedRules) {
    GroupingOptions added = options();
    added.readable.push_back("hdr");
    added.companions.push_back({"hdr", false, false, true});
    EXPECT_EQ(grouped({"file.png", "file_png.hdr", "b.png", "b-png.HDR"}, added),
              (Lines{"file.png | file_png.hdr of file.png", "b.png | b-png.HDR of b.png"}));
    EXPECT_EQ(grouped({"file.png", "file.hdr", "sky.hdr"}, added), (Lines{"file.png", "file.hdr", "sky.hdr"}));
    EXPECT_EQ(grouped({"file.png", "file_png.xmp"}, added), (Lines{"file.png"}));  // not asked for
}

// A rename gives a new stem to every member and keeps what follows it, which says whose it is.
TEST(FileGroups, RenamesMembersByTheirStem) {
    EXPECT_EQ(withNewStem("P1.RW2.pp3", "P1", "trip"), "trip.RW2.pp3");
    EXPECT_EQ(withNewStem("file_png.hdr", "file", "new"), "new_png.hdr");
    EXPECT_EQ(withNewStem("p1.xmp", "P1", "trip"), "trip.xmp");
    EXPECT_EQ(withNewStem("other.xmp", "P1", "trip"), std::nullopt);
    EXPECT_EQ(fileStem("a.b.jpg"), "a.b");
    EXPECT_EQ(fileStem(".hidden"), ".hidden");
    EXPECT_EQ(fileStem("README"), "README");
}

TEST(FileGroups, KnowsRawFiles) {
    EXPECT_TRUE(isRawFileName("P1.RW2"));
    EXPECT_TRUE(isRawFileName("x.raf"));
    EXPECT_FALSE(isRawFileName("x.jpg"));
    EXPECT_FALSE(isRawFileName("rw2"));
}

}  // namespace
}  // namespace iv
