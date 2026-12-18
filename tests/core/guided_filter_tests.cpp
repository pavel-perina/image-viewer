// The guided filter that Clarity and Local tone share (adjustments-draft.md), and its parts.
// The truth is the definition: box means computed by brute force, and the properties the filter
// is for, keeping edges much stronger than the root of eps and smoothing texture much weaker.

#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "core/edit/guided_filter.h"

using namespace iv;

namespace {

FloatPlane randomPlane(int w, int h, unsigned seed) {
    FloatPlane plane(w, h);
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> value(0.0F, 1.0F);
    for (float& v : plane.values) {
        v = value(random);
    }
    return plane;
}

// The filtered plane at full size from its coefficients.
FloatPlane filtered(const GuidedCoefficients& c, const FloatPlane& guide) {
    FloatPlane out(guide.width, guide.height);
    const double sx = static_cast<double>(c.a.width) / guide.width;
    const double sy = static_cast<double>(c.a.height) / guide.height;
    for (int y = 0; y < guide.height; ++y) {
        for (int x = 0; x < guide.width; ++x) {
            out.at(x, y) = guidedBase(c, (x + 0.5) * sx, (y + 0.5) * sy, guide.at(x, y));
        }
    }
    return out;
}

double variance(const FloatPlane& p) {
    double sum = 0;
    double squares = 0;
    for (const float v : p.values) {
        sum += v;
        squares += static_cast<double>(v) * v;
    }
    const double n = static_cast<double>(p.values.size());
    return squares / n - (sum / n) * (sum / n);
}

}  // namespace

// Running sums give the mean of the window, which keeps to the plane at the edges: checked at
// every place against summing the window itself.
TEST(GuidedFilter, BoxMeanIsTheMeanOfTheWindowAlsoAtTheEdges) {
    const FloatPlane plane = randomPlane(23, 17, 1);
    for (const int radius : {0, 1, 3, 12}) {
        const FloatPlane mean = boxMean(plane, radius);
        for (int y = 0; y < plane.height; ++y) {
            for (int x = 0; x < plane.width; ++x) {
                double sum = 0;
                int count = 0;
                for (int v = std::max(0, y - radius); v <= std::min(plane.height - 1, y + radius); ++v) {
                    for (int u = std::max(0, x - radius); u <= std::min(plane.width - 1, x + radius); ++u) {
                        sum += plane.at(u, v);
                        ++count;
                    }
                }
                ASSERT_NEAR(mean.at(x, y), sum / count, 1e-5) << "radius " << radius << " at " << x << ", " << y;
            }
        }
    }
}

// A flat plane has nothing to keep: a is 0 and b the value.
TEST(GuidedFilter, AFlatPlaneStaysFlat) {
    const FloatPlane flat(20, 10, 0.4F);
    const GuidedCoefficients c = guidedCoefficients(flat, flat, 4, 0.01F);
    for (std::size_t i = 0; i < flat.values.size(); ++i) {
        EXPECT_NEAR(c.a.values[i], 0.0F, 1e-5);
        EXPECT_NEAR(c.b.values[i], 0.4F, 1e-5);
    }
}

// Input: a step of 0.5 with texture of 0.01 on both sides, eps 0.01 (a root of 0.1). Beside the
// step, five times the root, the filter strays from it less than a third as far as a plain mean
// of the same window does; the texture, a tenth of the root, loses most of its variance.
TEST(GuidedFilter, StrongEdgesStayAndWeakTextureGoes) {
    FloatPlane plane(80, 40);
    std::mt19937 random(2);
    std::uniform_real_distribution<float> grain(-0.01F, 0.01F);
    for (int y = 0; y < plane.height; ++y) {
        for (int x = 0; x < plane.width; ++x) {
            plane.at(x, y) = (x < 40 ? 0.2F : 0.7F) + grain(random);
        }
    }
    const FloatPlane base = filtered(guidedCoefficients(plane, plane, 6, 0.01F), plane);
    const FloatPlane blurred = boxMean(plane, 6);
    for (const auto& [x, level] : {std::pair{38, 0.2F}, std::pair{41, 0.7F}}) {
        EXPECT_LT(std::abs(base.at(x, 20) - level), std::abs(blurred.at(x, 20) - level) / 3) << "at " << x;
    }

    FloatPlane left(30, 40);
    FloatPlane leftBase(30, 40);
    for (int y = 0; y < 40; ++y) {
        for (int x = 0; x < 30; ++x) {
            left.at(x, y) = plane.at(x, y);
            leftBase.at(x, y) = base.at(x, y);
        }
    }
    EXPECT_LT(variance(leftBase), variance(left) * 0.2);
}

// Coefficients from a plane reduced four times, read back for the full-size guide, come close
// to the full filter: the Fast Guided Filter's promise, on a smooth picture with an edge.
TEST(GuidedFilter, CoefficientsOfAReducedPlaneServeTheFullSize) {
    const int w = 160;
    const int h = 120;
    FloatPlane full(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            full.at(x, y) = 0.3F + 0.2F * std::sin(x * 0.05F) * std::cos(y * 0.07F) + (x > 90 ? 0.3F : 0.0F);
        }
    }
    FloatPlane reduced(w / 4, h / 4);
    for (int y = 0; y < reduced.height; ++y) {
        for (int x = 0; x < reduced.width; ++x) {
            float sum = 0;
            for (int v = 0; v < 4; ++v) {
                for (int u = 0; u < 4; ++u) {
                    sum += full.at(4 * x + u, 4 * y + v);
                }
            }
            reduced.at(x, y) = sum / 16;
        }
    }
    const FloatPlane exact = filtered(guidedCoefficients(full, full, 16, 0.005F), full);
    const FloatPlane fast = filtered(guidedCoefficients(reduced, reduced, 4, 0.005F), full);
    double squares = 0;
    for (std::size_t i = 0; i < exact.values.size(); ++i) {
        squares += std::pow(exact.values[i] - fast.values[i], 2);
    }
    EXPECT_LT(std::sqrt(squares / static_cast<double>(exact.values.size())), 0.01);
    EXPECT_NEAR(fast.at(92, 60), exact.at(92, 60), 0.03) << "the edge stays where the full guide has it";
}

// The domain: 0 at black, 1 at white, a stop ln 2 / ln 101 wide above the floor, straight below
// it, rising past white, and black for negative light.
TEST(GuidedFilter, TheLogDomainHasAFloorAndStopsOfEqualWidth) {
    EXPECT_FLOAT_EQ(logDomain(0, 100), 0);
    EXPECT_FLOAT_EQ(logDomain(1, 100), 1);
    EXPECT_FLOAT_EQ(logDomain(-0.5F, 100), 0);
    EXPECT_GT(logDomain(2, 100), 1);
    const double stop = std::log(2.0) / std::log(101.0);
    EXPECT_NEAR(logDomain(0.5F, 100) - logDomain(0.25F, 100), stop, 0.01);
    EXPECT_NEAR(logDomain(0.0002F, 100) / logDomain(0.0001F, 100), 2.0, 0.02) << "straight near black";
}

// Haze filters another plane by the guide, the others the guide itself, which skips two means:
// both forms agree when the input is a copy of the guide, and an input independent of the guide
// is smoothed rather than given the guide's detail.
TEST(GuidedFilter, AnotherInputGivesWhatTheGuideItselfWould) {
    const FloatPlane guide = randomPlane(40, 30, 3);
    const FloatPlane copy = guide;
    const GuidedCoefficients self = guidedCoefficients(guide, guide, 3, 0.02F);
    const GuidedCoefficients other = guidedCoefficients(guide, copy, 3, 0.02F);
    for (std::size_t i = 0; i < guide.values.size(); ++i) {
        ASSERT_NEAR(self.a.values[i], other.a.values[i], 1e-5);
        ASSERT_NEAR(self.b.values[i], other.b.values[i], 1e-5);
    }
    const FloatPlane flat(40, 30, 0.5F);
    const GuidedCoefficients ofFlat = guidedCoefficients(guide, flat, 3, 0.02F);
    for (std::size_t i = 0; i < guide.values.size(); ++i) {
        ASSERT_NEAR(ofFlat.a.values[i], 0.0F, 1e-5);
        ASSERT_NEAR(ofFlat.b.values[i], 0.5F, 1e-5);
    }
}
