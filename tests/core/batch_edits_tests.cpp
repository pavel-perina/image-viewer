// What the rules of a batch make of one picture (core/edit/batch_edits.h). The pictures are made up,
// with known sizes and colours. The truth is the sizes worked out by hand, and for the pixels the
// same edits made one by one with Document, whose own results are tested elsewhere.

#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <vector>

#include "core/edit/batch_edits.h"
#include "core/edit/document.h"
#include "core/formats/jpeg_source.h"
#include "test_jpeg.h"

using namespace iv;
using namespace iv::test;

namespace {

using Rule = BatchSize::Rule;

// Stored 80 x 40 in two colours, and 40 x 80 upright.
std::shared_ptr<ImageSource> turnedJpeg() {
    JpegOptions options;
    options.width = 80;
    options.height = 40;
    options.orientation = 6;
    options.pixel = [](int x, int) { return x < 40 ? Rgb{230, 20, 20} : Rgb{20, 20, 230}; };
    return openJpegSource(encodeJpeg(options)).value();
}

ImageBuffer pixelsOf(ImageSource& source) { return readLevel(source, 0, 0, {}).value(); }

bool samePixels(const ImageBuffer& a, const ImageBuffer& b) {
    if (a.size() != b.size() || a.format() != b.format()) {
        return false;
    }
    for (int y = 0; y < a.height(); ++y) {
        if (std::memcmp(a.row(y), b.row(y), static_cast<std::size_t>(a.width()) * static_cast<std::size_t>(bytesPerPixel(a.format()))) != 0) {
            return false;
        }
    }
    return true;
}

}  // namespace

// Why: sites ask for a long edge (2048) or a short one (1080), whichever way the photo is held.
// Input: a photo across and upright, each rule. The truth: worked out by hand.
TEST(BatchEdits, EachRuleGivesItsSize) {
    const Size across{6000, 4000};
    const Size upright{4000, 6000};
    const BatchSize longEdge{.rule = Rule::LongEdge, .edge = 2048};
    EXPECT_EQ(sizeUnder(longEdge, across), (Size{2048, 1365}));
    EXPECT_EQ(sizeUnder(longEdge, upright), (Size{1365, 2048}));
    const BatchSize shortEdge{.rule = Rule::ShortEdge, .edge = 1080};
    EXPECT_EQ(sizeUnder(shortEdge, across), (Size{1620, 1080}));
    EXPECT_EQ(sizeUnder(shortEdge, upright), (Size{1080, 1620}));
    const BatchSize box{.rule = Rule::Box, .box = {1920, 1080}};
    EXPECT_EQ(sizeUnder(box, across), (Size{1620, 1080}));
    EXPECT_EQ(sizeUnder(box, upright), (Size{720, 1080}));
    EXPECT_EQ(sizeUnder({.rule = Rule::Percent, .percent = 25}, across), (Size{1500, 1000}));
    EXPECT_EQ(sizeUnder({}, across), across);
}

// Why: enlarging adds nothing and is rarely meant. Input: a small picture, and sizes that cannot be
// used. The truth: its own size unless enlarging is asked for, and never less than a pixel.
TEST(BatchEdits, SmallPicturesKeepTheirSizeUnlessAsked) {
    const Size small{800, 600};
    EXPECT_EQ(sizeUnder({.rule = Rule::LongEdge, .edge = 2048}, small), small);
    EXPECT_EQ(sizeUnder({.rule = Rule::Percent, .percent = 200}, small), small);
    EXPECT_EQ(sizeUnder({.rule = Rule::LongEdge, .edge = 1600, .enlarge = true}, small), (Size{1600, 1200}));
    EXPECT_EQ(sizeUnder({.rule = Rule::LongEdge, .edge = 0}, small), small);
    EXPECT_EQ(sizeUnder({.rule = Rule::Box, .box = {0, 100}}, small), small);
    EXPECT_EQ(sizeUnder({.rule = Rule::LongEdge, .edge = 10}, {5000, 3}), (Size{10, 1}));
}

// Why: a batch must give what the same edits give one by one, turned upright first and framed
// last, so that a border keeps its width. Input: a turned photo to a long edge of 40, gray, with a
// red border of 3. The truth: Document with those edits, and 20 x 40 with 3 on every side.
TEST(BatchEdits, APictureComesOutAsWhenEditedAlone) {
    BatchRecipe recipe{.size = {.rule = Rule::LongEdge, .edge = 40}, .gray = true, .frame = FrameLook{}};
    recipe.frame->frames[0] = {3, {200, 0, 0, 255}};
    const auto source = turnedJpeg();
    const auto converted = convertedPicture(source, 0, recipe);
    ASSERT_TRUE(converted) << converted.error();
    const ImageBuffer pixels = pixelsOf(**converted);
    EXPECT_EQ(pixels.size(), (Size{26, 46}));
    EXPECT_EQ(convertedSize(recipe, source->subimages()[0]), pixels.size()) << "as shown before";

    Document document(source, 0);
    document.apply(ResizeEdit{{20, 40}});
    document.apply(GrayEdit{});
    document.apply(FrameEdit{*recipe.frame});
    EXPECT_TRUE(samePixels(pixels, pixelsOf(*document.source())));
}

// Why: cameras a few pixels off 4:3 give 1440 x 1081, where 1440 x 1080 is meant. Input: the sizes of two
// such cameras, upright too, and pictures of other ratios: a crop for a wide screen and one 0.5 % off.
// The truth: worked out by hand; without the option, and for the others, the size is as before.
TEST(BatchEdits, ARatioNearlyUsualIsMadeExact) {
    const Size camera{5776, 4336};
    BatchSize rule{.rule = Rule::LongEdge, .edge = 1440};
    EXPECT_EQ(sizeUnder(rule, camera), (Size{1440, 1081}));
    rule.exactRatio = true;
    EXPECT_EQ(sizeUnder(rule, camera), (Size{1440, 1080}));
    EXPECT_EQ(sizeUnder(rule, {4336, 5776}), (Size{1080, 1440}));
    EXPECT_EQ(sizeUnder(rule, {4592, 3448}), (Size{1440, 1080}));
    EXPECT_EQ(sizeUnder({.rule = Rule::ShortEdge, .edge = 1080, .exactRatio = true}, camera), (Size{1440, 1080}));
    EXPECT_EQ(sizeUnder({.rule = Rule::Box, .box = {1440, 1080}, .exactRatio = true}, camera), (Size{1440, 1080}));
    EXPECT_EQ(sizeUnder({.rule = Rule::Percent, .percent = 50, .exactRatio = true}, camera), (Size{2888, 2166}));
    EXPECT_EQ(sizeUnder({.rule = Rule::Keep, .exactRatio = true}, camera), camera);

    rule.edge = 3440;
    EXPECT_EQ(sizeUnder(rule, {5776, 2418}), (Size{3440, 1440}));
    rule.edge = 2000;
    EXPECT_EQ(sizeUnder(rule, {4020, 3000}), (Size{2000, 1493})) << "0.5 % off is meant so";
}

// Why: the strip is to be cut off evenly and the picture not stretched. Input: a gray picture of 1200 x 901
// with a black row at the top and bottom, to a long edge of 1200. The truth: 1200 x 900, and
// the same as Document filling that size.
TEST(BatchEdits, AnExactRatioCropsRatherThanStretches) {
    JpegOptions options;
    options.width = 1200;
    options.height = 901;
    options.pixel = [](int x, int y) { return y == 0 || y == 900 ? Rgb{0, 0, 0} : x < 600 ? Rgb{200, 200, 200} : Rgb{90, 90, 90}; };
    const std::shared_ptr<ImageSource> source = openJpegSource(encodeJpeg(options)).value();
    const auto converted = convertedPicture(source, 0, {.size = {.rule = Rule::LongEdge, .edge = 1200, .exactRatio = true}});
    ASSERT_TRUE(converted) << converted.error();
    const ImageBuffer pixels = pixelsOf(**converted);
    EXPECT_EQ(pixels.size(), (Size{1200, 900}));
    Document filled(source, 0);
    filled.apply(ResizeEdit{{1200, 900}, true});
    EXPECT_TRUE(samePixels(pixels, pixelsOf(*filled.source())));
}

// Why: some sites sharpen by themselves and prints want more, so the choice has to reach the resize.
// Input: a photo with a sharp edge halved with each setting. The truth: Document with the same setting,
// and three different pictures.
TEST(BatchEdits, TheSharpeningChosenIsUsed) {
    std::vector<ImageBuffer> results;
    for (const Sharpening sharpening : {Sharpening::None, Sharpening::Standard, Sharpening::High}) {
        const auto source = turnedJpeg();
        const auto converted = convertedPicture(source, 0, {.size = {.rule = Rule::LongEdge, .edge = 40}, .sharpening = sharpening});
        ASSERT_TRUE(converted) << converted.error();
        results.push_back(pixelsOf(**converted));
        Document document(source, 0);
        document.apply(ResizeEdit{{20, 40}, false, sharpening});
        EXPECT_TRUE(samePixels(results.back(), pixelsOf(*document.source())));
    }
    EXPECT_FALSE(samePixels(results[0], results[1]));
    EXPECT_FALSE(samePixels(results[1], results[2]));
}

// Why: with no rules on, a batch is still useful to change the format, and must turn the picture.
// The truth: the upright size and the pixels of the original turned.
TEST(BatchEdits, WithNoRulesThePictureIsOnlyTurnedUpright) {
    const auto converted = convertedPicture(turnedJpeg(), 0, {});
    ASSERT_TRUE(converted) << converted.error();
    EXPECT_EQ((*converted)->subimages()[0].orientation, Orientation::Normal);
    EXPECT_EQ(pixelsOf(**converted).size(), (Size{40, 80}));
}

// Why: a size too large to be saved must be refused before memory is taken for it. Input: a small
// picture enlarged a thousandfold, and a page that is not there. The truth: errors.
TEST(BatchEdits, WhatCannotBeMadeIsRefused) {
    EXPECT_FALSE(convertedPicture(turnedJpeg(), 0, {.size = {.rule = Rule::Percent, .percent = 100000, .enlarge = true}}));
    EXPECT_FALSE(convertedPicture(turnedJpeg(), 1, {}));
}
