#pragma once

#include <QQuickPaintedItem>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace iv {

// Draws the graph of exposure and tone: its curve on axes in stops, the input from -10 to +2
// EV across and the output up, with white as a line and what lies above it shaded as what will
// be clipped; behind the curve, the picture's tones before as a gray area and after as an
// outline, along the same axis, so that one sees where the tones went. A dark field like
// HistogramView's, over any theme. It knows nothing about pictures: it draws a ToneGraph.
class ToneGraphView : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariant graph READ graph WRITE setGraph NOTIFY graphChanged)

public:
    explicit ToneGraphView(QQuickItem* parent = nullptr);
    ~ToneGraphView() override;

    QVariant graph() const;
    void setGraph(const QVariant& graph);

    void paint(QPainter* painter) override;

    // Where a tone in stops is drawn, across and up, in the item's coordinates; for tests.
    Q_INVOKABLE double xOf(double stops) const;
    Q_INVOKABLE double yOf(double stops) const;

signals:
    void graphChanged();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace iv
