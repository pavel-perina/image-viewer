#pragma once

#include <QDateTime>
#include <QList>
#include <QStringList>

#include <filesystem>

#include "core/metadata/metadata_edit.h"
#include "ui/files/file_operations.h"

namespace iv {

enum class MetadataCommand { ChangeZone, FixDrift, RemoveLocation, RemoveMetadata };

struct MetadataOptions {
    MetadataCommand command;
    bool setOffset = false;
    QString sourceZone;
    QString targetZone;
    int startSeconds = 0;
    int endSeconds = 0;
    bool gradual = false;
};

struct MetadataRow {
    QString path;
    int page = 0;
    int directory = 0;
    CaptureTime original;
    CaptureTime proposed;
    std::filesystem::file_time_type modified;
    std::uintmax_t size = 0;
    QString problem;
    bool changed = false;
    bool noApplicableMetadata = false;
};

QList<MetadataRow> previewMetadata(const QStringList& paths, int page, const MetadataOptions& options,
                                    std::stop_token stop, const JobProgress& progress);
FileJobResult applyMetadata(const QList<MetadataRow>& rows, MetadataCommand command,
                            std::stop_token stop, const JobProgress& progress);

}  // namespace iv
