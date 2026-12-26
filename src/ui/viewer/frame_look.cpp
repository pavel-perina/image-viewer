#include "ui/viewer/frame_look.h"

#include <QColor>

#include <algorithm>
#include <cstdint>

namespace iv {

FrameLook frameLookFrom(const QVariantMap& map) {
    FrameLook look;
    const QVariantList frames = map.value(QStringLiteral("frames")).toList();
    for (qsizetype i = 0; i < std::min<qsizetype>(frames.size(), 3); ++i) {
        const QVariantMap frame = frames[i].toMap();
        const QColor colour = frame.value(QStringLiteral("colour")).value<QColor>().toRgb();
        look.frames[static_cast<std::size_t>(i)] = {
            std::max(0, frame.value(QStringLiteral("width")).toInt()),
            {static_cast<std::uint8_t>(colour.red()), static_cast<std::uint8_t>(colour.green()), static_cast<std::uint8_t>(colour.blue()), 255}};
    }
    look.shadow = std::max(0, map.value(QStringLiteral("shadow")).toInt());
    look.transparent = map.value(QStringLiteral("transparent")).toBool();
    return look;
}

}  // namespace iv
