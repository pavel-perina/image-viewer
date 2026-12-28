#include "core/edit/guided_filter.h"

#include <algorithm>
#include <cmath>

#include "core/model/bands.h"

namespace iv {

float logDomain(float linear, float k) {
    return std::log1p(k * std::max(linear, 0.0F)) / std::log1p(k);
}

namespace {

// The box mean of plane into result, which may be the plane itself, through scratch of the same
// size, so that the filter below touches few new pages: on a plane of megapixels, fresh memory
// costs more than the sums.
void boxMeanInto(const FloatPlane& plane, int radius, FloatPlane& scratch, FloatPlane& result) {
    const int w = plane.width;
    const int h = plane.height;
    if (w == 0 || h == 0) {
        return;
    }
    radius = std::max(radius, 0);
    const auto stride = static_cast<std::size_t>(w);
    // Down the columns first, a band of columns to a thread and all of its row at once, so the
    // compiler can vectorise across x; in doubles, as long running sums of floats drift.
    FloatPlane& vertical = scratch;
    inBands(w, h, [&](int first, int end) {
        const auto count = static_cast<std::size_t>(end - first);
        std::vector<double> sums(count, 0.0);
        const auto add = [&](int y, double sign) {
            const float* in = plane.values.data() + static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(first);
            for (std::size_t x = 0; x < count; ++x) {
                sums[x] += sign * in[x];
            }
        };
        for (int y = 0; y < std::min(radius, h - 1) + 1; ++y) {
            add(y, 1);
        }
        for (int y = 0; y < h; ++y) {
            const double scale = 1.0 / (std::min(h - 1, y + radius) - std::max(0, y - radius) + 1);
            float* out = vertical.values.data() + static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(first);
            for (std::size_t x = 0; x < count; ++x) {
                out[x] = static_cast<float>(sums[x] * scale);
            }
            if (y + radius + 1 < h) {
                add(y + radius + 1, 1);
            }
            if (y - radius >= 0) {
                add(y - radius, -1);
            }
        }
    });
    // Then along each row, a band of rows to a thread.
    inBands(h, w, [&](int first, int end) {
        for (int y = first; y < end; ++y) {
            const float* in = vertical.values.data() + static_cast<std::size_t>(y) * stride;
            float* out = result.values.data() + static_cast<std::size_t>(y) * stride;
            double sum = 0;
            for (int x = 0; x < std::min(radius, w - 1) + 1; ++x) {
                sum += in[x];
            }
            for (int x = 0; x < w; ++x) {
                out[x] = static_cast<float>(sum / (std::min(w - 1, x + radius) - std::max(0, x - radius) + 1));
                if (x + radius + 1 < w) {
                    sum += in[x + radius + 1];
                }
                if (x - radius >= 0) {
                    sum -= in[x - radius];
                }
            }
        }
    });
}

}  // namespace

FloatPlane boxMean(const FloatPlane& plane, int radius) {
    FloatPlane scratch(plane.width, plane.height);
    FloatPlane result(plane.width, plane.height);
    boxMeanInto(plane, radius, scratch, result);
    return result;
}

GuidedCoefficients guidedCoefficients(const FloatPlane& guide, const FloatPlane& input, int radius, float eps) {
    const int w = guide.width;
    const int h = guide.height;
    const std::size_t n = guide.values.size();
    // Guided by itself, as Clarity and Local tone are, the input's means are the guide's.
    const bool self = &guide == &input;
    FloatPlane scratch(w, h);
    FloatPlane meanGuide(w, h);
    boxMeanInto(guide, radius, scratch, meanGuide);
    FloatPlane meanInput;
    if (!self) {
        meanInput = FloatPlane(w, h);
        boxMeanInto(input, radius, scratch, meanInput);
    }
    // The means of the guide squared and of guide times input, the planes reused for a and b.
    GuidedCoefficients c{FloatPlane(w, h), FloatPlane(w, h)};
    for (std::size_t i = 0; i < n; ++i) {
        c.a.values[i] = guide.values[i] * guide.values[i];
    }
    boxMeanInto(c.a, radius, scratch, c.a);
    if (!self) {
        for (std::size_t i = 0; i < n; ++i) {
            c.b.values[i] = guide.values[i] * input.values[i];
        }
        boxMeanInto(c.b, radius, scratch, c.b);
    }
    const FloatPlane& meanIn = self ? meanGuide : meanInput;
    for (std::size_t i = 0; i < n; ++i) {
        const float mean = meanGuide.values[i];
        const float variance = std::max(c.a.values[i] - mean * mean, 0.0F);
        const float covariance = self ? variance : c.b.values[i] - mean * meanIn.values[i];
        const float a = covariance / (variance + eps);
        c.a.values[i] = a;
        c.b.values[i] = meanIn.values[i] - a * mean;
    }
    // Every window that covers a place had its own line; the place takes their mean.
    boxMeanInto(c.a, radius, scratch, c.a);
    boxMeanInto(c.b, radius, scratch, c.b);
    return c;
}

GuidedCoefficients fittedCoefficients(const FloatPlane& plane, int radius, float eps, float fit) {
    const int w = plane.width;
    const int h = plane.height;
    const std::size_t n = plane.values.size();
    FloatPlane scratch(w, h);
    FloatPlane weights(w, h);  // the mean at first
    boxMeanInto(plane, radius, scratch, weights);
    GuidedCoefficients c{FloatPlane(w, h), FloatPlane(w, h)};
    for (std::size_t i = 0; i < n; ++i) {
        c.a.values[i] = plane.values[i] * plane.values[i];
    }
    boxMeanInto(c.a, radius, scratch, c.a);
    for (std::size_t i = 0; i < n; ++i) {
        const float mean = weights.values[i];
        const float variance = std::max(c.a.values[i] - mean * mean, 0.0F);
        const float a = variance / (variance + eps);
        const float error = (1 - a) * (1 - a) * variance;
        const float weight = fit * fit / ((error + fit) * (error + fit));
        c.a.values[i] = a * weight;
        c.b.values[i] = (1 - a) * mean * weight;
        weights.values[i] = weight;
    }
    boxMeanInto(c.a, radius, scratch, c.a);
    boxMeanInto(c.b, radius, scratch, c.b);
    boxMeanInto(weights, radius, scratch, weights);
    for (std::size_t i = 0; i < n; ++i) {
        const float weight = std::max(weights.values[i], 1e-9F);
        c.a.values[i] /= weight;
        c.b.values[i] /= weight;
    }
    return c;
}

float guidedBase(const GuidedCoefficients& coefficients, double x, double y, float guide) {
    const FloatPlane& a = coefficients.a;
    const int w = a.width;
    const int h = a.height;
    const double fx = std::clamp(x - 0.5, 0.0, static_cast<double>(w - 1));
    const double fy = std::clamp(y - 0.5, 0.0, static_cast<double>(h - 1));
    const int x0 = std::min(static_cast<int>(fx), std::max(w - 2, 0));
    const int y0 = std::min(static_cast<int>(fy), std::max(h - 2, 0));
    const int x1 = std::min(x0 + 1, w - 1);
    const int y1 = std::min(y0 + 1, h - 1);
    const auto tx = static_cast<float>(fx - x0);
    const auto ty = static_cast<float>(fy - y0);
    const auto bilinear = [&](const FloatPlane& p) {
        const float top = p.at(x0, y0) + (p.at(x1, y0) - p.at(x0, y0)) * tx;
        const float bottom = p.at(x0, y1) + (p.at(x1, y1) - p.at(x0, y1)) * tx;
        return top + (bottom - top) * ty;
    };
    return bilinear(coefficients.a) * guide + bilinear(coefficients.b);
}

}  // namespace iv
