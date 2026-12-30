#include "ui/viewer/image_view.h"

#include "core/color/gray_mix.h"
#include "core/color/oklab.h"
#include "core/color/local_tone.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLocale>
#include <QColor>
#include <QCursor>
#include <QMatrix4x4>
#include <QtMath>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPixmap>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSGSimpleTextureNode>
#include <QSGTexture>
#include <QSGTransformNode>
#include <QPointingDevice>
#include <QWheelEvent>
#include <QtDebug>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <memory>
#include <new>
#include <numbers>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "core/color/color.h"
#include "core/color/color_edit.h"
#include "core/edit/document.h"
#include "core/color/histogram.h"
#include "core/metadata/image_details.h"
#include "core/edit/image_layer.h"
#include "core/edit/image_ops.h"
#include "core/model/image_source.h"
#include "core/edit/perspective.h"
#include "ui/viewer/color_lut.h"
#include "ui/viewer/frame_look.h"
#include "core/color/pixel_probe.h"
#include "core/color/white_balance.h"
#include "core/model/shared_image.h"
#include "core/model/viewport.h"
#include "core/background/work_queue.h"
#include "ui/viewer/color_settings.h"
#include "ui/viewer/edited_image.h"
#include "ui/viewer/histogram_handle.h"
#include "ui/viewer/qimage_bridge.h"
#include "ui/viewer/tile_store.h"
#include "ui/tools/annotate/shape_painter.h"

namespace iv {

namespace {

// Whole steps from a wheel's turning, adding up the small steps a touchpad sends; turning back
// starts over, so that a little jitter the other way does not count.
int wholeSteps(int& turned, int delta, int perStep) {
    turned = (turned < 0) == (delta < 0) ? turned + delta : delta;
    const int steps = turned / perStep;
    turned -= steps * perStep;
    return steps;
}

// A touchpad, told apart from a mouse wheel: by the device where the system says, else by the
// phases of a scroll and the distance in pixels, which wheels do not send.
bool fromTouchpad(const QWheelEvent& event) {
    const QPointingDevice* device = event.pointingDevice();
    return (device && device->type() == QInputDevice::DeviceType::TouchPad) || event.phase() != Qt::NoScrollPhase
           || !event.pixelDelta().isNull();
}

constexpr int kOpenPriority = 1000;
constexpr int kTilePriority = 500;
constexpr int kHistogramPriority = 100;
constexpr int kProbePriority = 900;
constexpr int kStraightenPriority = 800;
constexpr int kStraightenBaseEdge = 1200;  // the long edge of the copy straightening works on
constexpr double kDefaultFocal35mm = 28;
// Degrees from vertical or horizontal for a line found. Pictures needing more are rare, and
// diagonal edges, such as traces on a board, would otherwise come in.
constexpr double kMaxLineLean = 15;
// A notch of a mouse wheel, in eighths of a degree: one zoom step, three to a doubling.
constexpr int kWheelNotch = 120;
// A touchpad zooms smoothly instead, a doubling for a swipe of three notches' worth, and holds
// at 25, 50, 100, 200 and 400% for a tenth of a doubling on each side, to be landed on.
constexpr double kTouchpadPerDoubling = 3 * kWheelNotch;
constexpr double kTouchpadHold = 0.1;
// Tile textures kept on the GPU. Past this, the least recently drawn ones are dropped.
constexpr qint64 kTextureBudgetBytes = 768ll * 1024 * 1024;
// Limits how much is uploaded per frame, so a burst of tiles cannot stall panning.
constexpr qint64 kUploadBytesPerFrame = 64ll * 1024 * 1024;
// From this zoom up, show individual pixels instead of blurring them.
constexpr double kNearestFilterZoom = 2.0;
// How far Magic Kernel Sharp 2013 reaches, in its own units.
constexpr double kResampleSupport = 2.5;

QVariantMap detailRow(const QString& section, const QString& label, const QString& value) {
    return {{QStringLiteral("section"), section}, {QStringLiteral("label"), label}, {QStringLiteral("value"), value}};
}

// A magnifying glass, as Qt has no such cursor. Light on dark, to show on any image.
QCursor loupeCursor(qreal devicePixelRatio) {
    constexpr int kSize = 24;
    constexpr QPointF kCentre(10, 10);
    QImage image(qCeil(kSize * devicePixelRatio), qCeil(kSize * devicePixelRatio), QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(devicePixelRatio);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    const auto draw = [&](const QColor& color, qreal width) {
        painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap));
        painter.drawEllipse(kCentre, 7, 7);
        painter.drawLine(QPointF(15.5, 15.5), QPointF(22, 22));
    };
    draw(Qt::black, 3.5);
    draw(Qt::white, 1.75);
    painter.setPen(QPen(Qt::white, 1.5));
    painter.drawLine(kCentre - QPointF(3.5, 0), kCentre + QPointF(3.5, 0));
    painter.drawLine(kCentre - QPointF(0, 3.5), kCentre + QPointF(0, 3.5));
    painter.end();
    return QCursor(QPixmap::fromImage(image), static_cast<int>(kCentre.x()), static_cast<int>(kCentre.y()));
}

// "12kB 2021-12-24 12:34:56". Touches the file system, so it runs on the worker.
// The file's size and modification time, for the preview's line under the image's own,
// where the time gives way to the EXIF capture time when there is one.
std::pair<QString, QString> summarizeFile(const QString& path) {
    const QFileInfo info(path);
    QString size = QString::fromStdString(shortDataSize(static_cast<std::uint64_t>(info.size())));
    size.remove(QLatin1Char(' '));
    return {size, info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))};
}

// Touches the file system, so it runs on the worker.
QVariantList describeFile(const QString& path) {
    const QFileInfo info(path);
    const QString section = QStringLiteral("File");
    return {detailRow(section, QStringLiteral("Name"), info.fileName()),
            detailRow(section, QStringLiteral("Folder"), QDir::toNativeSeparators(info.absolutePath())),
            detailRow(section, QStringLiteral("Size"), QLocale().formattedDataSize(info.size())),
            detailRow(section, QStringLiteral("Modified"), info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")))};
}

struct TextureEntry {
    std::unique_ptr<QSGTexture> texture;
    qint64 bytes = 0;
    std::uint64_t lastDrawnFrame = 0;
};

// A tile's texture in one format: while another is prepared, a tile may have one of each.
using TextureKey = std::pair<TileFormat, TileKey>;

// Owns the textures, so that they live and die with the scene graph.
class ImageRootNode final : public QSGTransformNode {
public:
    std::uint64_t document = 0;
    std::map<TextureKey, TextureEntry> textures;
    std::vector<TileKey> drawn;
    TileFormat drawnFormat = TileFormat::Eight;
    QSGTexture::Filtering filtering = QSGTexture::Linear;
    qint64 textureBytes = 0;
    std::uint64_t frame = 0;

    void clearTextures() {
        removeTileNodes();
        drawn.clear();
        textures.clear();
        textureBytes = 0;
    }

    void removeTileNodes() {
        while (QSGNode* child = firstChild()) {
            delete child;
        }
    }
};

}  // namespace

struct ImageView::Impl {
    explicit Impl(ImageView* view) : q(view) {}

    ImageView* q;
    WorkQueue& queue = WorkQueue::global();
    WorkQueue::GroupId group = queue.createGroup();

    QString path;
    Status status = Status::Null;
    QString error;
    std::uint64_t latestRequest = 0;

    // The file shown or being loaded, held for other views to share what is decoded of it.
    std::shared_ptr<SharedImage> wanted;

    // Lets go of the file wanted before only once the event being handled is over. Going between
    // the preview and the large view takes the file from one view and gives it to the other, in
    // either order, and it has to be wanted throughout to be handed over.
    void want(std::shared_ptr<SharedImage> next) {
        QMetaObject::invokeMethod(q, [before = std::exchange(wanted, std::move(next))] {}, Qt::QueuedConnection);
    }

    // The file and its page, which the edits, if any, apply to.
    std::shared_ptr<ImageSource> fileSource;
    int filePage = 0;
    std::optional<Document> edit;
    std::shared_ptr<ImageSource> editSource;  // the edited page as it is now, shown or about to be

    // The displayed document: the page of the file, or the edited page. It stays until a newly
    // requested one is ready to show.
    std::uint64_t document = 0;
    std::shared_ptr<ImageSource> source;
    // Everything below describes the displayed document, and is set anew for each one.
    int page = 0;  // of source, which is always 0 for an edited page
    bool autoContrast = false;
    bool keepAutoContrast = false;  // a setting, not of the document
    bool wideTiles = false;  // half-float textures, as tileImage makes them
    bool linearPreview = qgetenv("IV_LINEAR_PREVIEW") != "0";  // a setting, not of the document
    bool preparingAdjustments = false;  // set by the tool, not of the document
    bool changeOverPosted = false;  // the render thread found the tiles prepared ready
    // Linear for pictures of more than 8 bits, which have half floats anyway, and for others
    // while adjustments are being prepared; never through a profile of tables, which would clip
    // (adjust-colours.md, Preview).
    TileFormat wantedFormat() const {
        if (!wideTiles) {
            return TileFormat::Eight;
        }
        const PixelFormat format = subimage().format;
        const bool deep = format != PixelFormat::Bgrx8 && format != PixelFormat::Gray8;
        const bool extends = !colorTransform || colorTransform->appliesToFloats();
        return linearPreview && extends && (deep || preparingAdjustments) ? TileFormat::Linear : TileFormat::Wide;
    }
    DisplayRange autoDisplayRange;
    DisplayRange displayRange;
    std::shared_ptr<const ColorTransform> colorTransform;
    Backdrop backdrop;  // its x and y are set for each tile

    // The backdrop for a tile, its squares continuing those of the tiles before it.
    Backdrop backdropFor(const TileKey& key) const {
        const LevelInfo& level = levels()[static_cast<std::size_t>(key.level)];
        Backdrop placed = backdrop;
        placed.x = key.col * level.tileSize.width;
        placed.y = key.row * level.tileSize.height;
        return placed;
    }
    std::vector<std::pair<TileKey, ImageBuffer>> preview;
    bool previewIsRough = false;  // a likeness of the level, to be replaced by the level itself
    Size fullSize;
    double fitMargin = 0;  // item pixels
    Affine imageToDisplay;
    Viewport viewport;
    QPointF lastDragPosition;
    QVariantList fileDetails;
    QVariantList details;
    QString fileSummary;   // the file's size
    QString fileModified;  // shown when the image has no capture time
    QString summary;
    QString cameraSummary;
    bool wheelNavigates = false;
    int wheelTurned = 0;  // towards a whole notch, as a touchpad sends small steps
    int zoomTurned = 0;   // the same, towards a zoom step
    // Where a touchpad's swipe has taken the zoom, as if it had no stops, and the zoom it then
    // showed: when the zoom has since changed otherwise, the swipe starts again from there.
    double touchpadFree = 1;
    double touchpadShown = 0;

    // While the button is held on an image that fits, it shows at 100% around that place.
    struct Loupe {
        Viewport::State returnTo;
        QString path;
        int page = 0;
    };
    std::optional<Loupe> loupe;
    bool pressed = false;
    enum class CursorKind { Arrow, Loupe, OpenHand, ClosedHand };
    CursorKind cursorKind = CursorKind::Arrow;

    bool resampling = false;
    ResampleGeometry resample;  // inactive unless it is in use

    bool histogramEnabled = false;
    bool histogramValid = false;    // the histogram below belongs to the current page
    bool histogramPending = false;  // a worker is computing it
    std::uint64_t histogramRequest = 0;
    std::shared_ptr<const Histogram> histogram;

    TileStore tiles;
    std::uint64_t probeRequest = 0;
    // A reduced copy of the image as shown, ready to display, for straightening.
    ImageBuffer straightenBase;
    ImageBuffer drawBase;  // the picture at full size and upright, as stored, while annotating
    std::uint64_t drawRequest = 0;
    double straightenBaseScale = 1;  // its pixels per pixel of the image
    std::uint64_t straightenRequest = 0;

    // Colour adjustment: the cube loaded for it, and the edit the shader shows, if any.
    std::shared_ptr<const ColorCube> colorCube;
    QString colorCubeName;
    std::optional<ColorEdit> colorPreview;
    QImage colorPreviewLut;
    // The graph of Tone: the tones it starts from are measured in a group of their own, again
    // only when the picture, its white balance or the norm changes; the graph itself is redrawn
    // from them at once for every change of exposure or tone.
    bool toneGraphEnabled = false;
    WorkQueue::GroupId toneGroup = queue.createGroup();
    std::optional<ColorEdit> toneMeasuredFor;
    std::uint64_t toneRequest = 0;
    std::shared_ptr<const StopsHistogram> toneBefore;
    std::shared_ptr<const ToneGraph> toneGraph;
    // What Clarity, Local tone and Haze read, for the shader: made once for a picture, on a
    // reduced level in a group of its own, the first time the edit reads any of it. The texture
    // holds the coefficients in red and green: the base's, the haze's below, then the base of the
    // gray that colours are mixed to, and the wide base of Area contrast.
    WorkQueue::GroupId toneBaseGroup = queue.createGroup();
    std::uint64_t toneBaseRequest = 0;
    bool toneBaseAsked = false;
    bool toneBaseRunning = false;
    // The mix of colours to gray the maps were last asked for with, and that of those there are.
    // They are made again when it changes, one at a time and always for the latest; until they
    // arrive, the shader measures detail by the mix of those it has, so the two always agree.
    std::optional<GrayMix> toneBaseAskedMix;
    std::optional<GrayMix> toneBaseMix;
    // The level they are made from and what the mix does not change, kept while it may.
    struct ToneBaseSource {
        ImageBuffer pixels;
        ToneBase base;
        GuidedMap area;
        GuidedMap surround;
        std::shared_ptr<const HazeMap> haze;
    };
    std::shared_ptr<const ToneBaseSource> toneBaseSource;
    QImage toneBaseImage;
    std::shared_ptr<const HazeMap> hazeMap;

    // Comparing: the view that follows this one's zoom and scroll, and back.
    QPointer<ImageView> linked;
    bool following = false;  // taking the linked view's state, so not to send it back
    // Lines the picture up with the linked one again, after a drag with Shift moved it.
    void clearShift(bool redraw) {
        if (viewport.shiftX() != 0 || viewport.shiftY() != 0) {
            viewport.setShift(0, 0);
            emit q->shiftChanged();
            if (redraw) {
                viewChanged();
            }
        }
    }

    // The linked view, when it shows a picture of the same size as this one.
    Impl* matchingLink() const {
        if (!linked || !source || status != Status::Ready) {
            return nullptr;
        }
        Impl& other = *linked->m_impl;
        return other.source && other.status == Status::Ready && other.shownSize() == shownSize() ? &other : nullptr;
    }
    // The zoom and place a picture just loaded takes: the linked view's, when it shows a picture of
    // the same size or still shows one while loading the next, as when two compared pictures
    // change places at once.
    const Impl* zoomToJoin() const {
        if (!linked) {
            return nullptr;
        }
        const Impl& other = *linked->m_impl;
        const bool showing = other.status == Status::Ready || other.status == Status::Loading;
        return other.source && showing && other.shownSize() == shownSize() ? &other : nullptr;
    }

    // Takes the zoom and place of the other view; each keeps its own shift.
    void follow(const Impl& from) {
        const Viewport::State state = from.viewport.state();
        const Viewport::State mine = viewport.state();
        if (mine.fitMode == state.fitMode && mine.zoom == state.zoom && mine.offsetX == state.offsetX &&
            mine.offsetY == state.offsetY) {
            return;
        }
        following = true;
        viewport.restore(state);
        viewChanged();
        following = false;
    }

    // The picture's RGB to XYZ, for white balance: from its profile, else sRGB.
    Matrix3 workingSpace() const {
        if (source) {
            if (const auto m = profileRgbToXyz(subimage().iccProfile)) {
                return *m;
            }
        }
        return rgbToXyz(kSrgbPrimaries);
    }

    // The RGB the shader sees: the screen's when the picture is converted for it, else the
    // picture's own.
    Matrix3 previewSpace() const {
        if (!colorTransform) {
            return workingSpace();
        }
        const ColorTarget target = ColorSettings::target();
        if (target.displayProfile) {
            if (const auto m = profileRgbToXyz(*target.displayProfile)) {
                return *m;
            }
        }
        return rgbToXyz(kSrgbPrimaries);
    }

    bool gray() const { return source && isGray(subimage().format); }

    // The same edit for previewing and applying.
    ColorEdit colorEditFor(const QVariantMap& settings) const {
        const auto value = [&](const char* key, double fallback) {
            return settings.value(QLatin1StringView(key), fallback).toDouble();
        };
        ColorEdit result;
        result.whiteBalance = {value("temperature", 6500), value("tint", 0)};
        result.exposure = std::clamp(value("exposure", 0), -kMaxExposure, kMaxExposure);
        const auto stops = [&](const char* key) { return std::clamp(value(key, 0), -kMaxZoneStops, kMaxZoneStops); };
        result.zones = {stops("highlights"), stops("midtones"), stops("shadows"), stops("whites"),
                        std::clamp(value("blacks", 0), -1.0, 1.0), std::clamp(value("contrast", 0), -1.0, 1.0)};
        result.workingSpace = workingSpace();
        result.tone = levelsCurve(value("black", 0), value("white", 1), value("gamma", 1), value("outBlack", 0), value("outWhite", 1));
        result.chroma = value("saturation", 1);
        result.vibrance = std::clamp(value("vibrance", 0), -1.0, 1.0);
        result.local = {std::clamp(value("clarity", 0), -1.0, 1.0), std::clamp(value("local", 0), 0.0, 1.0),
                        std::clamp(value("areaContrast", 0), -1.0, 1.0), std::clamp(value("darkAreas", 0), -1.0, 1.0),
                        std::clamp(value("lightAreas", 0), -1.0, 1.0)};
        result.haze = {std::clamp(value("haze", 0), -1.0, 1.0), std::clamp(value("hazeLimit", 2), kHazeLimitLeast, kHazeLimitMost),
                       std::clamp(value("hazeSky", 0.5), 0.0, 1.0)};
        result.protectSkin = settings.value(QStringLiteral("protectSkin"), true).toBool();
        result.shoulder = !source || (subimage().format != PixelFormat::Rgba32F && subimage().format != PixelFormat::Gray32F);
        // No cube at all when none of it is taken or the picture is gray, rather than a cube
        // marked unused: the preview's lookup image holds the curves after the cube's slices,
        // and the shader finds them by the cube's size, so the two must agree.
        const double strength = std::clamp(value("cubeStrength", 1), 0.0, 1.0);
        const QVariantList mix = settings.value(QStringLiteral("grayMix")).toList();
        if (mix.size() == static_cast<qsizetype>(GrayMix::kColours) && !gray()) {
            result.grayMix.emplace();
            for (std::size_t i = 0; i < GrayMix::kColours; ++i) {
                result.grayMix->stops[i] = std::clamp(mix[static_cast<qsizetype>(i)].toDouble(), -kMaxGrayMixStops, kMaxGrayMixStops);
            }
        }
        if (!result.grayMix && settings.value(QStringLiteral("cube"), true).toBool() && strength > 0 && !gray()) {
            result.cube = colorCube;
            result.cubeStrength = strength;
        }
        return result;
    }

    void setColorPreview(std::optional<ColorEdit> newEdit) {
        if (newEdit == colorPreview) {
            return;
        }
        const bool newLut = !newEdit || !colorPreview || newEdit->tone != colorPreview->tone || newEdit->zones != colorPreview->zones ||
                            newEdit->lightness != colorPreview->lightness || newEdit->cube != colorPreview->cube;
        colorPreview = std::move(newEdit);
        if (newLut) {
            colorPreviewLut = colorPreview ? colorLutImage(*colorPreview) : QImage();
        }
        emit q->colorPreviewChanged();
        updateToneGraph();
        updateToneBase();
    }

    // Starts making the base when the edit first reads it; with pictureChanged, forgets the one
    // made for the picture before.
    void updateToneBase(bool pictureChanged = false) {
        if (pictureChanged) {
            queue.cancelGroup(toneBaseGroup);
            ++toneBaseRequest;
            toneBaseAsked = false;
            toneBaseRunning = false;
            toneBaseSource.reset();
            if (!toneBaseImage.isNull()) {
                toneBaseImage = {};
                hazeMap.reset();
                emit q->colorPreviewChanged();
            }
        }
        if (!colorPreview) {
            toneBaseSource.reset();
        }
        if (!source || !colorPreview || !readsPictureGrid(*colorPreview)) {
            return;
        }
        if (toneBaseAsked && (toneBaseRunning || toneBaseAskedMix == colorPreview->grayMix)) {
            return;
        }
        toneBaseAsked = true;
        toneBaseRunning = true;
        toneBaseAskedMix = colorPreview->grayMix;
        // The smallest level that still fills the base's grid.
        int level = 0;
        const auto all = levels();
        for (int i = 0; i < static_cast<int>(all.size()); ++i) {
            if (std::max(all[static_cast<std::size_t>(i)].size.width, all[static_cast<std::size_t>(i)].size.height) >= kToneBaseGrid) {
                level = i;
            }
        }
        const Matrix3 space = workingSpace();
        const std::uint64_t request = toneBaseRequest;
        queue.submit(toneBaseGroup, kHistogramPriority,
                     [this, source = source, page = page, level, orientation = subimage().orientation, space, mix = toneBaseAskedMix, kept = toneBaseSource, request](std::stop_token stop) {
            QImage image;
            std::shared_ptr<const ToneBaseSource> made = kept;
            try {
                if (!made) {
                    if (auto pixels = readLevel(*source, page, level, stop); pixels && !stop.stop_requested()) {
                        auto fresh = std::make_shared<ToneBaseSource>();
                        fresh->pixels = applyOrientation(*pixels, orientation, stop);
                        const PictureGrid grid = pictureGridOf(fresh->pixels, space);
                        fresh->base = toneBaseOf(grid);
                        fresh->area = areaBaseOf(grid, fresh->base);
                        fresh->surround = surroundBaseOf(grid);
                        fresh->haze = std::make_shared<const HazeMap>(hazeMapOf(grid, fresh->base));
                        made = std::move(fresh);
                    }
                }
                if (made && !stop.stop_requested()) {
                    ToneBase mixed;
                    GuidedMap mixedArea;
                    GuidedMap mixedSurround;
                    if (mix) {
                        const PictureGrid grid = pictureGridOf(made->pixels, space, mix);
                        mixed = toneBaseOf(grid);
                        mixedArea = areaBaseOf(grid, mixed);
                        mixedSurround = surroundBaseOf(grid);
                    }
                    const GuidedCoefficients& tone = made->base.coefficients;
                    const std::array maps{&tone, &made->haze->darkness.coefficients, mix ? &mixed.coefficients : &tone,
                                          mix ? &mixedArea.coefficients : &made->area.coefficients,
                                          mix ? &mixedSurround.coefficients : &made->surround.coefficients};
                    // One map below another; alpha stays 1, as an upload may premultiply by it.
                    const int h = tone.a.height;
                    image = QImage(tone.a.width, static_cast<int>(maps.size()) * h, QImage::Format_RGBA32FPx4);
                    for (int y = 0; y < image.height(); ++y) {
                        const GuidedCoefficients& map = *maps[static_cast<std::size_t>(y / h)];
                        auto* line = reinterpret_cast<float*>(image.scanLine(y));
                        for (int x = 0; x < tone.a.width; ++x) {
                            line[4 * x] = map.a.at(x, y % h);
                            line[4 * x + 1] = map.b.at(x, y % h);
                            line[4 * x + 2] = 0;
                            line[4 * x + 3] = 1;
                        }
                    }
                }
            } catch (const std::bad_alloc&) {
                qWarning() << "Not enough memory for the maps of Clarity and Haze";
            }
            QMetaObject::invokeMethod(q, [this, request, mix, image = std::move(image), made = std::move(made)] {
                if (request != toneBaseRequest) {
                    return;
                }
                toneBaseRunning = false;
                if (image.isNull()) {
                    return;
                }
                toneBaseMix = mix;
                if (colorPreview && colorPreview->grayMix) {
                    toneBaseSource = made;
                }
                toneBaseImage = image;
                hazeMap = made->haze;
                emit q->colorPreviewChanged();
                updateToneBase();  // for what changed meanwhile
            });
        });
    }

    template <typename MakeResult>
    void measurePatch(QRectF rect, MakeResult makeResult, void (ImageView::*report)(const QVariantMap&));

    // The edit the graph shows: the preview's, or none.
    ColorEdit graphedEdit() const {
        if (colorPreview) {
            return *colorPreview;
        }
        ColorEdit none;
        none.workingSpace = workingSpace();
        return none;
    }

    void updateToneGraph(bool pictureChanged = false) {
        if (!toneGraphEnabled || !source) {
            queue.cancelGroup(toneGroup);
            ++toneRequest;
            toneMeasuredFor.reset();
            toneBefore.reset();
            if (toneGraph) {
                toneGraph.reset();
                emit q->toneGraphChanged();
            }
            return;
        }
        const ColorEdit graphed = graphedEdit();
        ColorEdit measured;
        measured.whiteBalance = gray() ? WhiteBalance{} : graphed.whiteBalance;
        measured.workingSpace = graphed.workingSpace;
        measured.grayMix = graphed.grayMix;
        measured.toneNorm = graphed.toneNorm;
        if (measured != toneMeasuredFor || pictureChanged) {
            toneMeasuredFor = measured;
            queue.cancelGroup(toneGroup);
            const std::uint64_t request = ++toneRequest;
            queue.submit(toneGroup, kHistogramPriority, [this, source = source, page = page, measured, request](std::stop_token stop) {
                Result<std::shared_ptr<const StopsHistogram>> result = std::unexpected("cancelled");
                try {
                    auto computed = computeStopsHistogram(*source, page, stop, measured);
                    if (computed) {
                        result = std::make_shared<const StopsHistogram>(std::move(*computed));
                    } else {
                        result = std::unexpected(computed.error());
                    }
                } catch (const std::bad_alloc&) {
                    result = std::unexpected("not enough memory for histogram");
                }
                QMetaObject::invokeMethod(q, [this, request, result = std::move(result)] {
                    if (request != toneRequest || !result) {
                        return;
                    }
                    toneBefore = *result;
                    redrawToneGraph();
                });
            });
        }
        redrawToneGraph();  // with the tones measured last until the new ones arrive
    }

    void redrawToneGraph() {
        if (!toneBefore) {
            return;
        }
        toneGraph = std::make_shared<const ToneGraph>(iv::toneGraph(*toneBefore, graphedEdit()));
        emit q->toneGraphChanged();
    }

    Size shownSize() const { return source ? displaySize(fullSize, subimage().orientation) : Size{}; }

    // In pixels of the image as shown, from the 35mm equivalent, which refers to the picture
    // the camera took: the file's page before any edit, scaled by resizing since.
    double focalPixelsFor(double focal35mm) const {
        if (!fileSource) {
            return 1;
        }
        const SubimageInfo& original = fileSource->subimages()[static_cast<std::size_t>(filePage)];
        const double focal = focalPixels(displaySize(original.levels.front().size, original.orientation),
                                         focal35mm > 0 ? focal35mm : kDefaultFocal35mm);
        return focal * (edit ? edit->scale() : 1.0);
    }

    double devicePixelRatio() const {
        return q->window() ? q->window()->effectiveDevicePixelRatio() : 1.0;
    }

    const SubimageInfo& subimage() const { return source->subimages()[static_cast<std::size_t>(page)]; }

    std::span<const LevelInfo> levels() const { return subimage().levels; }

    void setStatus(Status newStatus, const QString& message = {}) {
        status = newStatus;
        error = message;
        emit q->statusChanged();
    }

    void updateViewSize() {
        const double dpr = devicePixelRatio();
        viewport.setFitMargin(fitMargin * dpr);
        viewport.setViewSize(q->width() * dpr, q->height() * dpr);
        viewChanged();
    }

    bool gpuAvailable() const {
        return q->window() && q->window()->rendererInterface()->graphicsApi() != QSGRendererInterface::Software;
    }

    double levelScale(int level) const {
        return static_cast<double>(levels()[static_cast<std::size_t>(level)].size.width) / fullSize.width;
    }

    // The kernel handles any reduction and wants the pixels; bilinear filtering does not.
    int targetLevel() const {
        return resampling && gpuAvailable() ? chooseLevel(levels(), viewport.zoom()) : chooseBilinearLevel(levels(), viewport.zoom());
    }

    void updateResampling() {
        resample = {};
        if (resampling && source && gpuAvailable()) {
            const int level = targetLevel();
            resample = resampleGeometry(viewport, displaySize(fullSize, subimage().orientation), levelScale(level), kResampleSupport,
                                        levels()[static_cast<std::size_t>(level)].soft);
        }
        emit q->resampleChanged();
    }

    bool canUseLoupe() const {
        return source && viewport.zoom() < 0.999 && viewport.showsWholeImage();
    }

    void updateCursor() {
        CursorKind kind = CursorKind::Arrow;
        if (loupe || canUseLoupe()) {
            kind = CursorKind::Loupe;
        } else if (source && !viewport.showsWholeImage()) {
            kind = pressed ? CursorKind::ClosedHand : CursorKind::OpenHand;
        }
        if (kind == cursorKind) {
            return;
        }
        cursorKind = kind;
        switch (kind) {
        case CursorKind::Arrow: q->unsetCursor(); break;
        case CursorKind::Loupe: q->setCursor(loupeCursor(q->window() ? q->window()->devicePixelRatio() : 1.0)); break;
        case CursorKind::OpenHand: q->setCursor(Qt::OpenHandCursor); break;
        case CursorKind::ClosedHand: q->setCursor(Qt::ClosedHandCursor); break;
        }
    }

    void startLoupe(QPointF position) {
        const double dpr = devicePixelRatio();
        loupe = Loupe{viewport.state(), path, page};
        viewport.setFitMode(FitMode::Manual);
        viewport.zoomBy(1 / viewport.zoom(), position.x() * dpr, position.y() * dpr);
    }

    void endPress() {
        pressed = false;
        if (loupe) {
            // Another image may have come by key in the meantime, with a view of its own.
            if (loupe->path == path && loupe->page == page) {
                viewport.restore(loupe->returnTo);
            }
            loupe.reset();
        }
        viewChanged();
    }

    void viewChanged() {
        updateResampling();
        updateCursor();
        emit q->zoomChanged();
        if (source) {
            requestVisibleTiles();
        }
        q->update();
        if (Impl* other = following ? nullptr : matchingLink()) {
            other->follow(*this);
        }
    }

    std::vector<TileKey> visibleTiles(int level, const RectD& storedRect) const {
        const LevelInfo& info = levels()[static_cast<std::size_t>(level)];
        const TileRange range = tilesInRect(info, fullSize, storedRect);
        std::vector<TileKey> keys;
        for (int row = range.firstRow; row <= range.lastRow; ++row) {
            for (int col = range.firstCol; col <= range.lastCol; ++col) {
                keys.push_back({level, col, row});
            }
        }
        return keys;
    }

    RectD visibleStoredRect() const {
        RectD visible = viewport.visibleRect();
        if (resample.active) {  // the kernel also reads what lies just outside the view
            const Size image = displaySize(fullSize, subimage().orientation);
            const double right = std::min<double>(image.width, visible.x + visible.width + resample.marginPixels);
            const double bottom = std::min<double>(image.height, visible.y + visible.height + resample.marginPixels);
            visible.x = std::max(0.0, visible.x - resample.marginPixels);
            visible.y = std::max(0.0, visible.y - resample.marginPixels);
            visible.width = right - visible.x;
            visible.height = bottom - visible.y;
        }
        return imageToDisplay.inverse().mapRect(visible);
    }

    void requestVisibleTiles() {
        const int level = targetLevel();
        const std::vector<TileKey> needed = visibleTiles(level, visibleStoredRect());

        // Drop queued requests that scrolled out of view or belong to another zoom.
        for (const WorkQueue::TaskId task : tiles.dropRequests(needed)) {
            queue.cancel(task);
        }
        // From the centre outwards, so what the user is looking at appears first.
        const auto distance = [&](const TileKey& key) {
            const RectD rect = tileRect(levels()[static_cast<std::size_t>(key.level)], fullSize, key.col, key.row);
            const RectD visible = visibleStoredRect();
            return std::abs(rect.x + rect.width / 2 - visible.x - visible.width / 2) +
                   std::abs(rect.y + rect.height / 2 - visible.y - visible.height / 2);
        };
        std::vector<TileKey> ordered = needed;
        std::ranges::sort(ordered, {}, distance);
        for (const TileKey& key : tiles.toRequest(ordered)) {
            requestTile(key);
        }
    }

    void requestTile(const TileKey& key) {
        const std::uint64_t doc = document;
        const auto id = queue.submit(group, kTilePriority,
                                     [this, source = source, key, doc, page = page, range = displayRange, color = colorTransform, format = tiles.requesting(),
                                      under = backdropFor(key)](std::stop_token stop) {
            const Result<ImageBuffer> read = source->readTile({page, key.level, key.col, key.row}, stop);
            Result<QImage> tile = std::unexpected(read ? std::string() : read.error());
            if (read) {
                try {
                    tile = tileImage(*read, range, color.get(), format, under);
                } catch (const std::bad_alloc&) {
                    tile = std::unexpected("not enough memory for tile");
                }
            }
            QMetaObject::invokeMethod(q, [this, key, doc, format, tile = std::move(tile)] {
                onTileRead(key, doc, format, tile);
            });
        });
        tiles.requested(key, id);
    }

    void onTileRead(const TileKey& key, std::uint64_t doc, TileFormat format, const Result<QImage>& tile) {
        if (doc != document) {
            return;
        }
        if (tile) {
            tiles.arrived(format, key, *tile);
            q->update();
        } else if (tile.error() != "cancelled") {
            qWarning() << "Cannot read tile of" << path << ":" << QString::fromStdString(tile.error());
            tiles.failed(format, key);
        } else {
            tiles.cancelled(format, key);
        }
    }

    // What the worker hands over: a page with its smallest level already decoded.
    struct Loaded {
        std::shared_ptr<ImageSource> source;
        int page = 0;
        std::vector<std::pair<TileKey, ImageBuffer>> preview;
        bool previewIsRough = false;
        DisplayRange autoRange;
        QVariantList fileDetails;  // only when a file was opened, not for another page
        QString fileSummary;   // the file's size
        QString fileModified{};  // shown when the image has no capture time
        enum class Kind { File, Page, Edit } kind = Kind::File;
    };

    static Result<Loaded> loadPreview(std::shared_ptr<ImageSource> source, int page, const std::stop_token& stop) {
        const SubimageInfo& info = source->subimages()[static_cast<std::size_t>(page)];
        Loaded loaded{source, page, {}, false, {}, {}, {}};
        const int coarsest = static_cast<int>(info.levels.size()) - 1;
        const LevelInfo& level = info.levels.back();
        const int cols = (level.size.width + level.tileSize.width - 1) / level.tileSize.width;
        const int rows = (level.size.height + level.tileSize.height - 1) / level.tileSize.height;
        // A level the viewer makes needs the whole image read first, while a likeness of it,
        // such as a JPEG decoded at 1/8, shows something sooner.
        std::optional<ImageBuffer> likeness;
        if (level.generated) {
            if (auto quick = source->roughLevel(page, level.size, stop); quick && quick->size() == level.size) {
                likeness = *quick;
                loaded.previewIsRough = true;
            }
        }
        std::vector<ImageBuffer> tiles;
        for (int row = 0; row < rows; ++row) {
            for (int col = 0; col < cols; ++col) {
                auto tile = likeness ? Result<ImageBuffer>(likeness->view(col * level.tileSize.width, row * level.tileSize.height,
                                                                          std::min(level.tileSize.width, level.size.width - col * level.tileSize.width),
                                                                          std::min(level.tileSize.height, level.size.height - row * level.tileSize.height)))
                                     : source->readTile({page, coarsest, col, row}, stop);
                if (!tile) {
                    return std::unexpected(tile.error());
                }
                tiles.push_back(*tile);
                loaded.preview.emplace_back(TileKey{coarsest, col, row}, *tile);
            }
        }
        // The range is of what is shown, which for now is the picture flattened.
        std::ranges::transform(tiles, tiles.begin(), [](const ImageBuffer& tile) { return flattened(tile); });
        loaded.autoRange = autoRange(tiles);
        displayTransform(info, ColorSettings::target());  // cached, so showing the page does not wait for it
        return loaded;
    }

    void open(const QString& newPath) {
        const std::uint64_t request = ++latestRequest;
        clearShift(false);
        setColorPreview(std::nullopt);
        queue.cancelGroup(group);
        tiles.forgetRequests();

        if (newPath.isEmpty()) {
            want(nullptr);
            closeDocument();
            setStatus(Status::Null);
            return;
        }
        want(SharedImage::want(QFileInfo(newPath).filesystemFilePath()));
        setStatus(Status::Loading);

        histogramPending = false;
        queue.submit(group, kOpenPriority, [this, newPath, openShared = wanted->opener(), request](std::stop_token stop) {
            Result<Loaded> loaded = std::unexpected("cancelled");
            try {
                auto source = openShared(stop);
                loaded = source ? loadPreview(*source, 0, stop) : Result<Loaded>(std::unexpected(source.error()));
                if (loaded) {
                    loaded->fileDetails = describeFile(newPath);
                    std::tie(loaded->fileSummary, loaded->fileModified) = summarizeFile(newPath);
                }
            } catch (const std::bad_alloc&) {
                loaded = std::unexpected("not enough memory to open image");
            }
            QMetaObject::invokeMethod(q, [this, request, loaded = std::move(loaded)] {
                onLoaded(request, loaded);
            });
        });
    }

    void showPage(int newPage) {
        if (!fileSource || newPage == filePage || newPage < 0 || newPage >= std::ssize(fileSource->subimages())) {
            return;
        }
        loadFilePage(newPage);
    }

    // Edits to the page shown are dropped.
    void loadFilePage(int newPage) {
        load(fileSource, newPage, Loaded::Kind::Page);
    }

    void showEdit() {
        editSource = edit->source();
        load(editSource, 0, Loaded::Kind::Edit);
        emit q->editChanged();  // undo and redo are up to date before the picture
    }

    void load(std::shared_ptr<ImageSource> from, int newPage, Loaded::Kind kind) {
        const std::uint64_t request = ++latestRequest;
        queue.cancelGroup(group);
        tiles.forgetRequests();
        histogramPending = false;
        setStatus(Status::Loading);
        queue.submit(group, kOpenPriority, [this, from = std::move(from), newPage, kind, request](std::stop_token stop) {
            Result<Loaded> loaded = std::unexpected("cancelled");
            try {
                loaded = loadPreview(from, newPage, stop);
                if (loaded) {
                    loaded->kind = kind;
                }
            } catch (const std::bad_alloc&) {
                loaded = std::unexpected("not enough memory to show the image");
            }
            QMetaObject::invokeMethod(q, [this, request, loaded = std::move(loaded)] {
                onLoaded(request, loaded);
            });
        });
    }

    void onLoaded(std::uint64_t request, const Result<Loaded>& loaded) {
        if (request != latestRequest) {
            return;
        }
        // A colour preview belongs to the picture it was drawn over. Applying one keeps it up
        // until the edited picture takes its place, so the change does not flash.
        setColorPreview(std::nullopt);
        if (!loaded) {
            closeDocument();
            setStatus(Status::Error, QString::fromStdString(loaded.error()));
            return;
        }

        source = loaded->source;
        page = loaded->page;
        switch (loaded->kind) {
        case Loaded::Kind::File:
            fileSource = source;
            filePage = page;
            edit.reset();
            editSource.reset();  // it keeps the decoded picture
            break;
        case Loaded::Kind::Page:
            filePage = page;
            edit.reset();
            editSource.reset();  // it keeps the decoded picture
            break;
        case Loaded::Kind::Edit:
            break;
        }
        emit q->editChanged();
        preview = loaded->preview;
        previewIsRough = loaded->previewIsRough;
        autoDisplayRange = loaded->autoRange;
        const SubimageInfo& info = subimage();
        // 8-bit images have nothing to map, and are shown as they are.
        autoContrast = (keepAutoContrast && info.format != PixelFormat::Bgrx8) ||
                       usesAutoRangeByDefault(info.format, !info.iccProfile.empty());
        fullSize = info.levels.front().size;
        imageToDisplay = displayFromStored(fullSize, info.orientation);

        if (viewport.fitMode() == FitMode::Manual) {
            viewport.setFitMode(FitMode::ShrinkToFit);
        }
        viewport.setImageSize(displaySize(fullSize, info.orientation));
        // Joining a comparison takes the other picture's zoom and place rather than refitting it.
        if (const Impl* other = zoomToJoin()) {
            viewport.restore(other->viewport.state());
        }
        startDisplaying();
        setStatus(Status::Ready);
        emit q->pageChanged();
        viewChanged();

        if (!loaded->fileDetails.isEmpty()) {
            fileDetails = loaded->fileDetails;
            fileSummary = loaded->fileSummary;
            fileModified = loaded->fileModified;
        }
        updateDetails();
        updateToneGraph(true);
        updateToneBase(true);
        histogramValid = false;
        if (histogramEnabled) {
            requestHistogram();  // the old one stays up until this arrives, without a flicker
        } else if (histogram) {
            histogram.reset();
            emit q->histogramChanged();
        }
    }

    void updateDetails() {
        details = fileDetails;
        summary.clear();
        cameraSummary.clear();
        if (source) {
            // Keep the file date on its own metadata line rather than burying it after
            // the dimensions, format and bit depth in the compact preview footer.
            // When it was taken says more than when the file was last copied or edited.
            const auto& taken = subimage().exif.dateTaken;
            summary = QString::fromStdString(imageSummary(subimage())) + QLatin1Char('\n') + fileSummary +
                      QStringLiteral(" · ") + (taken.empty() ? fileModified : QString::fromStdString(taken));
            cameraSummary = QString::fromStdString(iv::cameraSummary(subimage().exif));
            const auto pages = std::ssize(fileSource->subimages());
            if (pages > 1) {
                details.append(detailRow(QStringLiteral("File"), QStringLiteral("Page"), QStringLiteral("%1 of %2").arg(filePage + 1).arg(pages)));
            }
            for (const DetailRow& row : describeImage(subimage())) {
                QVariantMap map = detailRow(QString::fromStdString(row.section), QString::fromStdString(row.label),
                                            QString::fromStdString(row.value));
                if (!row.link.empty()) {
                    map.insert(QStringLiteral("link"), QString::fromStdString(row.link));
                }
                if (row.reduced) {
                    map.insert(QStringLiteral("reduced"), true);
                }
                details.append(map);
            }
        }
        emit q->detailsChanged();
    }

    void requestHistogram() {
        if (!histogramEnabled || !source || histogramValid || histogramPending) {
            return;
        }
        histogramPending = true;
        const std::uint64_t request = ++histogramRequest;
        queue.submit(group, kHistogramPriority, [this, source = source, page = page, request](std::stop_token stop) {
            Result<std::shared_ptr<const Histogram>> result = std::unexpected("cancelled");
            try {
                auto computed = computeHistogram(*source, page, stop);
                if (computed) {
                    result = std::make_shared<const Histogram>(std::move(*computed));
                } else {
                    result = std::unexpected(computed.error());
                }
            } catch (const std::bad_alloc&) {
                result = std::unexpected("not enough memory for histogram");
            }
            QMetaObject::invokeMethod(q, [this, request, result = std::move(result)] {
                if (request != histogramRequest) {
                    return;
                }
                histogramPending = false;
                if (!result && result.error() == "cancelled") {
                    return;
                }
                histogramValid = true;
                histogram = result ? *result : nullptr;
                emit q->histogramChanged();
            });
        });
    }

    // Starts drawing the current page with the current display range, from the preview.
    void startDisplaying() {
        ++document;
        const PixelFormat format = subimage().format;
        displayRange = autoContrast ? autoDisplayRange : fullRange(format);
        colorTransform = displayTransform(subimage(), ColorSettings::target());
        const QQuickWindow* window = q->window();
        wideTiles = !window || window->rendererInterface()->graphicsApi() != QSGRendererInterface::Software;
        const bool wasLinear = tiles.format() == TileFormat::Linear;
        const TileFormat tileFormat = wantedFormat();
        tiles.start(tileFormat, previewTiles(tileFormat), previewIsRough);
        changeOverPosted = false;
        if (wasLinear != (tileFormat == TileFormat::Linear)) {
            emit q->linearTilesChanged();
        }
    }

    // The coarsest level, read when the page was loaded, as tiles in a format.
    std::vector<std::pair<TileKey, QImage>> previewTiles(TileFormat format) const {
        std::vector<std::pair<TileKey, QImage>> made;
        for (const auto& [key, tile] : preview) {
            made.emplace_back(key, tileImage(tile, displayRange, colorTransform.get(), format, backdropFor(key)));
        }
        return made;
    }

    // Starts preparing tiles of the format now wanted, or stops preparing them, while the tiles
    // shown stay until the new ones cover the view.
    void prepareWantedFormat() {
        if (!source) {
            return;
        }
        const TileFormat format = wantedFormat();
        if (format == tiles.format() ? !tiles.preparing() : tiles.preparing() == format) {
            return;
        }
        auto made = format == tiles.format() ? std::vector<std::pair<TileKey, QImage>>{} : previewTiles(format);
        for (const WorkQueue::TaskId task : tiles.prepare(format, std::move(made), previewIsRough)) {
            queue.cancel(task);
        }
        requestVisibleTiles();
        q->update();
    }

    // On the GUI thread, after the render thread found the prepared tiles ready: the shader's
    // mode follows linearTiles, so both change before the same frame.
    void changeOver(std::uint64_t doc, TileFormat format) {
        changeOverPosted = false;
        if (doc != document || tiles.preparing() != format) {
            return;
        }
        const bool wasLinear = tiles.format() == TileFormat::Linear;
        tiles.changeOver();
        if (wasLinear != (format == TileFormat::Linear)) {
            emit q->linearTilesChanged();
        }
        requestVisibleTiles();
        q->update();
    }

    void setAutoContrast(bool enabled) {
        if (!source || enabled == autoContrast) {
            return;
        }
        autoContrast = enabled;
        redisplay();
    }

    void colorSettingsChanged() {
        if (status == Status::Loading && edit) {
            showEdit();
        } else if (status == Status::Loading) {
            open(path);  // what is being loaded would be cancelled along with the tiles
        } else if (source) {
            redisplay();
        }
    }

    void redisplay() {
        queue.cancelGroup(group);
        histogramPending = false;
        startDisplaying();
        emit q->pageChanged();
        viewChanged();
        requestHistogram();  // cancelling the group may have stopped one
    }

    void closeDocument() {
        ++document;
        const bool wasLinear = q->linearTiles();
        fileSource.reset();
        filePage = 0;
        edit.reset();
        editSource.reset();
        emit q->editChanged();
        source.reset();
        colorTransform.reset();
        page = 0;
        autoContrast = false;
        preview.clear();
        previewIsRough = false;
        tiles.start(TileFormat::Eight, {}, false);
        if (wasLinear) {
            emit q->linearTilesChanged();  // or the shaders take the next picture's tiles for linear
        }
        viewport.setImageSize({});
        fileDetails.clear();
        details.clear();
        fileSummary.clear();
        fileModified.clear();
        summary.clear();
        cameraSummary.clear();
        updateCursor();
        histogramValid = false;
        histogramPending = false;
        ++histogramRequest;
        histogram.reset();
        queue.cancelGroup(toneGroup);
        toneMeasuredFor.reset();
        ++toneRequest;
        toneBefore.reset();
        toneGraph.reset();
        emit q->toneGraphChanged();
        emit q->pageChanged();
        emit q->zoomChanged();
        emit q->detailsChanged();
        emit q->histogramChanged();
        q->update();
    }

    // The steps below run on the render thread while the GUI thread is blocked, so they
    // may touch this object, as Qt documents for updatePaintNode().

    void uploadPending(ImageRootNode& root) {
        bool more = false;
        for (TileStore::Upload& upload : tiles.takeUploads(kUploadBytesPerFrame, more)) {
            const qint64 bytes = upload.image.sizeInBytes();
            std::unique_ptr<QSGTexture> texture(q->window()->createTextureFromImage(upload.image));
            const TextureKey key{upload.format, upload.key};
            if (const auto old = root.textures.find(key); old != root.textures.end()) {
                // A rough tile replaced by the real one: no node may keep the old texture.
                if (upload.format == root.drawnFormat && std::ranges::find(root.drawn, upload.key) != root.drawn.end()) {
                    root.removeTileNodes();
                    root.drawn.clear();
                }
                root.textureBytes -= old->second.bytes;
            }
            root.textures.insert_or_assign(key, TextureEntry{std::move(texture), bytes, root.frame});
            root.textureBytes += bytes;
            tiles.uploaded(upload.format, upload.key);
        }
        if (more) {
            q->update();
        }
    }

    // Coarser levels go underneath as a placeholder until the target level is complete.
    std::vector<TileKey> tilesToDraw(const ImageRootNode& root) const {
        const int target = targetLevel();
        const RectD visible = visibleStoredRect();
        const std::vector<TileKey> targetTiles = visibleTiles(target, visible);
        const bool complete = std::ranges::all_of(
            targetTiles, [&](const TileKey& key) { return root.textures.contains({tiles.format(), key}); });
        if (complete) {
            return targetTiles;
        }

        std::vector<TileKey> result;
        for (int level = static_cast<int>(levels().size()) - 1; level >= target; --level) {
            for (const TileKey& key : visibleTiles(level, visible)) {
                if (root.textures.contains({tiles.format(), key})) {
                    result.push_back(key);
                }
            }
        }
        return result;
    }

    void syncTileNodes(ImageRootNode& root, const std::vector<TileKey>& keys, QSGTexture::Filtering filtering) {
        if (keys == root.drawn && filtering == root.filtering && tiles.format() == root.drawnFormat) {
            return;
        }
        root.removeTileNodes();
        for (const TileKey& key : keys) {
            const LevelInfo& level = levels()[static_cast<std::size_t>(key.level)];
            QSGTexture* texture = root.textures.at({tiles.format(), key}).texture.get();
            const RectD rect = tileRect(level, fullSize, key.col, key.row);
            auto* node = new QSGSimpleTextureNode;
            node->setOwnsTexture(false);
            node->setTexture(texture);
            // Going through the kernel the target level maps texel to texel, and must stay
            // exact, while what stands in for it until it arrives is enlarged as usual.
            node->setFiltering(resample.active && key.level != targetLevel() ? QSGTexture::Linear : filtering);
            node->setRect(rect.x, rect.y, rect.width, rect.height);
            root.appendChildNode(node);
        }
        root.drawn = keys;
        root.drawnFormat = tiles.format();
        root.filtering = filtering;
    }

    void evictTextures(ImageRootNode& root) {
        // A format neither shown nor prepared is of no more use.
        for (auto it = root.textures.begin(); it != root.textures.end();) {
            if (it->first.first != tiles.format() && it->first.first != tiles.preparing()) {
                root.textureBytes -= it->second.bytes;
                it = root.textures.erase(it);
            } else {
                ++it;
            }
        }
        const int coarsest = static_cast<int>(levels().size()) - 1;
        while (root.textureBytes > kTextureBudgetBytes) {
            auto oldest = root.textures.end();
            for (auto it = root.textures.begin(); it != root.textures.end(); ++it) {
                // The coarsest level is the placeholder and always stays.
                if (it->first.second.level != coarsest && it->second.lastDrawnFrame != root.frame &&
                    (oldest == root.textures.end() || it->second.lastDrawnFrame < oldest->second.lastDrawnFrame)) {
                    oldest = it;
                }
            }
            if (oldest == root.textures.end()) {
                return;
            }
            root.textureBytes -= oldest->second.bytes;
            tiles.evicted(oldest->first.first, oldest->first.second);
            root.textures.erase(oldest);
        }
    }

    QMatrix4x4 storedToItemMatrix() const {
        if (resample.active) {
            // Item coordinates are stretched over the texture, so one texel per level pixel
            // here means this.
            const double unitX = q->width() / resample.textureWidth;
            const double unitY = q->height() / resample.textureHeight;
            const Affine& m = imageToDisplay;
            return QMatrix4x4(static_cast<float>(m.a * resample.scale * unitX), static_cast<float>(m.c * resample.scale * unitX), 0,
                              static_cast<float>((m.tx * resample.scale + resample.translateX) * unitX),
                              static_cast<float>(m.b * resample.scale * unitY), static_cast<float>(m.d * resample.scale * unitY), 0,
                              static_cast<float>((m.ty * resample.scale + resample.translateY) * unitY),
                              0, 0, 1, 0,
                              0, 0, 0, 1);
        }
        const double scale = viewport.zoom() / devicePixelRatio();
        const double offsetX = viewport.offsetX() / devicePixelRatio();
        const double offsetY = viewport.offsetY() / devicePixelRatio();
        const Affine& m = imageToDisplay;
        return QMatrix4x4(static_cast<float>(m.a * scale), static_cast<float>(m.c * scale), 0,
                          static_cast<float>(m.tx * scale + offsetX),
                          static_cast<float>(m.b * scale), static_cast<float>(m.d * scale), 0,
                          static_cast<float>(m.ty * scale + offsetY),
                          0, 0, 1, 0,
                          0, 0, 0, 1);
    }
};

ImageView::ImageView(QQuickItem* parent) : QQuickItem(parent), m_impl(std::make_unique<Impl>(this)) {
    setFlag(ItemHasContents, true);
    setAcceptedMouseButtons(Qt::LeftButton);
    connect(ColorSettings::instance(), &ColorSettings::changed, this, [this] { m_impl->colorSettingsChanged(); });
}

ImageView::~ImageView() {
    // Running tasks post their results to this object, so they must finish first.
    m_impl->queue.cancelGroup(m_impl->group);
    m_impl->queue.cancelGroup(m_impl->toneGroup);
    m_impl->queue.cancelGroup(m_impl->toneBaseGroup);
    SharedImage::interruptAll();  // a task of this view may be decoding for another
    m_impl->queue.waitGroup(m_impl->group);
    m_impl->queue.waitGroup(m_impl->toneGroup);
    m_impl->queue.waitGroup(m_impl->toneBaseGroup);
}

QString ImageView::source() const { return m_impl->path; }

void ImageView::setSource(const QString& path) {
    if (path == m_impl->path) {
        return;
    }
    m_impl->path = path;
    emit sourceChanged();
    m_impl->open(path);
}

ImageView::Status ImageView::status() const { return m_impl->status; }
QString ImageView::errorString() const { return m_impl->error; }

int ImageView::imageWidth() const {
    return m_impl->source ? displaySize(m_impl->fullSize, m_impl->subimage().orientation).width : 0;
}

int ImageView::imageHeight() const {
    return m_impl->source ? displaySize(m_impl->fullSize, m_impl->subimage().orientation).height : 0;
}

int ImageView::page() const { return m_impl->filePage; }
void ImageView::setPage(int page) { m_impl->showPage(page); }
int ImageView::pageCount() const { return m_impl->fileSource ? static_cast<int>(m_impl->fileSource->subimages().size()) : 0; }

bool ImageView::contrastAdjustable() const {
    return m_impl->source && m_impl->subimage().format != PixelFormat::Bgrx8;
}

bool ImageView::highPrecision() const {
    if (!m_impl->source || !m_impl->wideTiles) {
        return false;
    }
    const PixelFormat format = m_impl->subimage().format;
    return format != PixelFormat::Bgrx8 && format != PixelFormat::Gray8;
}

bool ImageView::linearPreview() const { return m_impl->linearPreview; }

void ImageView::setLinearPreview(bool linear) {
    if (linear == m_impl->linearPreview) {
        return;
    }
    m_impl->linearPreview = linear;
    emit linearPreviewChanged();
    if (m_impl->source) {
        m_impl->redisplay();
    }
}

bool ImageView::linearTiles() const { return m_impl->source && m_impl->tiles.format() == TileFormat::Linear; }

bool ImageView::preparingAdjustments() const { return m_impl->preparingAdjustments; }

void ImageView::setPreparingAdjustments(bool preparing) {
    if (preparing == m_impl->preparingAdjustments) {
        return;
    }
    m_impl->preparingAdjustments = preparing;
    emit preparingAdjustmentsChanged();
    m_impl->prepareWantedFormat();
}

bool ImageView::autoContrast() const { return m_impl->autoContrast; }
void ImageView::setAutoContrast(bool enabled) { m_impl->setAutoContrast(enabled); }
double ImageView::displayLow() const { return m_impl->displayRange.low; }
double ImageView::displayHigh() const { return m_impl->displayRange.high; }
bool ImageView::keepAutoContrast() const { return m_impl->keepAutoContrast; }

void ImageView::setKeepAutoContrast(bool keep) {
    if (keep == m_impl->keepAutoContrast) {
        return;
    }
    m_impl->keepAutoContrast = keep;
    emit keepAutoContrastChanged();
    if (keep && contrastAdjustable()) {
        m_impl->setAutoContrast(true);
    }
}

namespace {

QColor toQColor(const Rgba8& c) { return QColor(c.r, c.g, c.b); }

Rgba8 fromQColor(const QColor& c) {
    const QColor rgb = c.toRgb();
    return {static_cast<std::uint8_t>(rgb.red()), static_cast<std::uint8_t>(rgb.green()), static_cast<std::uint8_t>(rgb.blue()), 255};
}

}  // namespace

QColor ImageView::backdropFirst() const { return toQColor(m_impl->backdrop.first); }

QColor ImageView::backdropSecond() const { return toQColor(m_impl->backdrop.second); }

void ImageView::setBackdropFirst(const QColor& colour) {
    if (fromQColor(colour) != m_impl->backdrop.first) {
        m_impl->backdrop.first = fromQColor(colour);
        emit backdropChanged();
        m_impl->colorSettingsChanged();  // the tiles are made again on it
    }
}

void ImageView::setBackdropSecond(const QColor& colour) {
    if (fromQColor(colour) != m_impl->backdrop.second) {
        m_impl->backdrop.second = fromQColor(colour);
        emit backdropChanged();
        m_impl->colorSettingsChanged();
    }
}

double ImageView::zoom() const { return m_impl->viewport.zoom(); }

QRectF ImageView::visibleArea() const {
    const RectD area = m_impl->viewport.visibleFraction();
    return {area.x, area.y, area.width, area.height};
}

double ImageView::fitMargin() const { return m_impl->fitMargin; }

void ImageView::setFitMargin(double margin) {
    margin = std::max(0.0, margin);
    if (margin == m_impl->fitMargin) {
        return;
    }
    m_impl->fitMargin = margin;
    m_impl->updateViewSize();
    emit fitMarginChanged();
}

QRectF ImageView::imageRect() const {
    const auto& vp = m_impl->viewport;
    if (!m_impl->source) {
        return {};
    }
    const QPointF corner = imageToItem({0, 0});
    const double dpr = m_impl->devicePixelRatio();
    return {corner, QSizeF(imageWidth() * vp.zoom() / dpr, imageHeight() * vp.zoom() / dpr)};
}

QVariantList ImageView::details() const { return m_impl->details; }
QString ImageView::summary() const { return m_impl->summary; }
QString ImageView::cameraSummary() const { return m_impl->cameraSummary; }
bool ImageView::wheelNavigates() const { return m_impl->wheelNavigates; }

void ImageView::setWheelNavigates(bool navigates) {
    if (navigates != m_impl->wheelNavigates) {
        m_impl->wheelNavigates = navigates;
        emit wheelNavigatesChanged();
    }
}

bool ImageView::histogramEnabled() const { return m_impl->histogramEnabled; }

void ImageView::setHistogramEnabled(bool enabled) {
    if (enabled == m_impl->histogramEnabled) {
        return;
    }
    m_impl->histogramEnabled = enabled;
    emit histogramChanged();
    m_impl->requestHistogram();
}

QVariant ImageView::histogram() const {
    return m_impl->histogram ? QVariant::fromValue(m_impl->histogram) : QVariant();
}

bool ImageView::toneGraphEnabled() const { return m_impl->toneGraphEnabled; }

void ImageView::setToneGraphEnabled(bool enabled) {
    if (enabled == m_impl->toneGraphEnabled) {
        return;
    }
    m_impl->toneGraphEnabled = enabled;
    emit toneGraphChanged();
    m_impl->updateToneGraph();
}

QVariant ImageView::toneGraph() const {
    return m_impl->toneGraph ? QVariant::fromValue(m_impl->toneGraph) : QVariant();
}

bool ImageView::resampling() const { return m_impl->resampling; }

void ImageView::setResampling(bool enabled) {
    if (enabled == m_impl->resampling) {
        return;
    }
    m_impl->resampling = enabled;
    m_impl->viewChanged();
}

bool ImageView::resampleActive() const { return m_impl->resample.active; }

QSize ImageView::resampleTextureSize() const { return {m_impl->resample.textureWidth, m_impl->resample.textureHeight}; }

QPointF ImageView::resamplePhase() const { return {m_impl->resample.phaseX, m_impl->resample.phaseY}; }

QRectF ImageView::resampleBounds() const {
    const RectD& r = m_impl->resample.imageTexels;
    return {r.x, r.y, r.width, r.height};
}

QRectF ImageView::resampleImageRect() const {
    const auto& vp = m_impl->viewport;
    if (!m_impl->resample.active || vp.viewWidth() <= 0 || vp.viewHeight() <= 0) {
        return {};
    }
    const Size image = displaySize(m_impl->fullSize, m_impl->subimage().orientation);
    return {vp.offsetX() / vp.viewWidth(), vp.offsetY() / vp.viewHeight(), image.width * vp.zoom() / vp.viewWidth(),
            image.height * vp.zoom() / vp.viewHeight()};
}

double ImageView::resampleRatio() const { return m_impl->resample.ratio; }
double ImageView::resampleSpacing() const { return m_impl->resample.spacing; }
double ImageView::resampleDevicePixelRatio() const { return m_impl->devicePixelRatio(); }

bool ImageView::resampleSharpenOnly() const { return m_impl->resample.sharpenOnly; }

bool ImageView::editable() const {
    return m_impl->fileSource && notEditableReason().isEmpty();
}

QString ImageView::notEditableReason() const {
    const Impl& impl = *m_impl;
    if (!impl.fileSource) {
        return {};
    }
    const auto allowed = canEdit(impl.fileSource->subimages()[static_cast<std::size_t>(impl.filePage)]);
    return allowed ? QString() : QString::fromStdString(allowed.error());
}

bool ImageView::modified() const { return m_impl->edit && m_impl->edit->modified(); }
bool ImageView::canUndo() const { return m_impl->edit && m_impl->edit->canUndo(); }
bool ImageView::canRedo() const { return m_impl->edit && m_impl->edit->canRedo(); }

bool ImageView::grayImage() const { return m_impl->gray(); }

bool ImageView::colorPreviewActive() const { return m_impl->colorPreview.has_value(); }
QImage ImageView::colorPreviewLut() const { return m_impl->colorPreviewLut; }

int ImageView::colorPreviewCubeSize() const {
    const auto& preview = m_impl->colorPreview;
    return preview && preview->cube ? preview->cube->size : 0;
}

double ImageView::colorPreviewCubeStrength() const {
    const auto& preview = m_impl->colorPreview;
    return preview ? preview->cubeStrength : 1.0;
}

double ImageView::colorPreviewChroma() const {
    const auto& preview = m_impl->colorPreview;
    return preview && !preview->grayMix && !grayImage() ? preview->chroma : 1.0;
}

double ImageView::colorPreviewVibrance() const {
    const auto& preview = m_impl->colorPreview;
    return preview && !preview->grayMix && !grayImage() ? preview->vibrance : 0.0;
}

bool ImageView::colorPreviewProtectSkin() const {
    return !m_impl->colorPreview || m_impl->colorPreview->protectSkin;
}

bool ImageView::colorPreviewZones() const { return m_impl->colorPreview && !m_impl->colorPreview->zones.isIdentity(); }

bool ImageView::colorPreviewBrightestNorm() const {
    return m_impl->colorPreview && m_impl->colorPreview->toneNorm == ToneNorm::BrightestChannel;
}

bool ImageView::colorPreviewTone() const {
    return m_impl->colorPreview && !m_impl->colorPreview->tone.isIdentity();
}

bool ImageView::colorPreviewLightness() const {
    return m_impl->colorPreview && !m_impl->colorPreview->lightness.isIdentity();
}

QVector4D ImageView::colorPreviewDomainMin() const {
    const auto& preview = m_impl->colorPreview;
    if (!preview || !preview->cube) {
        return {0, 0, 0, 0};
    }
    const auto& domain = preview->cube->domainMin;
    return {domain[0], domain[1], domain[2], 0};
}

QVector4D ImageView::colorPreviewDomainMax() const {
    const auto& preview = m_impl->colorPreview;
    if (!preview || !preview->cube) {
        return {1, 1, 1, 1};
    }
    const auto& domain = preview->cube->domainMax;
    return {domain[0], domain[1], domain[2], 1};
}

bool ImageView::colorPreviewWhite() const {
    const auto& preview = m_impl->colorPreview;
    return preview && linearStage(*preview, grayImage());
}

namespace {

QMatrix4x4 toMatrix4x4(const Matrix3& matrix) {
    const auto f = [&](std::size_t i) { return static_cast<float>(matrix.m[i]); };
    return {f(0), f(1), f(2), 0, f(3), f(4), f(5), 0, f(6), f(7), f(8), 0, 0, 0, 0, 1};
}

}  // namespace

bool ImageView::colorPreviewOwnColors() const {
    if (!m_impl->colorPreview || grayImage()) {
        return false;
    }
    const auto& picture = m_impl->colorPreview->workingSpace.m;
    const auto shown = m_impl->previewSpace().m;
    // Profiles round their primaries, so those of the same space differ a little.
    return !std::equal(picture.begin(), picture.end(), shown.begin(), [](double a, double b) { return std::abs(a - b) < 1e-3; });
}

QMatrix4x4 ImageView::colorPreviewToPicture() const {
    return colorPreviewOwnColors() ? toMatrix4x4(m_impl->colorPreview->workingSpace.inverse() * m_impl->previewSpace()) : QMatrix4x4();
}

QMatrix4x4 ImageView::colorPreviewToScreen() const {
    return colorPreviewOwnColors() ? toMatrix4x4(m_impl->previewSpace().inverse() * m_impl->colorPreview->workingSpace) : QMatrix4x4();
}

QMatrix4x4 ImageView::colorPreviewWhiteMatrix() const {
    return colorPreviewWhite() ? toMatrix4x4(*linearStage(*m_impl->colorPreview, grayImage())) : QMatrix4x4();
}

QVector4D ImageView::colorPreviewLuminance() const {
    const Matrix3 space = m_impl->workingSpace();
    return {static_cast<float>(space.m[3]), static_cast<float>(space.m[4]), static_cast<float>(space.m[5]), 0};
}

bool ImageView::colorPreviewUsesBase() const {
    return m_impl->colorPreview && readsToneBase(*m_impl->colorPreview) && !m_impl->toneBaseImage.isNull();
}

QImage ImageView::colorPreviewToneBase() const {
    if (!m_impl->toneBaseImage.isNull()) {
        return m_impl->toneBaseImage;
    }
    // A texture there must be; this one is never read.
    QImage none(1, 5, QImage::Format_RGBA32FPx4);
    none.fill(Qt::black);
    return none;
}

bool ImageView::colorPreviewUsesHaze() const {
    return m_impl->colorPreview && m_impl->colorPreview->usesHaze() && m_impl->hazeMap;
}

QVector4D ImageView::colorPreviewHaze() const {
    if (!colorPreviewUsesHaze()) {
        return {};
    }
    const Haze& haze = m_impl->colorPreview->haze;
    const Matrix3& space = m_impl->colorPreview->workingSpace;
    const double gain = hazeGain(haze, *m_impl->hazeMap, {space.m[3], space.m[4], space.m[5]});
    return {static_cast<float>(kHazeStrength * haze.amount), static_cast<float>(1 / haze.limit), static_cast<float>(haze.sky),
            static_cast<float>(gain)};
}

double ImageView::colorPreviewShoulder() const {
    const auto& edit = m_impl->colorPreview;
    return edit ? shoulderWhite(*edit, toneGains(edit->zones, kLutToneSamples)) : 1;
}

QVector4D ImageView::colorPreviewAirlight() const {
    if (!m_impl->hazeMap) {
        return {1, 1, 1, 0};
    }
    const auto& a = m_impl->hazeMap->airlight;
    return {a[0], a[1], a[2], 0};
}

namespace {

QVector4D mixPart(const std::optional<GrayMix>& mix, std::size_t from) {
    const auto at = [&](std::size_t i) { return mix ? static_cast<float>(mix->stops[from + i]) : 0.0F; };
    return {at(0), at(1), at(2), at(3)};
}

}  // namespace

bool ImageView::colorPreviewMixes() const { return m_impl->colorPreview && m_impl->colorPreview->grayMix && !grayImage(); }

QVector4D ImageView::colorPreviewMixLow() const { return mixPart(colorPreviewMixes() ? m_impl->colorPreview->grayMix : std::nullopt, 0); }

QVector4D ImageView::colorPreviewMixHigh() const { return mixPart(colorPreviewMixes() ? m_impl->colorPreview->grayMix : std::nullopt, 4); }

bool ImageView::colorPreviewBaseMixed() const { return m_impl->toneBaseMix && !grayImage(); }

QVector4D ImageView::colorPreviewBaseMixLow() const { return mixPart(m_impl->toneBaseMix, 0); }

QVector4D ImageView::colorPreviewBaseMixHigh() const { return mixPart(m_impl->toneBaseMix, 4); }

QMatrix4x4 ImageView::colorPreviewMixToSrgb() const { return toMatrix4x4(toLinearSrgb(m_impl->workingSpace())); }

double ImageView::colorPreviewClarity() const { return m_impl->colorPreview ? m_impl->colorPreview->local.clarity : 0; }

double ImageView::colorPreviewAreaContrast() const { return m_impl->colorPreview ? m_impl->colorPreview->local.area : 0; }

double ImageView::colorPreviewDarkAreas() const { return m_impl->colorPreview ? m_impl->colorPreview->local.darkAreas : 0; }

double ImageView::colorPreviewLightAreas() const { return m_impl->colorPreview ? m_impl->colorPreview->local.lightAreas : 0; }

double ImageView::colorPreviewLocal() const { return m_impl->colorPreview ? m_impl->colorPreview->local.local : 0; }

QVector4D ImageView::colorPreviewBaseMap() const {
    const auto& impl = *m_impl;
    const auto& vp = impl.viewport;
    if (!impl.source || vp.viewWidth() <= 0 || vp.viewHeight() <= 0) {
        return {1, 1, 0, 0};
    }
    if (impl.resample.active) {
        // The level's texels, which the kernel's texture holds the image in.
        const RectD& r = impl.resample.imageTexels;
        return {static_cast<float>(impl.resample.textureWidth / r.width), static_cast<float>(impl.resample.textureHeight / r.height),
                static_cast<float>(-r.x / r.width), static_cast<float>(-r.y / r.height)};
    }
    const Size image = displaySize(impl.fullSize, impl.subimage().orientation);
    const double w = image.width * vp.zoom() / vp.viewWidth();
    const double h = image.height * vp.zoom() / vp.viewHeight();
    return {static_cast<float>(1 / w), static_cast<float>(1 / h), static_cast<float>(-vp.offsetX() / vp.viewWidth() / w),
            static_cast<float>(-vp.offsetY() / vp.viewHeight() / h)};
}

QString ImageView::colorCubeName() const { return m_impl->colorCubeName; }

ImageView* ImageView::linkedView() const { return m_impl->linked; }

void ImageView::setLinkedView(ImageView* view) {
    if (view == m_impl->linked || view == this) {
        return;
    }
    m_impl->linked = view;
    m_impl->clearShift(true);
    emit linkedViewChanged();
    // The newly linked view takes this one's zoom and place.
    if (Impl* other = m_impl->matchingLink()) {
        other->follow(*m_impl);
    }
}

bool ImageView::shifted() const { return m_impl->viewport.shiftX() != 0 || m_impl->viewport.shiftY() != 0; }

void ImageView::resetShift() {
    m_impl->clearShift(true);
    if (m_impl->linked) {
        m_impl->linked->m_impl->clearShift(true);
    }
    if (Impl* other = m_impl->matchingLink()) {
        other->follow(*m_impl);
    }
}

void ImageView::showPictureOf(ImageView* other, bool original) {
    Impl& impl = *m_impl;
    if (!other || other == this) {
        return;
    }
    const Impl& o = *other->m_impl;
    std::shared_ptr<ImageSource> from = original ? o.fileSource : o.source;
    const int page = original ? o.filePage : o.page;
    if (!from) {
        setSource({});
        return;
    }
    impl.path = o.path;
    emit sourceChanged();
    impl.setColorPreview(std::nullopt);
    impl.want(o.wanted);
    impl.fileSource = std::move(from);
    impl.loadFilePage(page);
}

void ImageView::previewColors(const QVariantMap& settings) {
    Impl& impl = *m_impl;
    if (impl.status != Status::Ready) {
        return;
    }
    impl.setColorPreview(impl.colorEditFor(settings));
}

void ImageView::endColorPreview() { m_impl->setColorPreview(std::nullopt); }

void ImageView::adjustColors(const QVariantMap& settings) {
    Impl& impl = *m_impl;
    ColorEdit color = impl.colorEditFor(settings);
    if (grayImage()) {
        color.whiteBalance = {};
        color.chroma = 1;
        color.vibrance = 0;
        color.cube.reset();
    }
    if (!editable() || impl.status != Status::Ready || color.isIdentity()) {
        impl.setColorPreview(std::nullopt);
        return;
    }
    if (!impl.edit) {
        impl.edit.emplace(impl.fileSource, impl.filePage);
    }
    impl.edit->apply(std::move(color));
    impl.showEdit();
}

QString ImageView::loadColorCube(const QUrl& file) {
    constexpr qint64 kLargestFile = 256LL << 20;
    QFile in(file.isLocalFile() ? file.toLocalFile() : file.toString());
    if (!in.open(QIODevice::ReadOnly)) {
        return QStringLiteral("Cannot open the file: %1.").arg(in.errorString());
    }
    if (in.size() > kLargestFile) {
        return QStringLiteral("The file is too large for a colour table.");
    }
    const QByteArray text = in.readAll();
    auto cube = parseCube(std::string_view(text.constData(), static_cast<std::size_t>(text.size())));
    if (!cube) {
        QString reason = QString::fromStdString(cube.error());
        if (!reason.isEmpty()) {
            reason[0] = reason[0].toUpper();
        }
        return reason + QLatin1Char('.');
    }
    m_impl->colorCube = std::make_shared<const ColorCube>(std::move(*cube));
    m_impl->colorCubeName = QFileInfo(in.fileName()).completeBaseName();
    emit colorPreviewChanged();
    return {};
}

void ImageView::clearColorCube() {
    m_impl->colorCube.reset();
    m_impl->colorCubeName.clear();
    emit colorPreviewChanged();
}

void ImageView::panBy(double dx, double dy) {
    const double dpr = m_impl->devicePixelRatio();
    m_impl->viewport.panBy(dx * dpr, dy * dpr);
    m_impl->viewChanged();
}

QPointF ImageView::imageToItem(QPointF point) const {
    const auto& vp = m_impl->viewport;
    const double dpr = m_impl->devicePixelRatio();
    return {(point.x() * vp.zoom() + vp.offsetX()) / dpr, (point.y() * vp.zoom() + vp.offsetY()) / dpr};
}

bool ImageView::stacksLarger(double roomWidth, double roomHeight, double parting) const {
    return stackedIsLarger(roomWidth, roomHeight, {imageWidth(), imageHeight()}, parting, m_impl->fitMargin);
}

QPointF ImageView::itemToImage(QPointF point) const {
    const auto& vp = m_impl->viewport;
    const double dpr = m_impl->devicePixelRatio();
    return {(point.x() * dpr - vp.offsetX()) / vp.zoom(), (point.y() * dpr - vp.offsetY()) / vp.zoom()};
}

void ImageView::crop(const QRect& rect) {
    Impl& impl = *m_impl;
    if (!editable() || impl.status != Status::Ready || rect.isEmpty()) {
        return;
    }
    if (!impl.edit) {
        impl.edit.emplace(impl.fileSource, impl.filePage);
    }
    const Size size = impl.edit->size();
    const PixelRect pixels{rect.x(), rect.y(), rect.width(), rect.height()};
    if (pixels.x < 0 || pixels.y < 0 || pixels.right() > size.width || pixels.bottom() > size.height ||
        pixels == PixelRect{0, 0, size.width, size.height}) {
        return;
    }
    impl.edit->apply(CropEdit{pixels});
    impl.showEdit();
}

QString ImageView::resizeProblem(int width, int height) const {
    const Impl& impl = *m_impl;
    if (!editable() || impl.status != Status::Ready) {
        return QStringLiteral("The image cannot be edited.");
    }
    const auto ok = impl.edit ? impl.edit->canResizeTo({width, height}) : Document(impl.fileSource, impl.filePage).canResizeTo({width, height});
    if (!ok) {
        QString reason = QString::fromStdString(ok.error());
        reason[0] = reason[0].toUpper();
        return reason + QLatin1Char('.');
    }
    return {};
}

QSize ImageView::framedSize(const QVariantMap& look) const {
    if (m_impl->status != Status::Ready) {
        return {};
    }
    const Size size = iv::framedSize({imageWidth(), imageHeight()}, frameLookFrom(look));
    return {size.width, size.height};
}

QString ImageView::frameProblem(const QVariantMap& look) const {
    const QSize size = framedSize(look);
    if (size.isValid() && size == QSize(imageWidth(), imageHeight())) {
        return QStringLiteral("Give a frame a width, or the shadow a size.");
    }
    return resizeProblem(size.width(), size.height());
}

void ImageView::frameImage(const QVariantMap& look) {
    Impl& impl = *m_impl;
    if (!frameProblem(look).isEmpty()) {
        return;
    }
    if (!impl.edit) {
        impl.edit.emplace(impl.fileSource, impl.filePage);
    }
    impl.edit->apply(FrameEdit{frameLookFrom(look)});
    impl.showEdit();
}

void ImageView::resizeImage(int width, int height, bool fill, int sharpening) {
    Impl& impl = *m_impl;
    if (!resizeProblem(width, height).isEmpty()) {
        return;
    }
    if (!impl.edit) {
        impl.edit.emplace(impl.fileSource, impl.filePage);
    }
    if (impl.edit->size() == Size{width, height}) {
        return;
    }
    impl.edit->apply(ResizeEdit{{width, height}, fill, static_cast<Sharpening>(std::clamp(sharpening, 0, 2))});
    impl.showEdit();
}

void ImageView::grayscale(int method) {
    Impl& impl = *m_impl;
    if (!editable() || impl.status != Status::Ready) {
        return;
    }
    if (!impl.edit) {
        impl.edit.emplace(impl.fileSource, impl.filePage);
    }
    impl.edit->apply(GrayEdit{method == 1 ? GrayMethod::Lightness : GrayMethod::Luma, impl.workingSpace()});
    impl.showEdit();
}

void ImageView::rotate(int quarterTurns) {
    switch (((quarterTurns % 4) + 4) % 4) {
    case 1: applyRotateFlip(Orientation::Rotate90CW); break;
    case 2: applyRotateFlip(Orientation::Rotate180); break;
    case 3: applyRotateFlip(Orientation::Rotate270CW); break;
    default: break;  // a whole turn changes nothing
    }
}

void ImageView::flip(bool horizontal) {
    applyRotateFlip(horizontal ? Orientation::MirrorHorizontal : Orientation::MirrorVertical);
}

void ImageView::applyRotateFlip(Orientation orientation) {
    Impl& impl = *m_impl;
    if (!editable() || impl.status != Status::Ready) {
        return;
    }
    if (!impl.edit) {
        impl.edit.emplace(impl.fileSource, impl.filePage);
    }
    impl.edit->apply(RotateFlipEdit{orientation});
    impl.showEdit();
}

void ImageView::draw(const std::vector<Shape>& shapes) {
    Impl& impl = *m_impl;
    if (!editable() || impl.status != Status::Ready || shapes.empty()) {
        return;
    }
    if (!impl.edit) {
        impl.edit.emplace(impl.fileSource, impl.filePage);
    }
    impl.edit->apply(renderShapes(shapes, impl.edit->size(), impl.displayRange));
    impl.showEdit();
}

void ImageView::prepareDraw() {
    Impl& impl = *m_impl;
    impl.drawBase = {};
    const std::uint64_t request = ++impl.drawRequest;
    if (!impl.source || impl.status != Status::Ready) {
        return;
    }
    impl.queue.submit(impl.group, kStraightenPriority,
                   [this, source = impl.source, page = impl.page, orientation = impl.subimage().orientation, request](std::stop_token stop) {
        auto pixels = readLevel(*source, page, 0, stop);
        if (!pixels) {
            return;
        }
        ImageBuffer base;
        try {
            base = applyOrientation(flattened(*pixels), orientation);  // until drawing keeps alpha
        } catch (const std::bad_alloc&) {
            return;
        }
        QMetaObject::invokeMethod(this, [this, base = std::move(base), request] {
            if (request == m_impl->drawRequest) {
                m_impl->drawBase = base;
                emit drawReady();
            }
        });
    });
}

void ImageView::endDraw() {
    ++m_impl->drawRequest;
    m_impl->drawBase = {};
}

QImage ImageView::drawPreview(const Shape& shape, QRect* where) const {
    const Impl& impl = *m_impl;
    if (impl.drawBase.isNull()) {
        return {};
    }
    const QRect area = shapeArea(shape, impl.drawBase.size());
    if (area.isEmpty()) {
        return {};
    }
    *where = area;
    // More pixels than this are reduced first: quick enough to follow the mouse, and a part
    // that large is shown smaller than it is anyway.
    constexpr double kMostPixels = 1.5e6;
    const double scale = std::min(1.0, std::sqrt(kMostPixels / (static_cast<double>(area.width()) * area.height())));
    try {
        ImageBuffer part = impl.drawBase.view(area.x(), area.y(), area.width(), area.height());
        Shape local = shape;
        moveBy(local, {-static_cast<double>(area.x()), -static_cast<double>(area.y())});
        if (scale < 1) {
            const Size reduced{std::max(1, static_cast<int>(area.width() * scale)), std::max(1, static_cast<int>(area.height() * scale))};
            const double sx = static_cast<double>(reduced.width) / area.width();
            const double sy = static_cast<double>(reduced.height) / area.height();
            part = shrink(part, reduced);
            for (PointD& p : local.points) {
                p = {p.x * sx, p.y * sy};
            }
            local.style.width = std::max(1.0, local.style.width * sx);
        }
        const DrawEdit edit = renderShapes(std::span(&local, 1), part.size(), impl.displayRange);
        for (const DrawEdit::Pixelated& box : edit.pixelated) {
            part = pixelate(part, box.rect, box.block);
        }
        if (!edit.markers.isNull()) {
            part = blendLayer(edit.colour ? toColour(part) : part, edit.markers, edit.x, edit.y, LayerBlend::Multiply, edit.range);
        }
        return toQImage(toDisplay(part, impl.displayRange, impl.colorTransform.get()));
    } catch (const std::bad_alloc&) {
        return {};
    }
}

void ImageView::undo() {
    if (canUndo()) {
        m_impl->edit->undo();
        m_impl->showEdit();
    }
}

void ImageView::redo() {
    if (canRedo()) {
        m_impl->edit->redo();
        m_impl->showEdit();
    }
}

void ImageView::discardEdits() {
    if (m_impl->edit) {
        m_impl->loadFilePage(m_impl->filePage);
    }
}

QVariant ImageView::editedImage() const {
    const Impl& impl = *m_impl;
    return impl.edit && !impl.edit->edits().empty() ? QVariant::fromValue(impl.editSource) : QVariant();
}

void ImageView::markSaved(const QVariant& image) {
    Impl& impl = *m_impl;
    if (impl.edit && image.value<std::shared_ptr<ImageSource>>() == impl.editSource) {
        impl.edit->markSaved();
        emit editChanged();
    }
}

void ImageView::probe(QPointF point) {
    Impl& impl = *m_impl;
    if (!impl.source || impl.status != Status::Ready) {
        return;
    }
    const int x = static_cast<int>(std::floor(point.x()));
    const int y = static_cast<int>(std::floor(point.y()));
    const Size shown = displaySize(impl.fullSize, impl.subimage().orientation);
    if (x < 0 || y < 0 || x >= shown.width || y >= shown.height) {
        return;
    }
    // The centre of the pixel as shown lands in the middle of the stored one.
    double storedX = 0;
    double storedY = 0;
    impl.imageToDisplay.inverse().apply(x + 0.5, y + 0.5, storedX, storedY);
    const std::uint64_t request = ++impl.probeRequest;
    impl.queue.submit(impl.group, kProbePriority,
                   [this, source = impl.source, page = impl.page, x, y, sx = static_cast<int>(std::floor(storedX)),
                    sy = static_cast<int>(std::floor(storedY)), request](std::stop_token stop) {
        const auto result = probePixel(*source, page, sx, sy, stop);
        if (!result) {
            return;
        }
        QVariantMap pixel;
        const auto colour = result->srgb.value_or(result->eightBit);
        pixel.insert(QStringLiteral("x"), x);
        pixel.insert(QStringLiteral("y"), y);
        pixel.insert(QStringLiteral("hex"), QString::fromStdString(hexText(result->eightBit)));
        pixel.insert(QStringLiteral("values"), QString::fromStdString(valuesText(*result)));
        pixel.insert(QStringLiteral("fractions"), QString::fromStdString(fractionsText(*result)));
        pixel.insert(QStringLiteral("gray"), result->channels == 1);
        pixel.insert(QStringLiteral("depth"), result->format == PixelFormat::Bgrx8 || result->format == PixelFormat::Gray8 ? QStringLiteral("8-bit")
                                              : result->format == PixelFormat::Gray16 || result->format == PixelFormat::Rgba16
                                                  ? QStringLiteral("16-bit")
                                                  : QStringLiteral("32-bit float"));
        pixel.insert(QStringLiteral("srgbHex"), result->srgb ? QString::fromStdString(hexText(*result->srgb)) : QString());
        pixel.insert(QStringLiteral("srgbValues"), result->srgb ? QString::fromStdString(eightBitText(*result->srgb)) : QString());
        pixel.insert(QStringLiteral("oklch"), QString::fromStdString(oklchText(result->oklch)));
        pixel.insert(QStringLiteral("color"), QColor(colour[0], colour[1], colour[2]));
        QMetaObject::invokeMethod(this, [this, request, pixel = std::move(pixel)] {
            if (request == m_impl->probeRequest) {  // only the latest, while the mouse drags
                emit this->probed(pixel);
            }
        });
    });
}

void ImageView::pickGray(QRectF rect) {
    m_impl->measurePatch(rect, [this](const std::array<double, 3>& mean, const Matrix3& space) {
        const WhiteBalanceFit fit = whiteBalanceFor(mean, space);
        return QVariantMap{{QStringLiteral("temperature"), fit.balance.kelvin},
                           {QStringLiteral("tint"), fit.balance.tint},
                           {QStringLiteral("clamped"), fit.clamped}};
    }, &ImageView::grayPicked);
}

void ImageView::pickMixColour(QRectF rect) {
    m_impl->measurePatch(rect, [](const std::array<double, 3>& mean, const Matrix3& space) {
        const std::array<double, 3> srgb = toLinearSrgb(space) * mean;
        const Oklab lab = linearToOklab(srgb[0], srgb[1], srgb[2]);
        QVariantList weights;
        for (const double weight : grayMixWeights(std::atan2(lab.b, lab.a) * 180 / std::numbers::pi)) {
            weights.append(weight);
        }
        return QVariantMap{{QStringLiteral("weights"), weights},
                           {QStringLiteral("presence"), grayMixPresence(lab.L, std::hypot(lab.a, lab.b))}};
    }, &ImageView::mixColourPicked);
}

// The mean colour of a rectangle of the image as shown, made into a result on a worker and
// reported with a signal; a result with "error" says why there is none.
template <typename MakeResult>
void ImageView::Impl::measurePatch(QRectF rect, MakeResult makeResult, void (ImageView::*report)(const QVariantMap&)) {
    Impl& impl = *this;
    if (!impl.source || impl.status != Status::Ready) {
        return;
    }
    // The pixels as shown that the rectangle touches, then the stored ones under them.
    const Size shown = impl.shownSize();
    const double left = std::clamp(std::floor(rect.left()), 0.0, double(shown.width));
    const double top = std::clamp(std::floor(rect.top()), 0.0, double(shown.height));
    const double right = std::clamp(std::max(std::ceil(rect.right()), left + 1), 0.0, double(shown.width));
    const double bottom = std::clamp(std::max(std::ceil(rect.bottom()), top + 1), 0.0, double(shown.height));
    if (left >= right || top >= bottom) {
        return;
    }
    const RectD stored = impl.imageToDisplay.inverse().mapRect({left, top, right - left, bottom - top});
    const int x = static_cast<int>(std::lround(stored.x));
    const int y = static_cast<int>(std::lround(stored.y));
    const int width = std::max(1, static_cast<int>(std::lround(stored.width)));
    const int height = std::max(1, static_cast<int>(std::lround(stored.height)));
    const std::uint64_t request = ++impl.probeRequest;
    impl.queue.submit(impl.group, kProbePriority,
                   [this, source = impl.source, page = impl.page, space = impl.workingSpace(), x, y, width, height, makeResult, report,
                    request](std::stop_token stop) {
        const auto mean = patchAverage(*source, page, x, y, width, height, stop);
        if (!mean && stop.stop_requested()) {
            return;
        }
        QVariantMap result;
        if (mean) {
            result = makeResult(*mean, space);
        } else {
            result.insert(QStringLiteral("error"), QString::fromStdString(mean.error()));
        }
        QMetaObject::invokeMethod(q, [this, request, report, result = std::move(result)] {
            if (request == probeRequest) {
                emit (q->*report)(result);
            }
        });
    });
}

void ImageView::prepareStraighten() {
    Impl& impl = *m_impl;
    impl.straightenBase = {};
    const std::uint64_t request = ++impl.straightenRequest;
    if (!impl.source || impl.status != Status::Ready) {
        return;
    }
    // The smallest level that still has the size wanted, or the full one.
    const auto levels = impl.levels();
    int level = 0;
    for (int i = 0; i < static_cast<int>(levels.size()); ++i) {
        const Size size = levels[static_cast<std::size_t>(i)].size;
        if (std::max(size.width, size.height) >= kStraightenBaseEdge) {
            level = i;
        }
    }
    const double scale = static_cast<double>(levels[static_cast<std::size_t>(level)].size.width) / impl.fullSize.width;
    impl.queue.submit(impl.group, kStraightenPriority,
                   [this, source = impl.source, page = impl.page, level, scale, orientation = impl.subimage().orientation,
                    range = impl.displayRange, transform = impl.colorTransform, under = impl.backdrop, request](std::stop_token stop) {
        auto pixels = readLevel(*source, page, level, stop);
        if (!pixels) {
            return;
        }
        ImageBuffer base;
        try {
            ImageBuffer shown = toDisplay(applyOrientation(*pixels, orientation), range, transform.get(), under);
            // Larger levels than wanted, as a small file may have only its full size.
            const int edge = std::max(shown.width(), shown.height());
            if (edge > kStraightenBaseEdge * 2) {
                const double reduced = static_cast<double>(kStraightenBaseEdge) / edge;
                shown = resize(shown, {std::max(1, static_cast<int>(shown.width() * reduced)),
                                       std::max(1, static_cast<int>(shown.height() * reduced))}, stop);
                if (shown.isNull()) {
                    return;
                }
            }
            base = std::move(shown);
        } catch (const std::bad_alloc&) {
            return;
        }
        QMetaObject::invokeMethod(this, [this, base = std::move(base), scale, request] {
            Impl& impl = *m_impl;
            if (request != impl.straightenRequest) {
                return;
            }
            impl.straightenBase = base;
            // Its pixels per pixel of the image as shown, whichever way it stands.
            const Size shown = impl.shownSize();
            impl.straightenBaseScale = shown.width > 0 ? static_cast<double>(base.width()) / shown.width : scale;
            emit straightenReady();
        });
    });
}

namespace {

std::vector<GuideLine> guideLines(const QVariantList& lines) {
    std::vector<GuideLine> result;
    for (const QVariant& value : lines) {
        const QVariantMap line = value.toMap();
        result.push_back({{line.value(QStringLiteral("x1")).toDouble(), line.value(QStringLiteral("y1")).toDouble()},
                          {line.value(QStringLiteral("x2")).toDouble(), line.value(QStringLiteral("y2")).toDouble()},
                          line.value(QStringLiteral("drawn")).toBool()});
    }
    return result;
}

}  // namespace

QVariantList ImageView::detectStraightLines() const {
    const Impl& impl = *m_impl;
    QVariantList result;
    if (impl.straightenBase.isNull()) {
        return result;
    }
    const double scale = impl.straightenBaseScale;
    for (const GuideLine& line : detectLines(impl.straightenBase)) {
        const double degrees = std::atan2(line.b.y - line.a.y, line.b.x - line.a.x) * 180 / std::numbers::pi;
        const double fromHorizontal = std::abs(std::remainder(degrees, 180.0));
        if (std::min(fromHorizontal, 90 - fromHorizontal) > kMaxLineLean) {
            continue;
        }
        result.append(QVariantMap{{QStringLiteral("x1"), line.a.x / scale}, {QStringLiteral("y1"), line.a.y / scale},
                                  {QStringLiteral("x2"), line.b.x / scale}, {QStringLiteral("y2"), line.b.y / scale}});
    }
    return result;
}

QVariantMap ImageView::fitStraightLines(const QVariantList& lines, int mode, double focal35mm, bool robust) const {
    const Impl& impl = *m_impl;
    const auto guides = guideLines(lines);
    const TiltMode tiltMode = mode <= 0 ? TiltMode::Rotation : mode == 1 ? TiltMode::RotationAndVerticals : TiltMode::Full;
    const TiltFit fit = fitTilt(guides, impl.shownSize(), impl.focalPixelsFor(focal35mm), tiltMode, robust);
    QVariantList used;
    for (const bool u : fit.used) {
        used.append(u);
    }
    return {{QStringLiteral("roll"), fit.tilt.roll}, {QStringLiteral("pitch"), fit.tilt.pitch},
            {QStringLiteral("yaw"), fit.tilt.yaw}, {QStringLiteral("used"), used}};
}

double ImageView::focalLength35mm() const {
    const Impl& impl = *m_impl;
    if (!impl.fileSource) {
        return 0;
    }
    return impl.fileSource->subimages()[static_cast<std::size_t>(impl.filePage)].exif.focalLength35mm.value_or(0);
}

QSize ImageView::straightenedSize(double roll, double pitch, double yaw, double focal35mm, bool keepRatio, bool crop) const {
    const Impl& impl = *m_impl;
    const Size size = planTilt(impl.shownSize(), impl.focalPixelsFor(focal35mm), {roll, pitch, yaw}, {keepRatio, crop}).size;
    return {size.width, size.height};
}

void ImageView::straighten(double roll, double pitch, double yaw, double focal35mm, bool keepRatio, bool crop) {
    Impl& impl = *m_impl;
    const Tilt tilt{roll, pitch, yaw};
    if (!editable() || impl.status != Status::Ready || tilt.isZero()) {
        return;
    }
    // Without the crop, strong perspective can make the result much larger than the picture.
    const TiltFraming framing{keepRatio, crop};
    const Size size = planTilt(impl.shownSize(), impl.focalPixelsFor(focal35mm), tilt, framing).size;
    const bool fits = impl.edit ? impl.edit->canResizeTo(size).has_value() : Document(impl.fileSource, impl.filePage).canResizeTo(size).has_value();
    if (!fits) {
        return;
    }
    if (!impl.edit) {
        impl.edit.emplace(impl.fileSource, impl.filePage);
    }
    impl.edit->apply(TiltEdit{tilt, impl.focalPixelsFor(focal35mm), framing});
    impl.showEdit();
}

QImage ImageView::straightenPreview(const Tilt& tilt, double focal35mm, TiltFraming framing) const {
    const Impl& impl = *m_impl;
    if (impl.straightenBase.isNull()) {
        return {};
    }
    const ImageBuffer& base = impl.straightenBase;
    const TiltPlan plan = planTilt(base.size(), impl.focalPixelsFor(focal35mm) * impl.straightenBaseScale, tilt, framing);
    const Homography toSource = plan.transform.inverse() * Homography{{1, 0, plan.kept.x, 0, 1, plan.kept.y, 0, 0, 1}};
    try {
        // The corners left empty show as transparency is shown, on mid gray for now.
        return toQImage(framing.crop ? warp(base, toSource.m, plan.size) : flattened(warp(base, toSource.m, plan.size, {}, WarpEdge::Clear)));
    } catch (const std::bad_alloc&) {
        return {};
    }
}

std::array<QPointF, 4> ImageView::straightenKept(const Tilt& tilt, double focal35mm, TiltFraming framing) const {
    const Impl& impl = *m_impl;
    const TiltPlan plan = planTilt(impl.shownSize(), impl.focalPixelsFor(focal35mm), tilt, framing);
    const Homography back = plan.transform.inverse();
    const RectD k = plan.kept;
    std::array<QPointF, 4> corners;
    const std::array<PointD, 4> kept{{{k.x, k.y}, {k.x + k.width, k.y}, {k.x + k.width, k.y + k.height}, {k.x, k.y + k.height}}};
    for (std::size_t i = 0; i < 4; ++i) {
        const PointD p = back.apply(kept[i]);
        corners[i] = {p.x, p.y};
    }
    return corners;
}

void ImageView::zoomIn() {
    auto& vp = m_impl->viewport;
    vp.zoomSteps(1, vp.viewWidth() / 2, vp.viewHeight() / 2);
    m_impl->viewChanged();
}

void ImageView::zoomOut() {
    auto& vp = m_impl->viewport;
    vp.zoomSteps(-1, vp.viewWidth() / 2, vp.viewHeight() / 2);
    m_impl->viewChanged();
}

void ImageView::fitToView() {
    m_impl->viewport.setFitMode(FitMode::Fit);
    m_impl->viewChanged();
}

void ImageView::fillView() {
    m_impl->viewport.setFitMode(FitMode::Fill);
    m_impl->viewChanged();
}

void ImageView::reload() {
    if (!m_impl->path.isEmpty()) {
        m_impl->open(m_impl->path);
    }
}

void ImageView::actualSize() {
    auto& vp = m_impl->viewport;
    vp.setFitMode(FitMode::Manual);
    vp.zoomBy(1 / vp.zoom(), vp.viewWidth() / 2, vp.viewHeight() / 2);
    m_impl->viewChanged();
}

QSGNode* ImageView::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
    auto* root = static_cast<ImageRootNode*>(oldNode);
    Impl& impl = *m_impl;

    if (!impl.source) {
        delete root;
        return nullptr;
    }
    if (!root) {
        root = new ImageRootNode;
        // A new node means no textures, for instance after the scene graph was invalidated.
        if (impl.tiles.texturesLost()) {
            QMetaObject::invokeMethod(this, [this] { m_impl->requestVisibleTiles(); }, Qt::QueuedConnection);
        }
    }
    if (root->document != impl.document) {
        root->clearTextures();
        root->document = impl.document;
    }

    ++root->frame;
    impl.uploadPending(*root);
    // Tiles of another format, prepared alongside, take over once they cover the view; the GUI
    // thread does it, as the shader's mode is a property there.
    if (const auto preparing = impl.tiles.preparing(); preparing && !impl.changeOverPosted &&
        impl.tiles.covers(impl.visibleTiles(impl.targetLevel(), impl.visibleStoredRect()))) {
        impl.changeOverPosted = true;
        QMetaObject::invokeMethod(this, [this, doc = impl.document, format = *preparing] { m_impl->changeOver(doc, format); },
                                  Qt::QueuedConnection);
    }

    const std::vector<TileKey> tiles = impl.tilesToDraw(*root);
    for (const TileKey& key : tiles) {
        root->textures.at({impl.tiles.format(), key}).lastDrawnFrame = root->frame;
    }
    const auto filtering = impl.resample.active || impl.viewport.zoom() >= kNearestFilterZoom ? QSGTexture::Nearest : QSGTexture::Linear;
    impl.syncTileNodes(*root, tiles, filtering);
    impl.evictTextures(*root);
    root->setMatrix(impl.storedToItemMatrix());
    return root;
}

void ImageView::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    m_impl->updateViewSize();
}

void ImageView::itemChange(ItemChange change, const ItemChangeData& value) {
    QQuickItem::itemChange(change, value);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
        m_impl->updateViewSize();
    }
}

void ImageView::wheelEvent(QWheelEvent* event) {
    if (m_impl->wheelNavigates && !event->modifiers().testFlag(Qt::ControlModifier)) {
        const int notches = wholeSteps(m_impl->wheelTurned, event->angleDelta().y(), kWheelNotch);
        if (notches != 0) {
            emit navigateRequested(-notches);  // turning it towards the user goes on to the next
        }
        event->accept();
        return;
    }
    const double dpr = m_impl->devicePixelRatio();
    const double x = event->position().x() * dpr;
    const double y = event->position().y() * dpr;
    auto& vp = m_impl->viewport;
    if (fromTouchpad(*event)) {
        if (vp.zoom() != m_impl->touchpadShown) {
            m_impl->touchpadFree = freeZoomFor(vp.zoom(), kTouchpadHold);
        }
        m_impl->touchpadFree *= std::exp2(event->angleDelta().y() / kTouchpadPerDoubling);
        const double target = detentZoom(m_impl->touchpadFree, kTouchpadHold);
        vp.zoomBy(target / vp.zoom(), x, y);
        if (vp.zoom() != target) {  // held at a limit: turning back moves at once
            m_impl->touchpadFree = freeZoomFor(vp.zoom(), kTouchpadHold);
        }
        m_impl->touchpadShown = vp.zoom();
        m_impl->viewChanged();
    } else if (const int steps = wholeSteps(m_impl->zoomTurned, event->angleDelta().y(), kWheelNotch); steps != 0) {
        vp.zoomSteps(steps, x, y);
        m_impl->viewChanged();
    }
    event->accept();
}

void ImageView::mousePressEvent(QMouseEvent* event) {
    m_impl->lastDragPosition = event->position();
    m_impl->pressed = true;
    if (m_impl->canUseLoupe()) {
        m_impl->startLoupe(event->position());
    }
    m_impl->viewChanged();
    event->accept();
}

void ImageView::mouseMoveEvent(QMouseEvent* event) {
    const QPointF delta = (event->position() - m_impl->lastDragPosition) * m_impl->devicePixelRatio();
    m_impl->lastDragPosition = event->position();
    Impl& impl = *m_impl;
    if (event->modifiers().testFlag(Qt::ShiftModifier) && impl.matchingLink()) {
        // Alone: the place both share stays, so the linked view does not move.
        impl.viewport.shiftBy(delta.x(), delta.y());
        emit shiftChanged();
        impl.viewChanged();
    } else {
        impl.viewport.panBy(delta.x(), delta.y());
        impl.viewChanged();
    }
    event->accept();
}

void ImageView::mouseReleaseEvent(QMouseEvent* event) {
    m_impl->endPress();
    event->accept();
}

void ImageView::mouseUngrabEvent() {
    if (m_impl->pressed) {
        m_impl->endPress();
    }
}

void ImageView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (m_impl->viewport.fitMode() == FitMode::Manual) {
        m_impl->viewport.setFitMode(FitMode::ShrinkToFit);
        m_impl->viewChanged();
    } else {
        actualSize();
    }
    event->accept();
}

}  // namespace iv
