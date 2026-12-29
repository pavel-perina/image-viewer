#include "ui/viewer/color_lut.h"

#include <QQuickWindow>
#include <QRunnable>
#include <QSGTexture>
#include <QtGui/qrgbafloat.h>

#include <algorithm>
#include <memory>

namespace iv {

class ColorLutProvider : public QSGTextureProvider {
public:
    QSGTexture* texture() const override { return m_texture.get(); }
    void setTexture(QSGTexture* texture) {
        m_texture.reset(texture);
        if (m_texture) {
            m_texture->setFiltering(QSGTexture::Nearest);
            m_texture->setMipmapFiltering(QSGTexture::None);
            m_texture->setHorizontalWrapMode(QSGTexture::ClampToEdge);
            m_texture->setVerticalWrapMode(QSGTexture::ClampToEdge);
        }
        emit textureChanged();
    }

private:
    std::unique_ptr<QSGTexture> m_texture;
};

namespace {

QRgbaFloat16 half(float r, float g, float b) {
    return QRgbaFloat16{qfloat16(r), qfloat16(g), qfloat16(b), qfloat16(1.0F)};
}

void writeCurve(QImage& image, int row, const Curve& curve) {
    auto* line = reinterpret_cast<QRgbaFloat16*>(image.scanLine(row));
    for (int i = 0; i < kLutCurveSamples; ++i) {
        const float v = curve(static_cast<float>(i) / (kLutCurveSamples - 1));
        line[i] = half(v, v, v);
    }
}

void writeGains(QImage& image, int row, const ToneGains& gains) {
    auto* line = reinterpret_cast<QRgbaFloat16*>(image.scanLine(row));
    for (int i = 0; i < kLutToneSamples; ++i) {
        const float v = gains.isIdentity() ? 1.0F : gains.gains[static_cast<std::size_t>(i)];
        line[i] = half(v, v, v);
    }
}

}  // namespace

QImage colorLutImage(const ColorEdit& edit) {
    const int n = edit.cube ? edit.cube->size : 0;
    const int width = std::max(n * n, kLutToneSamples);
    QImage image(width, n + 5, QImage::Format_RGBA16FPx4);
    image.fill(Qt::black);
    for (int g = 0; g < n; ++g) {
        auto* line = reinterpret_cast<QRgbaFloat16*>(image.scanLine(g));
        for (int b = 0; b < n; ++b) {
            for (int r = 0; r < n; ++r) {
                const float* entry = &edit.cube->rgb[(static_cast<std::size_t>(b * n + g) * static_cast<std::size_t>(n) +
                                                      static_cast<std::size_t>(r)) *
                                                     3];
                line[b * n + r] = half(entry[0], entry[1], entry[2]);
            }
        }
    }
    writeCurve(image, n, edit.tone);
    writeCurve(image, n + 1, edit.lightness);
    writeGains(image, n + 2, toneGains(edit.zones, kLutToneSamples));
    // Tone in two, for Local: the zones and Contrast read by the base, Blacks by the pixel.
    ToneZones zones = edit.zones;
    zones.blacks = 0;
    writeGains(image, n + 3, toneGains(zones, kLutToneSamples));
    writeGains(image, n + 4, toneGains(ToneZones{.blacks = edit.zones.blacks}, kLutToneSamples));
    return image;
}

ColorLutTexture::ColorLutTexture(QQuickItem* parent) : QQuickItem(parent) { setFlag(ItemHasContents); }

ColorLutTexture::~ColorLutTexture() { releaseProvider(); }

void ColorLutTexture::releaseProvider() {
    if (!m_provider) {
        return;
    }
    // The texture belongs to the render thread, and goes with the provider there. A closing
    // window may delete the job without running it, so the job owns the provider and deletes
    // it either way; by then nothing renders, so deleting it on this thread is safe.
    class Cleanup : public QRunnable {
    public:
        explicit Cleanup(ColorLutProvider* provider) : m_provider(provider) {}
        void run() override { m_provider.reset(); }

    private:
        std::unique_ptr<ColorLutProvider> m_provider;
    };
    // A window being destroyed deletes its items last, as children, when it is no longer a
    // window and has stopped rendering: then the provider goes here and now.
    if (m_window) {
        m_window->scheduleRenderJob(new Cleanup(m_provider), QQuickWindow::NoStage);
    } else {
        delete m_provider;
    }
    m_provider = nullptr;
}

void ColorLutTexture::setImage(const QImage& image) {
    // The preview hands over the same image at every step of a slider, and the maps are over 100 MB.
    if (image.cacheKey() == m_image.cacheKey()) {
        return;
    }
    m_image = image;
    m_dirty = true;
    update();
    emit imageChanged();
}

QSGTextureProvider* ColorLutTexture::textureProvider() const {
    if (!m_provider) {
        m_provider = new ColorLutProvider;
    }
    return m_provider;
}

QSGNode* ColorLutTexture::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
    delete oldNode;
    if (m_dirty && window()) {
        m_dirty = false;
        auto* provider = static_cast<ColorLutProvider*>(textureProvider());
        provider->setTexture(m_image.isNull() ? nullptr : window()->createTextureFromImage(m_image));
    }
    return nullptr;
}

void ColorLutTexture::itemChange(ItemChange change, const ItemChangeData& data) {
    if (change == ItemSceneChange) {
        m_window = data.window;
    }
    QQuickItem::itemChange(change, data);
}

void ColorLutTexture::releaseResources() {
    releaseProvider();
    m_dirty = true;
}

}  // namespace iv
