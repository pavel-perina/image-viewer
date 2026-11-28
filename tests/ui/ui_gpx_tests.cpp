#include <gtest/gtest.h>

#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QDateTime>
#include <QTimeZone>

#include "ui/files/gpx_reader.h"
#include "ui/files/track_view.h"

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

// The track drawn north up at one scale both ways, centred: inputs are a walk due east, a
// photo halfway along it, then a jump far off in time and place. The source of truth is the
// geometry: the photo's dot lands in the middle of the drawing, the walk is a solid line, the
// jump is dashed (coloured and empty pixels along it), and the scale bar is a round distance
// at most 30% of the width.
TEST(TrackView, DrawsTheTrackWithPhotosAndGaps) {
    using iv::TrackPoint;
    const auto track = std::make_shared<const iv::GpsTrack>(std::vector<TrackPoint>{
        TrackPoint{0, 49, 16, {}}, TrackPoint{60, 49, 16.01, {}}, TrackPoint{1860, 49, 16.02, {}}});
    iv::TrackView view;
    view.setSize({300, 100});
    view.setProperty("lineColor", QColor(Qt::red));
    view.setProperty("gapColor", QColor(Qt::blue));
    view.setProperty("photoColor", QColor(Qt::green));
    view.setTrack(QVariant::fromValue(track));
    view.setPhotos({QVariantMap{{QStringLiteral("latitude"), 49.0}, {QStringLiteral("longitude"), 16.005}},
                    QVariantMap{{QStringLiteral("name"), QStringLiteral("not placed")}}});
    QImage image(300, 100, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    view.paint(&painter);
    painter.end();

    // The track spans the width, so halfway in the first of its two equal steps is a quarter.
    const auto near = [&](int x, auto test) {
        for (int y = 47; y <= 53; ++y) {
            if (test(image.pixelColor(x, y))) {
                return true;
            }
        }
        return false;
    };
    const auto green = [](const QColor& c) { return c.green() > 200 && c.red() < 60; };
    const auto red = [](const QColor& c) { return c.red() > 128 && c.green() < 60; };
    const auto blue = [](const QColor& c) { return c.blue() > 128 && c.red() < 60; };
    const double margin = 7.5;  // room for a ringed dot and the line
    const int quarter = static_cast<int>(margin + (300 - 2 * margin) / 4);
    EXPECT_TRUE(near(quarter, green)) << "the photo's dot";
    EXPECT_TRUE(near(quarter - 30, red) && near(quarter + 30, red)) << "the walk, solid";
    int dashed = 0;
    int empty = 0;
    for (int x = 160; x < 290; ++x) {
        near(x, blue) ? ++dashed : ++empty;
        EXPECT_FALSE(near(x, red)) << "no solid line across the gap, at " << x;
    }
    EXPECT_GT(dashed, 20);
    EXPECT_GT(empty, 20);

    const double metresAcross = iv::groundDistance(49, 16, 49, 16.02);
    const double scale = (300 - 2 * margin) / metresAcross;
    // 30% of the width is about 450 m here, so the bar shows 200 m.
    EXPECT_EQ(view.scaleText(), QStringLiteral("200 m"));
    EXPECT_NEAR(view.scaleLength(), 200 * scale, 1e-6);
    EXPECT_LE(view.scaleLength(), 0.3 * 300);
}

// A photo in the list and its dot point at each other. Inputs: a walk with two photos on it.
// A click near a dot finds that photo, one far from any finds none; a highlighted photo is
// drawn larger, ringed in the line's colour, which is the truth checked in pixels.
TEST(TrackView, FindsAndHighlightsAPhoto) {
    using iv::TrackPoint;
    const auto track = std::make_shared<const iv::GpsTrack>(
        std::vector<TrackPoint>{TrackPoint{0, 49, 16, {}}, TrackPoint{60, 49, 16.01, {}}});
    iv::TrackView view;
    view.setSize({300, 100});
    view.setProperty("lineColor", QColor(Qt::red));
    view.setProperty("photoColor", QColor(Qt::green));
    view.setTrack(QVariant::fromValue(track));
    view.setPhotos({QVariantMap{{QStringLiteral("latitude"), 49.0}, {QStringLiteral("longitude"), 16.0025}},
                    QVariantMap{{QStringLiteral("latitude"), 49.0}, {QStringLiteral("longitude"), 16.0075}}});
    const double margin = 7.5;
    const double first = margin + (300 - 2 * margin) / 4;
    const double second = margin + (300 - 2 * margin) * 3 / 4;
    EXPECT_EQ(view.photoAt(first + 3, 52), 0);
    EXPECT_EQ(view.photoAt(second - 3, 48), 1);
    EXPECT_EQ(view.photoAt(150, 50), -1) << "on the line, between the dots";

    const auto paint = [&] {
        QImage image(300, 100, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        view.paint(&painter);
        return image;
    };
    // Five pixels from the centre: outside a dot, on the ring of a highlighted one.
    const auto ringAt = [](const QImage& image, double x) {
        const QColor c = image.pixelColor(static_cast<int>(x), 50 - 6);
        return c.red() > 128 && c.green() < 100;
    };
    EXPECT_FALSE(ringAt(paint(), second));
    view.setHighlighted(1);
    const auto ringed = paint();
    EXPECT_TRUE(ringAt(ringed, second));
    EXPECT_FALSE(ringAt(ringed, first));
}
