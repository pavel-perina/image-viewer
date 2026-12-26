#pragma once

#include <QList>
#include <QString>
#include <QVariantMap>

#include <stop_token>

#include "core/edit/batch_edits.h"
#include "ui/files/file_operations.h"

namespace iv {

// One picture of a batch, with the name its copy gets.
struct BatchFile {
    QString source;  // full path
    QString name;    // in the folder written to, with the extension of the format
};

// The rules as QML gives them: rule ("keep", "long", "short", "box" or "percent") with edge, width
// and height, or percent; exactRatio, enlarge, sharpening (0 none, 1 standard, 2 high), gray, and frame as frameLookFrom takes it, if any.
BatchRecipe batchRecipeFrom(const QVariantMap& map);

// Writes a copy of each picture, or of its first page, into the folder, which is made if missing.
// The options are those of saveImageAs. One at a time, to bound memory. Nothing is ever replaced: a
// file that has come to be there meanwhile is a problem of that picture, and the rest go on.
// failed lists the sources of those that did not work out. Stopped, it keeps the copies finished.
// Blocks, so call it from a worker.
FileJobResult convertFiles(const QList<BatchFile>& files, const QString& folder, const BatchRecipe& recipe, const QVariantMap& options,
                           std::stop_token stop, const JobProgress& progress);

}  // namespace iv
