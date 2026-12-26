// The file jobs of BrowseContext: copying, moving, renaming, deleting, editing and saving.

#include "ui/browse/browse_context.h"
#include "ui/browse/browse_context_p.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QSet>
#include <QTimeZone>
#include <QVariantMap>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <utility>

#include "core/background/thumbnail_cache.h"
#include "core/model/image_source.h"
#include "core/save/jpeg_transform.h"
#include "ui/viewer/edited_image.h"
#include "ui/files/batch_convert.h"
#include "ui/files/file_operations.h"
#include "ui/browse/thumbnail_provider.h"
#include "ui/files/gpx_reader.h"
#include "ui/files/track_view.h"
#include "core/metadata/image_details.h"

namespace iv {

namespace {

ConflictPolicy toPolicy(BrowseContext::Conflict conflict) {
    switch (conflict) {
    case BrowseContext::ReplaceExisting:
        return ConflictPolicy::Replace;
    case BrowseContext::KeepBoth:
        return ConflictPolicy::KeepBoth;
    case BrowseContext::SkipExisting:
        break;
    }
    return ConflictPolicy::Skip;
}

// The path after a folder is renamed, for a path in or below that folder.
QString afterFolderRename(const QString& path, const QString& oldFolder, const QString& newFolder) {
    return path == oldFolder ? newFolder : newFolder + path.mid(oldFolder.size());
}

bool isInFolder(const QString& path, const QString& folder) {
    return path == folder || path.startsWith(folder + QLatin1Char('/'));
}

}  // namespace

void BrowseContext::trash(const QStringList& paths) {
    if (paths.isEmpty()) {
        return;
    }
    m_impl->startJob(this, tr("Moving to trash"), static_cast<int>(paths.size()), [paths](std::stop_token stop, const JobProgress& progress) {
        return trashFiles(paths, stop, progress);
    });
}

void BrowseContext::deletePermanently(const QStringList& paths) {
    if (paths.isEmpty()) {
        return;
    }
    m_impl->startJob(this, tr("Deleting"), static_cast<int>(paths.size()), [paths](std::stop_token stop, const JobProgress& progress) {
        return deleteFiles(paths, stop, progress);
    });
}

void BrowseContext::copyTo(const QStringList& paths, const QString& folder, Conflict conflict) {
    if (paths.isEmpty()) {
        return;
    }
    m_impl->startJob(this, tr("Copying"), static_cast<int>(paths.size()),
                     [paths, folder, policy = toPolicy(conflict), join = m_impl->joinRawAndJpeg](
                         std::stop_token stop, const JobProgress& progress) {
                         const QStringList rest = restOfPhotos(paths, folder, join);
                         FileJobResult result = copyFiles(paths, folder, policy, stop, progress);
                         result.leftBehind = rest;
                         return result;
                     });
}

void BrowseContext::moveTo(const QStringList& paths, const QString& folder, Conflict conflict) {
    if (paths.isEmpty()) {
        return;
    }
    m_impl->startJob(this, tr("Moving"), static_cast<int>(paths.size()),
                     [paths, folder, policy = toPolicy(conflict), join = m_impl->joinRawAndJpeg](
                         std::stop_token stop, const JobProgress& progress) {
                         const QStringList rest = restOfPhotos(paths, folder, join);
                         FileJobResult result = moveFiles(paths, folder, policy, stop, progress);
                         result.leftBehind = rest;
                         return result;
                     });
}

int BrowseContext::conflictCount(const QStringList& paths, const QString& folder) const { return countConflicts(paths, folder); }

QString BrowseContext::newFileProblem(const QString& folder, const QString& name) const {
    if (QString problem = fileNameProblem(name); !problem.isEmpty()) {
        return problem;
    }
    if (QFileInfo::exists(QDir(folder).filePath(name))) {
        return tr("%1 already exists.").arg(name);
    }
    return {};
}

QString BrowseContext::rename(const QString& path, const QString& newName) {
    const QFileInfo info(path);
    if (newName == info.fileName()) {
        return {};
    }
    if (QString problem = fileNameProblem(newName); !problem.isEmpty()) {
        return problem;
    }
    const bool isFolder = info.isDir();
    QStringList names;
    for (const QString& file : isFolder ? QStringList{path} : photoFiles({path})) {
        names << QFileInfo(file).fileName();
    }
    const Renames renames = photoRenames(names, newName);
    QSet<QString> taken;
    for (const auto& [from, to] : renames) {
        // Only the case differs: on some file systems that is the same name, and still a rename.
        const bool caseOnly = to.compare(from, Qt::CaseInsensitive) == 0;
        if (taken.contains(to.toLower()) || (!caseOnly && QFileInfo::exists(info.dir().filePath(to)))) {
            return tr("%1 already exists.").arg(to);
        }
        taken.insert(to.toLower());
    }
    const QString oldPath = info.absoluteFilePath();
    const QString newPath = info.dir().filePath(newName);
    Impl::Done done;
    if (isFolder) {
        done = [this, oldPath, newPath](const FileJobResult& result) {
            if (!result.problems.isEmpty()) {
                return;
            }
            for (QList<HistoryEntry>* stack : {&m_impl->backStack, &m_impl->forwardStack}) {
                for (HistoryEntry& entry : *stack) {
                    if (isInFolder(entry.directory, oldPath)) {
                        entry.directory = afterFolderRename(entry.directory, oldPath, newPath);
                    }
                }
            }
            if (isInFolder(m_impl->directory, oldPath)) {
                const QString directory = afterFolderRename(m_impl->directory, oldPath, newPath);
                const QString name = m_impl->currentName;
                m_impl->open(this, name.isEmpty() ? directory : QDir(directory).filePath(name));
            }
        };
    }
    m_impl->startJob(this, tr("Renaming"), 1,
                     [folder = info.absolutePath(), renames](std::stop_token, const JobProgress&) { return renameFiles(folder, renames); },
                     std::move(done));
    return {};
}

QString BrowseContext::createFolder(const QString& parent, const QString& name) {
    if (QString problem = fileNameProblem(name); !problem.isEmpty()) {
        return problem;
    }
    if (QFileInfo::exists(QDir(parent).filePath(name))) {
        return tr("%1 already exists.").arg(name);
    }
    m_impl->startJob(this, tr("Creating folder"), 1, [parent, name](std::stop_token, const JobProgress&) { return iv::createFolder(parent, name); },
                     [this, path = QDir(parent).filePath(name)](const FileJobResult& result) {
                         if (result.problems.isEmpty()) {
                             emit folderCreated(path);
                         }
                     });
    return {};
}

void BrowseContext::trashFolder(const QString& path) {
    const QString folder = QFileInfo(path).absoluteFilePath();
    const QDir directory(folder);
    if (directory.isRoot() || isInFolder(QDir::homePath(), folder)) {
        emit operationFinished({folder + tr(": this folder cannot be moved to the trash")});
        return;
    }
    if (isInFolder(m_impl->directory, folder)) {
        // Leave it first, as nothing should be reading from it any more.
        openPath(QFileInfo(folder).absolutePath());
    }
    m_impl->startJob(this, tr("Moving to trash"), 1, [folder](std::stop_token stop, const JobProgress& progress) {
        return trashFiles({folder}, stop, progress);
    }, [](const FileJobResult&) {});
}

bool BrowseContext::allJpeg(const QStringList& paths) const {
    return !paths.isEmpty() && std::ranges::all_of(paths, [](const QString& path) {
        return hasJpegExtension(QFileInfo(path).filesystemFilePath());
    });
}

void BrowseContext::editJpegs(const QStringList& paths, JpegOperation operation, bool trimEdges, bool keepOriginals) {
    if (paths.isEmpty()) {
        return;
    }
    static constexpr JpegEdit kEdits[] = {JpegEdit::RotateClockwise, JpegEdit::RotateCounterclockwise, JpegEdit::Rotate180,
                                          JpegEdit::FlipHorizontal,  JpegEdit::FlipVertical,           JpegEdit::ApplyOrientation};
    const JpegEdit edit = kEdits[operation];
    m_impl->startJob(this, operation == ApplyOrientation ? tr("Applying orientation") : tr("Rotating"),
                     static_cast<int>(paths.size()),
                     [paths, edit, trimEdges, keepOriginals](std::stop_token stop, const JobProgress& progress) {
                         return editJpegFiles(paths, edit, trimEdges, keepOriginals, stop, progress);
                     },
                     [this](const FileJobResult& result) {
                         // Select what failed, so that trying again acts on those files alone:
                         // a drift correction applied twice would move the others twice.
                         QStringList failed;
                         for (const auto& path : result.failed) {
                             if (const QFileInfo info(path); info.dir() == QDir(m_impl->directory)) {
                                 failed << info.fileName();
                             }
                         }
                         m_impl->scan(this, failed);
                         if (!result.created.isEmpty()) {
                             emit filesEdited(result.created);
                         }
                     });
}

void BrowseContext::convertToJxl(const QStringList& paths, bool trashOriginals) {
    if (paths.isEmpty()) {
        return;
    }
    m_impl->startJob(this, tr("Converting to JPEG XL"), static_cast<int>(paths.size()),
                     [paths, trashOriginals](std::stop_token stop, const JobProgress& progress) {
                         return convertJpegFilesToJxl(paths, trashOriginals, stop, progress);
                     });
}

bool BrowseContext::canConvertToJxl() const { return iv::canConvertToJxl(); }

bool BrowseContext::canEditMetadata(const QStringList& paths) const {
    return std::ranges::any_of(paths, [](const QString& path) {
        return supportsMetadataEditing(QFileInfo(path).filesystemFilePath());
    });
}

void BrowseContext::clearMetadataPreview() {
    ++m_impl->metadataPreviewRevision;
    m_impl->metadataPreview.clear();
    m_impl->trackPoints.clear();
    m_impl->trackFiles.clear();
    m_impl->trackProblems.clear();
    m_impl->metadataOptions.track.reset();
}

void BrowseContext::addMetadataTrack(const QString& path) {
    if (path.isEmpty() || m_impl->jobs.busy()) {
        return;
    }
    const auto revision = m_impl->metadataPreviewRevision;
    auto read = std::make_shared<Result<GpxPoints>>(std::unexpected(std::string()));
    m_impl->startJob(this, tr("Reading track"), 1,
                     [path, read](std::stop_token, const JobProgress&) {
                         *read = readGpxFile(path);
                         return FileJobResult{};
                     },
                     [this, revision, read, path](const FileJobResult&) {
                         if (revision != m_impl->metadataPreviewRevision) {
                             return;
                         }
                         const auto name = QFileInfo(path).fileName();
                         if (!*read) {
                             m_impl->trackProblems << name + QStringLiteral(": ") + QString::fromStdString(read->error());
                         } else if ((*read)->points.empty()) {
                             m_impl->trackProblems << name + QStringLiteral(": ") +
                                 ((*read)->untimed > 0 ? tr("no times, so a planned route rather than a recording")
                                                       : tr("no track points"));
                         } else {
                             auto& points = m_impl->trackPoints;
                             points.insert(points.end(), (*read)->points.begin(), (*read)->points.end());
                             m_impl->trackFiles << name;
                             m_impl->metadataOptions.track = std::make_shared<const GpsTrack>(points);
                         }
                         emitMetadataTrack();
                         if (*read && !(*read)->points.empty() && !m_impl->metadataPreview.isEmpty()) {
                             showMetadataPreview();
                         }
                     });
}

QVariant BrowseContext::metadataTrack() const {
    if (!m_impl->metadataOptions.track) {
        return {};
    }
    return QVariant::fromValue(m_impl->metadataOptions.track);
}

namespace {

// Read once: the zones Qt knows do not change while the program runs.
const QList<ZoneChoice>& zoneChoices() {
    static const QList<ZoneChoice> choices = timeZoneChoices();
    return choices;
}

}  // namespace

QStringList BrowseContext::timeZoneNames() const {
    QStringList names;
    for (const ZoneChoice& choice : zoneChoices()) {
        names.append(choice.name);
    }
    return names;
}

QStringList BrowseContext::timeZoneLabels() const {
    QStringList labels;
    for (const ZoneChoice& choice : zoneChoices()) {
        labels.append(choice.label);
    }
    return labels;
}

void BrowseContext::emitMetadataTrack() {
    QString summary;
    if (const auto& track = m_impl->metadataOptions.track; track && !track->empty()) {
        const auto utc = [](double seconds) {
            return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(seconds), QTimeZone::UTC);
        };
        const auto first = utc(track->points().front().time);
        const auto last = utc(track->points().back().time);
        const auto format = QStringLiteral("yyyy-MM-dd HH:mm");
        summary = tr("%1: %2 points, %3 to %4 UTC")
                      .arg(m_impl->trackFiles.join(QStringLiteral(", ")))
                      .arg(QLocale().toString(static_cast<qlonglong>(track->points().size())))
                      .arg(first.toString(format))
                      .arg(last.date() == first.date() ? last.toString(QStringLiteral("HH:mm")) : last.toString(format));
    }
    emit metadataTrackChanged(summary, m_impl->trackProblems.join(u'\n'));
}

namespace {

// The settings from the dialog; the track is the context's own, kept from before.
MetadataOptions metadataOptions(MetadataCommand command, const QVariantMap& values,
                                std::shared_ptr<const GpsTrack> track) {
    return {command, values.value(QStringLiteral("setOffset")).toBool(),
            values.value(QStringLiteral("source")).toString(), values.value(QStringLiteral("target")).toString(),
            values.value(QStringLiteral("seconds")).toInt(), std::move(track),
            values.value(QStringLiteral("replace")).toBool()};
}

}  // namespace

void BrowseContext::previewMetadataEdit(const QStringList& paths, int page, MetadataAction action, const QVariantMap& values) {
    if (paths.isEmpty() || m_impl->jobs.busy()) {
        return;
    }
    MetadataCommand command = MetadataCommand::ChangeZone;
    switch (action) {
    case ChangeTimeZone: break;
    case FixTimeDrift: command = MetadataCommand::FixDrift; break;
    case RemoveGeolocation: command = MetadataCommand::RemoveLocation; break;
    case RemoveMetadata: command = MetadataCommand::RemoveMetadata; break;
    case AddLocation: command = MetadataCommand::SetLocation; break;
    case SetFileTime: command = MetadataCommand::SetFileTime; break;
    default: return;
    }
    ++m_impl->metadataPreviewRevision;
    m_impl->metadataPreview.clear();
    m_impl->metadataCommand = command;
    m_impl->metadataOptions = metadataOptions(command, values, m_impl->metadataOptions.track);
    const auto revision = m_impl->metadataPreviewRevision;
    auto read = std::make_shared<QList<MetadataRow>>();
    m_impl->startJob(this, tr("Reading metadata"), static_cast<int>(paths.size()),
                     [paths, page, command, read](std::stop_token stop, const JobProgress& progress) {
                         *read = readMetadata(paths, page, command, stop, progress);
                         return FileJobResult{};
                     },
                     [this, revision, read](const FileJobResult&) {
                         if (revision != m_impl->metadataPreviewRevision) {
                             return;
                         }
                         // The settings may have changed while the files were read.
                         m_impl->metadataPreview = std::move(*read);
                         showMetadataPreview();
                     });
}

void BrowseContext::updateMetadataPreview(const QVariantMap& values) {
    m_impl->metadataOptions = metadataOptions(m_impl->metadataCommand, values, m_impl->metadataOptions.track);
    if (!m_impl->metadataPreview.isEmpty()) {
        showMetadataPreview();
    }
}

void BrowseContext::showMetadataPreview() {
    proposeMetadata(m_impl->metadataPreview, m_impl->metadataOptions);
    const auto stamp = [](const CaptureTime& capture) {
        const auto time = QString::fromStdString(capture.dateTime);
        return capture.offset.empty() ? time : time + u' ' + QString::fromStdString(capture.offset);
    };
    const bool ofFile = m_impl->metadataCommand == MetadataCommand::SetFileTime;
    const auto localStamp = [](const QDateTime& time) {
        return time.isValid() ? time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString();
    };
    QVariantList displayed;
    int changed = 0;
    for (const auto& row : m_impl->metadataPreview) {
        const QFileInfo info(row.path);
        const auto suffix = info.suffix().toLower();
        auto name = info.fileName();
        if (row.page >= 0 && !ofFile && (suffix == QStringLiteral("tif") || suffix == QStringLiteral("tiff"))) {
            name += tr(" (page %1)").arg(row.page + 1);
        }
        QString proposed = ofFile ? localStamp(row.proposedFileTime) : stamp(row.proposed);
        if (row.position) {
            proposed = QString::fromStdString(coordinatesText(row.position->latitude, row.position->longitude));
            if (row.position->altitude) {
                proposed += tr(", %1 m").arg(std::lround(*row.position->altitude));
            }
        }
        QVariantMap shown{{QStringLiteral("name"), name},
            {QStringLiteral("original"), ofFile ? localStamp(row.fileTime) : stamp(row.original)},
            {QStringLiteral("proposed"), proposed},
            {QStringLiteral("noApplicableMetadata"), row.noApplicableMetadata},
            {QStringLiteral("status"), !row.problem.isEmpty() ? row.problem
                                       : row.changed && row.located ? tr("Ready; replaces its location")
                                       : row.changed ? tr("Ready") : tr("No change")}};
        if (row.position) {  // for the dot on the track, and the maps
            shown.insert(QStringLiteral("latitude"), row.position->latitude);
            shown.insert(QStringLiteral("longitude"), row.position->longitude);
            shown.insert(QStringLiteral("link"),
                         QString::fromStdString(mapLink(row.position->latitude, row.position->longitude)));
        }
        shown.insert(QStringLiteral("thumbnail"), ThumbnailProvider::urlForPath(row.path, info.lastModified().toMSecsSinceEpoch()));
        displayed.push_back(shown);
        changed += row.changed && row.problem.isEmpty();
    }
    emit metadataPreviewReady(displayed, changed);
}

namespace {

// The thumbnails kept on disk are found by the file's time, so they are told of the new one
// rather than made again.
void keepThumbnails(const QList<MetadataRow>& rows, const FileJobResult& result) {
    ThumbnailCache* cache = ThumbnailProvider::diskCache();
    if (!cache) {
        return;
    }
    const QSet<QString> done(result.created.begin(), result.created.end());
    for (const auto& row : rows) {
        if (!done.contains(row.path)) {
            continue;
        }
        const auto path = QFileInfo(row.path).filesystemFilePath();
        std::error_code error;
        const auto now = std::filesystem::last_write_time(path, error);  // as the disk rounded it
        if (!error) {
            cache->fileTimeChanged(thumbnailCachePath(path), row.size, thumbnailCacheTime(row.modified), thumbnailCacheTime(now));
        }
    }
}

}  // namespace

void BrowseContext::applyMetadataEdit(bool keepOriginals) {
    if (m_impl->jobs.busy() || m_impl->metadataPreview.isEmpty()) {
        return;
    }
    const auto total = static_cast<int>(std::ranges::count_if(m_impl->metadataPreview, [](const MetadataRow& row) {
        return row.changed && row.problem.isEmpty();
    }));
    auto rows = std::exchange(m_impl->metadataPreview, {});
    if (total == 0) {
        return;
    }
    m_impl->startJob(this, tr("Updating metadata"), total,
                     [rows = std::move(rows), command = m_impl->metadataCommand, keepOriginals](
                         std::stop_token stop, const JobProgress& progress) {
                         const auto result = applyMetadata(rows, command, keepOriginals, stop, progress);
                         if (command == MetadataCommand::SetFileTime) {
                             keepThumbnails(rows, result);
                         }
                         return result;
                     },
                     [this](const FileJobResult& result) {
                         // Select what failed, so that trying again acts on those files alone:
                         // a drift correction applied twice would move the others twice.
                         QStringList failed;
                         for (const auto& path : result.failed) {
                             if (const QFileInfo info(path); info.dir() == QDir(m_impl->directory)) {
                                 failed << info.fileName();
                             }
                         }
                         m_impl->scan(this, failed);
                         if (!result.created.isEmpty()) {
                             emit filesEdited(result.created);
                         }
                     });
}

QStringList BrowseContext::imageExtensions() {
    QStringList extensions;
    for (const std::string_view extension : supportedExtensions()) {
        extensions << QString::fromLatin1(extension);
    }
    return extensions;
}

QString BrowseContext::saveFormat(const QString& path) const { return saveFormatFor(path); }

QVariantList BrowseContext::saveTypes() const {
    struct Type {
        const char* label;
        QStringList extensions;
    };
    const Type kTypes[] = {
        {"JPEG", {QStringLiteral("jpg"), QStringLiteral("jpeg")}}, {"PNG", {QStringLiteral("png")}},
        {"TIFF", {QStringLiteral("tif"), QStringLiteral("tiff")}}, {"WebP", {QStringLiteral("webp")}},
        {"AVIF", {QStringLiteral("avif")}},                        {"JPEG XL", {QStringLiteral("jxl")}},
    };
    QVariantList types;
    for (const Type& type : kTypes) {
        if (!saveFormatFor(QStringLiteral("x.") + type.extensions.first()).isEmpty()) {
            types << QVariantMap{{QStringLiteral("label"), QLatin1String(type.label)},
                                 {QStringLiteral("extensions"), type.extensions}};
        }
    }
    return types;
}

void BrowseContext::saveAs(const QString& source, int page, const QString& target, const QVariantMap& options,
                           const QVariant& edited) {
    if (source.isEmpty() || target.isEmpty()) {
        return;
    }
    auto image = edited.value<std::shared_ptr<ImageSource>>();
    if (image) {
        m_impl->saving.push_back({image});
    }
    // Asked again when the job ends, as the user may have moved on by then.
    const auto current = [this] { return std::pair(m_impl->directory, m_impl->currentName); };
    m_impl->startJob(this, tr("Saving"), 1,
                     [source, page, target, options, image](std::stop_token stop, const JobProgress&) {
                         return saveImageAs(source, page, target, options, stop, image);
                     },
                     [this, edited, image, source, current, before = current()](const FileJobResult& result) {
                         bool left = false;
                         if (const auto found = std::ranges::find(m_impl->saving, image, &Impl::Saving::image); image && found != m_impl->saving.end()) {
                             left = found->left;
                             m_impl->saving.erase(found);
                         }
                         if (image && !result.created.isEmpty()) {
                             emit editedImageSaved(edited);
                         } else if (image) {
                             emit editedImageNotSaved(edited, source, result.problems.join(u'\n'), left);
                         }
                         QStringList toSelect;
                         const bool stay = m_impl->keepCurrent || current() != before;
                         for (const QString& path : result.created) {
                             if (!stay && QFileInfo(path).dir() == QDir(m_impl->directory)) {
                                 toSelect << QFileInfo(path).fileName();
                             }
                         }
                         m_impl->scan(this, toSelect);
                         // A file that was replaced may be on show.
                         if (!result.created.isEmpty()) {
                             emit filesEdited(result.created);
                         }
                     },
                     true);
}

void BrowseContext::convert(const QVariantList& files, const QString& folder, const QVariantMap& recipe, const QVariantMap& options) {
    QList<BatchFile> batch;
    for (const QVariant& file : files) {
        const QVariantMap map = file.toMap();
        batch << BatchFile{map.value(QStringLiteral("source")).toString(), map.value(QStringLiteral("name")).toString()};
    }
    if (batch.isEmpty() || folder.isEmpty()) {
        return;
    }
    m_impl->startJob(this, tr("Converting"), static_cast<int>(batch.size()),
                     [batch, folder, recipe = batchRecipeFrom(recipe), options](std::stop_token stop, const JobProgress& progress) {
                         return convertFiles(batch, folder, recipe, options, stop, progress);
                     },
                     [this, folder](const FileJobResult& result) {
                         m_impl->scan(this, {});
                         if (!result.created.isEmpty()) {
                             emit converted(static_cast<int>(result.created.size()), folder);
                         }
                     });
}

bool BrowseContext::isSaving(const QVariant& edited) const {
    const auto image = edited.value<std::shared_ptr<ImageSource>>();
    return image && std::ranges::contains(m_impl->saving, image, &Impl::Saving::image);
}

void BrowseContext::leaveWhileSaving(const QVariant& edited) {
    const auto image = edited.value<std::shared_ptr<ImageSource>>();
    for (Impl::Saving& saving : m_impl->saving) {
        if (image && saving.image == image) {
            saving.left = true;
        }
    }
}

bool BrowseContext::keepCurrent() const { return m_impl->keepCurrent; }

void BrowseContext::setKeepCurrent(bool keep) {
    if (keep != m_impl->keepCurrent) {
        m_impl->keepCurrent = keep;
        emit keepCurrentChanged();
    }
}

void BrowseContext::cancelJob() { m_impl->jobs.cancel(); }

void BrowseContext::pasteImage() {
    const QImage image = QGuiApplication::clipboard()->image();
    if (image.isNull()) {
        emit operationFinished({tr("The clipboard holds no image.")});
        return;
    }
    m_impl->startJob(this, tr("Pasting"), 1, [image, folder = m_impl->directory](std::stop_token, const JobProgress&) {
        return saveNewImage(image, folder, QDateTime::currentDateTime());
    });
}

}  // namespace iv
