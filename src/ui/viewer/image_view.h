#pragma once

#include <QColor>
#include <QPointF>
#include <QQuickItem>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QVariant>
#include <QVariantMap>
#include <QUrl>
#include <QMatrix4x4>
#include <QVector4D>
#include <QImage>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <memory>

#include "core/model/geometry.h"
#include "core/edit/perspective.h"
#include "core/edit/shapes.h"

namespace iv {

// Shows one image, drawing only the visible tiles of the suitable pyramid level. Decoding
// runs in the background and the previous image stays up until the new one has a preview.
class ImageView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY statusChanged)
    Q_PROPERTY(int imageWidth READ imageWidth NOTIFY statusChanged)
    Q_PROPERTY(int imageHeight READ imageHeight NOTIFY statusChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY zoomChanged)
    // The part of the image in view, as fractions of it. Changes with panning too.
    Q_PROPERTY(QRectF visibleArea READ visibleArea NOTIFY zoomChanged)
    // Room left around the picture when it is fitted, in item pixels; zoomed in, it fills the view.
    Q_PROPERTY(double fitMargin READ fitMargin WRITE setFitMargin NOTIFY fitMarginChanged)
    // Where the picture is in the item, for what is drawn around it.
    Q_PROPERTY(QRectF imageRect READ imageRect NOTIFY zoomChanged)
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY pageChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pageChanged)
    Q_PROPERTY(bool contrastAdjustable READ contrastAdjustable NOTIFY pageChanged)
    // Drawn from half floats, with more than 8 bits that the output should dither.
    Q_PROPERTY(bool highPrecision READ highPrecision NOTIFY pageChanged)
    // Asks for tiles in linear light, unclipped, for the colour preview and sharp resampling to
    // encode once at the end (adjust-colours.md, Preview). On unless turned off, by this
    // or by IV_LINEAR_PREVIEW=0 for comparing by eye.
    Q_PROPERTY(bool linearPreview READ linearPreview WRITE setLinearPreview NOTIFY linearPreviewChanged)
    // Whether the tiles shown are linear: as asked, where shaders draw them, where the picture's
    // profile, if any, continues past its ends, and for a picture of more than 8 bits or while
    // adjustments are prepared.
    Q_PROPERTY(bool linearTiles READ linearTiles NOTIFY linearTilesChanged)
    // Set while the Adjust tool is open: 8-bit pictures then get linear tiles too, prepared
    // while the tiles shown stay, so that nothing flashes when they take over.
    Q_PROPERTY(bool preparingAdjustments READ preparingAdjustments WRITE setPreparingAdjustments NOTIFY preparingAdjustmentsChanged)
    Q_PROPERTY(bool autoContrast READ autoContrast WRITE setAutoContrast NOTIFY pageChanged)
    // The sample values shown as black and as white: the format's range, or the picture's own with
    // Auto Contrast.
    Q_PROPERTY(double displayLow READ displayLow NOTIFY pageChanged)
    Q_PROPERTY(double displayHigh READ displayHigh NOTIFY pageChanged)
    // Auto Contrast for every image that can have it, rather than by its kind; turning it on
    // turns it on for the image shown too.
    Q_PROPERTY(bool keepAutoContrast READ keepAutoContrast WRITE setKeepAutoContrast NOTIFY keepAutoContrastChanged)
    // What transparent parts are shown on: squares of these two colours, or one colour when
    // they are the same. From Theme, as the user chose.
    Q_PROPERTY(QColor backdropFirst READ backdropFirst WRITE setBackdropFirst NOTIFY backdropChanged)
    Q_PROPERTY(QColor backdropSecond READ backdropSecond WRITE setBackdropSecond NOTIFY backdropChanged)
    // Rows of {section, label, value} describing the file and the current page.
    Q_PROPERTY(QVariantList details READ details NOTIFY detailsChanged)
    // The same in a line: "400x300 0.12MP 24bit PNG 12kB 2021-12-24 12:34:56", and
    // "50mm 1/60s f/4 ISO-500 EV -0.33", which is empty for an image without these.
    Q_PROPERTY(QString summary READ summary NOTIFY detailsChanged)
    Q_PROPERTY(QString cameraSummary READ cameraSummary NOTIFY detailsChanged)
    // The wheel asks for another image with navigateRequested, and zooms only with Ctrl.
    Q_PROPERTY(bool wheelNavigates READ wheelNavigates WRITE setWheelNavigates NOTIFY wheelNavigatesChanged)
    // Computing it costs a read of the image, so it only happens while this is enabled.
    Q_PROPERTY(bool histogramEnabled READ histogramEnabled WRITE setHistogramEnabled NOTIFY histogramChanged)
    // Opaque; meant for HistogramView.histogram. Empty until computed.
    Q_PROPERTY(QVariant histogram READ histogram NOTIFY histogramChanged)
    // The graph of exposure and tone with the picture's tones before and after, while enabled,
    // as Adjust is open. Opaque; meant for ToneGraphView.graph. Empty until measured.
    Q_PROPERTY(bool toneGraphEnabled READ toneGraphEnabled WRITE setToneGraphEnabled NOTIFY toneGraphChanged)
    Q_PROPERTY(QVariant toneGraph READ toneGraph NOTIFY toneGraphChanged)
    // Whether to draw through ResampledView where that helps. The rest describes how, for that
    // item, and resampleActive says whether it applies now: it needs the GPU, and some zooms
    // show pixels as they are.
    Q_PROPERTY(bool resampling READ resampling WRITE setResampling NOTIFY resampleChanged)
    Q_PROPERTY(bool resampleActive READ resampleActive NOTIFY resampleChanged)
    Q_PROPERTY(QSize resampleTextureSize READ resampleTextureSize NOTIFY resampleChanged)
    Q_PROPERTY(QPointF resamplePhase READ resamplePhase NOTIFY resampleChanged)
    Q_PROPERTY(QRectF resampleBounds READ resampleBounds NOTIFY resampleChanged)
    Q_PROPERTY(QRectF resampleImageRect READ resampleImageRect NOTIFY resampleChanged)
    Q_PROPERTY(double resampleRatio READ resampleRatio NOTIFY resampleChanged)
    Q_PROPERTY(double resampleSpacing READ resampleSpacing NOTIFY resampleChanged)
    Q_PROPERTY(double resampleDevicePixelRatio READ resampleDevicePixelRatio NOTIFY resampleChanged)
    // At exactly a soft level's scale: only the kernel's sharpening step.
    Q_PROPERTY(bool resampleSharpenOnly READ resampleSharpenOnly NOTIFY resampleChanged)
    // Editing the page shown: whether it can be, and the state of its edits.
    Q_PROPERTY(bool editable READ editable NOTIFY editChanged)
    Q_PROPERTY(QString notEditableReason READ notEditableReason NOTIFY editChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY editChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY editChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY editChanged)
    // Whether the page shown is gray, which only takes the curves of a colour edit.
    Q_PROPERTY(bool grayImage READ grayImage NOTIFY statusChanged)
    // A colour edit drawn over the picture by a shader while it is adjusted: the lookup image
    // from colorLutImage and how to read it.
    Q_PROPERTY(bool colorPreviewActive READ colorPreviewActive NOTIFY colorPreviewChanged)
    Q_PROPERTY(QImage colorPreviewLut READ colorPreviewLut NOTIFY colorPreviewChanged)
    Q_PROPERTY(int colorPreviewCubeSize READ colorPreviewCubeSize NOTIFY colorPreviewChanged)
    Q_PROPERTY(double colorPreviewCubeStrength READ colorPreviewCubeStrength NOTIFY colorPreviewChanged)
    Q_PROPERTY(double colorPreviewChroma READ colorPreviewChroma NOTIFY colorPreviewChanged)
    Q_PROPERTY(double colorPreviewVibrance READ colorPreviewVibrance NOTIFY colorPreviewChanged)
    Q_PROPERTY(bool colorPreviewProtectSkin READ colorPreviewProtectSkin NOTIFY colorPreviewChanged)
    Q_PROPERTY(bool colorPreviewTone READ colorPreviewTone NOTIFY colorPreviewChanged)
    // Tone in stops, and whether its norm is a pixel's brightest channel rather than luminance.
    Q_PROPERTY(bool colorPreviewZones READ colorPreviewZones NOTIFY colorPreviewChanged)
    Q_PROPERTY(bool colorPreviewBrightestNorm READ colorPreviewBrightestNorm NOTIFY colorPreviewChanged)
    Q_PROPERTY(bool colorPreviewLightness READ colorPreviewLightness NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewDomainMin READ colorPreviewDomainMin NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewDomainMax READ colorPreviewDomainMax NOTIFY colorPreviewChanged)
    // The preview works in the picture's own RGB, as applying does. Where the shader sees the
    // screen's instead, as the picture is converted for it: the matrices there and back, on linear RGB.
    Q_PROPERTY(bool colorPreviewOwnColors READ colorPreviewOwnColors NOTIFY colorPreviewChanged)
    Q_PROPERTY(QMatrix4x4 colorPreviewToPicture READ colorPreviewToPicture NOTIFY colorPreviewChanged)
    Q_PROPERTY(QMatrix4x4 colorPreviewToScreen READ colorPreviewToScreen NOTIFY colorPreviewChanged)
    // White balance and exposure in the preview, a matrix on the picture's linear RGB, identity
    // when off; and the luminance weights of that RGB.
    Q_PROPERTY(bool colorPreviewWhite READ colorPreviewWhite NOTIFY colorPreviewChanged)
    Q_PROPERTY(QMatrix4x4 colorPreviewWhiteMatrix READ colorPreviewWhiteMatrix NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewLuminance READ colorPreviewLuminance NOTIFY colorPreviewChanged)
    // Clarity and Local tone: whether the base is ready and read, the base's coefficients as a
    // texture of a and b, and the map from the shader's coordinates to the image's, 0 to 1, as
    // scale x, y and offset x, y.
    Q_PROPERTY(bool colorPreviewUsesBase READ colorPreviewUsesBase NOTIFY colorPreviewChanged)
    Q_PROPERTY(QImage colorPreviewToneBase READ colorPreviewToneBase NOTIFY colorPreviewChanged)
    // Colours to gray: whether they are mixed, the gains of the first four colours and the last
    // four, the same of the mix the base was made with, and the picture's linear RGB to linear sRGB.
    Q_PROPERTY(bool colorPreviewMixes READ colorPreviewMixes NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewMixLow READ colorPreviewMixLow NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewMixHigh READ colorPreviewMixHigh NOTIFY colorPreviewChanged)
    Q_PROPERTY(bool colorPreviewBaseMixed READ colorPreviewBaseMixed NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewBaseMixLow READ colorPreviewBaseMixLow NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewBaseMixHigh READ colorPreviewBaseMixHigh NOTIFY colorPreviewChanged)
    Q_PROPERTY(QMatrix4x4 colorPreviewMixToSrgb READ colorPreviewMixToSrgb NOTIFY colorPreviewChanged)
    Q_PROPERTY(double colorPreviewClarity READ colorPreviewClarity NOTIFY colorPreviewChanged)
    Q_PROPERTY(double colorPreviewAreaContrast READ colorPreviewAreaContrast NOTIFY colorPreviewChanged)
    Q_PROPERTY(double colorPreviewDarkAreas READ colorPreviewDarkAreas NOTIFY colorPreviewChanged)
    Q_PROPERTY(double colorPreviewLightAreas READ colorPreviewLightAreas NOTIFY colorPreviewChanged)
    Q_PROPERTY(double colorPreviewLocal READ colorPreviewLocal NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewBaseMap READ colorPreviewBaseMap NOTIFY zoomChanged)
    // Haze: whether its map is ready and read; its strength, the floor of t, the sparing of the sky
    // and the gain that keeps the brightness; and the airlight.
    Q_PROPERTY(bool colorPreviewUsesHaze READ colorPreviewUsesHaze NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewHaze READ colorPreviewHaze NOTIFY colorPreviewChanged)
    // What the shoulder brings back to white, in linear light; 1 for none.
    Q_PROPERTY(double colorPreviewShoulder READ colorPreviewShoulder NOTIFY colorPreviewChanged)
    Q_PROPERTY(QVector4D colorPreviewAirlight READ colorPreviewAirlight NOTIFY colorPreviewChanged)
    // The name of the loaded .cube file, empty without one.
    Q_PROPERTY(QString colorCubeName READ colorCubeName NOTIFY colorPreviewChanged)
    // Another view that zooms and scrolls with this one while both show pictures of the same size,
    // for comparing them. Set it on both.
    Q_PROPERTY(iv::ImageView* linkedView READ linkedView WRITE setLinkedView NOTIFY linkedViewChanged)
    // Dragged with Shift, a linked view moves alone, to line up pictures taken a little apart; it
    // stays that far from the other, in image pixels, until reset, linked anew or given another
    // picture.
    Q_PROPERTY(bool shifted READ shifted NOTIFY shiftChanged)

public:
    enum class Status { Null, Loading, Ready, Error };
    Q_ENUM(Status)

    explicit ImageView(QQuickItem* parent = nullptr);
    ~ImageView() override;

    QString source() const;
    void setSource(const QString& path);
    Status status() const;
    QString errorString() const;
    int imageWidth() const;
    int imageHeight() const;
    double zoom() const;  // device pixels per image pixel
    QRectF visibleArea() const;
    double fitMargin() const;
    void setFitMargin(double margin);
    QRectF imageRect() const;
    int page() const;
    void setPage(int page);
    int pageCount() const;
    bool contrastAdjustable() const;  // whether the image has more than 8 bits to map
    bool highPrecision() const;
    bool linearPreview() const;
    void setLinearPreview(bool linear);
    bool linearTiles() const;
    bool preparingAdjustments() const;
    void setPreparingAdjustments(bool preparing);
    bool autoContrast() const;
    void setAutoContrast(bool enabled);
    double displayLow() const;
    double displayHigh() const;
    bool keepAutoContrast() const;
    void setKeepAutoContrast(bool keep);
    QColor backdropFirst() const;
    void setBackdropFirst(const QColor& colour);
    QColor backdropSecond() const;
    void setBackdropSecond(const QColor& colour);
    QVariantList details() const;
    QString summary() const;
    QString cameraSummary() const;
    bool wheelNavigates() const;
    void setWheelNavigates(bool navigates);
    bool histogramEnabled() const;
    void setHistogramEnabled(bool enabled);
    QVariant histogram() const;
    bool toneGraphEnabled() const;
    void setToneGraphEnabled(bool enabled);
    QVariant toneGraph() const;
    bool resampling() const;
    void setResampling(bool enabled);
    bool resampleActive() const;
    QSize resampleTextureSize() const;
    QPointF resamplePhase() const;
    QRectF resampleBounds() const;
    QRectF resampleImageRect() const;  // the image in the view, from 0 to 1
    double resampleRatio() const;
    double resampleSpacing() const;
    double resampleDevicePixelRatio() const;
    bool resampleSharpenOnly() const;
    bool editable() const;
    QString notEditableReason() const;
    bool modified() const;
    bool canUndo() const;
    bool canRedo() const;
    bool grayImage() const;
    bool colorPreviewActive() const;
    QImage colorPreviewLut() const;
    int colorPreviewCubeSize() const;
    double colorPreviewCubeStrength() const;
    double colorPreviewChroma() const;
    double colorPreviewVibrance() const;
    bool colorPreviewProtectSkin() const;
    bool colorPreviewTone() const;
    bool colorPreviewZones() const;
    bool colorPreviewBrightestNorm() const;
    bool colorPreviewLightness() const;
    QVector4D colorPreviewDomainMin() const;
    QVector4D colorPreviewDomainMax() const;
    bool colorPreviewWhite() const;
    bool colorPreviewOwnColors() const;
    QMatrix4x4 colorPreviewToPicture() const;
    QMatrix4x4 colorPreviewToScreen() const;
    QMatrix4x4 colorPreviewWhiteMatrix() const;
    QVector4D colorPreviewLuminance() const;
    bool colorPreviewUsesBase() const;
    QImage colorPreviewToneBase() const;
    bool colorPreviewMixes() const;
    QVector4D colorPreviewMixLow() const;
    QVector4D colorPreviewMixHigh() const;
    bool colorPreviewBaseMixed() const;
    QVector4D colorPreviewBaseMixLow() const;
    QVector4D colorPreviewBaseMixHigh() const;
    QMatrix4x4 colorPreviewMixToSrgb() const;
    double colorPreviewClarity() const;
    double colorPreviewAreaContrast() const;
    double colorPreviewDarkAreas() const;
    double colorPreviewLightAreas() const;
    double colorPreviewLocal() const;
    QVector4D colorPreviewBaseMap() const;
    bool colorPreviewUsesHaze() const;
    QVector4D colorPreviewHaze() const;
    double colorPreviewShoulder() const;
    QVector4D colorPreviewAirlight() const;
    QString colorCubeName() const;
    ImageView* linkedView() const;
    void setLinkedView(ImageView* view);
    bool shifted() const;
    Q_INVOKABLE void resetShift();  // of this view and the linked one

    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void fitToView();
    Q_INVOKABLE void fillView();
    Q_INVOKABLE void actualSize();
    // Loads the file again, after it changed on disk.
    Q_INVOKABLE void reload();
    Q_INVOKABLE void panBy(double dx, double dy);  // in item coordinates

    // Between pixel coordinates of the image as shown, upright and edited, and item coordinates.
    Q_INVOKABLE QPointF imageToItem(QPointF point) const;
    // Whether this picture and another of its size, side by side in a room of this many item
    // pixels, come out larger one over the other, with this view's margin.
    Q_INVOKABLE bool stacksLarger(double roomWidth, double roomHeight, double parting) const;
    Q_INVOKABLE QPointF itemToImage(QPointF point) const;

    // Keeps a rectangle of the image as shown.
    Q_INVOKABLE void crop(const QRect& rect);
    // Scales the image as shown to exactly that size; with fill, a different ratio crops the
    // middle instead of stretching. What is reduced is sharpened: 0 not at all, 1 as on screen, 2
    // more. resizeProblem says why a size cannot be used, or is empty.
    Q_INVOKABLE void resizeImage(int width, int height, bool fill, int sharpening = 1);
    Q_INVOKABLE QString resizeProblem(int width, int height) const;
    // Frames and a shadow around the image, as FrameEdit: the look is {frames: [{width,
    // colour}, ...] outer first, shadow, transparent}. The size it gives, why it cannot be
    // applied or empty, and applying it.
    Q_INVOKABLE QSize framedSize(const QVariantMap& look) const;
    Q_INVOKABLE QString frameProblem(const QVariantMap& look) const;
    Q_INVOKABLE void frameImage(const QVariantMap& look);
    // Turns the picture gray: 0 weighs R, G and B as JPEG does, 1 keeps Oklab lightness.
    Q_INVOKABLE void grayscale(int method);
    // Turns the picture by quarter turns, clockwise for positive numbers, or mirrors it left to
    // right (horizontal) or top to bottom, as one edit that moves the pixels exactly.
    Q_INVOKABLE void rotate(int quarterTurns);
    Q_INVOKABLE void flip(bool horizontal);
    // Burns annotation shapes into the picture, as one edit.
    void draw(const std::vector<Shape>& shapes);
    // Before drawing: reads the picture at full size in the background and reports drawReady,
    // after which drawPreview has pixels to work on. endDraw lets go of them.
    Q_INVOKABLE void prepareDraw();
    Q_INVOKABLE void endDraw();
    // The part of the picture a shape changes, as it will look once applied and as it is
    // shown, with where it is in pixels of the image. For the shapes whose result depends on
    // what is under them. A large part comes smaller, to be drawn stretched. Null until
    // drawReady.
    QImage drawPreview(const Shape& shape, QRect* where) const;
    // Colour adjustment, from a map in which every key is optional. White balance first:
    // temperature in kelvins, 6500 leaving it, and tint from -100 to 100, 0 leaving it, in the
    // picture's own RGB, with exposure in stops, -3 to 3, 0 leaving it, also for gray pictures.
    // Tone in stops: highlights, midtones, shadows and whites from -2 to 2, blacks and contrast
    // from -1 to 1, 0 leaving each. Levels, which Adjust no longer offers but a free curve
    // may take up: black and white, from
    // 0 to 1 of the samples as stored, gamma above 1 lightening their midtones, and outBlack and
    // outWhite, the range they map to. In Oklab, keeping colours: saturation scaling chroma, 1
    // leaving it. A loaded cube comes last, unless cube is false. previewColors shows them by the shader until
    // endColorPreview or another picture is shown; adjustColors applies them, and the preview
    // stays until the result replaces it.
    Q_INVOKABLE void previewColors(const QVariantMap& settings);
    Q_INVOKABLE void endColorPreview();
    Q_INVOKABLE void adjustColors(const QVariantMap& settings);
    Q_INVOKABLE QString loadColorCube(const QUrl& file);
    Q_INVOKABLE void clearColorCube();
    // Shows what another view shows, sharing its decoded file rather than reading it again: with
    // original, the file's page without edits; otherwise its picture as it is now, without a
    // colour preview. Nothing is shown if the other view has no picture.
    Q_INVOKABLE void showPictureOf(iv::ImageView* other, bool original);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // Back to the page as it is in the file.
    Q_INVOKABLE void discardEdits();
    // The edited page, to be saved; empty without edits. Saving it is reported with markSaved.
    Q_INVOKABLE QVariant editedImage() const;
    // Unless it has been edited further since the image was taken.
    Q_INVOKABLE void markSaved(const QVariant& image);

    // Reads the pixel at a point of the image as shown, at full size, and reports it with
    // probed: x and y as shown, hex, values and fractions as stored, depth, srgbHex and
    // srgbValues when the colour profile makes them differ, oklch, and color for a swatch.
    Q_INVOKABLE void probe(QPointF point);
    // Finds the white balance that makes a rectangle of the image as shown neutral, from its
    // mean colour in the picture as it is now, before any colour preview, and reports it with
    // grayPicked: temperature and tint, clamped when the colour lay beyond their range, or
    // error saying why the patch was refused.
    Q_INVOKABLE void pickGray(QRectF rect);
    // The mean colour of a rectangle for the mix of colours to gray, reported the same way with
    // mixColourPicked: weights, the share of each colour of GrayMix, and presence, from 0 for a
    // gray, which no mix moves, to 1.
    Q_INVOKABLE void pickMixColour(QRectF rect);

    // Straightening the image as shown, as if the camera had been turned. prepareStraighten reads
    // a reduced copy for previews and finding lines, and reports straightenReady; until then
    // detectStraightLines and straightenPreview give nothing. Angles are in degrees, lines are
    // {x1, y1, x2, y2} in pixels of the image as shown, and a focal length of 0 assumes 28 mm.
    Q_INVOKABLE void prepareStraighten();
    // Long straight edges near vertical or horizontal, longest first.
    Q_INVOKABLE QVariantList detectStraightLines() const;
    // roll, pitch and yaw that make the lines vertical or horizontal, and used, which of them
    // were kept; robust leaves out the ones that disagree. mode: 0 rotation only, 1 with
    // verticals, 2 with horizontals too.
    Q_INVOKABLE QVariantMap fitStraightLines(const QVariantList& lines, int mode, double focal35mm, bool robust) const;
    // From the camera data, or 0 when unknown.
    Q_INVOKABLE double focalLength35mm() const;
    Q_INVOKABLE QSize straightenedSize(double roll, double pitch, double yaw, double focal35mm, bool keepRatio, bool crop = true) const;
    // Without crop the whole turned picture is kept, with transparent corners. Nothing happens
    // if the result would be too large to be saved.
    Q_INVOKABLE void straighten(double roll, double pitch, double yaw, double focal35mm, bool keepRatio, bool crop = true);
    // The reduced copy straightened; null until it is ready.
    QImage straightenPreview(const Tilt& tilt, double focal35mm, TiltFraming framing = {}) const;
    // The corners of what straightening keeps, in pixels of the image as shown.
    std::array<QPointF, 4> straightenKept(const Tilt& tilt, double focal35mm, TiltFraming framing = {}) const;

signals:
    void sourceChanged();
    void statusChanged();
    void zoomChanged();
    void fitMarginChanged();
    void pageChanged();
    void linearPreviewChanged();
    void linearTilesChanged();
    void preparingAdjustmentsChanged();
    void detailsChanged();
    void histogramChanged();
    void toneGraphChanged();
    void resampleChanged();
    void wheelNavigatesChanged();
    void keepAutoContrastChanged();
    void backdropChanged();
    void editChanged();
    void colorPreviewChanged();
    void linkedViewChanged();
    void shiftChanged();
    void probed(const QVariantMap& pixel);
    void grayPicked(const QVariantMap& result);
    void mixColourPicked(const QVariantMap& result);
    void straightenReady();
    void drawReady();
    void navigateRequested(int steps);  // positive towards the next image

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    void applyRotateFlip(Orientation orientation);

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace iv
