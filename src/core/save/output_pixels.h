#pragma once

#include "core/model/image_buffer.h"
#include "core/model/image_source.h"

namespace iv {

// What a save may change of the pixels on request, before they are written.

// The colours of a subimage's pixels in sRGB, through its profile, at the depth they have. What
// sRGB cannot show is clipped, except in floats converted by a matrix profile. Alpha stays. A
// gray picture with a profile becomes a colour one with gray pixels, which the writers store as
// gray. Without a profile, or with one of no use, the pixels are taken for sRGB and come back as
// they are; the profile no longer belongs with them either way.
ImageBuffer toSrgb(const ImageBuffer& pixels, const SubimageInfo& subimage);

// Eight bits for each channel, 0 to 1 of floats, dithered so that a smooth sky shows no steps. The
// same pixels always give the same result, a value that eight bits hold exactly stays exact, and
// gray stays gray. Alpha is rounded. Pictures of eight bits come back as they are.
ImageBuffer toEightBits(const ImageBuffer& pixels);

}  // namespace iv
