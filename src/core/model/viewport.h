#pragma once

#include <span>

#include "core/model/geometry.h"
#include "core/model/image_source.h"

namespace iv {

enum class FitMode {
    Manual,        // the user chose the zoom
    ShrinkToFit,   // fit the view, but never enlarge a smaller image
    Fit,           // fit the view, enlarging if necessary
    Fill,          // fill the view: the side that would leave room fits, the other runs over it
};

// Zoom and pan state, with lengths in device pixels. "Image" here means the image as
// displayed, after orientation has been applied.
class Viewport {
public:
    void setImageSize(Size size);
    void setViewSize(double width, double height);
    void setFitMode(FitMode mode);
    // Room left around the image when it is fitted, in device pixels on each side. Only fitting
    // keeps it: zoomed in, the image still fills the whole view.
    void setFitMargin(double margin);
    double fitMargin() const { return m_fitMargin; }

    // Multiplies the zoom, keeping the given view position over the same image point. A
    // step that would cross 100% stops there, so that scale is easy to land on.
    void zoomBy(double factor, double viewX, double viewY);
    // Moves the zoom by whole steps on the ladder of zoomStep, the same way.
    void zoomSteps(int steps, double viewX, double viewY);
    void panBy(double dx, double dy);

    // Moves the image alone, by device pixels, kept in image pixels so that it holds through
    // zooming, fitting and panning, and beyond where panning stops: to line up one picture with
    // another taken a little apart. At most the image's size each way.
    void shiftBy(double dx, double dy);
    void setShift(double imageX, double imageY);
    double shiftX() const { return m_shiftX; }
    double shiftY() const { return m_shiftY; }

    // Zoom and position to return to later, or to give to a view showing another picture; the
    // shift is not in it. A fit mode fits the view as it is by then.
    struct State {
        FitMode fitMode = FitMode::ShrinkToFit;
        double zoom = 1;
        double offsetX = 0;
        double offsetY = 0;
    };
    State state() const { return {m_fitMode, m_zoom, m_offsetX, m_offsetY}; }
    void restore(const State& state);

    // Nothing is left out of the view, so there is nowhere to pan to.
    bool showsWholeImage() const;

    FitMode fitMode() const { return m_fitMode; }
    double zoom() const { return m_zoom; }
    // Where the image's corner is in the view, shift included.
    double offsetX() const { return m_offsetX + m_shiftX * m_zoom; }
    double offsetY() const { return m_offsetY + m_shiftY * m_zoom; }
    double viewWidth() const { return m_viewWidth; }
    double viewHeight() const { return m_viewHeight; }

    // The part of the image that is visible, in image coordinates.
    RectD visibleRect() const;
    // The same as fractions of the image, from 0 to 1, or all of it if there is no image.
    RectD visibleFraction() const;

private:
    void applyFit();
    // The image point in the middle of the view, and putting one there.
    PointD middle() const;
    void setMiddle(PointD image);
    void clampOffset();

    Size m_image;
    double m_viewWidth = 0;
    double m_viewHeight = 0;
    double m_fitMargin = 0;
    FitMode m_fitMode = FitMode::ShrinkToFit;
    double m_zoom = 1;
    double m_offsetX = 0;  // without the shift
    double m_offsetY = 0;
    double m_shiftX = 0;
    double m_shiftY = 0;
};

// Whether two pictures of one size, shown each in half of a room, come out larger one over the
// other than next to each other: halves parted by `parting`, each fitted with `margin` on every side.
// Next to each other when both are the same, as screens are wider than tall.
bool stackedIsLarger(double roomWidth, double roomHeight, Size image, double parting, double margin);

// The zoom `steps` rungs away on a ladder of three per doubling, 2^(k/3): each step is the
// same, x1.26, and every third lands exactly on 25, 50, 100, 200 or 400%. From a zoom between
// rungs, one step up is the next rung above it and one down the next below.
double zoomStep(double zoom, int steps);

// For a touchpad, which zooms smoothly: the zoom shown for a swipe that would reach `free`
// without stops. It is held at each power of two (25, 50, 100, 200, 400%) while `free` is
// within `hold` doublings of it, so that those are easy to land on, and the rest of each half
// doubling is stretched to fill the gap, so that the zoom never jumps.
double detentZoom(double free, double hold);
// The other way: a `free` that shows `shown`, the middle of the stop for a power of two. Where
// a swipe starts from a zoom set otherwise.
double freeZoomFor(double shown, double hold);

struct TileRange {
    int firstCol = 0;
    int firstRow = 0;
    int lastCol = -1;
    int lastRow = -1;
};

// The lowest resolution level that still has at least as many pixels as the zoom shows.
int chooseLevel(std::span<const LevelInfo> levels, double zoom);
// For bilinear filtering, which skips pixels when reducing by much: moves to the next level
// earlier, so that a level is reduced by at most 1.6 and enlarged by at most 1.25.
int chooseBilinearLevel(std::span<const LevelInfo> levels, double zoom);

// Tiles of a level overlapping a rectangle given in level 0 coordinates.
TileRange tilesInRect(const LevelInfo& level, Size fullSize, const RectD& rect);

// The area a tile covers, in level 0 coordinates.
RectD tileRect(const LevelInfo& level, Size fullSize, int col, int row);

// How to draw through a resampling kernel: a level's tiles go into a texture at one texel per
// pixel of the level, aligned to it, and the kernel takes that texture to the view. A
// "texel" position below is in that texture, where a texel's centre is at +0.5.
struct ResampleGeometry {
    bool active = false;
    // At exactly the level's scale: only the sharpening step, one texel to one pixel.
    bool sharpenOnly = false;
    double ratio = 1;    // texels per device pixel
    double spacing = 1;  // how far the kernel is stretched, in texels; only when minifying
    int textureWidth = 0;
    int textureHeight = 0;
    double scale = 1;       // texels per image pixel
    double translateX = 0;  // texel = image * scale + translate; whole numbers, for alignment
    double translateY = 0;
    double phaseX = 0;  // the texel position of the view's corner
    double phaseY = 0;
    RectD imageTexels;     // the image in the texture
    double marginPixels = 0;  // how far beyond the view the kernel reads, in image pixels
};

// Inactive from 200%, where individual pixels are shown, and if the texture would be
// unreasonably large for the GPU. At exactly the level's scale, a soft level takes only the
// sharpening step, so that it looks as Magic Kernel Sharp makes every other zoom look, while any
// other level (the image itself, or one stored in the file) is shown as it is. The kernel
// reaches supportRadius of its own units.
ResampleGeometry resampleGeometry(const Viewport& viewport, Size imageSize, double levelScale, double supportRadius,
                                  bool softLevel = false);

}  // namespace iv
