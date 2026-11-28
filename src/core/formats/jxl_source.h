#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "core/model/image_source.h"

namespace iv {

bool isJxl(std::span<const std::uint8_t> header);
Result<std::shared_ptr<ImageSource>> openJxlSource(std::vector<std::uint8_t> bytes);

}  // namespace iv
