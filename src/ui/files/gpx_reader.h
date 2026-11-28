#pragma once

#include <QString>

#include "core/metadata/gps_track.h"

class QIODevice;

namespace iv {

// The recorded points of a GPX file, for geotagging. Only track points count: routes and
// waypoints are plans, not where someone was and when.
struct GpxPoints {
    std::vector<TrackPoint> points;  // those with a time, in file order
    int untimed = 0;                 // track points without a time, as in a planned route
};

// GPX 1.0 and 1.1. A time without a zone is taken as UTC, as GPX prescribes; extensions,
// such as heart rate, are skipped.
Result<GpxPoints> readGpx(QIODevice& device);
Result<GpxPoints> readGpxFile(const QString& path);

}  // namespace iv
