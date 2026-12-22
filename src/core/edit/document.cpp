#include "core/edit/document.h"

#include <algorithm>
#include <limits>
#include <mutex>
#include <new>
#include <utility>

#include "core/metadata/exif.h"
#include "core/edit/image_ops.h"
#include "core/model/overview_source.h"
#include "core/save/save_image.h"
#include "core/model/whole_image_source.h"
#include "core/metadata/xmp.h"

namespace iv {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

Size sizeAfter(Size before, const Edit& edit) {
    return std::visit(Overloaded{[](const CropEdit& crop) { return Size{crop.rect.width, crop.rect.height}; },
                                 [](const ResizeEdit& resize) { return resize.size; },
                                 [&](const TiltEdit& tilt) { return planTilt(before, tilt.focalPixels, tilt.tilt, tilt.framing).size; },
                                 [&](const GrayEdit&) { return before; },
                                 [&](const ColorEdit&) { return before; },
                                 [&](const DrawEdit&) { return before; },
                                 [&](const FrameEdit& frame) { return framedSize(before, frame.look); },
                                 [&](const RotateFlipEdit& turn) { return displaySize(before, turn.orientation); }},
                      edit);
}

ImageBuffer draw(ImageBuffer pixels, const DrawEdit& edit) {
    for (const DrawEdit::Pixelated& part : edit.pixelated) {
        pixels = pixelate(pixels, part.rect, part.block);
    }
    if (edit.colour) {
        pixels = toColour(pixels);
    }
    if (!edit.markers.isNull()) {
        pixels = blendLayer(pixels, edit.markers, edit.x, edit.y, LayerBlend::Multiply, edit.range);
    }
    if (!edit.drawing.isNull()) {
        pixels = blendLayer(pixels, edit.drawing, edit.x, edit.y, LayerBlend::Over, edit.range);
    }
    return pixels;
}

// A profile for gray pixels, which fits no others: its colour space is at byte 16.
bool isGrayProfile(std::span<const std::uint8_t> profile) {
    return profile.size() >= 20 && std::equal(profile.begin() + 16, profile.begin() + 20, "GRAY");
}

PixelFormat colourFormat(PixelFormat format) {
    switch (format) {
    case PixelFormat::Gray8: return PixelFormat::Bgrx8;
    case PixelFormat::Gray16: return PixelFormat::Rgba16;
    case PixelFormat::Gray32F: return PixelFormat::Rgba32F;
    default: return format;
    }
}

// Empty when stopped.
ImageBuffer applyEdit(const ImageBuffer& pixels, const Edit& edit, const std::stop_token& stop) {
    return std::visit(Overloaded{[&](const CropEdit& crop) {
                                     return pixels.view(crop.rect.x, crop.rect.y, crop.rect.width, crop.rect.height);
                                 },
                                 [&](const ResizeEdit& scale) {
                                     ImageBuffer from = pixels;
                                     if (scale.fill) {
                                         const PixelRect part = fitAspect({0, 0, pixels.width(), pixels.height()},
                                                                          {scale.size.width, scale.size.height});
                                         from = pixels.view(part.x, part.y, part.width, part.height);
                                     }
                                     if (from.width() == scale.size.width && from.height() == scale.size.height) {
                                         return from;
                                     }
                                     return resize(from, scale.size, stop, scale.sharpening);
                                 },
                                 [&](const TiltEdit& tilt) {
                                     if (tilt.tilt.isZero()) {
                                         return pixels;
                                     }
                                     const TiltPlan plan = planTilt(pixels.size(), tilt.focalPixels, tilt.tilt, tilt.framing);
                                     // From pixels of the result to those of the picture.
                                     const Homography toSource =
                                         plan.transform.inverse() *
                                         Homography{{1, 0, plan.kept.x, 0, 1, plan.kept.y, 0, 0, 1}};
                                     if (plan.size.width < 1 || plan.size.height < 1) {
                                         return pixels;  // no whole picture; the view refuses it
                                     }
                                     if (!tilt.framing.crop) {
                                         return warp(toColour(pixels), toSource.m, plan.size, stop, WarpEdge::Clear);
                                     }
                                     return warp(pixels, toSource.m, plan.size, stop);
                                 },
                                 [&](const GrayEdit& gray) { return toGray(pixels, gray.method, gray.workingSpace, stop); },
                                 [&](const ColorEdit& color) { return applyColor(pixels, color, stop); },
                                 [&](const DrawEdit& drawn) { return draw(pixels, drawn); },
                                 [&](const FrameEdit& frame) { return framed(pixels, frame.look); },
                                 [&](const RotateFlipEdit& turn) { return applyOrientation(pixels, turn.orientation, stop); }},
                      edit);
}

}  // namespace

// The full-size picture turned upright, decoded the first time it is needed and then shared by
// every source the document hands out.
struct Document::Upright {
    std::shared_ptr<ImageSource> base;
    int subimage = 0;
    std::mutex mutex;
    ImageBuffer pixels;

    Result<ImageBuffer> get(const std::stop_token& stop) {
        const std::scoped_lock lock(mutex);
        if (pixels.isNull()) {
            try {
                auto decoded = readLevel(*base, subimage, 0, stop);
                if (!decoded) {
                    return decoded;
                }
                pixels = applyOrientation(*decoded, base->subimages()[static_cast<std::size_t>(subimage)].orientation);
            } catch (const std::bad_alloc&) {
                return std::unexpected("not enough memory to edit the image");
            }
        }
        return pixels;
    }
};

Result<void> canEdit(const SubimageInfo& subimage) {
    if (!canSaveWhole(subimage)) {
        return std::unexpected("the image is too large to be edited");
    }
    return {};
}

Document::Document(std::shared_ptr<ImageSource> base, int subimage)
    : m_base(std::move(base)), m_subimage(subimage), m_upright(std::make_shared<Upright>()) {
    m_upright->base = m_base;
    m_upright->subimage = m_subimage;
}

void Document::apply(Edit edit) {
    m_edits.resize(m_position);
    if (m_savedPosition > m_position) {
        m_savedPosition = std::numeric_limits<std::size_t>::max();
    }
    m_edits.push_back(std::move(edit));
    ++m_position;
}

void Document::undo() {
    if (canUndo()) {
        --m_position;
    }
}

void Document::redo() {
    if (canRedo()) {
        ++m_position;
    }
}

Size Document::size() const {
    const SubimageInfo& info = m_base->subimages()[static_cast<std::size_t>(m_subimage)];
    Size size = displaySize(info.levels.front().size, info.orientation);
    for (const Edit& edit : edits()) {
        size = sizeAfter(size, edit);
    }
    return size;
}

double Document::scale() const {
    const SubimageInfo& info = m_base->subimages()[static_cast<std::size_t>(m_subimage)];
    Size size = displaySize(info.levels.front().size, info.orientation);
    double scale = 1;
    for (const Edit& edit : edits()) {
        if (const auto* resize = std::get_if<ResizeEdit>(&edit)) {
            double width = size.width;
            if (resize->fill) {
                width = fitAspect({0, 0, size.width, size.height}, {resize->size.width, resize->size.height}).width;
            }
            scale *= resize->size.width / width;
        }
        size = sizeAfter(size, edit);
    }
    return scale;
}

Result<void> Document::canResizeTo(Size size) const {
    if (size.width < 1 || size.height < 1) {
        return std::unexpected("the size has to be at least one pixel");
    }
    SubimageInfo info = m_base->subimages()[static_cast<std::size_t>(m_subimage)];
    info.levels.front().size = size;
    if (!canSaveWhole(info)) {
        return std::unexpected("the image would be too large to be saved");
    }
    return {};
}

std::shared_ptr<ImageSource> Document::source() const {
    SubimageInfo info = m_base->subimages()[static_cast<std::size_t>(m_subimage)];
    const Size edited = size();
    // The pixels are upright now, and the metadata says so, as the file written from it will.
    info.orientation = Orientation::Normal;
    info.exif.orientation = Orientation::Normal;
    resetExifForPixels(info.rawExif, edited.width, edited.height);
    // A pixel resized spans more or less than before; cropping or framing changes no pixel.
    if (const double scale = this->scale(); scale != 1) {
        scaleExifResolution(info.rawExif, scale);
    }
    resetXmpOrientation(info.xmp);
    info.stored.storedLevels = 1;
    // A straightening that keeps the empty corners makes them transparent; a frame takes
    // alpha away, unless its shadow is on transparency. In the order of the edits.
    bool drawnInColour = false;
    for (const Edit& edit : this->edits()) {
        if (const auto* tilt = std::get_if<TiltEdit>(&edit); tilt && !tilt->framing.crop && !tilt->tilt.isZero()) {
            info.alpha = true;
            drawnInColour = true;
        } else if (const auto* frame = std::get_if<FrameEdit>(&edit)) {
            info.alpha = framedWithAlpha(frame->look);
            drawnInColour = drawnInColour || framedInColour(frame->look);
        } else if (const auto* drawn = std::get_if<DrawEdit>(&edit); drawn && drawn->colour) {
            drawnInColour = true;
        }
    }
    if (drawnInColour && isGray(info.format)) {
        info.format = colourFormat(info.format);
        info.stored.colorModel = "RGB";
        if (isGrayProfile(info.iccProfile)) {
            info.iccProfile.clear();
        }
    }

    std::vector<Edit> edits(this->edits().begin(), this->edits().end());
    auto decoder = [upright = m_upright, edits = std::move(edits)](const std::stop_token& stop) -> Result<ImageBuffer> {
        auto pixels = upright->get(stop);
        if (!pixels) {
            return pixels;
        }
        ImageBuffer result = *pixels;
        try {
            for (const Edit& edit : edits) {
                result = applyEdit(result, edit, stop);
                if (result.isNull()) {
                    return std::unexpected("stopped");
                }
            }
        } catch (const std::bad_alloc&) {
            return std::unexpected("not enough memory to edit the image");
        }
        return result;
    };
    return withOverviews(makeWholeImageSource(std::move(info), edited, std::move(decoder)));
}

}  // namespace iv
