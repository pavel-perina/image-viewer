#pragma once

#include <QColor>
#include <QFont>
#include <QQuickPaintedItem>
#include <QString>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <vector>

#include "ui/viewer/graph_axis.h"

namespace iv {

// Draws a histogram: one filled shape for gray, three overlapping ones for RGB. Under it a table
// of grays, the values as stored over how they are shown, and the numbers of the axis, which are
// the file's own. It knows nothing about where the data comes from, so any view can bind its
// histogram here.
class HistogramView : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariant histogram READ histogram WRITE setHistogram NOTIFY histogramChanged)
    Q_PROPERTY(bool logScale READ logScale WRITE setLogScale NOTIFY displayChanged)
    // Spreads the values in use over the full width, for example 12-bit data in 16-bit samples.
    Q_PROPERTY(bool fitRange READ fitRange WRITE setFitRange NOTIFY displayChanged)
    // The values shown as black and as white, which Auto Contrast moves; for the lower strip.
    Q_PROPERTY(double displayLow READ displayLow WRITE setDisplayLow NOTIFY displayChanged)
    Q_PROPERTY(double displayHigh READ displayHigh WRITE setDisplayHigh NOTIFY displayChanged)
    // The size of the level it was measured on, which may be a reduced one.
    Q_PROPERTY(QString description READ description NOTIFY displayChanged)
    Q_PROPERTY(QFont labelFont READ labelFont WRITE setLabelFont NOTIFY labelsChanged)
    Q_PROPERTY(QColor labelColor READ labelColor WRITE setLabelColor NOTIFY labelsChanged)

public:
    explicit HistogramView(QQuickItem* parent = nullptr);
    ~HistogramView() override;

    QVariant histogram() const;
    void setHistogram(const QVariant& histogram);
    bool logScale() const;
    void setLogScale(bool enabled);
    bool fitRange() const;
    void setFitRange(bool enabled);
    double displayLow() const;
    void setDisplayLow(double value);
    double displayHigh() const;
    void setDisplayHigh(double value);
    QString description() const;
    QFont labelFont() const;
    void setLabelFont(const QFont& font);
    QColor labelColor() const;
    void setLabelColor(const QColor& color);

    void paint(QPainter* painter) override;

    // The numbers under the graph and where they stand, before those that would touch are left
    // out: the ends of what is shown, and round values between.
    std::vector<AxisLabel> axisLabels() const;
    // Where the bars end and the table of grays begins, and where that ends.
    double fieldBottom() const;
    double tableBottom() const;

signals:
    void histogramChanged();
    void displayChanged();
    void labelsChanged();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace iv
