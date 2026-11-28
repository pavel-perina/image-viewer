#include "core/metadata/gps_track.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace iv {

namespace {

constexpr double kEarthRadius = 6371008.8;  // metres, the mean radius

double radians(double degrees) { return degrees * std::numbers::pi / 180; }

GpsPosition positionOf(const TrackPoint& point) { return {point.latitude, point.longitude, point.elevation}; }

// The position a fraction of the way from one point to the next. Over the short steps of a
// track, straight in degrees is straight on the ground; the longitude goes the short way round
// where a track crosses the 180th meridian.
GpsPosition between(const TrackPoint& a, const TrackPoint& b, double fraction) {
    double east = b.longitude - a.longitude;
    if (east > 180) {
        east -= 360;
    } else if (east < -180) {
        east += 360;
    }
    double longitude = a.longitude + east * fraction;
    if (longitude > 180) {
        longitude -= 360;
    } else if (longitude < -180) {
        longitude += 360;
    }
    std::optional<double> elevation;
    if (a.elevation && b.elevation) {
        elevation = *a.elevation + (*b.elevation - *a.elevation) * fraction;
    }
    return {a.latitude + (b.latitude - a.latitude) * fraction, longitude, elevation};
}

}  // namespace

double groundDistance(double latitude1, double longitude1, double latitude2, double longitude2) {
    // The haversine formula, which stays exact for the short distances that matter here.
    const double north = radians(latitude2 - latitude1);
    const double east = radians(longitude2 - longitude1);
    const double h = std::sin(north / 2) * std::sin(north / 2) +
                     std::cos(radians(latitude1)) * std::cos(radians(latitude2)) * std::sin(east / 2) * std::sin(east / 2);
    return 2 * kEarthRadius * std::asin(std::min(1.0, std::sqrt(h)));
}

LocalPlane::LocalPlane(double latitude, double longitude)
    : m_latitude(latitude), m_longitude(longitude),
      m_eastScale(kEarthRadius * radians(1) * std::cos(radians(latitude))) {}

LocalPlane::Point LocalPlane::project(double latitude, double longitude) const {
    double east = longitude - m_longitude;
    if (east > 180) {
        east -= 360;
    } else if (east < -180) {
        east += 360;
    }
    return {east * m_eastScale, (latitude - m_latitude) * kEarthRadius * radians(1)};
}

GpsTrack::GpsTrack(std::vector<TrackPoint> points) : m_points(std::move(points)) {
    std::erase_if(m_points, [](const TrackPoint& point) {
        return !std::isfinite(point.time) || !std::isfinite(point.latitude) || !std::isfinite(point.longitude) ||
               std::abs(point.latitude) > 90 || std::abs(point.longitude) > 180;
    });
    // Recordings given in any order make one track; a moment recorded twice keeps its first fix.
    std::ranges::stable_sort(m_points, {}, &TrackPoint::time);
    const auto repeated = std::ranges::unique(m_points, {}, &TrackPoint::time);
    m_points.erase(repeated.begin(), repeated.end());
}

TrackMatch GpsTrack::locate(double time) const {
    if (m_points.empty() || time < m_points.front().time) {
        return {TrackMatch::Kind::BeforeTrack, {}};
    }
    if (time > m_points.back().time) {
        return {TrackMatch::Kind::AfterTrack, {}};
    }
    const auto next = std::ranges::lower_bound(m_points, time, {}, &TrackPoint::time);
    if (next->time == time) {
        return {TrackMatch::Kind::Matched, positionOf(*next)};
    }
    const auto step = static_cast<std::size_t>(next - m_points.begin()) - 1;
    if (!bridged(step)) {
        return {TrackMatch::Kind::InGap, {}};
    }
    const auto& a = m_points[step];
    const auto& b = *next;
    return {TrackMatch::Kind::Matched, between(a, b, (time - a.time) / (b.time - a.time))};
}

bool GpsTrack::bridged(std::size_t step) const {
    if (step + 1 >= m_points.size()) {
        return false;
    }
    const auto& a = m_points[step];
    const auto& b = m_points[step + 1];
    return b.time - a.time <= kMaxStep || groundDistance(a.latitude, a.longitude, b.latitude, b.longitude) <= kSamePlace;
}

}  // namespace iv
