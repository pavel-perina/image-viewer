#pragma once

#include <memory>
#include <optional>

#include "core/edit/image_ops.h"
#include "core/model/canvas.h"
#include "core/model/image_source.h"

namespace iv {

// What one set of rules makes of each picture of a batch, all through the edits of Document, so
// that a picture comes out as when edited alone.

struct BatchSize {
    enum class Rule {
        Keep,
        LongEdge,   // the longer edge becomes edge
        ShortEdge,  // the shorter edge becomes edge
        Box,        // the largest that fits in box, which is not turned for upright pictures
        Percent,
    };
    Rule rule = Rule::Keep;
    int edge = 0;
    Size box{};
    double percent = 100;
    // A picture within 0.15 % of 4:3, 3:2, 5:4, 16:9 or 1:1, either way up, takes exactly that ratio by
    // losing a few rows or columns at the edges, as the sensors of some cameras are a little off.
    bool exactRatio = false;
    bool enlarge = false;  // otherwise a picture smaller than asked for keeps its size
};

// The size of a picture under the rule, with its ratio kept but for exactRatio and at least one pixel each way. A rule
// without a size to go by, such as an edge of 0, keeps the picture's.
Size sizeUnder(const BatchSize& rule, Size upright);

struct BatchRecipe {
    BatchSize size;
    Sharpening sharpening = Sharpening::Standard;  // where the size is reduced
    bool gray = false;
    std::optional<FrameLook> frame{};  // outside the size above
};

// The size of a picture of an opened file once converted, with its frame.
Size convertedSize(const BatchRecipe& recipe, const SubimageInfo& subimage);

// The picture upright, resized, turned gray and framed, in this order. Nothing is decoded before it
// is read. An error if it is too large.
Result<std::shared_ptr<ImageSource>> convertedPicture(std::shared_ptr<ImageSource> source, int subimage, const BatchRecipe& recipe);

}  // namespace iv
