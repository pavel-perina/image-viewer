#include "ui/files/batch_convert.h"

#include <QDir>
#include <QFileInfo>

#include <memory>
#include <utility>

namespace iv {

FileJobResult convertFiles(const QList<BatchFile>& files, const QString& folder, const BatchRecipe& recipe, const QVariantMap& options,
                           std::stop_token stop, const JobProgress& progress) {
    FileJobResult result;
    const QDir directory(folder);
    if (!directory.mkpath(QStringLiteral("."))) {
        result.problems << QObject::tr("%1: cannot create the folder").arg(QDir::toNativeSeparators(folder));
        for (const BatchFile& file : files) {
            result.failed << file.source;
        }
        return result;
    }
    // JPEG has no transparency and would put a shadow on gray, where a frame has white otherwise.
    BatchRecipe opaque = recipe;
    if (opaque.frame) {
        opaque.frame->transparent = false;
    }
    int done = 0;
    for (const BatchFile& file : files) {
        if (stop.stop_requested()) {
            break;
        }
        progress(done);
        const BatchRecipe& used = saveFormatFor(file.name) == QLatin1String("jpeg") ? opaque : recipe;
        auto picture = openImageSource(QFileInfo(file.source).filesystemFilePath(), ReadPriority::Background, stop)
                           .and_then([&](std::shared_ptr<ImageSource> source) { return convertedPicture(std::move(source), 0, used); });
        FileJobResult saved;
        if (picture) {
            saved = saveImageAs(file.source, 0, directory.filePath(file.name), options, stop, *picture, false);
        } else if (!stop.stop_requested()) {
            saved.problems << QObject::tr("%1: %2").arg(QFileInfo(file.source).fileName(), QString::fromStdString(picture.error()));
        }
        result.created << saved.created;
        result.problems << saved.problems;
        if (!saved.problems.isEmpty()) {
            result.failed << file.source;
        }
        if (!saved.created.isEmpty() || !saved.problems.isEmpty()) {
            ++done;  // rather than stopped on the way
        }
    }
    result.cancelled = done < files.size();
    progress(done);
    return result;
}

}  // namespace iv
