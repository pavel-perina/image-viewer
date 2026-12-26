#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>

#include "core/model/image_source.h"

namespace iv {

// Decodes the full picture, in the format of the subimage. Called at most once successfully.
using WholeImageDecoder = std::function<Result<ImageBuffer>(const std::stop_token&)>;

// A source for formats that cannot be entered at a tile or scaled while decoding. It holds
// one level, decodes it when first needed, and serves tiles as views of the result.
std::shared_ptr<ImageSource> makeWholeImageSource(SubimageInfo info, Size size, WholeImageDecoder decoder);

// Refuses sizes the machine has no room for (util/memory_limits.h), rather than swap or risk the
// OOM killer.
bool fitsInMemoryLimit(Size size, PixelFormat format);

// The error for a size refused, one of those isTooLarge() knows, with the memory it would take
// and the memory there is for it.
std::string tooLargeError(Size size, PixelFormat format);

}  // namespace iv
