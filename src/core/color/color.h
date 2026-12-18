#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/model/geometry.h"
#include "core/model/image_buffer.h"

namespace iv {

struct SubimageInfo;

using IccBytes = std::vector<std::uint8_t>;

struct Chromaticity {
    double x = 0;
    double y = 0;
};

struct RgbPrimaries {
    Chromaticity red, green, blue, white;
};

inline constexpr RgbPrimaries kSrgbPrimaries{{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}, {0.3127, 0.3290}};
inline constexpr RgbPrimaries kAdobeRgbPrimaries{{0.64, 0.33}, {0.21, 0.71}, {0.15, 0.06}, {0.3127, 0.3290}};

// From linear RGB of those primaries to XYZ, white at Y = 1.
Matrix3 rgbToXyz(const RgbPrimaries& primaries);

// The same from an RGB matrix-shaper profile, as most are, referred to D65 like the above: ICC
// keeps the colorants adapted to D50, which is undone by the profile's own adaptation matrix,
// or by Bradford's from D50 to D65 for a profile without one. So an sRGB profile gives what
// sRGB's primaries give. Empty for a profile of another kind, or one that cannot be read.
std::optional<Matrix3> profileRgbToXyz(std::span<const std::uint8_t> profile);

// Chromatic adaptation of XYZ from one white to another by the Bradford matrix, as ICC
// profiles and Little CMS use.
Matrix3 bradfordAdaptation(const std::array<double, 3>& fromWhite, const std::array<double, 3>& toWhite);

// A gamma of 0 selects the sRGB curve. Empty if the values cannot make a profile.
IccBytes makeRgbProfile(const std::string& name, const RgbPrimaries& primaries, double gamma);

IccBytes adobeRgbProfile();

// A profile for the code points of H.273, which AVIF and PNG use instead of a profile. Empty
// when they mean sRGB, or for what a profile cannot express such as HDR transfer curves.
IccBytes profileFromCicp(int primaries, int transfer);

// A profile for the gAMA and cHRM values of a PNG; primaries may be null. Empty when they
// amount to sRGB, which is what encoders usually mean by a gamma of 1/2.2.
IccBytes profileFromPngGamma(double fileGamma, const RgbPrimaries* primaries);

// The name a profile gives itself. Empty if it cannot be read or has none.
std::string iccDescription(std::span<const std::uint8_t> profile);

// Why a profile cannot describe a display. Empty if it can.
std::string displayProfileProblem(std::span<const std::uint8_t> profile);

// What images are shown on.
struct ColorTarget {
    bool enabled = true;
    std::shared_ptr<const IccBytes> displayProfile;  // null for sRGB
};

struct LinearPath;

// Converts the pixels of a subimage for a display. Safe to use from several threads.
class ColorTransform {
public:
    ColorTransform(void* eightBit, void* direct, void* wide, void* floating, std::shared_ptr<const LinearPath> linear,
                   PixelFormat format);
    ~ColorTransform();
    ColorTransform(const ColorTransform&) = delete;
    ColorTransform& operator=(const ColorTransform&) = delete;

    // Takes either the subimage's own format, or Bgrx8 with its colours in the same encoding.
    // Returns Bgrx8.
    ImageBuffer apply(const ImageBuffer& source) const;
    // Takes Rgba16 with the colours in the subimage's encoding, as toDisplayWide makes it, and
    // returns Rgba16 for the display. The same buffer back for 8-bit subimages, which have none.
    ImageBuffer applyWide(const ImageBuffer& source) const;
    // Whether applyFloat can convert: only from one RGB matrix-shaper profile to another, whose
    // curves and matrices continue past black and white. A profile of tables may clip.
    bool appliesToFloats() const { return m_floating != nullptr; }
    // Takes Rgba32F with the colours in the subimage's encoding, 0 to 1 and beyond, and returns
    // Rgba32F for the display without clipping. The same buffer back when it cannot.
    ImageBuffer applyFloat(const ImageBuffer& source) const;
    // What applyFloat and decoding by the sRGB curve give together, in place on a row of Rgba32F,
    // by the profiles' curves as tables and their matrices as one: many times faster, for the
    // preview's tiles. Leaves the row alone where appliesToFloats is false.
    void linearizeRow(float* rgba, int width) const;

private:
    void* m_eightBit;
    void* m_direct;
    void* m_wide;
    void* m_floating;
    std::shared_ptr<const LinearPath> m_linear;
    PixelFormat m_format;
};

// Null when nothing needs converting, which is the usual case and costs nothing: colour
// management is off, the pixels are not colours as such, or source and display match. Files
// without a profile, or with one that is damaged or unusable for their pixels, count as sRGB.
// Results are cached, since a folder tends to use one or two profiles throughout.
std::shared_ptr<const ColorTransform> displayTransform(const SubimageInfo& subimage, const ColorTarget& target);

}  // namespace iv
