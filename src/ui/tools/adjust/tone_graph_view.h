#pragma once

#include <QColor>
#include <QFont>
#include <QQuickPaintedItem>
#include <QString>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace iv {

// Draws the graph of exposure and tone: its curve on axes in stops, the input from -10 to +2
// EV across, white marked, and the output up to white, where the curve runs flat from where it
// is clipped; behind the curve, the picture's tones before as a gray area and after as an
// outline, along the same axis, so that one sees where the tones went. Under them the same as a
// table of grays, in over out, and the numbers of the input in stops. A dark field like
// HistogramView's, over any theme. It knows nothing about pictures: it draws a ToneGraph.
class ToneGraphView : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariant graph READ graph WRITE setGraph NOTIFY graphChanged)
    // A zone to show where it acts, as its slider is pointed at: "whites", "highlights",
    // "midtones", "shadows" or "blacks"; empty for none.
    Q_PROPERTY(QString zone READ zone WRITE setZone NOTIFY zoneChanged)
    // The numbers under the graph, on the panel.
    Q_PROPERTY(QFont labelFont READ labelFont WRITE setLabelFont NOTIFY labelsChanged)
    Q_PROPERTY(QColor labelColor READ labelColor WRITE setLabelColor NOTIFY labelsChanged)

public:
    explicit ToneGraphView(QQuickItem* parent = nullptr);
    ~ToneGraphView() override;

    QVariant graph() const;
    void setGraph(const QVariant& graph);
    QString zone() const;
    void setZone(const QString& zone);
    QFont labelFont() const;
    void setLabelFont(const QFont& font);
    QColor labelColor() const;
    void setLabelColor(const QColor& color);

    void paint(QPainter* painter) override;

    // Where a tone in stops is drawn, across and up, in the item's coordinates; for tests.
    Q_INVOKABLE double xOf(double stops) const;
    Q_INVOKABLE double yOf(double stops) const;
    // Where the graph ends and the table of grays begins, and where that ends.
    double fieldBottom() const;
    double tableBottom() const;

signals:
    void graphChanged();
    void zoneChanged();
    void labelsChanged();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace iv
