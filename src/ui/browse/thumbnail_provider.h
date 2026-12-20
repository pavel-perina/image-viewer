#pragma once

#include <QQuickAsyncImageProvider>
#include <QString>

#include <cstdint>

namespace iv {

class ThumbnailCache;

// Serves image://thumbnails/<id> from the shared work queue. Requests behind visible items
// run before older ones and are cancelled when their delegate goes away, so scrolling
// through a huge directory only decodes what is on screen.
class ThumbnailProvider : public QQuickAsyncImageProvider {
public:
    static constexpr const char* kProviderId = "thumbnails";

    // The URL to give an Image item for this file. It holds the colour settings' generation and
    // the file's modification time, so that a change of either loads the thumbnail anew instead
    // of finding it in Qt's cache.
    static QString urlForPath(const QString& path, qint64 modified = 0);

    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

    // What a cell shows where its thumbnail failed: "File too big" for a picture refused for
    // its size alone, "No preview yet" for a camera RAW, "Invalid image file" otherwise. Takes the address the Image was given;
    // known as soon as the Image reports the error.
    static QString failureText(const QString& url);

    // The thumbnails kept on disk, opened on first use. It can touch the disk, so call it from a
    // worker. Null if it cannot be used.
    static ThumbnailCache* diskCache();

    // How large the disk cache may grow, 512 MiB until set. Safe from any thread; the cache
    // takes a new budget on its next use.
    static void setCacheBudget(std::uint64_t bytes);
    static std::uint64_t cacheBudget();
};

}  // namespace iv
