#include <gtest/gtest.h>

#include <QBuffer>
#include <QDateTime>
#include <QTimeZone>

#include "ui/files/gpx_reader.h"

using iv::GpxPoints;

namespace {

iv::Result<GpxPoints> read(const char* text) {
    QByteArray bytes(text);
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    return iv::readGpx(buffer);
}

double utc(int year, int month, int day, int hour, int minute, int second) {
    return QDateTime(QDate(year, month, day), QTime(hour, minute, second), QTimeZone::UTC).toSecsSinceEpoch();
}

}  // namespace

// As a sports tracker exports it: GPX 1.1, a time in UTC on each point, an elevation, and
// extensions of its own (heart rate) to skip. The metadata's time is not a point. Two
// segments are read as one list; the track joins them.
TEST(Gpx, ReadsARecordedTrack) {
    const auto gpx = read(R"(<?xml version="1.0" encoding="UTF-8"?>
<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"
     xmlns:tp="http://www.garmin.com/xmlschemas/TrackPointExtension/v1">
  <metadata><time>2026-07-10T15:30:29Z</time></metadata>
  <trk><name>walk</name>
    <trkseg>
      <trkpt lat="49.25" lon="16.5"><ele>310.4</ele><time>2026-07-10T15:30:29Z</time>
        <extensions><tp:TrackPointExtension><tp:hr>92</tp:hr></tp:TrackPointExtension></extensions></trkpt>
      <trkpt lat="-49.5" lon="-16.75"><time>2026-07-10T15:30:34.250Z</time></trkpt>
    </trkseg>
    <trkseg><trkpt lat="1" lon="2"><time>2026-07-10T17:30:00+02:00</time></trkpt></trkseg>
  </trk>
</gpx>)");
    ASSERT_TRUE(gpx) << gpx.error();
    ASSERT_EQ(gpx->points.size(), 3);
    EXPECT_EQ(gpx->untimed, 0);
    EXPECT_EQ(gpx->points[0].latitude, 49.25);
    EXPECT_EQ(gpx->points[0].longitude, 16.5);
    EXPECT_EQ(gpx->points[0].elevation, 310.4);
    EXPECT_EQ(gpx->points[0].time, utc(2026, 7, 10, 15, 30, 29));
    EXPECT_EQ(gpx->points[1].latitude, -49.5);
    EXPECT_FALSE(gpx->points[1].elevation);
    EXPECT_DOUBLE_EQ(gpx->points[1].time, utc(2026, 7, 10, 15, 30, 34) + 0.25);
    EXPECT_EQ(gpx->points[2].time, utc(2026, 7, 10, 15, 30, 0)) << "an offset is honoured";
}

// A planned route, as a map site exports it, has points without times: nothing to match a
// photo against, which the dialog must be able to say. A time without a zone is UTC, and
// GPX 1.0 reads the same. Routes and waypoints are plans, not where someone was.
TEST(Gpx, CountsPointsWithoutATime) {
    const auto planned = read(R"(<gpx xmlns="http://www.topografix.com/GPX/1/1" version="1.1">
  <trk><trkseg><trkpt lat="49" lon="16"><ele>177</ele></trkpt><trkpt lat="49.1" lon="16"/></trkseg></trk></gpx>)");
    ASSERT_TRUE(planned) << planned.error();
    EXPECT_TRUE(planned->points.empty());
    EXPECT_EQ(planned->untimed, 2);

    const auto old = read(R"(<gpx xmlns="http://www.topografix.com/GPX/1/0" version="1.0">
  <wpt lat="5" lon="5"><time>2020-01-01T00:00:00Z</time></wpt>
  <rte><rtept lat="6" lon="6"><time>2020-01-01T00:00:00Z</time></rtept></rte>
  <trk><trkseg><trkpt lat="49" lon="16"><time>2020-01-01T10:00:00</time></trkpt></trkseg></trk></gpx>)");
    ASSERT_TRUE(old) << old.error();
    ASSERT_EQ(old->points.size(), 1);
    EXPECT_EQ(old->points[0].time, utc(2020, 1, 1, 10, 0, 0));
}

// Anything but GPX, or broken XML, is an error to show, not an empty track.
TEST(Gpx, RefusesWhatIsNotGpx) {
    EXPECT_FALSE(read("<kml xmlns=\"http://www.opengis.net/kml/2.2\"/>"));
    EXPECT_FALSE(read("<gpx xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"1\""));
    EXPECT_FALSE(read(""));
}
