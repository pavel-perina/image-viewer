#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QSGTextureProvider>
#include <QtQml/qqmlregistration.h>

#include "core/color/color_edit.h"

namespace iv {

// The rows a colour edit's curves take below its cube in the preview's lookup image, and how many
// samples each has.
constexpr int kLutCurveSamples = 256;
// Tone in stops spans 24 stops and bends at white and where contrast ends, which a sample every
// tenth of a stop drew visibly off what applying gives; one every 170th of a stop does not.
constexpr int kLutToneSamples = 4096;

// A colour edit as one image for the preview shader: the cube's slices side by side, blue picking
// the slice, then a row for the tone curve, one for the lightness curve, and one for the gains of
// tone in stops, by log2 of the norm from kToneLowStops to kToneHighStops, then the same gains
// split for Local tone: without Blacks, and Blacks alone. Half floats, so curves and cube keep
// more than 8 bits.
QImage colorLutImage(const ColorEdit& edit);

class ColorLutProvider;

// Hands an image to a ShaderEffect as a texture, exactly as it is: no filtering, no mipmaps.
class ColorLutTexture : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QImage image READ image WRITE setImage NOTIFY imageChanged)

public:
    explicit ColorLutTexture(QQuickItem* parent = nullptr);
    ~ColorLutTexture() override;

    QImage image() const { return m_image; }
    void setImage(const QImage& image);

    bool isTextureProvider() const override { return true; }
    QSGTextureProvider* textureProvider() const override;

signals:
    void imageChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
    void releaseResources() override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;

private:
    void releaseProvider();

    QImage m_image;
    bool m_dirty = true;
    mutable ColorLutProvider* m_provider = nullptr;
    // The window it is shown in, followed apart from window(), which still names a window that
    // is being destroyed when its items go: this one is empty by then.
    QPointer<QQuickWindow> m_window;
};

}  // namespace iv
