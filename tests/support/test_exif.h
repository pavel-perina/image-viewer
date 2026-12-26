#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace iv::test {

// A complete APP1 payload: orientation 6, a Canon EOS 5D with a 50mm lens at 1/250 s, f/2.8,
// ISO 400, -2/3 EV, pattern metering, manual/cloudy white balance and software,
// taken 2024-05-01 12:30:00.
std::vector<std::uint8_t> exampleExifBlock(bool littleEndian);

// The numbers of a Panasonic's look and white balance, as its maker note holds them.
struct PanasonicLook {
    std::uint16_t filmMode = 0;
    std::uint16_t photoStyle = 0;
    std::uint16_t filter = 0;
    std::string_view custom = {};  // the name of a style of the user's own
    std::string_view lut = {};
    std::uint8_t lutOpacity = 0;
    std::uint16_t whiteBalance = 0;
    std::uint16_t kelvin = 0;
    std::string_view version = "0162";  // of the maker note, four digits
};

// A little-endian APP1 payload without LensModel, whose Panasonic maker note names the lens and look.
std::vector<std::uint8_t> panasonicExifBlock(std::string_view lens, PanasonicLook look = {});

// An APP1 payload whose Fujifilm maker note gives the film mode and the saturation, each left out
// when below zero.
std::vector<std::uint8_t> fujiExifBlock(bool littleEndian, int filmMode, int saturation);

// A little-endian APP1 payload with only a description, if not empty, and a density of so many
// pixels per unit (2 inch, 3 centimetre, 1 none), if not 0.
std::vector<std::uint8_t> densityExifBlock(double perUnit, int unit, std::string_view description);

}  // namespace iv::test
