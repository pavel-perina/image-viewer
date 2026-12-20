#include "ui/files/metadata_jobs.h"

#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QObject>
#include <QSaveFile>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>

#include "core/save/file_io.h"
#include "core/formats/tiff_source.h"

namespace iv {

namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
constexpr auto kCameraDateFormat = "yyyy-MM-dd HH:mm:ss";
constexpr auto kExifNamespace = "http://ns.adobe.com/exif/1.0/";

QDateTime cameraTime(const CaptureTime& capture) {
    if (capture.dateTime.size() != 19) {
        return {};
    }
    const auto text = QString::fromStdString(capture.dateTime);
    return QDateTime(QDate::fromString(text.first(10), Qt::ISODate),
                     QTime::fromString(text.mid(11), Qt::ISODate), QTimeZone::utc());
}

// Invalid for blank text: Qt would take an empty name for the system's zone.
QTimeZone zoneFrom(const QString& text) {
    const auto trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    const auto value = trimmed.toStdString();
    if (validCaptureOffset(value)) {
        const auto hours = trimmed.mid(1, 2).toInt();
        const auto minutes = trimmed.mid(4, 2).toInt();
        const auto seconds = (hours * 60 + minutes) * 60;
        return QTimeZone::fromSecondsAheadOfUtc(trimmed.startsWith(u'-') ? -seconds : seconds);
    }
    return QTimeZone(trimmed.toUtf8());
}

// The zone the camera's clock was in: the one typed (`typed`, from options.sourceZone), else the
// file's offset, else local time, which an old camera without an offset most likely kept.
QTimeZone cameraZone(const MetadataOptions& options, const QTimeZone& typed, const CaptureTime& capture) {
    if (!options.sourceZone.trimmed().isEmpty()) {
        return typed;
    }
    if (!capture.offset.empty()) {
        return zoneFrom(QString::fromStdString(capture.offset));
    }
    return QTimeZone::systemTimeZone();
}

std::string offsetText(int seconds) {
    if (seconds % 60 != 0 || std::abs(seconds) >= 24 * 3600) {
        return {};
    }
    const auto minutes = std::abs(seconds) / 60;
    return QStringLiteral("%1%2:%3").arg(QChar(seconds < 0 ? u'-' : u'+'))
        .arg(minutes / 60, 2, 10, u'0').arg(minutes % 60, 2, 10, u'0').toStdString();
}

Result<CaptureTime> changeZone(const CaptureTime& input, const MetadataOptions& options,
                               const QTimeZone& source, const QTimeZone& target) {
    const auto clock = cameraTime(input);
    if (!clock.isValid()) {
        return std::unexpected("No original capture time");
    }
    if (!target.isValid()) {
        return std::unexpected("Enter a valid target zone or offset");
    }
    QDateTime resolved;
    if (options.setOffset) {
        resolved = QDateTime(clock.date(), clock.time(), target, QDateTime::TransitionResolution::Reject);
    } else {
        const auto camera = cameraZone(options, source, input);
        if (!camera.isValid()) {
            return std::unexpected("Supply the camera's source time zone or offset");
        }
        const QDateTime sourceTime(clock.date(), clock.time(), camera, QDateTime::TransitionResolution::Reject);
        if (sourceTime.isValid()) {
            resolved = sourceTime.toTimeZone(target);
        }
    }
    if (!resolved.isValid()) {
        return std::unexpected("Time is ambiguous or skipped in this zone. Choose an explicit offset.");
    }
    const auto offset = offsetText(resolved.offsetFromUtc());
    if (offset.empty()) {
        return std::unexpected("The zone's historical offset cannot be stored in EXIF");
    }
    return CaptureTime{resolved.toString(QLatin1String(kCameraDateFormat)).toStdString(), offset};
}

Result<Bytes> withoutGpsXmp(std::span<const std::uint8_t> packet) {
    QXmlStreamReader reader(QByteArray::fromRawData(reinterpret_cast<const char*>(packet.data()), packet.size()));
    QByteArray output;
    QXmlStreamWriter writer(&output);
    bool changed = false;
    const auto gps = [](QStringView uri, QStringView name) {
        return uri == QLatin1String(kExifNamespace) && name.startsWith(QLatin1String("GPS"));
    };
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
            return std::unexpected("XMP contains an unsupported XML declaration");
        }
        if (token != QXmlStreamReader::StartElement) {
            if (token != QXmlStreamReader::Invalid) {
                writer.writeCurrentToken(reader);
            }
            continue;
        }
        if (gps(reader.namespaceUri(), reader.name())) {
            changed = true;
            reader.skipCurrentElement();
            continue;
        }
        writer.writeStartElement(reader.qualifiedName().toString());
        for (const auto& ns : reader.namespaceDeclarations()) {
            writer.writeNamespace(ns.namespaceUri().toString(), ns.prefix().toString());
        }
        for (const auto& attribute : reader.attributes()) {
            if (gps(attribute.namespaceUri(), attribute.name())) {
                changed = true;
            } else {
                writer.writeAttribute(attribute.qualifiedName().toString(), attribute.value().toString());
            }
        }
    }
    if (reader.hasError() || writer.hasError()) {
        return std::unexpected("cannot update malformed XMP");
    }
    if (!changed) {
        return Bytes(packet.begin(), packet.end());
    }
    return Bytes(output.begin(), output.end());
}

MetadataEdit editFor(MetadataCommand command, const MetadataRow& row) {
    switch (command) {
    case MetadataCommand::RemoveLocation: return {MetadataOperation::RemoveLocation, {}, withoutGpsXmp};
    case MetadataCommand::RemoveMetadata: return {MetadataOperation::RemoveMetadata, {}, {}};
    case MetadataCommand::SetLocation:
        return {MetadataOperation::SetLocation, {}, withoutGpsXmp, row.position.value_or(GpsPosition{})};
    default: return {MetadataOperation::CaptureTime, row.proposed, {}};
    }
}

// How far a moment lies from the track, roughly, as a person would say it.
QString spanText(double seconds) {
    const auto minutes = static_cast<qint64>(std::ceil(seconds / 60));
    if (minutes < 60) {
        return QObject::tr("%n min", nullptr, static_cast<int>(minutes));
    }
    if (minutes < 48 * 60) {
        return QObject::tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60);
    }
    return QObject::tr("%n days", nullptr, static_cast<int>(minutes / (24 * 60)));
}

// The moment a photo was taken, or nothing, with the reason as the row's problem.
std::optional<QDateTime> momentTaken(MetadataRow& row, const MetadataOptions& options, const QTimeZone& typed) {
    const auto zone = cameraZone(options, typed, row.original);
    if (!zone.isValid()) {
        row.problem = QObject::tr("Enter a valid camera zone or offset");
        return {};
    }
    const auto clock = cameraTime(row.original);
    const QDateTime taken(clock.date(), clock.time(), zone, QDateTime::TransitionResolution::Reject);
    if (!taken.isValid()) {
        row.problem = QObject::tr("Time is ambiguous or skipped in this zone. Choose an explicit offset.");
        return {};
    }
    return taken;
}

// The file's time as the photo's moment. FAT, as on camera cards, keeps even seconds only, so
// less than two apart is the same.
void placeInTime(MetadataRow& row, const MetadataOptions& options, const QTimeZone& typed) {
    const auto taken = momentTaken(row, options, typed);
    if (taken && std::abs(row.fileTime.msecsTo(*taken)) >= 2000) {
        row.proposedFileTime = *taken;
        row.changed = true;
    }
}

// Where a photo was by the track, or why it is left without a position.
void placeOnTrack(MetadataRow& row, const MetadataOptions& options, const QTimeZone& typed) {
    if (row.located && !options.replaceLocation) {
        row.problem = QObject::tr("Has a location; kept");
        return;
    }
    const auto taken = momentTaken(row, options, typed);
    if (!taken) {
        return;
    }
    const double moment = static_cast<double>(taken->toSecsSinceEpoch()) + options.seconds;
    const auto match = options.track->locate(moment);
    switch (match.kind) {
    case TrackMatch::Kind::Matched:
        row.position = match.position;
        row.changed = true;
        return;
    case TrackMatch::Kind::BeforeTrack:
        row.problem = QObject::tr("%1 before the track starts").arg(spanText(options.track->points().front().time - moment));
        return;
    case TrackMatch::Kind::AfterTrack:
        row.problem = QObject::tr("%1 after the track ends").arg(spanText(moment - options.track->points().back().time));
        return;
    case TrackMatch::Kind::InGap:
        row.problem = QObject::tr("In a gap of the track, where the path is unknown");
        return;
    }
}

bool removal(MetadataCommand command) {
    return command == MetadataCommand::RemoveLocation || command == MetadataCommand::RemoveMetadata;
}

bool fileVersion(const fs::path& path, fs::file_time_type& modified, std::uintmax_t& size) {
    std::error_code error;
    const auto type = fs::symlink_status(path, error);
    if (error || !fs::is_regular_file(type)) {
        return false;
    }
    modified = fs::last_write_time(path, error);
    if (error) {
        return false;
    }
    size = fs::file_size(path, error);
    return !error;
}

bool sameFileVersion(const fs::path& path, const MetadataRow& row) {
    fs::file_time_type modified;
    std::uintmax_t size = 0;
    return fileVersion(path, modified, size) && modified == row.modified && size == row.size;
}

}  // namespace

// The start of a JPEG, up to its image data, where its EXIF is; other formats whole, as
// theirs may come anywhere.
Result<Bytes> readMetadataHead(const fs::path& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(file.errorString().toStdString());
    }
    Bytes head;
    for (qint64 want = 64 * 1024;; want *= 2) {
        const auto chunk = file.read(want - static_cast<qint64>(head.size()));
        head.insert(head.end(), chunk.begin(), chunk.end());
        const auto length = jpegMetadataLength(head);
        if (!length) {
            return readFile(path);
        }
        if (*length > 0 || file.atEnd() || chunk.isEmpty()) {
            return head;
        }
    }
}

QList<MetadataRow> readMetadata(const QStringList& paths, int page, MetadataCommand command,
                                 std::stop_token stop, const JobProgress& progress) {
    QList<MetadataRow> rows;
    const bool isRemoval = removal(command);
    for (qsizetype i = 0; i < paths.size(); ++i) {
        if (stop.stop_requested()) {
            return {};
        }
        progress(static_cast<int>(i));
        MetadataRow row;
        row.path = paths[i];
        // A file has one time, so it is its first page's.
        row.page = isRemoval ? -1 : paths.size() == 1 && command != MetadataCommand::SetFileTime ? page : 0;
        row.directory = row.page;
        const auto path = QFileInfo(row.path).filesystemFilePath();
        const auto fail = [&](const QString& problem) {
            row.fileProblem = problem;
            rows.push_back(std::move(row));
        };
        if (!supportsMetadataEditing(path) || !fileVersion(path, row.modified, row.size)) {
            fail(QObject::tr("Unsupported file or file unavailable"));
            continue;
        }
        row.fileTime = QFileInfo(row.path).lastModified(QTimeZone::UTC);
        if (isRemoval) {
            // Nothing to show before Apply, which reports the files it could not change.
            rows.push_back(std::move(row));
            continue;
        }
        try {
            const auto head = readMetadataHead(path);
            if (!head) {
                fail(QString::fromStdString(head.error()));
                continue;
            }
            if (isTiff(*head)) {
                const auto directory = tiffDirectoryForPage(path, row.page);
                if (!directory) {
                    fail(QString::fromStdString(directory.error()));
                    continue;
                }
                row.directory = *directory;
            }
            const auto original = readCaptureTime(*head, row.directory);
            if (!original) {
                fail(QString::fromStdString(original.error()));
                continue;
            }
            row.original = *original;
            if (!cameraTime(row.original).isValid()) {
                row.noApplicableMetadata = true;
                fail(QObject::tr("No valid EXIF capture time found"));
                continue;
            }
            if (command == MetadataCommand::SetLocation) {
                const auto located = readLocated(*head, row.directory);
                row.located = located && *located;
            }
        } catch (const std::bad_alloc&) {
            fail(QObject::tr("Not enough memory to read this file"));
            continue;
        }
        rows.push_back(std::move(row));
    }
    return stop.stop_requested() ? QList<MetadataRow>{} : rows;
}

void proposeMetadata(QList<MetadataRow>& rows, const MetadataOptions& options) {
    if (removal(options.command)) {
        for (auto& row : rows) {
            row.problem = row.fileProblem;
            row.changed = row.problem.isEmpty();
        }
        return;
    }
    const auto source = zoneFrom(options.sourceZone);
    const auto target = zoneFrom(options.targetZone);
    for (auto& row : rows) {
        row.problem = row.fileProblem;
        row.proposed = {};
        row.position.reset();
        row.proposedFileTime = {};
        row.changed = false;
        if (!row.problem.isEmpty()) {
            continue;
        }
        if (options.command == MetadataCommand::SetLocation) {
            if (options.track && !options.track->empty()) {
                placeOnTrack(row, options, source);
            }
            continue;  // without a track: show the files and their times, change nothing
        }
        if (options.command == MetadataCommand::SetFileTime) {
            placeInTime(row, options, source);
            continue;
        }
        if (options.command == MetadataCommand::ChangeZone) {
            if (options.targetZone.trimmed().isEmpty()) {
                continue;  // nothing chosen yet: show the files and their times, change nothing
            }
            const auto proposed = changeZone(row.original, options, source, target);
            if (!proposed) {
                row.problem = QString::fromStdString(proposed.error());
                continue;
            }
            row.proposed = *proposed;
        } else {
            const auto adjusted = cameraTime(row.original).addSecs(options.seconds);
            row.proposed = {adjusted.toString(QLatin1String(kCameraDateFormat)).toStdString(), row.original.offset};
        }
        row.changed = row.proposed != row.original;
    }
}

FileJobResult applyMetadata(const QList<MetadataRow>& rows, MetadataCommand command, bool keepOriginals,
                            std::stop_token stop, const JobProgress& progress) {
    FileJobResult result;
    int completed = 0;
    for (const auto& row : rows) {
        if (stop.stop_requested()) {
            break;
        }
        if (!row.changed || !row.problem.isEmpty()) {
            continue;
        }
        progress(completed++);
        const auto path = QFileInfo(row.path).filesystemFilePath();
        const auto report = [&](const QString& problem) {
            result.problems << QFileInfo(row.path).fileName() + QStringLiteral(": ") + problem;
            result.failed << row.path;
        };
        if (!sameFileVersion(path, row)) {
            report(QObject::tr("File changed after the preview"));
            continue;
        }
        if (command == MetadataCommand::SetFileTime) {
            // By the difference, as the clock of file times has no one epoch on every system.
            std::error_code error;
            fs::last_write_time(path, row.modified + std::chrono::milliseconds(row.fileTime.msecsTo(row.proposedFileTime)), error);
            if (error) {
                report(QString::fromStdString(error.message()));
            } else {
                result.created << row.path;
            }
            continue;
        }
        auto bytes = readFile(path);
        if (!bytes) {
            report(QString::fromStdString(bytes.error()));
            continue;
        }
        try {
            const auto status = editMetadata(*bytes, editFor(command, row), row.directory);
            if (!status) {
                report(QString::fromStdString(status.error()));
            } else if (*status && !stop.stop_requested()) {
                if (keepOriginals) {
                    if (const auto kept = keepOriginal(path); !kept) {
                        report(QString::fromStdString(kept.error()));
                        continue;
                    }
                }
                QSaveFile file(row.path);
                if (!file.open(QIODevice::WriteOnly) ||
                    file.write(reinterpret_cast<const char*>(bytes->data()), bytes->size()) != static_cast<qint64>(bytes->size())) {
                    report(file.errorString());
                } else if (stop.stop_requested()) {
                    file.cancelWriting();
                } else if (!sameFileVersion(path, row)) {
                    file.cancelWriting();
                    report(QObject::tr("File changed after the preview"));
                } else if (!file.commit()) {
                    report(file.errorString());
                } else {
                    result.created << row.path;
                }
            }
        } catch (const std::bad_alloc&) {
            report(QObject::tr("Not enough memory to edit this file"));
        }
    }
    progress(completed);
    if (!result.failed.isEmpty()) {
        result.problems << QString() << QObject::tr("The files that were not changed are selected.");
    }
    return result;
}

QList<ZoneChoice> timeZoneChoices() {
    QList<ZoneChoice> choices;
    for (const QByteArray& id : QTimeZone::availableTimeZoneIds()) {
        const auto name = QString::fromLatin1(id);
        if (name.startsWith(u"Etc/")) {
            continue;
        }
        auto label = name;
        if (name.contains(u'/')) {
            const auto territory = QTimeZone(id).territory();
            if (territory != QLocale::AnyTerritory) {
                label += QStringLiteral(" — ") + QLocale::territoryToString(territory);
            }
        }
        choices.append({name, label});
    }
    return choices;
}

}  // namespace iv
