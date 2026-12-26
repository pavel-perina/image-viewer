// How large a picture may be for the memory of the machine (core/util/memory_limits.h). The
// pictures are made up and small, with limits lowered to match, so nothing here takes memory
// or depends on the machine. The truth is the rule: half of the memory for one picture, 3/8 for
// its pixels and 1/8 for the reduced sizes made from them.

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/formats/jpeg_source.h"
#include "core/formats/legacy/netpbm_source.h"
#include "core/model/overview_source.h"
#include "core/model/whole_image_source.h"
#include "core/util/memory_limits.h"
#include "test_jpeg.h"

using namespace iv;
using namespace iv::test;

namespace {

constexpr std::uint64_t kMiB = 1024 * 1024;
constexpr std::uint64_t kGiB = 1024 * kMiB;

// Limits for one test, put back after it.
class LimitsFor {
public:
    explicit LimitsFor(MemoryLimits limits) : m_before(memoryLimits()) { setMemoryLimits(limits); }
    ~LimitsFor() { setMemoryLimits(m_before); }
    LimitsFor(const LimitsFor&) = delete;
    LimitsFor& operator=(const LimitsFor&) = delete;

private:
    MemoryLimits m_before;
};

// Only the header of a colour PPM, so a picture that is let in fails later, at its pixels.
std::vector<std::uint8_t> ppmHeader(int width, int height) {
    const std::string header = "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
    return {header.begin(), header.end()};
}

}  // namespace

// Why: a fixed limit made a machine with 8 GB swap and refused pictures one with 64 GB could
// hold. Input: amounts of memory. The truth: the rule above, and the old fixed limits where
// the system does not tell its memory.
TEST(MemoryLimits, FollowTheMemoryOfTheMachine) {
    EXPECT_EQ(memoryLimitsFor(8 * kGiB), (MemoryLimits{3 * kGiB, 1 * kGiB}));
    EXPECT_EQ(memoryLimitsFor(16 * kGiB), (MemoryLimits{6 * kGiB, 2 * kGiB}));
    EXPECT_EQ(memoryLimitsFor(64 * kGiB), (MemoryLimits{24 * kGiB, 8 * kGiB}));
    EXPECT_EQ(memoryLimitsFor(0), (MemoryLimits{8 * kGiB, 2 * kGiB}));
}

// Why: the limit is worth nothing if the system's answer is not read. The truth: any machine
// that runs this has more than 256 MiB, and less than 1 PiB.
TEST(MemoryLimits, OfThisMachineAreSensible) {
    EXPECT_GT(memoryLimits().decoded, 96 * kMiB);
    EXPECT_LT(memoryLimits().decoded, 384 * 1024 * kGiB);
    EXPECT_EQ(memoryLimits().decoded, 3 * memoryLimits().overviews);
}

// Why: a picture must be refused by its header, before anything is allocated, and the user told
// why. Input: headers of 512 x 512, just 1 MiB as decoded, and one row more, under a limit of
// 1 MiB. The truth: the first opens; the second is refused with the memory it needs.
TEST(MemoryLimits, APictureOverTheLimitIsRefusedByItsHeader) {
    const LimitsFor limits({1 * kMiB, 1 * kMiB});
    EXPECT_TRUE(openNetpbmSource(ppmHeader(512, 512)));
    const auto refused = openNetpbmSource(ppmHeader(512, 513));
    ASSERT_FALSE(refused);
    EXPECT_TRUE(isTooLarge(refused.error())) << refused.error();
}

// Why: the numbers are what tells the user whether another computer would open it. Input: the
// 30000 x 30000 picture that made a machine with 8 GB swap, and that machine's limit. The truth:
// 3.6 GB of pixels against 3/8 of 8 GiB; and no numbers where the size fits and is not the reason.
TEST(MemoryLimits, TheErrorTellsTheMemoryNeededAndTheMemoryThereIs) {
    const LimitsFor limits(memoryLimitsFor(8 * kGiB));
    const Size size{30000, 30000};
    EXPECT_FALSE(fitsInMemoryLimit(size, PixelFormat::Bgrx8));
    EXPECT_EQ(tooLargeError(size, PixelFormat::Bgrx8),
              "image is too large: it needs 3.6 GB of memory, and this computer can spare 3.2 GB for one image");
    EXPECT_EQ(tooLargeError({10, 10}, PixelFormat::Bgrx8), kTooLargeError);
}

// Why: the bytes of the largest size a header can claim do not fit in 64 bits, and came round to
// a small number that was let in. The truth: refused.
TEST(MemoryLimits, SizesWhoseBytesOverflowAreRefused) {
    EXPECT_FALSE(fitsInMemoryLimit({1 << 30, 1 << 30}, PixelFormat::Rgba32F));
}

// Why: a JPEG can be decoded at reduced sizes, so one too large for the machine still opens.
// Input: 800 x 600, 1.9 MB as decoded, under a limit of 1 MiB. The truth: libjpeg's half size
// and the smaller ones are there, the half can be read, and the full size is refused.
TEST(MemoryLimits, AJpegOverTheLimitOpensAtReducedSizes) {
    const LimitsFor limits({1 * kMiB, 1 * kMiB});
    JpegOptions options;
    options.width = 800;
    options.height = 600;
    const auto source = openJpegSource(encodeJpeg(options));
    ASSERT_TRUE(source) << source.error();
    const auto& levels = (*source)->subimages()[0].levels;
    ASSERT_EQ(levels.size(), 4u);
    EXPECT_EQ(levels[1].size, (Size{400, 300}));
    EXPECT_FALSE((*source)->readTile({0, 0, 0, 0}, {}));
    const auto half = (*source)->readTile({.subimage = 0, .level = 1, .col = 0, .row = 0}, {});
    ASSERT_TRUE(half) << half.error();
    EXPECT_EQ(half->size(), (Size{400, 300}));
}

// Why: the reduced sizes take memory of their own, a third of the picture's. Input: a gray
// picture of 4096 x 4096, whose halves take 4 and 1 MiB, under limits of 8 and 2 MiB. The truth:
// with room for both it gets both, and with less only the smaller.
TEST(MemoryLimits, ReducedSizesKeepToTheirShare) {
    const auto levelsUnder = [](std::uint64_t overviews) {
        const LimitsFor limits({64 * kMiB, overviews});
        SubimageInfo info;
        info.format = PixelFormat::Gray8;
        const auto source = withOverviews(makeWholeImageSource(info, {4096, 4096}, nullptr));
        return source->subimages()[0].levels.size();
    };
    EXPECT_EQ(levelsUnder(8 * kMiB), 3u);
    EXPECT_EQ(levelsUnder(2 * kMiB), 2u);
}
