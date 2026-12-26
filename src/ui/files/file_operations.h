#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <stop_token>
#include <utility>

#include "core/util/file_groups.h"

class QDateTime;
class QImage;

namespace iv {

enum class JpegEdit;
class ImageSource;

// What to do when a file with the same name is already in the target folder.
enum class ConflictPolicy {
    Skip,
    Replace,   // the existing file goes to the trash
    KeepBoth,  // the new file becomes "name (1).ext"
};

struct FileJobResult {
    QStringList created;   // full paths of the new files
    QStringList problems;  // one "name: reason" per file that failed
    QStringList failed;    // full paths of the files that failed, where the job tells them
    QStringList leftBehind;  // after copying or moving, what restOfPhotos said before it
    bool cancelled = false;  // a save or batch stopped on request, which is not a problem to report
};

// Which files are one photo, for this build: what it can read, with a RAW and its JPEG joined or not.
GroupingOptions photoGrouping(bool joinRawAndJpeg = true);

// Files that belong to the photos of those given, are not among them, and are not in the target
// folder under their names either: the RAW of a JPEG dragged here from a file manager, say.
QStringList restOfPhotos(const QStringList& paths, const QString& folder, bool joinRawAndJpeg);

// Called with the number of files finished. These functions block, so call them from a worker.
using JobProgress = std::function<void(int done)>;

// Why this cannot be a file or folder name, or empty if it can.
QString fileNameProblem(const QString& name);

// A name free in the folder: the given one, or else "name (1).ext" and so on.
QString freeFileName(const QString& folder, const QString& name);

// How many of the files would meet another file of the same name in the folder. A file that
// is already there does not count, as it cannot replace itself.
int countConflicts(const QStringList& paths, const QString& folder);

FileJobResult trashFiles(const QStringList& paths, std::stop_token stop, const JobProgress& progress);

// Removes files for good, bypassing the trash. Files only, so a folder is reported as a problem.
FileJobResult deleteFiles(const QStringList& paths, std::stop_token stop, const JobProgress& progress);

// Files that are one photo, a RAW, its JPEG and their sidecars, are transferred together. When the
// RAW or the JPEG fails, neither is transferred; a sidecar that fails is only reported. The policy
// applies to them as one: KeepBoth gives them a name free for all, and Skip leaves them out when
// the target has a different file under any of their names. Those it has already, of the same time
// and size, are passed over, so that what is missing is brought.
// Photos of one name from different folders, given together, are all brought, whatever the policy.
// A file copied onto itself gets a free name, and one moved onto itself stays where it is,
// whatever the policy. An interrupted copy leaves no partial file behind.
FileJobResult copyFiles(const QStringList& paths, const QString& folder, ConflictPolicy policy, std::stop_token stop,
                        const JobProgress& progress);
FileJobResult moveFiles(const QStringList& paths, const QString& folder, ConflictPolicy policy, std::stop_token stop,
                        const JobProgress& progress);

// Old and new names of the files of a photo when its picture, the first, is renamed: the others get
// the new stem and keep what follows it, which says whose they are.
using Renames = QList<std::pair<QString, QString>>;
Renames photoRenames(const QStringList& names, const QString& newName);
// Files or a folder, never replacing an existing one. When a picture fails, those already renamed
// get their names back; a sidecar that fails is only reported.
FileJobResult renameFiles(const QString& folder, const Renames& renames);
FileJobResult createFolder(const QString& parent, const QString& name);

// Turns or mirrors JPEG files in place without loss, as jpeg_transform.h describes. created
// lists the files that changed.
FileJobResult editJpegFiles(const QStringList& paths, JpegEdit edit, bool trimEdges, bool keepOriginals, std::stop_token stop,
                            const JobProgress& progress);

// Whether this build can write JPEG XL.
bool canConvertToJxl();

// Writes a JPEG XL file next to each JPEG, each checked to give back the original exactly. With
// trashOriginals, each JPEG whose conversion succeeded then goes to the trash.
FileJobResult convertJpegFilesToJxl(const QStringList& paths, bool trashOriginals, std::stop_token stop,
                                    const JobProgress& progress);

// The format a file name's extension asks for: "jpeg", "png", "tiff", "webp", "avif" or "jxl",
// or empty if this build cannot write it.
QString saveFormatFor(const QString& path);

// Writes a page of an image to a file in the format its extension names, replacing one that is
// there unless replace is off. The options come as the save dialog gives them: quality (1-100), chroma ("4:4:4",
// "4:2:2" or "4:2:0"), progressive, lossless, effort (0-9, the format's own range), compression
// for TIFF ("none", "lzw", "deflate") or the level for PNG (0-9), keepMetadata,
// removeLocation, toSrgb and eightBits. What is missing takes the writer's default. An edited page, if given, is
// saved instead of the page of the source file. Stopped, it leaves no file, and one that was
// there as it was.
FileJobResult saveImageAs(const QString& source, int page, const QString& target, const QVariantMap& options,
                          std::stop_token stop, std::shared_ptr<ImageSource> edited = nullptr, bool replace = true);

// A name for a new file from the time it is made, such as 2026-12-24_125959, without extension.
QString timeStampName(const QDateTime& now);

// Saves as a new file named after the time, such as 2026-12-24_125959.png, adding _1 and so on
// if that name is taken.
FileJobResult saveNewImage(const QImage& image, const QString& folder, const QDateTime& now);

}  // namespace iv
