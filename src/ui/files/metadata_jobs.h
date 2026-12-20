#pragma once

#include <QDateTime>
#include <QList>
#include <QStringList>

#include <filesystem>
#include <memory>

#include "core/metadata/gps_track.h"
#include "core/metadata/metadata_edit.h"
#include "ui/files/file_operations.h"

namespace iv {

enum class MetadataCommand { ChangeZone, FixDrift, RemoveLocation, RemoveMetadata, SetLocation, SetFileTime };

struct MetadataOptions {
    MetadataCommand command;
    bool setOffset = false;
    // The camera's zone; for SetLocation and SetFileTime too, where blank uses the EXIF offset.
    QString sourceZone{};
    QString targetZone{};
    int seconds = 0;  // the drift correction, the same for every file
    // SetLocation: the track the photos' moments are placed on, and whether a photo that has
    // a position already takes the new one.
    std::shared_ptr<const GpsTrack> track{};
    bool replaceLocation = false;
};

struct MetadataRow {
    QString path;
    int page = 0;
    int directory = 0;
    CaptureTime original;
    CaptureTime proposed;
    std::filesystem::file_time_type modified;
    std::uintmax_t size = 0;
    QString fileProblem;  // found when the file was read; no setting changes it
    QString problem;      // the file's, or the one the current settings give
    bool changed = false;
    bool noApplicableMetadata = false;
    bool located = false;                 // SetLocation: the file has a position already
    std::optional<GpsPosition> position;  // SetLocation: the one proposed
    QDateTime fileTime;                   // SetFileTime: the file's own time, as modified says
    QDateTime proposedFileTime;           // SetFileTime: when the photo was taken
};

// Reads what the dialog shows as it opens: each file's capture time, from only the start of
// a JPEG. Whether a file can be edited is found by Apply, which reports it. A removal has
// nothing to show, so its files are not read.
QList<MetadataRow> readMetadata(const QStringList& paths, int page, MetadataCommand command,
                                 std::stop_token stop, const JobProgress& progress);
// The new times for the rows read, from the settings alone, without touching the disk; so it
// runs on every change of a setting.
void proposeMetadata(QList<MetadataRow>& rows, const MetadataOptions& options);
// A zone the time fields suggest: its name, and what is shown and matched for it.
struct ZoneChoice {
    QString name;   // "Europe/Berlin"
    QString label;  // "Europe/Berlin — Germany"
};
// The zones Qt knows, which are the names the time fields accept, in Qt's order. An area's city
// takes its country, so that "germ" finds Europe/Berlin; the old short names (CET, EST) take
// none, as Qt gives them that of one city only. Etc/GMT+1 and the like are left out: their sign
// is the opposite of what it looks like, and an offset typed does the same.
QList<ZoneChoice> timeZoneChoices();

// With keepOriginals, each file as it was stays beside it; see keepOriginal() in file_io.h. Not
// for SetFileTime, which leaves the content alone.
FileJobResult applyMetadata(const QList<MetadataRow>& rows, MetadataCommand command, bool keepOriginals,
                            std::stop_token stop, const JobProgress& progress);

}  // namespace iv
