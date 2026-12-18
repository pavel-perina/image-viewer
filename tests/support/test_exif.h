#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace iv::test {

// A complete APP1 payload: orientation 6, a Canon EOS 5D with a 50mm lens at 1/250 s, f/2.8,
// ISO 400, -2/3 EV, pattern metering, manual/cloudy white balance and software,
// taken 2024-05-01 12:30:00.
std::vector<std::uint8_t> exampleExifBlock(bool littleEndian);

// A little-endian APP1 payload without LensModel, whose Panasonic maker note names the lens.
std::vector<std::uint8_t> panasonicExifBlock(std::string_view lens);

// A little-endian APP1 payload with only a description, if not empty, and a density of so many
// pixels per unit (2 inch, 3 centimetre, 1 none), if not 0.
std::vector<std::uint8_t> densityExifBlock(double perUnit, int unit, std::string_view description);

}  // namespace iv::test
