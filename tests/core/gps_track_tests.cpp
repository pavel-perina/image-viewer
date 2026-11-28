#include <gtest/gtest.h>

#include <cmath>

#include "core/metadata/gps_track.h"

using namespace iv;

namespace {

// One degree of latitude on a sphere of the Earth's mean radius.
constexpr double kDegree = 111194.9;

TrackPoint at(double time, double latitude, double longitude, std::optional<double> elevation = {}) {
    return {time, latitude, longitude, elevation};
}

}  // namespace

// The source of truth is the length of a degree along a meridian and along the equator,
// which a sphere of the mean radius gives as πR/180.
TEST(GpsTrack, MeasuresGroundDistance) {
    EXPECT_NEAR(groundDistance(49, 16, 50, 16), kDegree, 1);
    EXPECT_NEAR(groundDistance(0, 10, 0, 11), kDegree, 1);
    EXPECT_NEAR(groundDistance(0, 179.5, 0, -179.5), kDegree, 1);  // across the 180th meridian
    EXPECT_DOUBLE_EQ(groundDistance(49.2, 16.6, 49.2, 16.6), 0);
    // A degree of longitude shrinks with the cosine of the latitude.
    EXPECT_NEAR(groundDistance(60, 10, 60, 11), kDegree / 2, 5);
}

// A photo between two fixes logged seconds apart takes the position in between, with the
// elevation when both fixes have one. One taken at a fix takes that fix.
TEST(GpsTrack, PlacesAMomentBetweenTwoFixes) {
    const GpsTrack track({at(100, 49.0, 16.0, 200), at(110, 49.001, 16.002, 210), at(120, 49.002, 16.004)});
    const auto middle = track.locate(105);
    ASSERT_EQ(middle.kind, TrackMatch::Kind::Matched);
    EXPECT_NEAR(middle.position.latitude, 49.0005, 1e-9);
    EXPECT_NEAR(middle.position.longitude, 16.001, 1e-9);
    ASSERT_TRUE(middle.position.altitude);
    EXPECT_NEAR(*middle.position.altitude, 205, 1e-9);

    const auto exact = track.locate(110);
    ASSERT_EQ(exact.kind, TrackMatch::Kind::Matched);
    EXPECT_EQ(exact.position, (GpsPosition{49.001, 16.002, 210}));

    EXPECT_FALSE(track.locate(115).position.altitude) << "the later fix has no elevation";
}

// Nothing is guessed beyond the ends of the track, however close the photo is to them.
TEST(GpsTrack, DoesNotExtrapolate) {
    const GpsTrack track({at(100, 49, 16), at(110, 49.001, 16)});
    EXPECT_EQ(track.locate(99.9).kind, TrackMatch::Kind::BeforeTrack);
    EXPECT_EQ(track.locate(110.1).kind, TrackMatch::Kind::AfterTrack);
    EXPECT_EQ(track.locate(100).kind, TrackMatch::Kind::Matched);
    EXPECT_EQ(track.locate(110).kind, TrackMatch::Kind::Matched);
    EXPECT_NE(GpsTrack({}).locate(100).kind, TrackMatch::Kind::Matched);
}

// A long step between fixes is a pause, sparse logging or a lost signal. Ends within a couple
// of hundred metres place the photo between them; ends far apart leave the path unknown.
TEST(GpsTrack, BridgesAPauseInOnePlaceButNotAGap) {
    const double metres = 1 / kDegree;
    const GpsTrack paused({at(0, 49, 16), at(1800, 49 + 30 * metres, 16)});
    const auto stayed = paused.locate(900);
    ASSERT_EQ(stayed.kind, TrackMatch::Kind::Matched);
    EXPECT_NEAR(stayed.position.latitude, 49 + 15 * metres, 1e-9);

    // Sparse logging while walking slowly: a few minutes over a hundred metres or so.
    const GpsTrack slow({at(0, 49, 16), at(240, 49 + 120 * metres, 16)});
    EXPECT_EQ(slow.locate(120).kind, TrackMatch::Kind::Matched);
    const GpsTrack moved({at(0, 49, 16), at(1800, 49 + 500 * metres, 16)});
    EXPECT_EQ(moved.locate(900).kind, TrackMatch::Kind::InGap);
    // Logged often enough, however far apart, the step is walked straight: a train at speed.
    const GpsTrack fast({at(0, 49, 16), at(GpsTrack::kMaxStep, 49 + 3000 * metres, 16)});
    EXPECT_EQ(fast.locate(GpsTrack::kMaxStep / 2).kind, TrackMatch::Kind::Matched);
}

// Across the 180th meridian the position goes the short way round, not across the world.
TEST(GpsTrack, CrossesTheDateLine) {
    const GpsTrack track({at(0, -17, 179.9), at(10, -17, -179.9)});
    const auto middle = track.locate(5);
    ASSERT_EQ(middle.kind, TrackMatch::Kind::Matched);
    EXPECT_NEAR(std::abs(middle.position.longitude), 180, 1e-9);
    EXPECT_NEAR(track.locate(7.5).position.longitude, -179.95, 1e-9);
}

// Several recordings given in any order make one track; impossible fixes and a moment
// logged twice are dropped, the first fix of that moment kept.
TEST(GpsTrack, MergesRecordingsAndDropsBadFixes) {
    const GpsTrack track({at(20, 49.002, 16), at(0, 49.0, 16), at(10, 49.001, 16), at(10, 1, 1),
                          at(5, 95, 16), at(6, 49, std::nan(""))});
    ASSERT_EQ(track.points().size(), 3);
    EXPECT_EQ(track.points()[0].time, 0);
    EXPECT_EQ(track.points()[1].latitude, 49.001);
    EXPECT_EQ(track.points()[2].time, 20);
}

// The track is drawn flattened around a point. The source of truth is the length of a degree:
// a degree north is the same everywhere, a degree east shrinks with the cosine of the latitude,
// and east across the 180th meridian is a short way, not round the world.
TEST(GpsTrack, FlattensAroundAPoint) {
    const LocalPlane plane(60, 179.99);
    EXPECT_NEAR(plane.project(61, 179.99).north, kDegree, 1);
    EXPECT_NEAR(plane.project(61, 179.99).east, 0, 1e-9);
    EXPECT_NEAR(plane.project(60, -179.99).east, kDegree * 0.02 / 2, 1);
    EXPECT_NEAR(plane.project(60, 179.98).east, -kDegree * 0.01 / 2, 1);
}

// The drawing dashes the steps where photos are not placed, by the same rule as locate().
TEST(GpsTrack, TellsWhichStepsAreBridged) {
    const double metres = 1 / kDegree;
    const GpsTrack track({at(0, 49, 16), at(30, 49 + 100 * metres, 16), at(1800, 49 + 1000 * metres, 16)});
    EXPECT_TRUE(track.bridged(0));
    EXPECT_FALSE(track.bridged(1));
    EXPECT_FALSE(track.bridged(2)) << "no step after the last point";
    EXPECT_EQ(track.locate(900).kind, TrackMatch::Kind::InGap);
}
