#include "ui/browse/thumbnail_provider.h"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QQuickTextureFactory>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

#include "core/util/file_groups.h"
#include "core/model/image_buffer.h"
#include "core/background/thumbnail_cache.h"
#include "core/background/work_queue.h"
#include "ui/viewer/color_settings.h"
#include "ui/viewer/qimage_bridge.h"

namespace iv {

namespace {

constexpr int kDefaultEdge = 256;

std::atomic<std::uint64_t> cacheBudgetBytes{512ull * 1024 * 1024};
// Below every other kind of work, so opening an image is never held up by thumbnails.
constexpr int kBasePriority = -1'000'000'000;

// The ids of the thumbnails refused for size. An id holds the file's modification time, so a
// changed file is asked anew. Emptied now and then, as the cells ask only right after failing.
constexpr qsizetype kMaxRememberedFailures = 4096;
std::mutex tooLargeMutex;
QSet<QString> tooLargeIds;

void rememberTooLarge(const QString& id) {
    const std::scoped_lock lock(tooLargeMutex);
    if (tooLargeIds.size() >= kMaxRememberedFailures) {
        tooLargeIds.clear();
    }
    tooLargeIds.insert(id);
}

class ThumbnailResponse final : public QQuickImageResponse {
public:
    ThumbnailResponse(const QString& id, const QString& path, int priority, int edge, QSize bounds)
        : m_link(std::make_shared<Link>()) {
        m_link->response = this;
        m_task = WorkQueue::global().submit(
            group(), priority,
            [link = m_link, id, edge, bounds, file = QFileInfo(path).filesystemFilePath(), name = QFileInfo(path).fileName()](std::stop_token stop) {
                auto thumbnail = makeCachedThumbnail(ThumbnailProvider::diskCache(), file, edge, stop, ColorSettings::target());
                QImage image;
                QString error;
                if (thumbnail) {
                    image = toQImage(*thumbnail);
                    if (thumbnail->hasAlpha()) {
                        image.reinterpretAsFormat(QImage::Format_ARGB32);
                        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);  // as scaling and drawing want it
                    }
                    if (bounds.width() > 0 && bounds.height() > 0 &&
                        (image.width() > bounds.width() || image.height() > bounds.height())) {
                        image = image.scaled(bounds, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    }
                } else {
                    if (thumbnail.error() == kTooLargeError) {
                        rememberTooLarge(id);  // before the Image hears of the error
                    }
                    // Qt prints it to the console as it is, where it tells nothing without the file.
                    error = name + QStringLiteral(": ") + QString::fromStdString(thumbnail.error());
                }
                const std::scoped_lock lock(link->mutex);
                if (link->response) {
                    link->response->finish(image, error);
                }
            });
    }

    ~ThumbnailResponse() override {
        // Afterwards the worker cannot reach this object any more.
        const std::scoped_lock lock(m_link->mutex);
        m_link->response = nullptr;
        WorkQueue::global().cancel(m_task);
    }

    QQuickTextureFactory* textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    QString errorString() const override { return m_error; }

    void cancel() override {
        WorkQueue::global().cancel(m_task);
        // Qt deletes a response only after finished(), and a task that was still queued will
        // never run to emit it.
        const std::scoped_lock lock(m_link->mutex);
        finish(QImage(), QStringLiteral("cancelled"));
    }

private:
    struct Link {
        std::mutex mutex;
        ThumbnailResponse* response = nullptr;
    };

    static WorkQueue::GroupId group() {
        static const WorkQueue::GroupId id = WorkQueue::global().createGroup();
        return id;
    }

    // Call with the link's mutex held. Only the first result counts.
    void finish(const QImage& image, const QString& error) {
        if (m_finished) {
            return;
        }
        m_finished = true;
        m_image = image;
        m_error = error;
        emit finished();  // documented as safe to emit from any thread
    }

    std::shared_ptr<Link> m_link;
    WorkQueue::TaskId m_task = 0;
    bool m_finished = false;
    QImage m_image;
    QString m_error;
};

}  // namespace

QString ThumbnailProvider::urlForPath(const QString& path, qint64 modified) {
    // Hex keeps any file name intact on its way through the URL handling.
    return QStringLiteral("image://") + QLatin1StringView(kProviderId) + QLatin1Char('/') +
           QString::fromLatin1(path.toUtf8().toHex()) + QLatin1Char('/') + QString::number(ColorSettings::generation()) + QLatin1Char('/') + QString::number(modified);
}

QQuickImageResponse* ThumbnailProvider::requestImageResponse(const QString& id, const QSize& requestedSize) {
    // The latest request is the one the user is looking at now.
    static std::atomic<int> sequence = 0;
    const QString path = QString::fromUtf8(QByteArray::fromHex(id.section(QLatin1Char('/'), 0, 0).toLatin1()));
    const int requested = std::max(requestedSize.width(), requestedSize.height());
    const int edge = requested > 0 ? requested : kDefaultEdge;
    return new ThumbnailResponse(id, path, kBasePriority + sequence.fetch_add(1, std::memory_order_relaxed), edge, requestedSize);
}

QString ThumbnailProvider::failureText(const QString& url) {
    const QString prefix = QStringLiteral("image://") + QLatin1StringView(kProviderId) + QLatin1Char('/');
    const QString id = url.startsWith(prefix) ? url.mid(prefix.size()) : url;
    if (isRawFileName(QByteArray::fromHex(id.section(QLatin1Char('/'), 0, 0).toLatin1()).toStdString())) {
        return QStringLiteral("No preview");
    }
    const std::scoped_lock lock(tooLargeMutex);
    return tooLargeIds.contains(id) ? QStringLiteral("File too big") : QStringLiteral("Invalid image file");
}

ThumbnailCache* ThumbnailProvider::diskCache() {
    static const std::unique_ptr<ThumbnailCache> cache = []() -> std::unique_ptr<ThumbnailCache> {
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (folder.isEmpty() || !QDir().mkpath(folder)) {
            return nullptr;
        }
        return ThumbnailCache::open(QFileInfo(folder + QStringLiteral("/thumbnails.db")).filesystemFilePath(), cacheBudget());
    }();
    if (cache) cache->setMaxBytes(cacheBudget());
    return cache.get();
}

void ThumbnailProvider::setCacheBudget(std::uint64_t bytes) { cacheBudgetBytes.store(bytes, std::memory_order_relaxed); }

std::uint64_t ThumbnailProvider::cacheBudget() { return cacheBudgetBytes.load(std::memory_order_relaxed); }

}  // namespace iv
