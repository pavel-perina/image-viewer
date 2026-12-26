#include "ui/files/file_operations.h"

#include <QBuffer>
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QStorageInfo>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "core/model/image_source.h"
#include "core/save/image_writer.h"
#include "core/save/jpeg_transform.h"
#include "core/save/save_image.h"
#ifdef IV_HAVE_JXL
#include "core/save/jxl_transcode.h"
#endif

namespace iv {

namespace {

// PNG keeps what was copied exactly. This becomes a setting with the configuration dialog.
constexpr const char* kPasteFormat = "png";

bool sameFile(const QFileInfo& a, const QFileInfo& b) {
    return a.exists() && b.exists() && a.canonicalFilePath() == b.canonicalFilePath();
}

QString problem(const QString& name, const QString& reason) { return name + QStringLiteral(": ") + reason; }

// QFile::copy does not keep the time, and a copied photo should still sort by when it was taken.
// Through the standard library, as Qt sets it only on a file opened for writing, and a moved file
// may be read-only.
void keepModificationTime(const QString& path, std::filesystem::file_time_type modified) {
    std::error_code ignored;
    std::filesystem::last_write_time(QFileInfo(path).filesystemFilePath(), modified, ignored);
}

// The files of one photo among those to transfer, or a single file of any other kind.
struct Photo {
    QString stem;  // what a new name replaces
    QStringList paths;  // the pictures first
    qsizetype pictures = 1;
};

// In the order the first file of each was given. Files of different folders are never one photo.
QList<Photo> photosOf(const QStringList& paths) {
    QHash<QString, QList<qsizetype>> byFolder;
    for (qsizetype i = 0; i < paths.size(); ++i) {
        byFolder[QFileInfo(paths[i]).absolutePath()] << i;
    }
    std::map<qsizetype, Photo> photos;  // by the place of their first file
    const auto add = [&](const QString& stem, const QList<qsizetype>& members, qsizetype pictures) {
        Photo photo{stem, {}, pictures};
        for (const qsizetype i : members) {
            photo.paths << paths[i];
        }
        photos.emplace(std::ranges::min(members), std::move(photo));
    };
    const GroupingOptions grouping = photoGrouping();
    for (const QList<qsizetype>& places : std::as_const(byFolder)) {
        std::vector<std::string> names;
        for (const qsizetype i : places) {
            names.push_back(QFileInfo(paths[i]).fileName().toStdString());
        }
        QSet<qsizetype> grouped;
        for (const FileGroup& group : groupFiles(names, grouping)) {
            QList<qsizetype> members;
            for (const std::size_t file : group.pictures) {
                members << places[static_cast<qsizetype>(file)];
            }
            for (const FileGroup::Companion& companion : group.companions) {
                members << places[static_cast<qsizetype>(companion.file)];
            }
            grouped += QSet<qsizetype>(members.begin(), members.end());
            add(QFileInfo(paths[members.front()]).completeBaseName(), members, static_cast<qsizetype>(group.pictures.size()));
        }
        for (const qsizetype i : places) {
            if (!grouped.contains(i)) {
                add(QFileInfo(paths[i]).completeBaseName(), {i}, 1);
            }
        }
    }
    QList<Photo> result;
    for (auto& [first, photo] : photos) {
        result << std::move(photo);
    }
    return result;
}

// Names free in the folder for all the files at once: theirs, or else "stem (1)" and what follows.
QStringList freeNames(const QDir& directory, const QString& stem, const QStringList& names) {
    for (int n = 0;; ++n) {
        QStringList candidates = names;
        if (n > 0) {
            const std::string newStem = QStringLiteral("%1 (%2)").arg(stem).arg(n).toStdString();
            for (QString& name : candidates) {
                name = QString::fromStdString(withNewStem(name.toStdString(), stem.toStdString(), newStem).value_or(name.toStdString()));
            }
        }
        if (std::ranges::none_of(candidates, [&](const QString& name) { return QFileInfo::exists(directory.filePath(name)); })) {
            return candidates;
        }
    }
}

// The same file brought before: some file systems keep times to two seconds.
bool isCopyOf(const QFileInfo& source, const QFileInfo& existing) {
    return existing.isFile() && source.size() == existing.size() &&
           std::abs(source.lastModified().msecsTo(existing.lastModified())) < 2000;
}

struct Transfer {
    QFileInfo source;
    QString target;
    bool picture = true;  // or a sidecar
};

// Transfers them all. When a picture fails, what was done is put back; a sidecar that fails stays
// where it is and is reported, as the photo is worth more than its settings.
void transferAll(const QList<Transfer>& files, const QDir& directory, bool move, FileJobResult& result) {
    // Between disks a move is a copy and a removal. The originals of a photo go only once all of
    // it has arrived; a single file is left to QFile, which does the same.
    const bool removeAfter = move && files.size() > 1 &&
                             QStorageInfo(files.front().source.absolutePath()).rootPath() != QStorageInfo(directory.absolutePath()).rootPath();
    const bool renames = move && !removeAfter;
    QList<Transfer> made;
    for (const Transfer& transfer : files) {
        std::error_code noTime;
        const auto modified = std::filesystem::last_write_time(transfer.source.filesystemFilePath(), noTime);
        QFile file(transfer.source.filePath());
        if (!(renames ? file.rename(transfer.target) : file.copy(transfer.target))) {
            result.problems << problem(transfer.source.fileName(), file.errorString());
            if (!transfer.picture) {
                continue;
            }
            for (const Transfer& before : std::as_const(made)) {
                if (!(renames ? QFile::rename(before.target, before.source.filePath()) : QFile::remove(before.target))) {
                    result.problems << problem(QFileInfo(before.target).fileName(), QObject::tr("left in the target folder"));
                    result.created << before.target;
                }
            }
            return;
        }
        if (!move) {
            // A copy from a CD or of a locked photo need not be read-only too.
            QFile::setPermissions(transfer.target, QFile::permissions(transfer.target) | QFile::WriteOwner | QFile::WriteUser);
        }
        if (!noTime) {
            keepModificationTime(transfer.target, modified);
        }
        made << transfer;
    }
    for (const Transfer& transfer : std::as_const(made)) {
        result.created << transfer.target;
        if (QFile original(transfer.source.filePath()); removeAfter && !original.remove()) {
            result.problems << problem(transfer.source.fileName(),
                                       QObject::tr("copied, but the original cannot be removed: ") + original.errorString());
        }
    }
}

void transferPhoto(const Photo& photo, const QDir& directory, ConflictPolicy policy, bool move, FileJobResult& result) {
    QList<Transfer> files;
    QStringList names;
    bool itself = false;
    bool exists = false;
    bool differs = false;
    bool broughtNow = false;  // a photo of this name from another folder, in the same job
    for (qsizetype i = 0; i < photo.paths.size(); ++i) {
        const QFileInfo source(photo.paths[i]);
        if (source.isDir()) {
            result.problems << problem(source.fileName(), QObject::tr("folders cannot be copied or moved yet"));
            continue;
        }
        const QFileInfo existing(directory.filePath(source.fileName()));
        itself = itself || sameFile(source, existing);
        exists = exists || existing.exists();
        broughtNow = broughtNow || (existing.exists() && result.created.contains(existing.filePath(), Qt::CaseInsensitive));
        differs = differs || (existing.exists() && !isCopyOf(source, existing));
        files << Transfer{source, existing.filePath(), i < photo.pictures};
        names << source.fileName();
    }
    if (files.isEmpty() || (itself && move)) {
        return;
    }
    // The policy is the user's answer about what was there before, and no reason to lose one of two
    // photos given together.
    if (itself || broughtNow || (exists && policy == ConflictPolicy::KeepBoth)) {
        const QStringList free = freeNames(directory, photo.stem, names);
        for (qsizetype i = 0; i < files.size(); ++i) {
            files[i].target = directory.filePath(free[i]);
        }
    } else if (exists && policy == ConflictPolicy::Skip) {
        if (differs) {
            return;
        }
        files.removeIf([](const Transfer& transfer) { return QFileInfo::exists(transfer.target); });
    } else if (exists) {
        for (const Transfer& transfer : std::as_const(files)) {
            if (QFileInfo(transfer.target).isDir()) {
                result.problems << problem(transfer.source.fileName(), QObject::tr("a folder in the target has this name"));
                return;
            }
        }
        for (const Transfer& transfer : std::as_const(files)) {
            if (QFile old(transfer.target); old.exists() && !old.moveToTrash()) {
                result.problems << problem(transfer.source.fileName(),
                                           QObject::tr("cannot move the existing file to the trash: ") + old.errorString());
                return;
            }
        }
    }
    if (!files.isEmpty()) {
        transferAll(files, directory, move, result);
    }
}

FileJobResult transfer(const QStringList& paths, const QString& folder, ConflictPolicy policy, bool move,
                       const std::stop_token& stop, const JobProgress& progress) {
    FileJobResult result;
    const QDir directory(folder);
    int done = 0;
    for (const Photo& photo : photosOf(paths)) {
        if (stop.stop_requested()) {
            break;
        }
        progress(done);
        transferPhoto(photo, directory, policy, move, result);
        done += static_cast<int>(photo.paths.size());
    }
    progress(done);
    return result;
}

}  // namespace

QString fileNameProblem(const QString& name) {
    if (name.trimmed().isEmpty()) {
        return QObject::tr("The name is empty.");
    }
    if (name == QStringLiteral(".") || name == QStringLiteral("..")) {
        return QObject::tr("This name is reserved.");
    }
#ifdef Q_OS_WIN
    const QString forbidden = QStringLiteral("/\\<>:\"|?*");
#else
    const QString forbidden = QStringLiteral("/");
#endif
    for (const QChar c : forbidden) {
        if (name.contains(c)) {
            return QObject::tr("The name cannot contain %1").arg(c);
        }
    }
    return {};
}

QString freeFileName(const QString& folder, const QString& name) {
    return freeNames(QDir(folder), QFileInfo(name).completeBaseName(), {name}).front();
}

GroupingOptions photoGrouping(bool joinRawAndJpeg) {
    GroupingOptions options;
    options.joinRawAndJpeg = joinRawAndJpeg;
    for (const std::string_view extension : supportedExtensions()) {
        options.readable.emplace_back(extension);
    }
    return options;
}

QStringList restOfPhotos(const QStringList& paths, const QString& folder, bool joinRawAndJpeg) {
    QHash<QString, QSet<QString>> given;  // names by folder
    for (const QString& path : paths) {
        const QFileInfo info(path);
        given[info.absolutePath()].insert(info.fileName());
    }
    const QDir target(folder);
    const GroupingOptions grouping = photoGrouping(joinRawAndJpeg);
    QStringList rest;
    for (const auto& [source, chosen] : std::as_const(given).asKeyValueRange()) {
        const QDir directory(source);
        if (directory == target) {
            continue;
        }
        std::vector<std::string> names;
        for (const QString& name : directory.entryList(QDir::Files)) {
            names.push_back(name.toStdString());
        }
        for (const FileGroup& group : groupFiles(names, grouping)) {
            QStringList members;
            for (const std::size_t picture : group.pictures) {
                members << QString::fromStdString(names[picture]);
            }
            for (const FileGroup::Companion& companion : group.companions) {
                members << QString::fromStdString(names[companion.file]);
            }
            const auto isGiven = [&](const QString& name) { return chosen.contains(name); };
            if (std::ranges::none_of(members, isGiven)) {
                continue;
            }
            for (const QString& name : std::as_const(members)) {
                if (!isGiven(name) && !QFileInfo::exists(target.filePath(name))) {
                    rest << directory.filePath(name);
                }
            }
        }
    }
    return rest;
}

int countConflicts(const QStringList& paths, const QString& folder) {
    const QDir directory(folder);
    int count = 0;
    for (const QString& path : paths) {
        const QFileInfo source(path);
        const QFileInfo existing(directory.filePath(source.fileName()));
        if (existing.exists() && !sameFile(source, existing)) {
            ++count;
        }
    }
    return count;
}

FileJobResult trashFiles(const QStringList& paths, std::stop_token stop, const JobProgress& progress) {
    FileJobResult result;
    int done = 0;
    for (const QString& path : paths) {
        if (stop.stop_requested()) {
            break;
        }
        progress(done++);
        QFile file(path);
        if (!file.moveToTrash()) {
            result.problems << problem(QFileInfo(path).fileName(), file.errorString());
        }
    }
    progress(done);
    return result;
}

FileJobResult deleteFiles(const QStringList& paths, std::stop_token stop, const JobProgress& progress) {
    FileJobResult result;
    int done = 0;
    for (const QString& path : paths) {
        if (stop.stop_requested()) {
            break;
        }
        progress(done++);
        const QFileInfo info(path);
        if (info.isDir() && !info.isSymLink()) {
            result.problems << problem(info.fileName(), QObject::tr("folders cannot be deleted permanently"));
            continue;
        }
        QFile file(path);
        if (!file.remove()) {
            result.problems << problem(info.fileName(), file.errorString());
        }
    }
    progress(done);
    return result;
}

FileJobResult copyFiles(const QStringList& paths, const QString& folder, ConflictPolicy policy, std::stop_token stop,
                        const JobProgress& progress) {
    return transfer(paths, folder, policy, false, stop, progress);
}

FileJobResult moveFiles(const QStringList& paths, const QString& folder, ConflictPolicy policy, std::stop_token stop,
                        const JobProgress& progress) {
    return transfer(paths, folder, policy, true, stop, progress);
}

Renames photoRenames(const QStringList& names, const QString& newName) {
    const QString& oldName = names.front();
    const std::string oldStem = QFileInfo(oldName).completeBaseName().toStdString();
    const std::string newStem = QFileInfo(newName).completeBaseName().toStdString();
    Renames renames{{oldName, newName}};
    for (const QString& name : names.sliced(1)) {
        // One named after the whole picture, photo.jpg.xmp, follows its extension too.
        if (name.startsWith(oldName + QLatin1Char('.'), Qt::CaseInsensitive)) {
            renames.emplace_back(name, newName + name.sliced(oldName.size()));
        } else if (const auto renamed = withNewStem(name.toStdString(), oldStem, newStem)) {
            renames.emplace_back(name, QString::fromStdString(*renamed));
        }
    }
    renames.removeIf([](const auto& names) { return names.first == names.second; });
    return renames;
}

FileJobResult renameFiles(const QString& folder, const Renames& renames) {
    FileJobResult result;
    const QDir directory(folder);
    for (qsizetype i = 0; i < renames.size(); ++i) {
        QFile file(directory.filePath(renames[i].first));
        if (file.rename(directory.filePath(renames[i].second))) {
            result.created << directory.filePath(renames[i].second);
            continue;
        }
        result.problems << problem(renames[i].first, file.errorString());
        if (i > 0 && !isRawFileName(renames[i].first.toStdString())) {
            continue;  // a sidecar
        }
        for (qsizetype before = i - 1; before >= 0; --before) {
            if (QFile::rename(directory.filePath(renames[before].second), directory.filePath(renames[before].first))) {
                result.created.removeOne(directory.filePath(renames[before].second));
            } else {
                result.problems << problem(renames[before].second, QObject::tr("cannot get its name back"));
            }
        }
        break;
    }
    return result;
}

FileJobResult createFolder(const QString& parent, const QString& name) {
    FileJobResult result;
    const QDir directory(parent);
    if (QFileInfo::exists(directory.filePath(name))) {
        result.problems << problem(name, QObject::tr("it already exists"));
    } else if (directory.mkdir(name)) {
        result.created << directory.filePath(name);
    } else {
        result.problems << problem(name, QObject::tr("cannot create the folder"));
    }
    return result;
}

FileJobResult editJpegFiles(const QStringList& paths, JpegEdit edit, bool trimEdges, bool keepOriginals, std::stop_token stop,
                            const JobProgress& progress) {
    FileJobResult result;
    int done = 0;
    for (const QString& path : paths) {
        if (stop.stop_requested()) {
            break;
        }
        progress(done++);
        const QFileInfo info(path);
        const Result<bool> changed = transformJpegFile(info.filesystemFilePath(), edit, trimEdges, keepOriginals);
        if (!changed) {
            result.problems << problem(info.fileName(), QString::fromStdString(changed.error()));
        } else if (*changed) {
            result.created << path;
        }
    }
    progress(done);
    return result;
}

bool canConvertToJxl() {
#ifdef IV_HAVE_JXL
    return true;
#else
    return false;
#endif
}

FileJobResult convertJpegFilesToJxl(const QStringList& paths, bool trashOriginals, std::stop_token stop,
                                    const JobProgress& progress) {
    FileJobResult result;
    int done = 0;
    for (const QString& path : paths) {
        if (stop.stop_requested()) {
            break;
        }
        progress(done++);
        const QFileInfo info(path);
#ifdef IV_HAVE_JXL
        const Result<std::filesystem::path> created = convertJpegFileToJxl(info.filesystemFilePath());
        if (!created) {
            result.problems << problem(info.fileName(), QString::fromStdString(created.error()));
            continue;
        }
        result.created << QFileInfo(*created).absoluteFilePath();
        if (trashOriginals) {
            QFile file(path);
            if (!file.moveToTrash()) {
                result.problems << problem(info.fileName(), QObject::tr("converted, but cannot be moved to the trash: %1").arg(file.errorString()));
            }
        }
#else
        Q_UNUSED(trashOriginals);
        result.problems << problem(info.fileName(), QObject::tr("this build cannot write JPEG XL"));
#endif
    }
    progress(done);
    return result;
}

QString timeStampName(const QDateTime& now) { return now.toString(QStringLiteral("yyyy-MM-dd_HHmmss")); }

FileJobResult saveNewImage(const QImage& image, const QString& folder, const QDateTime& now) {
    FileJobResult result;
    const QString stamp = timeStampName(now);
    const QString suffix = QLatin1Char('.') + QLatin1StringView(kPasteFormat);

    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, kPasteFormat)) {
        result.problems << problem(stamp + suffix, QObject::tr("cannot encode the image"));
        return result;
    }

    const QDir directory(folder);
    for (int n = 0;; ++n) {
        const QString name = n == 0 ? stamp + suffix : QStringLiteral("%1_%2%3").arg(stamp).arg(n).arg(suffix);
        const QString path = directory.filePath(name);
        QFile file(path);
        // NewOnly fails rather than replacing a file that appeared since the check.
        if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            if (file.write(bytes) == bytes.size() && file.flush()) {
                result.created << path;
            } else {
                result.problems << problem(name, file.errorString());
                file.remove();
            }
            return result;
        }
        if (!QFileInfo::exists(path)) {
            result.problems << problem(name, file.errorString());
            return result;
        }
    }
}

namespace {

ChromaSubsampling chromaFrom(const QVariantMap& options, ChromaSubsampling fallback) {
    const QString chroma = options.value(QStringLiteral("chroma")).toString();
    if (chroma == QLatin1String("4:4:4")) {
        return ChromaSubsampling::Full;
    }
    if (chroma == QLatin1String("4:2:2")) {
        return ChromaSubsampling::Horizontal;
    }
    if (chroma == QLatin1String("4:2:0")) {
        return ChromaSubsampling::Both;
    }
    return fallback;
}

int intFrom(const QVariantMap& options, const char* key, int fallback) {
    const QVariant value = options.value(QLatin1String(key));
    return value.isValid() ? value.toInt() : fallback;
}

bool boolFrom(const QVariantMap& options, const char* key, bool fallback) {
    const QVariant value = options.value(QLatin1String(key));
    return value.isValid() ? value.toBool() : fallback;
}

// The Butteraugli distance libjxl's cjxl uses for a quality, so that 90 means distance 1.
float jxlDistanceFor(int quality) {
    const double q = std::clamp(quality, 1, 100);
    return static_cast<float>(q >= 30 ? 0.1 + (100 - q) * 0.09 : 53.0 / 3000 * q * q - 23.0 / 20 * q + 25);
}

// The writer's options for the format the target names, adjusted by what the dialog chose.
std::optional<WriteOptions> writeOptionsFor(const QString& target, const QVariantMap& options) {
    auto chosen = optionsForExtension(QFileInfo(target).filesystemFilePath());
    if (!chosen) {
        return std::nullopt;
    }
    std::visit(
        [&](auto& o) {
            using T = std::decay_t<decltype(o)>;
            if constexpr (std::is_same_v<T, JpegWriteOptions>) {
                o.quality = intFrom(options, "quality", o.quality);
                o.chroma = chromaFrom(options, o.chroma);
                o.progressive = boolFrom(options, "progressive", o.progressive);
            } else if constexpr (std::is_same_v<T, PngWriteOptions>) {
                o.compressionLevel = intFrom(options, "compressionLevel", o.compressionLevel);
            } else if constexpr (std::is_same_v<T, TiffWriteOptions>) {
                const QString compression = options.value(QStringLiteral("compression")).toString();
                if (compression == QLatin1String("none")) {
                    o.compression = TiffCompression::None;
                } else if (compression == QLatin1String("lzw")) {
                    o.compression = TiffCompression::Lzw;
                } else if (compression == QLatin1String("deflate")) {
                    o.compression = TiffCompression::Deflate;
                }
            } else if constexpr (std::is_same_v<T, WebpWriteOptions>) {
                o.lossless = boolFrom(options, "lossless", o.lossless);
                o.quality = intFrom(options, "quality", o.quality);
                o.effort = intFrom(options, "effort", o.effort);
            } else if constexpr (std::is_same_v<T, AvifWriteOptions>) {
                o.quality = intFrom(options, "quality", o.quality);
                o.speed = intFrom(options, "speed", o.speed);
                o.chroma = chromaFrom(options, o.chroma);
            } else if constexpr (std::is_same_v<T, JxlWriteOptions>) {
                o.lossless = boolFrom(options, "lossless", o.lossless);
                if (options.contains(QStringLiteral("quality"))) {
                    o.distance = jxlDistanceFor(options.value(QStringLiteral("quality")).toInt());
                }
                o.effort = intFrom(options, "effort", o.effort);
            }
        },
        *chosen);
    return chosen;
}

}  // namespace

QString saveFormatFor(const QString& path) {
    const auto options = optionsForExtension(QFileInfo(path).filesystemFilePath());
    if (!options || !canWrite(*options)) {
        return {};
    }
    static constexpr const char* kNames[] = {"jpeg", "png", "tiff", "webp", "avif", "jxl"};
    return QLatin1String(kNames[options->index()]);
}

FileJobResult saveImageAs(const QString& source, int page, const QString& target, const QVariantMap& options,
                          std::stop_token stop, std::shared_ptr<ImageSource> edited, bool replace) {
    FileJobResult result;
    const QString name = QFileInfo(target).fileName();
    const auto writeOptions = writeOptionsFor(target, options);
    if (!writeOptions || !canWrite(*writeOptions)) {
        result.problems << QObject::tr("%1: this format cannot be written").arg(name);
        return result;
    }
    auto opened = edited ? Result<std::shared_ptr<ImageSource>>(edited) : openImageSource(QFileInfo(source).filesystemFilePath());
    if (edited) {
        page = 0;
    }
    if (!opened) {
        result.problems << QObject::tr("%1: %2").arg(QFileInfo(source).fileName(), QString::fromStdString(opened.error()));
        return result;
    }
    const SaveOptions saveOptions{.keepMetadata = boolFrom(options, "keepMetadata", true),
                                  .removeLocation = boolFrom(options, "removeLocation", false),
                                  .toSrgb = boolFrom(options, "toSrgb", false),
                                  .eightBits = boolFrom(options, "eightBits", false)};
    const auto saved = saveSubimage(**opened, page, QFileInfo(target).filesystemFilePath(), *writeOptions, saveOptions, replace, stop);
    if (!saved) {
        result.cancelled = stop.stop_requested();
        if (!result.cancelled) {
            result.problems << QObject::tr("%1: %2").arg(name, QString::fromStdString(saved.error()));
        }
        return result;
    }
    result.created << QFileInfo(target).absoluteFilePath();
    return result;
}

}  // namespace iv
