#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/model/image_source.h"

namespace iv {

// One line of text about an image, ready to display.
struct DetailRow {
    std::string section;
    std::string label;
    std::string value;
    std::string link;  // a web address the value opens, if any
    bool reduced = false;  // a size smaller than the photo's, as only a preview is shown
};

std::vector<DetailRow> describeImage(const SubimageInfo& subimage);

// A web page for a position in degrees, south and west negative. GeoHack, which Wikipedia uses
// for its coordinates, lists many map services for it to choose from, such as OpenStreetMap,
// Mapy.com, Google Maps and topographic maps.
std::string mapLink(double latitude, double longitude);
// A position as people read it, "49.19500° N, 16.60800° E": five decimals are about a
// metre, finer than a camera's GPS.
std::string coordinatesText(double latitude, double longitude);

// One compact line of each, for where there is no room for the rows above: "400x300 0.12MP 24bit
// PNG", and "50mm 1/60s f/4 ISO-500 EV -0.33", which is empty without any of these.
std::string imageSummary(const SubimageInfo& subimage);
std::string cameraSummary(const ExifData& exif);

// "780 B", "12 kB", "1.5 MB"; decimal units, as file managers show them.
std::string shortDataSize(std::uint64_t bytes);

// "4:2:0" from the sampling factors of the luma and chroma components.
std::string chromaSubsamplingName(int lumaH, int lumaV, int chromaH, int chromaV);

}  // namespace iv
