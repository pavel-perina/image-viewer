#pragma once

#include <QVariantMap>

#include "core/model/canvas.h"

namespace iv {

// The frames as QML gives them: frames, a list of {width, colour} from the outer one, shadow and
// transparent.
FrameLook frameLookFrom(const QVariantMap& map);

}  // namespace iv
