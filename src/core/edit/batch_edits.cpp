#include "core/edit/batch_edits.h"

#include <algorithm>
#include <cmath>

#include "core/color/color.h"
#include "core/edit/document.h"
#include "core/metadata/exif.h"

namespace iv {

namespace {

// Wide enough for the cameras known, 0.09 and 0.12 % off, and far from a crop made on purpose.
constexpr double kRatioTolerance = 0.0015;

// Width to height of the usual ratio a picture nearly has, or 0.
double usualRatio(Size size) {
    const double ratio = static_cast<double>(size.width) / size.height;
    for (const double usual : {1.0, 5.0 / 4, 4.0 / 3, 3.0 / 2, 16.0 / 9}) {
        for (const double wanted : {usual, 1 / usual}) {
            if (std::abs(ratio / wanted - 1) <= kRatioTolerance) {
                return wanted;
            }
        }
    }
    return 0;
}

}  // namespace

Size sizeUnder(const BatchSize& rule, Size upright) {
    if (upright.width < 1 || upright.height < 1) {
        return upright;
    }
    double width = upright.width;
    double height = upright.height;
    if (const double ratio = rule.exactRatio ? usualRatio(upright) : 0; ratio > 0) {
        width = std::min(width, height * ratio);
        height = std::min(height, width / ratio);
    }
    double scale = 1;
    switch (rule.rule) {
    case BatchSize::Rule::Keep: return upright;
    case BatchSize::Rule::LongEdge: scale = rule.edge / std::max(width, height); break;
    case BatchSize::Rule::ShortEdge: scale = rule.edge / std::min(width, height); break;
    case BatchSize::Rule::Box: scale = std::min(rule.box.width / width, rule.box.height / height); break;
    case BatchSize::Rule::Percent: scale = rule.percent / 100; break;
    }
    if (!(scale > 0) || (scale > 1 && !rule.enlarge)) {
        return upright;
    }
    const auto scaled = [scale](double edge) { return static_cast<int>(std::clamp(std::round(edge * scale), 1.0, 1e9)); };
    return {scaled(width), scaled(height)};
}

Size convertedSize(const BatchRecipe& recipe, const SubimageInfo& subimage) {
    const Size size = sizeUnder(recipe.size, displaySize(subimage.levels.front().size, subimage.orientation));
    return recipe.frame ? framedSize(size, *recipe.frame) : size;
}

Result<std::shared_ptr<ImageSource>> convertedPicture(std::shared_ptr<ImageSource> source, int subimage, const BatchRecipe& recipe) {
    const auto subimages = source->subimages();
    if (subimage < 0 || subimage >= static_cast<int>(subimages.size())) {
        return std::unexpected("there is no such page");
    }
    const SubimageInfo& info = subimages[static_cast<std::size_t>(subimage)];
    if (const auto fits = canEdit(info); !fits) {
        return std::unexpected(fits.error());
    }
    Document document(source, subimage);
    if (const auto fits = document.canResizeTo(convertedSize(recipe, info)); !fits) {
        return std::unexpected(fits.error());
    }
    if (const Size size = sizeUnder(recipe.size, document.size()); size != document.size()) {
        const bool crop = recipe.size.exactRatio && usualRatio(document.size()) > 0;
        document.apply(ResizeEdit{size, crop, recipe.sharpening});
    }
    if (recipe.gray) {
        document.apply(GrayEdit{GrayMethod::Luma, profileRgbToXyz(info.iccProfile).value_or(rgbToXyz(kSrgbPrimaries))});
    }
    if (recipe.frame) {
        document.apply(FrameEdit{*recipe.frame});
    }
    return document.source();
}

}  // namespace iv
