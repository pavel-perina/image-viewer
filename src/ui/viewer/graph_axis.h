#pragma once

#include <QColor>
#include <QFont>
#include <QRectF>
#include <QString>

#include <functional>
#include <vector>

class QPainter;

namespace iv {

// What goes under a graph whose x axis is a tone, the same for each: a table of grays, and the
// numbers of the axis. It knows nothing of the graph or its units.

// Two strips that touch, the gray that goes in over the gray that comes out, so that every column
// is one row of a lookup table, and nothing changed looks like one plain gradient. The functions
// take a place across, from 0 to 1, and give a gray as encoded in sRGB, from 0 to 1.
constexpr double kGrayTableHeight = 12;
void paintGrayTable(QPainter* painter, const QRectF& area, const std::function<double(double)>& in,
                    const std::function<double(double)>& out);

// Where the table ends in an item `height` tall, for a line of numbers in `font` to fit under it.
double axisTableBottom(double height, const QFont& font);

struct AxisLabel {
    double x = 0;  // where it points, in the painter's coordinates
    QString text;
};

// Writes the labels centred under their places but kept within `area`, and leaves out one that
// would touch the one before it. The first and the last win over those between.
void paintAxisLabels(QPainter* painter, const QRectF& area, const std::vector<AxisLabel>& labels, const QFont& font,
                     const QColor& color);

}  // namespace iv
