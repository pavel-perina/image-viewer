#pragma once

#include <optional>
#include <vector>

#include "core/metadata/metadata_edit.h"

namespace iv {

// One fix of a recorded track. The time is in seconds since 1970 in UTC, as GPX keeps it.
struct TrackPoint {
    double time = 0;
    double latitude = 0;
    double longitude = 0;
    std::optional<double> elevation{};  // metres
};

// The distance along the ground between two positions, in metres, on a sphere of the Earth's
// mean radius: within a fraction of a percent, which is all matching photos needs.
double groundDistance(double latitude1, double longitude1, double latitude2, double longitude2);

// A small part of the Earth flattened around a point, in metres east and north of it: the
// shape of a walk or a day's drive, true within a fraction of a percent, to draw a track.
class LocalPlane {
public:
    struct Point {
        double east = 0;
        double north = 0;
    };

    LocalPlane(double latitude, double longitude);
    Point project(double latitude, double longitude) const;

private:
    double m_latitude;
    double m_longitude;
    double m_eastScale;  // metres in a degree of longitude, here
};

// Where a moment falls on a track, for geotagging photos by their capture time.
struct TrackMatch {
    enum class Kind {
        Matched,      // the position is known
        BeforeTrack,  // earlier than the first point
        AfterTrack,   // later than the last point
        InGap,        // between two points far apart in time and place: a pause, or a lost signal
    };
    Kind kind = Kind::BeforeTrack;
    GpsPosition position;
};

// The points of one or more recordings, as one track sorted by time.
//
// A moment between two points close in time takes a position in between. Between two points
// far apart in time, it does only when they are close in place: someone who paused and stayed
// put. Otherwise nobody knows the path, and it is left without one. Nothing is guessed beyond
// the first or the last point.
class GpsTrack {
public:
    // The longest step between two points that is still walked straight, in seconds; and the
    // farthest the ends of a longer one may lie apart and still count as one place, in metres.
    static constexpr double kMaxStep = 60;
    static constexpr double kSamePlace = 200;

    explicit GpsTrack(std::vector<TrackPoint> points);

    bool empty() const { return m_points.empty(); }
    const std::vector<TrackPoint>& points() const { return m_points; }
    TrackMatch locate(double time) const;
    // Whether a moment between point `step` and the next is placed between them, or falls in
    // a gap of unknown path.
    bool bridged(std::size_t step) const;

private:
    std::vector<TrackPoint> m_points;
};

}  // namespace iv
