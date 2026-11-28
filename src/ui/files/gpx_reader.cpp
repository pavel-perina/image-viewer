#include "ui/files/gpx_reader.h"

#include <QDateTime>
#include <QFile>
#include <QTimeZone>
#include <QXmlStreamReader>

namespace iv {

namespace {

bool gpxNamespace(QStringView uri) {
    return uri.isEmpty() || uri == QLatin1String("http://www.topografix.com/GPX/1/1") ||
           uri == QLatin1String("http://www.topografix.com/GPX/1/0");
}

std::optional<double> utcSeconds(const QString& text) {
    auto time = QDateTime::fromString(text.trimmed(), Qt::ISODateWithMs);
    if (!time.isValid()) {
        return {};
    }
    if (time.timeSpec() == Qt::LocalTime) {
        time.setTimeZone(QTimeZone::UTC);  // no zone given: GPX times are UTC
    }
    return time.toMSecsSinceEpoch() / 1000.0;
}

}  // namespace

Result<GpxPoints> readGpx(QIODevice& device) {
    QXmlStreamReader reader(&device);
    GpxPoints result;
    bool gpx = false;
    while (!reader.atEnd()) {
        if (reader.readNext() != QXmlStreamReader::StartElement) {
            continue;
        }
        if (!gpx) {
            if (reader.name() != QLatin1String("gpx") || !gpxNamespace(reader.namespaceUri())) {
                return std::unexpected("not a GPX file");
            }
            gpx = true;
            continue;
        }
        if (!gpxNamespace(reader.namespaceUri()) || reader.name() != QLatin1String("trkpt")) {
            // Descend into tracks and segments; skip everything else whole, extensions too.
            if (!gpxNamespace(reader.namespaceUri()) ||
                (reader.name() != QLatin1String("trk") && reader.name() != QLatin1String("trkseg"))) {
                reader.skipCurrentElement();
            }
            continue;
        }
        bool latitudeOk = false;
        bool longitudeOk = false;
        TrackPoint point;
        point.latitude = reader.attributes().value(QLatin1String("lat")).toDouble(&latitudeOk);
        point.longitude = reader.attributes().value(QLatin1String("lon")).toDouble(&longitudeOk);
        std::optional<double> time;
        while (reader.readNextStartElement()) {
            if (gpxNamespace(reader.namespaceUri()) && reader.name() == QLatin1String("ele")) {
                bool ok = false;
                const double elevation = reader.readElementText().toDouble(&ok);
                if (ok) {
                    point.elevation = elevation;
                }
            } else if (gpxNamespace(reader.namespaceUri()) && reader.name() == QLatin1String("time")) {
                time = utcSeconds(reader.readElementText());
            } else {
                reader.skipCurrentElement();
            }
        }
        if (!latitudeOk || !longitudeOk) {
            continue;
        }
        if (time) {
            point.time = *time;
            result.points.push_back(point);
        } else {
            ++result.untimed;
        }
    }
    if (reader.hasError()) {
        return std::unexpected(QStringLiteral("line %1: %2").arg(reader.lineNumber()).arg(reader.errorString()).toStdString());
    }
    if (!gpx) {
        return std::unexpected("not a GPX file");
    }
    return result;
}

Result<GpxPoints> readGpxFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(file.errorString().toStdString());
    }
    return readGpx(file);
}

}  // namespace iv
