#include "ui/files/batch_convert.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <memory>
#include <utility>

#include "ui/viewer/frame_look.h"

namespace iv {

BatchRecipe batchRecipeFrom(const QVariantMap& map) {
    const auto number = [&](const char* name) { return map.value(QLatin1String(name)).toInt(); };
    const QString rule = map.value(QStringLiteral("rule")).toString();
    BatchRecipe recipe;
    recipe.size.rule = rule == QLatin1String("long") ? BatchSize::Rule::LongEdge : rule == QLatin1String("short") ? BatchSize::Rule::ShortEdge
                       : rule == QLatin1String("box") ? BatchSize::Rule::Box : rule == QLatin1String("percent") ? BatchSize::Rule::Percent
                                                                                                            : BatchSize::Rule::Keep;
    recipe.size.edge = number("edge");
    recipe.size.box = {number("width"), number("height")};
    recipe.size.percent = map.value(QStringLiteral("percent")).toDouble();
    recipe.size.exactRatio = map.value(QStringLiteral("exactRatio")).toBool();
    recipe.size.enlarge = map.value(QStringLiteral("enlarge")).toBool();
    recipe.sharpening = static_cast<Sharpening>(std::clamp(map.value(QStringLiteral("sharpening"), 1).toInt(), 0, 2));
    recipe.gray = map.value(QStringLiteral("gray")).toBool();
    if (const QVariantMap frame = map.value(QStringLiteral("frame")).toMap(); !frame.isEmpty()) {
        recipe.frame = frameLookFrom(frame);
    }
    return recipe;
}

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
