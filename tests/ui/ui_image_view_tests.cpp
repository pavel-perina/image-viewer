#include "ui_test_support.h"

#include <array>
#include <cmath>
#include <numbers>

#include <QPainter>

#include "core/color/color.h"
#include "core/color/oklab.h"
#include "core/model/overview_source.h"
#include "core/model/viewport.h"
#include "ui/viewer/graph_axis.h"

TEST(ImageView, RendersTheImageFittedAndCentred) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("quad.jpg"));
    JpegOptions options;
    options.width = 800;
    options.height = 800;
    options.pixel = [](int x, int y) {
        if (y < 400) {
            return x < 400 ? Rgb{220, 30, 30} : Rgb{30, 220, 30};
        }
        return x < 400 ? Rgb{30, 30, 220} : Rgb{230, 230, 30};
    };
    writeJpeg(path, options);

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    ASSERT_EQ(fixture.view->status(), ImageView::Status::Ready);
    EXPECT_EQ(fixture.view->imageWidth(), 800);
    EXPECT_DOUBLE_EQ(fixture.view->zoom(), 0.5);

    const QImage image = fixture.grab();
    expectColor(image, 100, 100, QColor(220, 30, 30));
    expectColor(image, 300, 100, QColor(30, 220, 30));
    expectColor(image, 100, 300, QColor(30, 30, 220));
    expectColor(image, 300, 300, QColor(230, 230, 30));
}

TEST(ImageView, AppliesExifOrientation) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rotated.jpg"));
    JpegOptions options;
    options.width = 800;
    options.height = 400;
    options.orientation = 6;  // rotate 90 degrees clockwise to display
    options.pixel = [](int x, int) { return x < 400 ? Rgb{220, 30, 30} : Rgb{30, 30, 220}; };
    writeJpeg(path, options);

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    EXPECT_EQ(fixture.view->imageWidth(), 400);
    EXPECT_EQ(fixture.view->imageHeight(), 800);

    // Stored left half (red) ends up on top after a clockwise quarter turn.
    const QImage image = fixture.grab();
    expectColor(image, 200, 100, QColor(220, 30, 30));
    expectColor(image, 200, 300, QColor(30, 30, 220));
}

TEST(ImageView, ActualSizeDrawsTheFullResolutionLevelAcrossTiles) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("large.jpg"));
    JpegOptions options;
    options.width = 4400;
    options.height = 4400;
    // The tile boundary at 2048 lies in the middle of the view at 100%.
    options.pixel = [](int x, int) { return x < 2048 ? Rgb{220, 30, 30} : Rgb{30, 30, 220}; };
    writeJpeg(path, options);

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    fixture.view->actualSize();
    EXPECT_DOUBLE_EQ(fixture.view->zoom(), 1.0);

    // At 100% and centred, view x=0 is image x=2000, so the boundary is at view x=48.
    const QImage image = fixture.grab();
    expectColor(image, 20, 200, QColor(220, 30, 30));
    expectColor(image, 100, 200, QColor(30, 30, 220));
}

TEST(ImageView, ShowsPagesAndResetsThemForTheNextImage) {
    QTemporaryDir dir;
    TiffImage red;
    red.width = 200;
    red.height = 200;
    red.pixel = [](int, int) { return Rgb{220, 30, 30}; };
    TiffImage blue = red;
    blue.width = 100;
    blue.pixel = [](int, int) { return Rgb{30, 30, 220}; };
    const QString multi = dir.filePath(QStringLiteral("multi.tif"));
    iv::test::writeTiff(QFileInfo(multi).filesystemFilePath(), {red, blue});
    const QString single = dir.filePath(QStringLiteral("single.jpg"));
    writeJpeg(single);

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(multi));
    ASSERT_EQ(fixture.view->status(), ImageView::Status::Ready);
    EXPECT_EQ(fixture.view->pageCount(), 2);
    EXPECT_EQ(fixture.view->page(), 0);
    EXPECT_EQ(fixture.view->imageWidth(), 200);

    fixture.view->setPage(1);
    ASSERT_TRUE(waitUntil([&] { return fixture.view->page() == 1; }));
    EXPECT_EQ(fixture.view->imageWidth(), 100);
    expectColor(fixture.grab(), 200, 200, QColor(30, 30, 220));

    // Pages that do not exist are ignored.
    fixture.view->setPage(5);
    fixture.view->setPage(-1);
    EXPECT_EQ(fixture.view->page(), 1);

    // Nothing about the previous file survives into the next one.
    ASSERT_TRUE(fixture.load(single));
    ASSERT_TRUE(waitUntil([&] { return fixture.view->status() == ImageView::Status::Ready; }));
    EXPECT_EQ(fixture.view->page(), 0);
    EXPECT_EQ(fixture.view->pageCount(), 1);
    EXPECT_EQ(fixture.view->imageWidth(), 64);

    ASSERT_TRUE(fixture.load(multi));
    ASSERT_TRUE(waitUntil([&] { return fixture.view->status() == ImageView::Status::Ready; }));
    EXPECT_EQ(fixture.view->page(), 0);
    EXPECT_EQ(fixture.view->imageWidth(), 200);
}

TEST(ImageView, SixteenBitGrayStretchesOnRequestAndContrastResetsPerImage) {
    QTemporaryDir dir;
    // A narrow range of 16-bit values, which would look black without stretching.
    TiffImage gray;
    gray.width = 200;
    gray.height = 200;
    gray.bits = 16;
    gray.samples = 1;
    gray.pixel = [](int x, int) { return x < 100 ? Rgb{2, 2, 2} : Rgb{4, 4, 4}; };
    const QString grayPath = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(grayPath).filesystemFilePath(), {gray});

    TiffImage photo = gray;
    photo.samples = 3;
    photo.pixel = [](int, int) { return Rgb{128, 128, 128}; };
    const QString photoPath = dir.filePath(QStringLiteral("photo.tif"));
    iv::test::writeTiff(QFileInfo(photoPath).filesystemFilePath(), {photo});

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(grayPath));
    EXPECT_TRUE(fixture.view->contrastAdjustable());
    EXPECT_FALSE(fixture.view->autoContrast());
    QImage image = fixture.grab();
    EXPECT_LT(image.pixelColor(250, 200).red(), 20);  // the true values are almost black

    fixture.view->setAutoContrast(true);
    EXPECT_TRUE(fixture.view->autoContrast());
    image = fixture.grab();
    EXPECT_LT(image.pixelColor(150, 200).red(), 40);   // bottom of the stretched range
    EXPECT_GT(image.pixelColor(250, 200).red(), 215);  // top of it

    // The manual choice belongs to that image and does not carry over.
    ASSERT_TRUE(fixture.load(photoPath));
    EXPECT_FALSE(fixture.view->autoContrast());
    ASSERT_TRUE(fixture.load(grayPath));
    EXPECT_FALSE(fixture.view->autoContrast());
}

// Why: a rendered scene came up dark, stretched to its lamp, and without its colours managed.
// Input: the same float picture, gray at 0.5 with a corner at 4, with an sRGB profile and
// without. The truth: with it, shown unstretched, 0.5 at its own level (gray 128); without it,
// stretched as before; and the button still turns it on for either.
TEST(ImageView, FloatColoursWithAProfileAreNotStretchedUnasked) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 400;
    image.height = 400;
    image.bits = 32;
    image.sampleFormat = 3;  // SAMPLEFORMAT_IEEEFP
    image.float32 = [](int x, int y, int) { return x < 100 && y < 100 ? 4.0F : 0.5F; };
    const QString plain = dir.filePath(QStringLiteral("plain.tif"));
    iv::test::writeTiff(QFileInfo(plain).filesystemFilePath(), {image});
    image.iccProfile = iv::makeRgbProfile("sRGB", iv::kSrgbPrimaries, 0);
    const QString managed = dir.filePath(QStringLiteral("managed.tif"));
    iv::test::writeTiff(QFileInfo(managed).filesystemFilePath(), {image});

    ViewFixture fixture;
    fixture.view->setLinearPreview(false);  // a view alone has nothing to encode linear tiles with
    ASSERT_TRUE(fixture.load(plain));
    EXPECT_TRUE(fixture.view->autoContrast());
    ASSERT_TRUE(fixture.load(managed));
    EXPECT_FALSE(fixture.view->autoContrast());
    EXPECT_NEAR(fixture.grab().pixelColor(250, 250).red(), 128, 2);
    fixture.view->setAutoContrast(true);
    EXPECT_TRUE(fixture.view->autoContrast());
}

TEST(ImageView, KeptAutoContrastCarriesOverToEveryImageWithMoreThanEightBits) {
    QTemporaryDir dir;
    TiffImage gray;
    gray.width = 100;
    gray.height = 100;
    gray.bits = 16;
    gray.samples = 1;
    gray.pixel = [](int x, int) { return x < 50 ? Rgb{2, 2, 2} : Rgb{4, 4, 4}; };
    const QString first = dir.filePath(QStringLiteral("first.tif"));
    const QString second = dir.filePath(QStringLiteral("second.tif"));
    iv::test::writeTiff(QFileInfo(first).filesystemFilePath(), {gray});
    iv::test::writeTiff(QFileInfo(second).filesystemFilePath(), {gray});
    const QString jpeg = dir.filePath(QStringLiteral("plain.jpg"));
    writeJpeg(jpeg);

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(first));
    ASSERT_FALSE(fixture.view->autoContrast());
    fixture.view->setKeepAutoContrast(true);
    EXPECT_TRUE(fixture.view->autoContrast()) << "on for the image shown too";
    ASSERT_TRUE(fixture.load(second));
    EXPECT_TRUE(fixture.view->autoContrast());
    ASSERT_TRUE(fixture.load(jpeg));
    EXPECT_FALSE(fixture.view->autoContrast()) << "8 bits are shown as they are";

    fixture.view->setKeepAutoContrast(false);
    ASSERT_TRUE(fixture.load(first));
    EXPECT_FALSE(fixture.view->autoContrast());
}

TEST(ImageView, EightBitImagesHaveNoContrastToAdjust) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("plain.jpg"));
    writeJpeg(path);
    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    EXPECT_FALSE(fixture.view->contrastAdjustable());
}

TEST(ImageView, DrawsAFlatLargeTiffThroughOverviewsAndRealTiles) {
    QTemporaryDir dir;
    TiffImage large;
    large.width = 5000;
    large.height = 5000;
    large.tileSize = 512;
    large.compression = 8;  // deflate
    large.pixel = [](int x, int) { return x < 2500 ? Rgb{220, 30, 30} : Rgb{30, 30, 220}; };
    const QString path = dir.filePath(QStringLiteral("flat.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {large});

    ViewFixture fixture;
    fixture.view->setSource(path);
    // Long, for sanitizers with other tests running beside.
    ASSERT_TRUE(waitUntil([&] { return fixture.view->status() != ImageView::Status::Loading; }, 90000));
    ASSERT_EQ(fixture.view->status(), ImageView::Status::Ready);
    QImage image = fixture.grab();
    expectColor(image, 100, 200, QColor(220, 30, 30));
    expectColor(image, 300, 200, QColor(30, 30, 220));

    // At 100% the view is centred on the colour boundary, using real tiles.
    fixture.view->actualSize();
    image = fixture.grab();
    expectColor(image, 100, 200, QColor(220, 30, 30));
    expectColor(image, 300, 200, QColor(30, 30, 220));
}

TEST(ImageView, DetailsFollowTheFileAndPage) {
    QTemporaryDir dir;
    TiffImage first;
    first.width = 100;
    TiffImage second;
    second.width = 50;
    second.bits = 16;
    const QString path = dir.filePath(QStringLiteral("two.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {first, second});

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    EXPECT_EQ(detail(*fixture.view, QStringLiteral("Name")), QStringLiteral("two.tif"));
    EXPECT_FALSE(detail(*fixture.view, QStringLiteral("Size")).isEmpty());
    EXPECT_FALSE(detail(*fixture.view, QStringLiteral("Modified")).isEmpty());
    EXPECT_EQ(detail(*fixture.view, QStringLiteral("Page")), QStringLiteral("1 of 2"));
    EXPECT_EQ(detail(*fixture.view, QStringLiteral("Bit depth")), QStringLiteral("8-bit"));

    fixture.view->setPage(1);
    ASSERT_TRUE(waitUntil([&] { return fixture.view->page() == 1; }));
    EXPECT_EQ(detail(*fixture.view, QStringLiteral("Page")), QStringLiteral("2 of 2"));
    EXPECT_EQ(detail(*fixture.view, QStringLiteral("Bit depth")), QStringLiteral("16-bit"));
    EXPECT_EQ(detail(*fixture.view, QStringLiteral("Name")), QStringLiteral("two.tif"));  // survives a page change

    fixture.view->setSource(dir.filePath(QStringLiteral("missing.tif")));
    ASSERT_TRUE(waitUntil([&] { return fixture.view->status() == ImageView::Status::Error; }));
    EXPECT_TRUE(fixture.view->details().isEmpty());
}

// Why: a RAW is shown by a preview that is often smaller than the photo, and the info panel tells so by
// colour. Input: the least of an RW2, a JPEG of 64 pixels and the borders of a sensor of 4000. Truth:
// the dimensions alone are marked, and nothing is for an ordinary JPEG.
TEST(ImageView, MarksTheSizeOfAReducedPreview) {
    const auto jpeg = encodeJpeg(JpegOptions{});
    std::vector<std::uint8_t> raw{'I', 'I', 0x55, 0, 8, 0, 0, 0, 3, 0};
    const auto entry = [&](std::uint32_t tag, std::uint32_t type, std::uint32_t count, std::uint32_t value) {
        for (const std::uint32_t word : {tag | type << 16, count, value}) {
            for (int shift = 0; shift < 32; shift += 8) {
                raw.push_back(static_cast<std::uint8_t>(word >> shift));
            }
        }
    };
    entry(6, 3, 1, 3000);
    entry(7, 3, 1, 4000);
    entry(0x2E, 7, static_cast<std::uint32_t>(jpeg.size()), 50);
    raw.resize(50);  // the end of the directory
    raw.insert(raw.end(), jpeg.begin(), jpeg.end());
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("p.rw2"));
    iv::test::writeFile(QFileInfo(path).filesystemFilePath(), raw);
    writeJpeg(dir.filePath(QStringLiteral("p.jpg")), JpegOptions{});

    ViewFixture fixture;
    const auto marked = [&] {
        QStringList labels;
        for (const QVariant& row : fixture.view->details()) {
            if (row.toMap().value(QStringLiteral("reduced")).toBool()) {
                labels << row.toMap().value(QStringLiteral("label")).toString();
            }
        }
        return labels.join(u' ').toStdString();
    };
    ASSERT_TRUE(fixture.load(path));
    EXPECT_EQ(detail(*fixture.view, QStringLiteral("Preview of")), QStringLiteral("4000 x 3000"));
    EXPECT_EQ(marked(), "Dimensions");
    ASSERT_TRUE(fixture.load(dir.filePath(QStringLiteral("p.jpg"))));
    EXPECT_EQ(marked(), "");
}

TEST(ImageView, TheLocationLinksToAMap) {
    QTemporaryDir dir;
    iv::test::JpegOptions options;
    options.exif = iv::test::exampleExifBlock(true);
    const QString path = dir.filePath(QStringLiteral("located.jpg"));
    iv::test::writeFile(QFileInfo(path).filesystemFilePath(), encodeJpeg(options));

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    QVariantMap coordinates;
    for (const QVariant& row : fixture.view->details()) {
        if (row.toMap().value(QStringLiteral("label")) == QStringLiteral("Coordinates")) {
            coordinates = row.toMap();
        }
    }
    EXPECT_EQ(coordinates.value(QStringLiteral("value")).toString(), QStringLiteral("49.19183° N, 16.60500° E"));
    EXPECT_EQ(coordinates.value(QStringLiteral("link")).toString(),
              QStringLiteral("https://geohack.toolforge.org/geohack.php?params=49.191833_N_16.605000_E"));
    EXPECT_FALSE(detail(*fixture.view, QStringLiteral("Altitude")).isEmpty());
}

TEST(ImageView, ComputesHistogramOnlyWhenEnabledAndFollowsThePage) {
    QTemporaryDir dir;
    TiffImage bright;
    bright.pixel = [](int, int) { return Rgb{200, 200, 200}; };
    TiffImage dark = bright;
    dark.pixel = [](int, int) { return Rgb{20, 20, 20}; };
    const QString path = dir.filePath(QStringLiteral("two.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {bright, dark});

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    QCoreApplication::processEvents();
    EXPECT_FALSE(histogramOf(*fixture.view));

    fixture.view->setHistogramEnabled(true);
    ASSERT_TRUE(waitUntil([&] { return bool(histogramOf(*fixture.view)); }));
    EXPECT_TRUE(histogramOf(*fixture.view)->gray);
    EXPECT_GT(histogramOf(*fixture.view)->channels[0][200], 0u);

    fixture.view->setPage(1);
    ASSERT_TRUE(waitUntil([&] {
        const auto histogram = histogramOf(*fixture.view);
        return histogram && histogram->channels[0][20] > 0;
    }));

    // A failed open leaves nothing behind.
    fixture.view->setSource(dir.filePath(QStringLiteral("missing.tif")));
    ASSERT_TRUE(waitUntil([&] { return fixture.view->status() == ImageView::Status::Error; }));
    EXPECT_FALSE(histogramOf(*fixture.view));
}

TEST(ImageView, ChangingContrastDoesNotLoseAPendingHistogram) {
    QTemporaryDir dir;
    TiffImage gray;
    gray.bits = 16;
    gray.samples = 1;
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {gray});

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    fixture.view->setHistogramEnabled(true);
    fixture.view->setAutoContrast(false);  // cancels the work queue group
    ASSERT_TRUE(waitUntil([&] { return bool(histogramOf(*fixture.view)); }));
}

// Why: the info panel's lower strip needs what is shown as black and as white. Input: a 16-bit
// gray picture that uses little of its range. The truth: the format's range without Auto
// Contrast, and a narrower one inside it with it, told by a signal.
TEST(ImageView, SaysWhichValuesAreShownAsBlackAndWhite) {
    QTemporaryDir dir;
    TiffImage gray;
    gray.bits = 16;
    gray.samples = 1;
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {gray});

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    fixture.view->setAutoContrast(false);
    EXPECT_EQ(fixture.view->displayLow(), 0);
    EXPECT_EQ(fixture.view->displayHigh(), 65535);
    QSignalSpy changed(fixture.view, &ImageView::pageChanged);
    fixture.view->setAutoContrast(true);
    EXPECT_GT(changed.count(), 0);
    EXPECT_LT(fixture.view->displayHigh() - fixture.view->displayLow(), 65535);
}

TEST(HistogramView, DrawsGrayAndRgbDifferently) {
    auto gray = emptyHistogram(256, true);
    gray->channels[0][100] = 50;
    const QImage grayImage = drawHistogram(gray);
    const QColor grayBar = grayImage.pixelColor(100, 99);
    EXPECT_EQ(grayBar.red(), grayBar.green());
    EXPECT_EQ(grayBar.green(), grayBar.blue());
    EXPECT_EQ(barHeight(grayImage, 100), 100);
    EXPECT_EQ(barHeight(grayImage, 50), 0);

    auto rgb = emptyHistogram(256, false);
    rgb->channels[0][50] = 50;
    rgb->channels[1][100] = 50;
    rgb->channels[2][150] = 50;
    const QImage rgbImage = drawHistogram(rgb);
    EXPECT_GT(rgbImage.pixelColor(50, 99).red(), rgbImage.pixelColor(50, 99).green() + 100);
    EXPECT_GT(rgbImage.pixelColor(100, 99).green(), rgbImage.pixelColor(100, 99).red() + 100);
    EXPECT_GT(rgbImage.pixelColor(150, 99).blue(), rgbImage.pixelColor(150, 99).red() + 100);
}

// Why: the colours tell the channels apart, and the first blue looked purple, though its red and green were equal.
// Input: a histogram with one bin, for each set of channels. The truth, in Oklab: every set has the hue of its pure
// colour within 5 degrees, the channels are equally light and the overlaps lighter, no two sets look alike,
// and all three channels make a neutral gray, as a gray histogram does.
TEST(HistogramView, ColoursLookLikeTheirChannels) {
    const auto labOf = [](const QColor& color) {
        return iv::linearToOklab(iv::srgbDecode(color.redF()), iv::srgbDecode(color.greenF()), iv::srgbDecode(color.blueF()));
    };
    const auto drawn = [](int channels) {
        auto histogram = emptyHistogram(256, false);
        for (int c = 0; c < 3; ++c) {
            if (channels & (1 << c)) {
                histogram->channels[static_cast<std::size_t>(c)][100] = 50;
            }
        }
        return drawHistogram(histogram).pixelColor(100, 99);
    };
    std::array<QColor, 8> colours;
    for (int channels = 1; channels < 8; ++channels) {
        colours[static_cast<std::size_t>(channels)] = drawn(channels);
    }
    const auto labOfSet = [&](int channels) { return labOf(colours[static_cast<std::size_t>(channels)]); };
    const double light = labOfSet(1).L;
    for (int channels = 1; channels < 7; ++channels) {
        const auto lab = labOfSet(channels);
        const auto pure = labOf(QColor(channels & 1 ? 255 : 0, channels & 2 ? 255 : 0, channels & 4 ? 255 : 0));
        const double turn = std::remainder(std::atan2(lab.b, lab.a) - std::atan2(pure.b, pure.a), 2 * std::numbers::pi);
        EXPECT_NEAR(turn * 180 / std::numbers::pi, 0, 5) << "channels " << channels;
        if (channels == 1 || channels == 2 || channels == 4) {
            EXPECT_NEAR(lab.L, light, 0.03) << "channels " << channels;
        } else {
            EXPECT_GT(lab.L, light + 0.1) << "channels " << channels;
        }
        for (int other = channels + 1; other < 8; ++other) {
            const auto second = labOfSet(other);
            EXPECT_GT(std::hypot(lab.L - second.L, lab.a - second.a, lab.b - second.b), 0.1) << channels << " and " << other;
        }
    }

    const QColor all = colours[7];
    EXPECT_EQ(all.red(), all.green());
    EXPECT_EQ(all.green(), all.blue());
    auto gray = emptyHistogram(256, true);
    gray->channels[0][100] = 50;
    EXPECT_EQ(drawHistogram(gray).pixelColor(100, 99), all);
}

TEST(HistogramView, SixteenBitBinsAreCombinedIntoColumns) {
    auto histogram = emptyHistogram(65536, true);
    // 256 columns of 256 bins each: these all land in column 128.
    histogram->channels[0][32768] = 10;
    histogram->channels[0][32900] = 10;
    histogram->channels[0][1000] = 10;  // column 3, half as tall
    const QImage image = drawHistogram(histogram);
    EXPECT_EQ(barHeight(image, 128), 100);
    EXPECT_EQ(barHeight(image, 3), 50);
}

TEST(HistogramView, LogScaleLiftsSmallCounts) {
    auto histogram = emptyHistogram(256, true);
    histogram->channels[0][100] = 100000;
    histogram->channels[0][150] = 100;
    EXPECT_LT(barHeight(drawHistogram(histogram, false), 150), 3);
    EXPECT_GT(barHeight(drawHistogram(histogram, true), 150), 30);
}

TEST(HistogramView, AClippedEndDoesNotFlattenALinearScale) {
    auto histogram = emptyHistogram(256, true);
    histogram->channels[0][0] = 1000000;
    histogram->channels[0][100] = 100;
    const QImage image = drawHistogram(histogram);
    EXPECT_EQ(barHeight(image, 100), 100);
    EXPECT_EQ(barHeight(image, 0), 100);  // cut off at the top
}

TEST(HistogramView, FitRangeSpreadsTheValuesInUse) {
    auto histogram = emptyHistogram(65536, true);
    histogram->measuredSize = {10, 10};
    histogram->channels[0][1000] = 10;
    histogram->channels[0][4000] = 10;  // like 12-bit data in 16-bit samples

    iv::HistogramView view;
    view.setHistogram(QVariant::fromValue(std::shared_ptr<const iv::Histogram>(histogram)));
    EXPECT_EQ(view.axisLabels().front().text, QStringLiteral("0"));
    EXPECT_EQ(view.axisLabels().back().text, QStringLiteral("65535"));
    view.setFitRange(true);
    EXPECT_EQ(view.axisLabels().front().text, QStringLiteral("1000"));
    EXPECT_EQ(view.axisLabels().back().text, QStringLiteral("4000"));
    EXPECT_EQ(view.description(), QStringLiteral("Measured at 10 x 10"));

    const QImage image = drawHistogram(histogram, false, true);
    EXPECT_GT(barHeight(image, 0), 0);
    EXPECT_GT(barHeight(image, 255), 0);
    EXPECT_EQ(barHeight(image, 128), 0);
}

// Why: the axis is in the file's own values, so its numbers must fit 8 bits, 16 bits, a part of
// them and floats alike. Input: histograms of each kind, 300 wide. The truth: the ends of what
// is shown and round values between, powers of two apart for whole numbers and 1, 2 or 5 times a
// power of ten for floats, each at its place.
TEST(HistogramView, TheAxisHasTheFilesOwnValues) {
    iv::HistogramView view;
    view.setWidth(300);
    const auto texts = [&](const std::shared_ptr<iv::Histogram>& histogram) {
        view.setHistogram(QVariant::fromValue(std::shared_ptr<const iv::Histogram>(histogram)));
        QStringList result;
        for (const iv::AxisLabel& label : view.axisLabels()) {
            result.append(label.text);
        }
        return result.join(QLatin1Char(' '));
    };
    EXPECT_EQ(texts(emptyHistogram(256, true)), QStringLiteral("0 64 128 192 255"));
    EXPECT_NEAR(view.axisLabels()[2].x, 128.0 / 255 * 300, 0.01);
    EXPECT_EQ(texts(emptyHistogram(65536, true)), QStringLiteral("0 16384 32768 49152 65535"));

    auto floats = emptyHistogram(4096, true);
    floats->bitsPerBin = 0;
    floats->low = -0.3;
    floats->high = 1.5;
    EXPECT_EQ(texts(floats), QStringLiteral("-0.3 0 0.5 1 1.5"));

    auto part = emptyHistogram(65536, true);
    part->channels[0][1000] = 10;
    part->channels[0][4000] = 10;
    view.setFitRange(true);
    EXPECT_EQ(texts(part), QStringLiteral("1000 1024 2048 3072 4000"));
}

// Why: the strips under the histogram say what is stored and how it is shown, which differ with
// Auto Contrast. Input: an 8-bit histogram shown as it is, then with 64 as black and 191 as white.
// The truth: alike in every column at first; then the lower strip black up to 64, white from 191,
// and middle gray halfway, and the upper one as it was.
TEST(HistogramView, TheStripsShowWhatIsStoredOverHowItIsShown) {
    QQuickWindow window;
    window.resize(256, 140);
    auto* view = new iv::HistogramView(window.contentItem());
    view->setSize(QSizeF(256, 140));
    view->setHistogram(QVariant::fromValue(std::shared_ptr<const iv::Histogram>(emptyHistogram(256, true))));
    window.show();
    const auto draw = [&] {
        waitUntil([] { return false; }, 150);
        return window.grabWindow();
    };
    const int upper = static_cast<int>(view->fieldBottom()) + 3;
    const int lower = static_cast<int>(view->tableBottom()) - 3;
    const QImage same = draw();
    ASSERT_FALSE(same.isNull());
    for (int x = 0; x < 256; ++x) {
        EXPECT_NEAR(qGray(same.pixel(x, upper)), x, 1) << x;
        EXPECT_EQ(same.pixel(x, upper), same.pixel(x, lower)) << x;
    }
    view->setDisplayLow(64);
    view->setDisplayHigh(191);
    const QImage stretched = draw();
    EXPECT_EQ(qGray(stretched.pixel(60, lower)), 0);
    EXPECT_NEAR(qGray(stretched.pixel(128, lower)), 128, 3);
    EXPECT_EQ(qGray(stretched.pixel(195, lower)), 255);
    EXPECT_NEAR(qGray(stretched.pixel(60, upper)), 60, 1);
}

// Why: numbers that touch cannot be read, and the ends matter most. Input: labels close together
// on a strip 100 wide. The truth: the first and the last are written, those that would touch one
// of them are not, so the ink is only at the two ends.
TEST(GraphAxis, LeavesOutNumbersThatWouldTouch) {
    QImage image(100, 20, QImage::Format_RGB32);
    image.fill(Qt::black);
    QPainter painter(&image);
    iv::paintAxisLabels(&painter, QRectF(0, 0, 100, 20), {{0, QStringLiteral("0")}, {4, QStringLiteral("888")}, {96, QStringLiteral("888")}, {100, QStringLiteral("1")}},
                        QGuiApplication::font(), Qt::white);
    painter.end();
    const auto inked = [&](int from, int to) {
        for (int x = from; x < to; ++x) {
            for (int y = 0; y < image.height(); ++y) {
                if (qGray(image.pixel(x, y)) > 60) {
                    return true;
                }
            }
        }
        return false;
    };
    EXPECT_TRUE(inked(0, 12));
    EXPECT_TRUE(inked(88, 100));
    EXPECT_FALSE(inked(14, 86));
}

TEST(HistogramView, EmptyIsSafe) {
    iv::HistogramView view;
    EXPECT_TRUE(view.description().isEmpty());
    view.setHistogram(QVariant());
    view.setFitRange(true);
    EXPECT_TRUE(view.description().isEmpty());
    const QImage image = drawHistogram(nullptr);
    EXPECT_EQ(barHeight(image, 100), 0);
}

TEST(ImageView, ReportsErrorsAndRecovers) {
    QTemporaryDir dir;
    const QString bad = dir.filePath(QStringLiteral("bad.jpg"));
    QFile file(bad);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("not an image");
    file.close();
    const QString good = dir.filePath(QStringLiteral("good.jpg"));
    writeJpeg(good);

    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(bad));
    EXPECT_EQ(fixture.view->status(), ImageView::Status::Error);
    EXPECT_FALSE(fixture.view->errorString().isEmpty());

    ASSERT_TRUE(fixture.load(good));
    EXPECT_EQ(fixture.view->status(), ImageView::Status::Ready);
    EXPECT_TRUE(fixture.view->errorString().isEmpty());
}

TEST(ImageView, RapidSwitchingEndsOnTheLastImage) {
    QTemporaryDir dir;
    JpegOptions small;
    small.width = 32;
    small.height = 16;
    const QString last = dir.filePath(QStringLiteral("last.jpg"));
    writeJpeg(last, small);

    JpegOptions large;
    large.width = 2000;
    large.height = 2000;
    const QString first = dir.filePath(QStringLiteral("first.jpg"));
    writeJpeg(first, large);

    ViewFixture fixture;
    for (int i = 0; i < 20; ++i) {
        fixture.view->setSource(first);
        fixture.view->setSource(last);
    }
    ASSERT_TRUE(waitUntil([&] { return fixture.view->status() == ImageView::Status::Ready; }));
    EXPECT_EQ(fixture.view->imageWidth(), 32);
}

TEST(ImageView, DestroyingWhileLoadingIsSafe) {
    QTemporaryDir dir;
    JpegOptions large;
    large.width = 3000;
    large.height = 3000;
    const QString path = dir.filePath(QStringLiteral("large.jpg"));
    writeJpeg(path, large);

    for (int i = 0; i < 5; ++i) {
        ViewFixture fixture;
        fixture.view->setSource(path);
    }
    QCoreApplication::processEvents();
    SUCCEED();
}

TEST(ColorView, ConvertsAndFollowsTheSetting) {
    const ColorSettingsGuard guard;
    QTemporaryDir dir;
    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(writeAdobeJpeg(dir, QStringLiteral("a.jpg"))));
    fixture.view->fitToView();
    const QColor managed = fixture.grab().pixelColor(200, 200);
    EXPECT_LT(managed.red(), 30);  // sRGB has to go well below the file's 60 to match Adobe's green
    EXPECT_NEAR(managed.green(), 200, 4);

    iv::ColorSettings::instance()->setEnabled(false);
    const QColor unmanaged = fixture.grab().pixelColor(200, 200);
    EXPECT_NEAR(unmanaged.red(), 60, 4);
    EXPECT_NEAR(unmanaged.green(), 200, 4);
    EXPECT_NEAR(unmanaged.blue(), 90, 4);

    iv::ColorSettings::instance()->setEnabled(true);
    EXPECT_NEAR(fixture.grab().pixelColor(200, 200).red(), managed.red(), 1);
}

TEST(ColorView, FollowsADisplayProfile) {
    const ColorSettingsGuard guard;
    QTemporaryDir dir;
    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(writeAdobeJpeg(dir, QStringLiteral("a.jpg"))));
    fixture.view->fitToView();
    EXPECT_LT(fixture.grab().pixelColor(200, 200).red(), 30);

    // Showing Adobe RGB on an Adobe RGB display changes nothing.
    const QString profile = dir.filePath(QStringLiteral("display.icc"));
    iv::test::writeFile(QFileInfo(profile).filesystemFilePath(), iv::adobeRgbProfile());
    EXPECT_EQ(iv::ColorSettings::instance()->useDisplayProfile(QUrl::fromLocalFile(profile)), QString());
    EXPECT_EQ(iv::ColorSettings::instance()->displayProfileName(), QStringLiteral("Adobe RGB (1998)"));
    EXPECT_NEAR(fixture.grab().pixelColor(200, 200).red(), 60, 4);

    iv::ColorSettings::instance()->useSrgbDisplay();
    EXPECT_EQ(iv::ColorSettings::instance()->displayProfileName(), QStringLiteral("sRGB"));
    EXPECT_LT(fixture.grab().pixelColor(200, 200).red(), 30);
}

TEST(ColorView, RefusesFilesThatAreNoDisplayProfile) {
    const ColorSettingsGuard guard;
    QTemporaryDir dir;
    const QString junk = dir.filePath(QStringLiteral("junk.icc"));
    iv::test::writeFile(QFileInfo(junk).filesystemFilePath(), {1, 2, 3, 4});
    EXPECT_FALSE(iv::ColorSettings::instance()->useDisplayProfile(QUrl::fromLocalFile(junk)).isEmpty());
    EXPECT_FALSE(iv::ColorSettings::instance()->useDisplayProfile(QUrl::fromLocalFile(dir.filePath(QStringLiteral("none.icc")))).isEmpty());
    EXPECT_FALSE(iv::ColorSettings::instance()->hasDisplayProfile());
}

TEST(ColorView, AChangeWhileLoadingIsNotLost) {
    const ColorSettingsGuard guard;
    QTemporaryDir dir;
    ViewFixture fixture;
    fixture.view->setSource(writeAdobeJpeg(dir, QStringLiteral("a.jpg")));
    iv::ColorSettings::instance()->setEnabled(false);
    ASSERT_TRUE(waitUntil([&] { return fixture.view->status() == ImageView::Status::Ready; }));
    fixture.view->fitToView();
    EXPECT_NEAR(fixture.grab().pixelColor(200, 200).red(), 60, 4);
}

TEST(ColorView, ThumbnailsGetNewUrlsWhenTheSettingChanges) {
    const ColorSettingsGuard guard;
    QTemporaryDir dir;
    writeAdobeJpeg(dir, QStringLiteral("a.jpg"));
    BrowseContext context;
    context.openPath(dir.path());
    ASSERT_TRUE(waitUntil([&] { return context.fileCount() == 1; }));
    QAbstractItemModel* model = context.files();
    const int role = model->roleNames().key("thumbnail");
    const QString before = model->data(model->index(0, 0), role).toString();
    int changes = 0;
    QObject::connect(model, &QAbstractItemModel::dataChanged, [&](const QModelIndex&, const QModelIndex&, const QList<int>& roles) {
        changes += roles.contains(role) ? 1 : 0;
    });
    iv::ColorSettings::instance()->setEnabled(false);
    EXPECT_EQ(changes, 1);
    EXPECT_NE(model->data(model->index(0, 0), role).toString(), before);
}

TEST(ImageView, ResamplingNeedsTheGpuAndLeavesTheSoftwareRendererAlone) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("a.jpg"));
    JpegOptions options;
    options.width = 800;
    options.height = 800;
    options.pixel = [](int, int) { return Rgb{200, 40, 40}; };
    writeJpeg(path, options);
    ViewFixture fixture;
    ASSERT_TRUE(fixture.load(path));
    fixture.view->setResampling(true);
    fixture.view->zoomOut();
    if (fixture.window.rendererInterface()->graphicsApi() != QSGRendererInterface::Software) {
        GTEST_SKIP() << "for the software renderer";
    }
    EXPECT_FALSE(fixture.view->resampleActive());
    expectColor(fixture.grab(), 200, 200, QColor(200, 40, 40));
}

// Why: the filter is spread over three shader passes, textures and coordinates, any of which can
// be off by part of a pixel without looking wrong. Input: a pattern of hard edges and a gradient,
// shown reduced and enlarged. Truth: the kernel computed here from the source pixels. Reduced, it
// is the Magic Kernel in linear light and then the sharpening on display values; enlarged, all of
// Magic Kernel Sharp in linear light.
// Needs a GPU or at least a GL driver, so run this one by hand on a real display or Xvfb:
//   QT_QPA_PLATFORM=xcb QSG_RHI_BACKEND=opengl iv_ui_tests --gtest_filter='ResampledView.*'
TEST(ResampledView, MatchesTheKernelComputedOnTheCpu) {
    QTemporaryDir dir;
    const int width = 600;
    const int height = 500;
    const auto pattern = [](int x, int y) {
        const auto v = static_cast<std::uint8_t>((x / 7 + y / 5) % 2 != 0 ? 230 : 25);
        return Rgb{v, static_cast<std::uint8_t>((x * 255) / 600), static_cast<std::uint8_t>(255 - v)};
    };
    TiffImage image;
    image.width = width;
    image.height = height;
    image.pixel = pattern;
    const QString path = dir.filePath(QStringLiteral("a.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    GpuViewerPage page;
    ASSERT_TRUE(page.window.isExposed());
    if (!page.gpu()) {
        GTEST_SKIP() << "needs a GPU";
    }
    QQuickView& window = page.window;
    ImageView* view = page.view;
    ASSERT_NE(view, nullptr);
    page.context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    ASSERT_TRUE(waitUntil([&] { return view->resampleActive(); }));

    QImage shown;
    const auto settle = [&] { shown = page.settle(); };
    settle();

    const auto mixed = [&](int px, int py) {
        const double ratio = view->resampleRatio();
        const double spacing = view->resampleSpacing();
        const QRectF bounds = view->resampleBounds();
        const double cx = view->resamplePhase().x() + (px + 0.5) * ratio - bounds.x();
        const double cy = view->resamplePhase().y() + (py + 0.5) * ratio - bounds.y();
        std::array<double, 3> sum{};
        double weights = 0;
        const int radiusX = static_cast<int>(std::ceil(2.5 * spacing));
        const auto kernel = ratio >= 1 ? magicKernel : mks2013;
        for (int j = static_cast<int>(std::floor(cy)) - radiusX; j <= static_cast<int>(std::floor(cy)) + radiusX; ++j) {
            const double wy = kernel((j + 0.5 - cy) / spacing);
            for (int i = static_cast<int>(std::floor(cx)) - radiusX; i <= static_cast<int>(std::floor(cx)) + radiusX; ++i) {
                const double w = wy * kernel((i + 0.5 - cx) / spacing);
                const Rgb c = pattern(std::clamp(i, 0, width - 1), std::clamp(j, 0, height - 1));
                sum[0] += w * srgbToLinear(c.r / 255.0);
                sum[1] += w * srgbToLinear(c.g / 255.0);
                sum[2] += w * srgbToLinear(c.b / 255.0);
                weights += w;
            }
        }
        return std::array<double, 3>{linearToSrgb(sum[0] / weights), linearToSrgb(sum[1] / weights), linearToSrgb(sum[2] / weights)};
    };
    const auto expected = [&](int px, int py) {
        if (view->resampleRatio() >= 1) {
            return mksSharpened(mixed, px, py);
        }
        const std::array<double, 3> c = mixed(px, py);
        return std::array<int, 3>{static_cast<int>(std::lround(255 * c[0])), static_cast<int>(std::lround(255 * c[1])),
                                  static_cast<int>(std::lround(255 * c[2]))};
    };

    const auto compareAll = [&](int tolerance) {
        if (shown.isNull()) {
            ADD_FAILURE() << "the window was closed";
            return;
        }
        const QRectF rect = view->resampleImageRect();
        int worst = 0;
        int checked = 0;
        for (int y = 0; y < shown.height(); ++y) {
            for (int x = 0; x < shown.width(); ++x) {
                const double u = (x + 0.5) / shown.width();
                const double v = (y + 0.5) / shown.height();
                if (u < rect.left() || v < rect.top() || u >= rect.right() || v >= rect.bottom()) {
                    continue;
                }
                const auto e = expected(x, y);
                const QColor c = shown.pixelColor(x, y);
                worst = std::max({worst, std::abs(c.red() - e[0]), std::abs(c.green() - e[1]), std::abs(c.blue() - e[2])});
                ++checked;
            }
        }
        EXPECT_GT(checked, 1000);
        EXPECT_LE(worst, tolerance);
    };
    compareAll(2);  // minifying
    // Past 100%, by steps rather than a count of them: where the fitted zoom lies decides whether
    // a given count lands exactly on 100%, where the pixels are shown as they are.
    for (int step = 0; step < 10 && view->zoom() <= 1.0; ++step) {
        view->zoomIn();
    }
    ASSERT_GT(view->zoom(), 1.0);
    ASSERT_TRUE(view->resampleActive()) << "zoom " << view->zoom();
    settle();
    compareAll(2);  // stretched less or not at all, panned to wherever the zoom left it

    // Panning, even onto tiles that are not there yet, must not take the kernel away, as dropping
    // to another filter and back shows as flicker.
    ASSERT_TRUE(view->resampleActive());
    int dropped = 0;
    const QMetaObject::Connection watching = QObject::connect(view, &ImageView::resampleChanged, view, [&] {
        dropped += view->resampleActive() ? 0 : 1;
    });
    const auto sendMouse = [&](QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent event(type, at, at, window.mapToGlobal(at), button, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &event);
        QCoreApplication::processEvents();
    };
    const QPointF start(window.width() / 2.0, window.height() / 2.0);
    sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    for (int step = 1; step <= 40; ++step) {
        sendMouse(QEvent::MouseMove, start + QPointF(step * 2 % 60, step % 30), Qt::NoButton, Qt::LeftButton);
        QTest::qWait(10);
    }
    sendMouse(QEvent::MouseButtonRelease, start, Qt::LeftButton, Qt::NoButton);
    QTest::qWait(600);
    QObject::disconnect(watching);
    EXPECT_EQ(dropped, 0);

    // Turned off, the view shows again at once.
    window.rootObject()->setProperty("sharpResampling", false);
    ASSERT_FALSE(view->resampleActive());
    settle();
    ASSERT_FALSE(shown.isNull()) << "the window was closed";
    const QPointF middle = view->imageToItem({width / 2.0, height / 2.0}) * window.devicePixelRatio();
    const Rgb inside = pattern(width / 2, height / 2);
    const QColor c = shown.pixelColor(middle.toPoint());
    EXPECT_NEAR(c.green(), inside.g, 40) << "the picture, not the background";
}

namespace {

// Zooms in by steps until exactly 50%, which the steps reach exactly from below.
void zoomToHalf(ImageView* view) {
    for (int step = 0; step < 20 && view->zoom() < 0.5 - 1e-9; ++step) {
        view->zoomIn();
    }
}

}  // namespace

// Why: at 50%, 25% and 12.5% the view showed a halved level's pixels as they were, without the
// sharpening Magic Kernel Sharp adds at every other zoom, so exactly the zooms the steps land on
// looked softer than those around them. A level stored in the file stays as its maker left it.
// Input: a flat 2400 x 2000 TIFF, whose 50% level is halved by the program, and one with a stored
// 50% level, both shown at exactly 50%. Truth: the first equals its level after the sharpening
// step alone, -1/4, 3/2, -1/4 on display values, computed here from the level's own pixels, and
// differs visibly from the level unsharpened; the second is not resampled at all. Needs a GPU,
// like the tests above.
TEST(ResampledView, ASoftLevelAtItsOwnScaleIsSharpenedOnce) {
    QTemporaryDir dir;
    const auto pattern = [](int x, int y) {
        const auto v = static_cast<std::uint8_t>((x / 9 + y / 7) % 2 != 0 ? 220 : 30);
        return Rgb{v, static_cast<std::uint8_t>((x * 255) / 2400), static_cast<std::uint8_t>(250 - v)};
    };
    TiffImage flat;
    flat.width = 2400;
    flat.height = 2000;
    flat.tileSize = 256;
    flat.pixel = pattern;
    const QString path = dir.filePath(QStringLiteral("flat.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {flat});

    GpuViewerPage page;
    ASSERT_TRUE(page.window.isExposed());
    if (!page.gpu()) {
        GTEST_SKIP() << "needs a GPU";
    }
    ImageView* view = page.view;
    ASSERT_NE(view, nullptr);
    page.context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    zoomToHalf(view);
    ASSERT_DOUBLE_EQ(view->zoom(), 0.5);
    ASSERT_TRUE(waitUntil([&] { return view->resampleActive(); }));
    ASSERT_TRUE(view->resampleSharpenOnly());
    const QImage shown = page.settle();
    ASSERT_FALSE(shown.isNull()) << "the window was closed";

    // The level the view shows, as the program halved it.
    const auto opened = iv::openImageSource(QFileInfo(path).filesystemFilePath());
    ASSERT_TRUE(opened) << opened.error();
    const auto source = iv::withOverviews(*opened);
    ASSERT_GT(source->subimages()[0].levels.size(), 1u);
    ASSERT_TRUE(source->subimages()[0].levels[1].soft);
    const auto level = iv::readLevel(*source, 0, 1, {});
    ASSERT_TRUE(level) << level.error();
    ASSERT_EQ(level->format(), iv::PixelFormat::Bgrx8);
    const auto texel = [&](int i, int j) {
        const auto* p = reinterpret_cast<const std::uint8_t*>(level->row(std::clamp(j, 0, level->height() - 1))) +
                        std::clamp(i, 0, level->width() - 1) * 4;
        return std::array<double, 3>{srgbToLinear(p[2] / 255.0), srgbToLinear(p[1] / 255.0), srgbToLinear(p[0] / 255.0)};
    };

    const QRectF bounds = view->resampleBounds();
    const QRectF rect = view->resampleImageRect();
    int worst = 0;
    int unsharpened = 0;
    int checked = 0;
    for (int y = 0; y < shown.height(); ++y) {
        for (int x = 0; x < shown.width(); ++x) {
            const double u = (x + 0.5) / shown.width();
            const double v = (y + 0.5) / shown.height();
            if (u < rect.left() || v < rect.top() || u >= rect.right() || v >= rect.bottom()) {
                continue;
            }
            const double cx = view->resamplePhase().x() + x + 0.5 - bounds.x();
            const double cy = view->resamplePhase().y() + y + 0.5 - bounds.y();
            // Between the level's pixels in linear light, as the view may be panned by part of one.
            const auto between = [&](int px, int py) {
                const double atX = cx + (px - x) - 0.5;
                const double atY = cy + (py - y) - 0.5;
                const int i = static_cast<int>(std::floor(atX));
                const int j = static_cast<int>(std::floor(atY));
                std::array<double, 3> c{};
                for (int k = 0; k < 3; ++k) {
                    const double top = std::lerp(texel(i, j)[k], texel(i + 1, j)[k], atX - i);
                    const double bottom = std::lerp(texel(i, j + 1)[k], texel(i + 1, j + 1)[k], atX - i);
                    c[k] = linearToSrgb(std::lerp(top, bottom, atY - j));
                }
                return c;
            };
            const std::array<int, 3> expected = mksSharpened(between, x, y);
            const QColor c = shown.pixelColor(x, y);
            const int got[3] = {c.red(), c.green(), c.blue()};
            const auto plain = texel(static_cast<int>(std::floor(cx)), static_cast<int>(std::floor(cy)));
            for (int k = 0; k < 3; ++k) {
                worst = std::max(worst, std::abs(got[k] - expected[k]));
                unsharpened = std::max(unsharpened, std::abs(got[k] - static_cast<int>(std::lround(255 * linearToSrgb(plain[k])))));
            }
            ++checked;
        }
    }
    EXPECT_GT(checked, 10000);
    EXPECT_LE(worst, 2);
    EXPECT_GT(unsharpened, 10) << "the sharpening shows";

    // A stored 50% level is shown as it is.
    TiffImage full;
    full.width = 1000;
    full.height = 800;
    full.tileSize = 256;
    full.pixel = pattern;
    TiffImage half = full;
    half.width = 500;
    half.height = 400;
    half.reduced = true;
    const QString stored = dir.filePath(QStringLiteral("stored.tif"));
    iv::test::writeTiff(QFileInfo(stored).filesystemFilePath(), {full, half});
    page.context.openPath(stored);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready && view->source().endsWith(QStringLiteral("stored.tif")); }));
    view->zoomOut();
    view->zoomOut();
    view->zoomOut();
    zoomToHalf(view);
    ASSERT_DOUBLE_EQ(view->zoom(), 0.5);
    page.settle();
    EXPECT_FALSE(view->resampleActive());
}

namespace {

// The largest difference of a channel between two grabs, on every other pixel of an area.
int largestDifference(const QImage& a, const QImage& b, const QRect& area) {
    int worst = 0;
    for (int y = area.top(); y <= area.bottom(); y += 2) {
        for (int x = area.left(); x <= area.right(); x += 2) {
            const QColor p = a.pixelColor(x, y);
            const QColor q = b.pixelColor(x, y);
            worst = std::max({worst, std::abs(p.red() - q.red()), std::abs(p.green() - q.green()), std::abs(p.blue() - q.blue())});
        }
    }
    return worst;
}

// Waits half a second for the window to draw, then grabs it.
QImage settledGrab(QQuickWindow& window) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 500) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return grabIfShown(window);
}

// Previews settings, then applies them, and compares the two on every third pixel of the picture
// shown 1:1 from its top left corner: the shader must show what applying gives. pixel is the
// picture as written, to check the edit changed it. Undoes the edit after.
void comparePreviewWithApply(ImageView* view, QQuickWindow& window, const QVariantMap& settings, int width, int height,
                             const std::function<Rgb(int, int)>& pixel, int tolerance = 10) {
    const QPointF topLeft = view->imageToItem({0, 0}) * window.devicePixelRatio();
    view->previewColors(settings);
    const QImage preview = settledGrab(window);
    view->adjustColors(settings);
    EXPECT_TRUE(view->colorPreviewActive()) << "until the result shows";
    EXPECT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    EXPECT_FALSE(view->colorPreviewActive());
    const QImage applied = settledGrab(window);
    view->undo();
    EXPECT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    if (preview.isNull() || applied.isNull()) {
        ADD_FAILURE() << "the window was closed";
        return;
    }
    int worst = 0;
    int off = 0;  // by more than 2
    int changed = 0;
    int samples = 0;
    for (int y = 2; y < height - 2; y += 3) {
        for (int x = 2; x < width - 2; x += 3) {
            const int px = static_cast<int>(topLeft.x()) + x;
            const int py = static_cast<int>(topLeft.y()) + y;
            const QColor a = preview.pixelColor(px, py);
            const QColor b = applied.pixelColor(px, py);
            const Rgb original = pixel(x, y);
            const QColor c(original.r, original.g, original.b);
            const int difference = std::max({std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())});
            worst = std::max(worst, difference);
            off += difference > 2 ? 1 : 0;
            changed += (b != c) ? 1 : 0;
            ++samples;
        }
    }
    EXPECT_GT(changed, samples / 7) << "the edit shows";
    // The shader reads half floats, which hold 8-bit values to about 1/4096. That is invisible
    // except at the edge of the gamut, where fitting halves the chroma step by step and a
    // colour may take one step more: a few pixels in a thousand, by a few levels.
    const std::string named = QJsonDocument(QJsonObject::fromVariantMap(settings)).toJson(QJsonDocument::Compact).toStdString();
    EXPECT_LE(off * 200, samples) << named;
    EXPECT_LE(worst, tolerance) << named;
}

}  // namespace

// Needs a GPU, like the test above:
//   QT_QPA_PLATFORM=xcb QSG_RHI_BACKEND=opengl iv_ui_tests --gtest_filter='ColorPreview.*'
TEST(ColorPreview, TheShaderShowsWhatApplyingGives) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 300;
    image.height = 200;
    image.pixel = [](int x, int y) {
        return Rgb{static_cast<std::uint8_t>(x * 255 / 299), static_cast<std::uint8_t>(y * 255 / 199),
                   static_cast<std::uint8_t>((x + y) % 256)};
    };
    const QString path = dir.filePath(QStringLiteral("a.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});
    // A 9-point cube that warms the picture and swaps green and blue a little.
    const QString cubePath = dir.filePath(QStringLiteral("look.cube"));
    {
        QFile cube(cubePath);
        ASSERT_TRUE(cube.open(QIODevice::WriteOnly));
        QTextStream out(&cube);
        out << "LUT_3D_SIZE 9\n";
        for (int b = 0; b < 9; ++b) {
            for (int g = 0; g < 9; ++g) {
                for (int r = 0; r < 9; ++r) {
                    const double rr = r / 8.0;
                    const double gg = g / 8.0;
                    const double bb = b / 8.0;
                    out << std::min(1.0, rr * 1.1 + 0.02) << ' ' << 0.7 * gg + 0.3 * bb << ' ' << 0.3 * gg + 0.6 * bb << '\n';
                }
            }
        }
    }

    BrowseContext context;
    QQuickView window;
    window.engine()->addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
    window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                 {QStringLiteral("active"), true},
                                 {QStringLiteral("fullScreen"), true}});
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(400, 400);
    window.loadFromModule("ImageViewer", "ViewerPage");
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isExposed(); }));
    QCoreApplication::processEvents();
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        GTEST_SKIP() << "needs a GPU";
    }
    auto* view = window.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(view, nullptr);
    context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    view->actualSize();
    ASSERT_EQ(view->loadColorCube(QUrl::fromLocalFile(cubePath)), QString());
    const auto compare = [&](const QVariantMap& settings) { comparePreviewWithApply(view, window, settings, 300, 200, image.pixel); };
    // Levels and the cube.
    compare({{QStringLiteral("black"), 0.1}, {QStringLiteral("white"), 0.9}, {QStringLiteral("gamma"), 1.4}});
    // Tone in stops, then Oklab chroma, then the cube.
    compare({{QStringLiteral("midtones"), 0.8}, {QStringLiteral("saturation"), 1.6}, {QStringLiteral("contrast"), 0.5}});
    compare({{QStringLiteral("shadows"), 1.5}, {QStringLiteral("highlights"), -1.0}, {QStringLiteral("blacks"), -0.5}});
    compare({{QStringLiteral("whites"), -1.5}, {QStringLiteral("exposure"), 1.5}, {QStringLiteral("contrast"), -0.6}});
    compare({{QStringLiteral("blacks"), 0.7}, {QStringLiteral("midtones"), -0.6}});
    // Colours pushed far beyond the range, fitted by chroma.
    compare({{QStringLiteral("saturation"), 2.0}, {QStringLiteral("whites"), 1.0}});
    // White balance first, warm and cool, with a tint, then levels and the cube; then with
    // the Oklab stages, and far enough to push colours out of range.
    compare({{QStringLiteral("temperature"), 3200}, {QStringLiteral("tint"), 25}, {QStringLiteral("black"), 0.05}});
    compare({{QStringLiteral("temperature"), 11000}, {QStringLiteral("tint"), -40}, {QStringLiteral("saturation"), 1.4}});
    compare({{QStringLiteral("temperature"), 2500}});
    // Exposure, in the same matrix: alone, darker with a white balance, and a little brighter.
    compare({{QStringLiteral("exposure"), 1.5}});
    // Far past white, so the shoulder presses half the picture; by Whites alone as well.
    compare({{QStringLiteral("exposure"), 3.0}, {QStringLiteral("cube"), false}});
    compare({{QStringLiteral("whites"), 2.0}, {QStringLiteral("highlights"), 1.0}, {QStringLiteral("cube"), false}});
    compare({{QStringLiteral("exposure"), -1.0}, {QStringLiteral("temperature"), 4000}, {QStringLiteral("tint"), 15}});
    compare({{QStringLiteral("exposure"), 0.8}});
    // The cube at a third of its strength, after the Oklab stages.
    compare({{QStringLiteral("cubeStrength"), 0.35}, {QStringLiteral("saturation"), 1.3}});
    // Vibrance, raised with skin spared and lowered without, after saturation.
    compare({{QStringLiteral("vibrance"), 0.8}, {QStringLiteral("saturation"), 1.2}});
    compare({{QStringLiteral("vibrance"), -0.7}, {QStringLiteral("protectSkin"), false}});
    // None of it, with levels and lightness: the shader finds the curves by the cube's size, and
    // at 0 read the cube's slices as curves while the lookup image still held them.
    compare({{QStringLiteral("cubeStrength"), 0.0}, {QStringLiteral("black"), 0.1}, {QStringLiteral("midtones"), 0.8}});
    view->clearColorCube();
    // Everything but a cube, with blacks lifted twice over.
    compare({{QStringLiteral("black"), 0.05}, {QStringLiteral("gamma"), 0.8}, {QStringLiteral("outBlack"), 0.1},
             {QStringLiteral("outWhite"), 0.9}, {QStringLiteral("shadows"), 0.6}, {QStringLiteral("contrast"), 0.4},
             {QStringLiteral("saturation"), 0.3}});
}

// Needs a GPU, like the test above. Clarity and Local read a base of the picture's tone, and Haze
// a map of its haze, which the view makes on a worker from a level and the shader reads between
// their places; Apply makes its own from the picture. Input: ramps with a fine checker of two levels and a dark square, a
// small picture, so both bases come from the same pixels. The truth: what applying gives.
TEST(ColorPreview, TheShaderShowsWhatApplyingGivesWithClarityLocalAndHaze) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 300;
    image.height = 200;
    image.pixel = [](int x, int y) {
        const int texture = ((x / 3 + y / 3) % 2) ? 12 : -12;
        const int dark = (x > 40 && x < 140 && y > 40 && y < 160) ? 4 : 1;
        const auto at = [&](int v) { return static_cast<std::uint8_t>(std::clamp(v / dark + texture / dark, 0, 255)); };
        return Rgb{at(60 + x / 2), at(80 + y / 2), at(140 - x / 4)};
    };
    const QString path = dir.filePath(QStringLiteral("texture.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    BrowseContext context;
    QQuickView window;
    window.engine()->addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
    window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                 {QStringLiteral("active"), true},
                                 {QStringLiteral("fullScreen"), true}});
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(400, 400);
    window.loadFromModule("ImageViewer", "ViewerPage");
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isExposed(); }));
    QCoreApplication::processEvents();
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        GTEST_SKIP() << "needs a GPU";
    }
    auto* view = window.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(view, nullptr);
    context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    view->actualSize();
    const auto compare = [&](const QVariantMap& settings) {
        // The maps arrive from the worker before the preview is grabbed.
        view->previewColors(settings);
        EXPECT_TRUE(waitUntil([&] { return view->colorPreviewUsesBase() || view->colorPreviewUsesHaze(); }));
        comparePreviewWithApply(view, window, settings, 300, 200, image.pixel, 4);
    };
    compare({{QStringLiteral("clarity"), 0.8}});
    compare({{QStringLiteral("clarity"), -0.7}, {QStringLiteral("exposure"), 0.5}});
    compare({{QStringLiteral("local"), 1.0}, {QStringLiteral("shadows"), 1.5}, {QStringLiteral("contrast"), 0.4}, {QStringLiteral("blacks"), -0.3}});
    compare({{QStringLiteral("local"), 0.5}, {QStringLiteral("highlights"), -1.2}, {QStringLiteral("clarity"), 0.5},
             {QStringLiteral("temperature"), 4000}, {QStringLiteral("saturation"), 1.3}});
    // Haze, taken first on the light as it came: alone, stretched to its limit without sparing the
    // sky, added, and with Clarity and Local on the same maps.
    compare({{QStringLiteral("haze"), 0.8}});
    compare({{QStringLiteral("haze"), 1.0}, {QStringLiteral("hazeLimit"), 2.5}, {QStringLiteral("hazeSky"), 0.0}});
    compare({{QStringLiteral("haze"), -0.6}, {QStringLiteral("clarity"), 0.4}, {QStringLiteral("local"), 1.0},
             {QStringLiteral("shadows"), 1.0}});

    // Colours to gray: alone, under a strong filter with tone, and with Clarity, whose base has to
    // be made again from the new gray; colour settings beside it are left out by both.
    const QVariantList none{0, 0, 0, 0, 0, 0, 0, 0};
    const QVariantList strong{1.0, 0.8, 0.3, -0.6, -1.3, -1.8, -0.8, 0.5};
    const QString mix = QStringLiteral("grayMix");
    comparePreviewWithApply(view, window, {{mix, none}}, 300, 200, image.pixel, 4);
    comparePreviewWithApply(view, window, {{mix, strong}, {QStringLiteral("contrast"), 0.4}, {QStringLiteral("saturation"), 1.6}}, 300, 200, image.pixel, 4);
    const QVariantMap mixed{{mix, strong}, {QStringLiteral("clarity"), 0.8}};
    view->previewColors(mixed);
    EXPECT_TRUE(waitUntil([&] { return view->colorPreviewUsesBase() && view->colorPreviewBaseMixed() && view->colorPreviewBaseMixLow().x() == 1.0F; }));
    comparePreviewWithApply(view, window, mixed, 300, 200, image.pixel, 4);
    // Area contrast reads a base wider still, of the mixed gray and of the picture's own colours, and
    // haze its own map beside them.
    const QString areas = QStringLiteral("areaContrast");
    const QVariantMap hazy{{mix, strong}, {areas, 1.0}, {QStringLiteral("clarity"), 0.4}, {QStringLiteral("haze"), 0.6}};
    view->previewColors(hazy);
    EXPECT_TRUE(waitUntil([&] { return view->colorPreviewUsesBase() && view->colorPreviewUsesHaze() && view->colorPreviewBaseMixed(); }));
    comparePreviewWithApply(view, window, hazy, 300, 200, image.pixel, 4);
    view->previewColors({{areas, -0.8}});
    EXPECT_TRUE(waitUntil([&] { return view->colorPreviewUsesBase() && !view->colorPreviewBaseMixed(); }));
    comparePreviewWithApply(view, window, {{areas, -0.8}}, 300, 200, image.pixel, 4);
    // Dark areas and Light areas read a map of their own: of the picture's colours, and of the mixed gray with
    // exposure and Clarity beside them.
    const QString dark = QStringLiteral("darkAreas");
    const QString light = QStringLiteral("lightAreas");
    compare({{dark, 1.0}});
    compare({{light, -1.0}});
    compare({{dark, -0.6}, {light, 0.8}});
    const QVariantMap softened{{mix, strong}, {dark, 0.7}, {light, -0.7}, {QStringLiteral("clarity"), 0.4}, {QStringLiteral("exposure"), 0.5}};
    view->previewColors(softened);
    EXPECT_TRUE(waitUntil([&] { return view->colorPreviewUsesBase() && view->colorPreviewBaseMixed() && view->colorPreviewBaseMixLow().x() == 1.0F; }));
    comparePreviewWithApply(view, window, softened, 300, 200, image.pixel, 4);

    // Zoomed out with sharp resampling the shader sees the level's texels, so the base is placed
    // by them: the dark square's edges must fall where applying puts them, else Clarity would
    // brighten a band along them.
    window.rootObject()->setProperty("sharpResampling", true);
    // Applying shows the new picture at the zoom a picture opens at, so the zoom is set again.
    const auto zoomOutToResample = [&] {
        view->actualSize();
        view->zoomOut();
        view->zoomOut();
        zoomToHalf(view);
        return waitUntil([&] { return view->resampleActive(); });
    };
    ASSERT_TRUE(zoomOutToResample());
    const QVariantMap settings{{QStringLiteral("clarity"), 1.0}, {QStringLiteral("local"), 1.0}, {QStringLiteral("shadows"), 1.5}};
    const QImage original = settledGrab(window);
    view->previewColors(settings);
    ASSERT_TRUE(waitUntil([&] { return view->colorPreviewUsesBase(); }));
    const QImage preview = settledGrab(window);
    view->adjustColors(settings);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready && !view->colorPreviewActive(); }));
    ASSERT_TRUE(zoomOutToResample());
    const QImage applied = settledGrab(window);
    ASSERT_FALSE(preview.isNull());
    ASSERT_FALSE(applied.isNull());
    const qreal ratio = window.devicePixelRatio();
    const QRect area = QRectF(view->imageToItem({8, 8}) * ratio, view->imageToItem({292, 192}) * ratio).toAlignedRect();
    EXPECT_GT(largestDifference(original, preview, area), 30) << "the edit shows";
    EXPECT_LE(largestDifference(preview, applied, area), 6);
}

// Needs a GPU, like the tests above. With sharp resampling, the adjustment comes before the
// kernel, as it does once applied: adjusting after it would stretch its halos too.
TEST(ColorPreview, SharpResamplingSharpensTheAdjustedPicture) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 600;
    image.height = 500;
    image.pixel = [](int x, int y) {
        const auto v = static_cast<std::uint8_t>((x / 7 + y / 5) % 2 != 0 ? 200 : 40);
        return Rgb{v, static_cast<std::uint8_t>((x * 255) / 600), static_cast<std::uint8_t>(255 - v)};
    };
    const QString path = dir.filePath(QStringLiteral("a.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    BrowseContext context;
    QQuickView window;
    window.engine()->addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
    window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                 {QStringLiteral("active"), true},
                                 {QStringLiteral("fullScreen"), true}});
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(400, 400);
    window.loadFromModule("ImageViewer", "ViewerPage");
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isExposed(); }));
    QCoreApplication::processEvents();
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        GTEST_SKIP() << "needs a GPU";
    }
    auto* view = window.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(view, nullptr);
    window.rootObject()->setProperty("sharpResampling", true);
    context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    ASSERT_TRUE(waitUntil([&] { return view->resampleActive(); }));
    const auto grab = [&] {
        waitUntil([] { return false; }, 500);
        return grabIfShown(window);
    };
    // Steep levels, which stretch whatever the kernel overshoots.
    const QVariantMap settings{{QStringLiteral("black"), 0.25}, {QStringLiteral("white"), 0.6}};
    view->previewColors(settings);
    const QImage preview = grab();
    view->adjustColors(settings);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready && !view->colorPreviewActive(); }));
    ASSERT_TRUE(waitUntil([&] { return view->resampleActive(); }));
    const QImage applied = grab();
    ASSERT_FALSE(preview.isNull() || applied.isNull());
    const QRectF rect(view->imageToItem({0, 0}) * window.devicePixelRatio(), view->imageToItem({600, 500}) * window.devicePixelRatio());
    int off = 0;
    int samples = 0;
    for (int y = static_cast<int>(rect.top()) + 4; y < static_cast<int>(rect.bottom()) - 4; y += 2) {
        for (int x = static_cast<int>(rect.left()) + 4; x < static_cast<int>(rect.right()) - 4; x += 2) {
            const QColor a = preview.pixelColor(x, y);
            const QColor b = applied.pixelColor(x, y);
            off += std::max({std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())}) > 3 ? 1 : 0;
            ++samples;
        }
    }
    ASSERT_GT(samples, 1000);
    EXPECT_LE(off * 100, samples) << off << " of " << samples << " differ by more than 3";

    // Previewing again and leaving sharp resampling, which takes its adjustment along, leaves the
    // picture shown.
    view->previewColors(settings);
    waitUntil([] { return false; }, 300);
    view->actualSize();
    ASSERT_TRUE(waitUntil([&] { return !view->resampleActive(); }));
    const QImage after = grab();
    ASSERT_FALSE(after.isNull());
    const QPointF middle = view->imageToItem({300, 250}) * window.devicePixelRatio();
    EXPECT_NE(after.pixelColor(middle.toPoint()), QColor(0x20, 0x20, 0x20)) << "not the background";
}

// Needs a GPU, like the tests above. A gray picture takes exposure through the same matrix as
// colour ones, which for it is a gain alone. Input: an 8-bit gray gradient, +1 EV. The truth:
// the preview within 2 levels of what applying gives, everywhere.
TEST(ColorPreview, AGrayPictureIsExposedAsApplied) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 256;
    image.height = 60;
    image.samples = 1;
    image.pixel = [](int x, int) { const auto v = static_cast<std::uint8_t>(x); return Rgb{v, v, v}; };
    const QString path = dir.filePath(QStringLiteral("gray.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    BrowseContext context;
    QQuickView window;
    window.engine()->addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
    window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                 {QStringLiteral("active"), true},
                                 {QStringLiteral("fullScreen"), true}});
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(400, 400);
    window.loadFromModule("ImageViewer", "ViewerPage");
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isExposed(); }));
    QCoreApplication::processEvents();
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        GTEST_SKIP() << "needs a GPU";
    }
    auto* view = window.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(view, nullptr);
    context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    ASSERT_TRUE(view->grayImage());
    view->actualSize();
    const QVariantMap settings{{QStringLiteral("exposure"), 1.0}};
    view->previewColors(settings);
    waitUntil([] { return false; }, 500);
    const QImage preview = grabIfShown(window);
    view->adjustColors(settings);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready && view->modified(); }));
    waitUntil([] { return false; }, 500);
    const QImage applied = grabIfShown(window);
    ASSERT_FALSE(preview.isNull());
    ASSERT_FALSE(applied.isNull());
    const QPointF topLeft = view->imageToItem({0, 0}) * window.devicePixelRatio();
    int worst = 0;
    int brighter = 0;
    for (int x = 2; x < 254; ++x) {
        const QPoint at(static_cast<int>(topLeft.x()) + x, static_cast<int>(topLeft.y()) + 30);
        worst = std::max(worst, std::abs(preview.pixelColor(at).red() - applied.pixelColor(at).red()));
        brighter += applied.pixelColor(at).red() > x ? 1 : 0;
    }
    EXPECT_LE(worst, 2);
    EXPECT_GT(brighter, 200) << "the exposure shows";
}

// Needs a GPU, like the tests above. A 12-bit gradient in a 16-bit file uses only the bottom
// sixteenth of the range; levels that stretch it must show the steps between, not sixteen bands.
TEST(ColorPreview, LevelsStretchTheBitsBeyondEight) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 300;
    image.height = 100;
    image.bits = 16;
    image.samples = 1;
    // TiffImage takes 8-bit values for 16-bit files too, so the 16-bit ones come from wide16.
    image.wide16 = [](int x, int, int) { return static_cast<std::uint16_t>(x * 4095 / 299); };
    const QString path = dir.filePath(QStringLiteral("twelve.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    BrowseContext context;
    QQuickView window;
    window.engine()->addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
    window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                 {QStringLiteral("active"), true},
                                 {QStringLiteral("fullScreen"), true}});
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(400, 400);
    window.loadFromModule("ImageViewer", "ViewerPage");
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isExposed(); }));
    QCoreApplication::processEvents();
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        GTEST_SKIP() << "needs a GPU";
    }
    auto* view = window.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(view, nullptr);
    context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    ASSERT_FALSE(view->autoContrast());
    view->actualSize();
    view->previewColors({{QStringLiteral("white"), 16.0 / 255.0}});
    waitUntil([] { return false; }, 500);
    const QImage shot = grabIfShown(window);
    ASSERT_FALSE(shot.isNull());
    const QPointF topLeft = view->imageToItem({0, 0}) * window.devicePixelRatio();
    QSet<int> values;
    for (int x = 2; x < 298; ++x) {
        values.insert(shot.pixelColor(static_cast<int>(topLeft.x()) + x, static_cast<int>(topLeft.y()) + 50).red());
    }
    EXPECT_GT(values.size(), 100) << "distinct levels across the gradient";
}

// Needs a GPU, like the tests above. A gradient over four 8-bit steps: rounded, it shows five
// bands; dithered, the average down each column follows the gradient, with or without sharp
// resampling, while each pixel stays within a step of it.
TEST(ColorPreview, DeepImagesAreDitheredRatherThanBanded) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 800;
    image.height = 600;
    image.bits = 16;
    image.samples = 1;
    image.wide16 = [](int x, int, int) { return static_cast<std::uint16_t>((128.0 + 4.0 * x / 799) * 257); };
    const QString path = dir.filePath(QStringLiteral("ramp.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    BrowseContext context;
    QQuickView window;
    window.engine()->addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
    window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                 {QStringLiteral("active"), true},
                                 {QStringLiteral("fullScreen"), true}});
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(400, 400);
    window.loadFromModule("ImageViewer", "ViewerPage");
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isExposed(); }));
    QCoreApplication::processEvents();
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        GTEST_SKIP() << "needs a GPU";
    }
    auto* view = window.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(view, nullptr);
    window.rootObject()->setProperty("sharpResampling", false);
    context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    EXPECT_TRUE(view->highPrecision());

    const auto measure = [&](const char* how) {
        waitUntil([] { return false; }, 500);
        const QImage shot = grabIfShown(window);
        ASSERT_FALSE(shot.isNull());
        const QRect rect = QRectF(view->imageToItem({0, 0}) * window.devicePixelRatio(), view->imageToItem({800, 600}) * window.devicePixelRatio())
                               .toRect()
                               .intersected(shot.rect())
                               .adjusted(4, 4, -4, -4);
        ASSERT_GT(rect.width(), 300);
        QSet<int> means;
        int worst = 0;
        for (int x = rect.left(); x <= rect.right(); ++x) {
            int sum = 0;
            for (int y = rect.top(); y <= rect.bottom(); ++y) {
                sum += shot.pixelColor(x, y).red();
            }
            const double mean = static_cast<double>(sum) / rect.height();
            means.insert(static_cast<int>(std::lround(mean * 8)));
            for (int y = rect.top(); y <= rect.bottom(); ++y) {
                worst = std::max(worst, static_cast<int>(std::ceil(std::abs(shot.pixelColor(x, y).red() - mean))));
            }
        }
        // Four steps in eighths are 32 at most, and rounded they would be 5.
        EXPECT_GT(means.size(), 20) << how << ": distinct column averages, in eighths of a step";
        EXPECT_LE(worst, 2) << how << ": the grain";
    };
    measure("shown as it is");
    window.rootObject()->setProperty("sharpResampling", true);
    ASSERT_TRUE(waitUntil([&] { return view->resampleActive(); }));
    measure("with sharp resampling");
}

// Needs a GPU, like the tests above. Deep colour keeps its channels in their places on the way
// to the screen, which gray images would not show.
TEST(ColorPreview, DeepColourKeepsItsChannels) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 100;
    image.height = 100;
    image.bits = 16;
    image.samples = 3;
    image.wide16 = [](int, int, int sample) { return std::uint16_t{sample == 0 ? std::uint16_t{0x8080} : sample == 1 ? std::uint16_t{0x4040} : std::uint16_t{0x2020}}; };
    const QString path = dir.filePath(QStringLiteral("colour.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    BrowseContext context;
    QQuickView window;
    window.engine()->addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
    window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                 {QStringLiteral("active"), true},
                                 {QStringLiteral("fullScreen"), true}});
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(400, 400);
    window.loadFromModule("ImageViewer", "ViewerPage");
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isExposed(); }));
    QCoreApplication::processEvents();
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        GTEST_SKIP() << "needs a GPU";
    }
    auto* view = window.rootObject()->property("view").value<ImageView*>();
    ASSERT_NE(view, nullptr);
    context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    ASSERT_TRUE(view->highPrecision());
    view->actualSize();
    waitUntil([] { return false; }, 500);
    const QImage shot = grabIfShown(window);
    ASSERT_FALSE(shot.isNull());
    const QColor shown = shot.pixelColor((view->imageToItem({50, 50}) * window.devicePixelRatio()).toPoint());
    EXPECT_NEAR(shown.red(), 128, 1);
    EXPECT_NEAR(shown.green(), 64, 1);
    EXPECT_NEAR(shown.blue(), 32, 1);
}

// Needs a GPU, like the tests above.
TEST(ColorPreview, BeforeAndAfterSplitTheShaderAtTheLine) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 300;
    image.height = 200;
    image.pixel = [](int x, int y) { return Rgb{200, static_cast<std::uint8_t>(60 + y / 2), static_cast<std::uint8_t>(40 + x / 4)}; };
    const QString path = dir.filePath(QStringLiteral("a.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});
    BrowseContext context;
    QQuickView window;
    window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                 {QStringLiteral("active"), true},
                                 {QStringLiteral("fullScreen"), true}});
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(400, 400);
    window.loadFromModule("ImageViewer", "ViewerPage");
    window.show();
    ASSERT_TRUE(waitUntil([&] { return window.isExposed(); }));
    QCoreApplication::processEvents();
    if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        GTEST_SKIP() << "needs a GPU";
    }
    QObject* page = window.rootObject();
    auto* view = page->property("view").value<ImageView*>();
    auto* splitter = page->findChild<QObject*>(QStringLiteral("compareSplitter"));
    context.openPath(path);
    ASSERT_TRUE(waitUntil([&] { return view->status() == ImageView::Status::Ready; }));
    view->actualSize();
    QMetaObject::invokeMethod(page, "startAdjust");
    page->findChild<QObject*>(QStringLiteral("adjustPanel"))->setProperty("saturation", 0);
    ASSERT_TRUE(view->colorPreviewActive());
    QMetaObject::invokeMethod(page, "toggleBeforeAfter");
    ASSERT_TRUE(waitUntil([&] { return splitter->property("active").toBool(); }));
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 500) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    const QImage shot = grabIfShown(window);
    ASSERT_FALSE(shot.isNull()) << "the window was closed";
    const double line = splitter->property("lineX").toDouble();
    const auto at = [&](double itemX) {
        const QPointF imagePoint(std::clamp(view->itemToImage(QPointF(itemX, 0)).x(), 0.0, 299.0), 100);
        return shot.pixelColor((view->mapToScene(view->imageToItem(imagePoint)) * window.devicePixelRatio()).toPoint());
    };
    const QColor left = at(line - 20);
    const QColor right = at(line + 20);
    EXPECT_GT(left.red() - left.blue(), 60) << "the picture as it was";
    EXPECT_NEAR(right.red(), right.blue(), 3) << "through the preview, without colour";
}

TEST(ImageView, HoldingTheButtonShowsThatPlaceAtActualSize) {
    LoupeFixture f;
    ASSERT_DOUBLE_EQ(f.view->zoom(), 0.25);
    EXPECT_EQ(f.view->cursor().shape(), Qt::BitmapCursor) << "a magnifying glass";

    // Near the top left, which is a quarter of the way in on the image.
    f.press(QPointF(100, 100));
    EXPECT_DOUBLE_EQ(f.view->zoom(), 1);
    QRectF area = f.view->visibleArea();
    EXPECT_NEAR(area.x(), (400 - 100) / 1600.0, 0.001) << "image x 400 stays under the mouse at view x 100";
    EXPECT_NEAR(area.y(), (400 - 100) / 1600.0, 0.001);
    EXPECT_EQ(f.view->cursor().shape(), Qt::BitmapCursor);

    // Moving looks around while it is held.
    f.move(QPointF(80, 100));
    area = f.view->visibleArea();
    EXPECT_NEAR(area.x(), (400 - 80) / 1600.0, 0.001);
    EXPECT_DOUBLE_EQ(f.view->zoom(), 1);

    f.release(QPointF(80, 100));
    EXPECT_DOUBLE_EQ(f.view->zoom(), 0.25);
    EXPECT_EQ(f.view->visibleArea(), QRectF(0, 0, 1, 1));
    f.view->setSize(QSizeF(200, 200));
    EXPECT_DOUBLE_EQ(f.view->zoom(), 0.125) << "it fits the view again, not one zoom";
}

TEST(ImageView, CursorIsAHandWhereThereIsSomethingToPanTo) {
    LoupeFixture f;
    f.view->actualSize();
    EXPECT_EQ(f.view->cursor().shape(), Qt::OpenHandCursor);
    f.press(QPointF(200, 200));
    EXPECT_DOUBLE_EQ(f.view->zoom(), 1) << "stays as it is";
    EXPECT_EQ(f.view->cursor().shape(), Qt::ClosedHandCursor);
    f.move(QPointF(150, 200));
    EXPECT_EQ(f.view->cursor().shape(), Qt::ClosedHandCursor);
    const QRectF panned = f.view->visibleArea();
    f.release(QPointF(150, 200));
    EXPECT_EQ(f.view->cursor().shape(), Qt::OpenHandCursor);
    EXPECT_EQ(f.view->visibleArea(), panned) << "panning stays where it went";
}

TEST(ImageView, SmallImageShownWholeHasNoLoupeOrHand) {
    ViewFixture f;
    QTemporaryDir dir;
    writeJpeg(dir.filePath(QStringLiteral("small.jpg")));
    ASSERT_TRUE(f.load(dir.filePath(QStringLiteral("small.jpg"))));
    ASSERT_DOUBLE_EQ(f.view->zoom(), 1);
    EXPECT_EQ(f.view->cursor().shape(), Qt::ArrowCursor);
}

TEST(ImageView, AnotherImageArrivingWhileHeldKeepsItsOwnView) {
    LoupeFixture f;
    JpegOptions options;
    options.width = 800;
    options.height = 800;
    writeJpeg(f.dir.filePath(QStringLiteral("other.jpg")), options);
    f.press(QPointF(100, 100));
    ASSERT_DOUBLE_EQ(f.view->zoom(), 1);
    ASSERT_TRUE(f.load(f.dir.filePath(QStringLiteral("other.jpg"))));
    const double zoom = f.view->zoom();
    f.release(QPointF(100, 100));
    EXPECT_DOUBLE_EQ(f.view->zoom(), zoom) << "the zoom of the first would not suit it";
}

// Why: the wheel, + and - zoom by the same steps, three to a doubling, through 100 and 200%
// exactly; a touchpad zooms smoothly instead, but holds at 100 and 200% to be landed on, and
// takes a swipe of three notches' worth for a doubling, or it flies from the whole picture to
// its pixels at once. Input: a picture at 100%, turned by a wheel's notches and by a
// touchpad's small steps (told by their scroll phase). The truth is the core's ladder
// (zoomStep) and its stops (detentZoom).
TEST(ImageView, TheWheelZoomsByStepsAndATouchpadSmoothlyWithStops) {
    LoupeFixture f;
    f.view->actualSize();
    ASSERT_EQ(f.view->zoom(), 1.0);
    f.wheel(120);
    EXPECT_DOUBLE_EQ(f.view->zoom(), iv::zoomStep(1, 1)) << "a notch, a step";
    f.wheel(240);
    EXPECT_EQ(f.view->zoom(), 2.0) << "three notches, a doubling";
    f.view->zoomOut();
    f.view->zoomOut();
    f.view->zoomOut();
    EXPECT_EQ(f.view->zoom(), 1.0) << "the keys go by the same steps";

    for (int i = 0; i < 6; ++i) {
        f.wheel(5, Qt::NoModifier, Qt::ScrollUpdate);
    }
    EXPECT_EQ(f.view->zoom(), 1.0) << "held at 100% for a little of the swipe";
    double last = f.view->zoom();
    for (int i = 0; i < 25; ++i) {  // to 280 of the 360 that make a doubling
        f.wheel(10, Qt::NoModifier, Qt::ScrollUpdate);
        EXPECT_GE(f.view->zoom(), last);
        last = f.view->zoom();
    }
    EXPECT_GT(f.view->zoom(), 1.0);
    EXPECT_LT(f.view->zoom(), 2.0) << "smoothly, between the stops";
    f.wheel(80, Qt::NoModifier, Qt::ScrollUpdate);
    EXPECT_EQ(f.view->zoom(), 2.0) << "three notches' worth, a doubling, onto the stop";
    f.wheel(-20, Qt::NoModifier, Qt::ScrollUpdate);
    EXPECT_EQ(f.view->zoom(), 2.0) << "held there turning back a little too";
}

TEST(ImageView, WheelCanAskForAnotherImageAndCtrlZooms) {
    LoupeFixture f;
    const double zoom = f.view->zoom();
    f.wheel(120);
    EXPECT_GT(f.view->zoom(), zoom) << "zooms unless told otherwise";

    f.view->fitToView();
    f.view->setWheelNavigates(true);
    QSignalSpy requests(f.view, &ImageView::navigateRequested);
    const double fitted = f.view->zoom();
    f.wheel(-120);
    ASSERT_EQ(requests.count(), 1);
    EXPECT_EQ(requests.takeFirst().at(0).toInt(), 1) << "towards the user is the next";
    f.wheel(120);
    ASSERT_EQ(requests.count(), 1);
    EXPECT_EQ(requests.takeFirst().at(0).toInt(), -1);
    EXPECT_DOUBLE_EQ(f.view->zoom(), fitted);

    // A touchpad's small steps add up to one, and turning back starts over.
    f.wheel(-50);
    f.wheel(-50);
    EXPECT_EQ(requests.count(), 0);
    f.wheel(-20);
    EXPECT_EQ(requests.count(), 1);
    requests.clear();
    f.wheel(-100);
    f.wheel(100);
    EXPECT_EQ(requests.count(), 0);

    f.wheel(120, Qt::ControlModifier);
    EXPECT_GT(f.view->zoom(), fitted);
    EXPECT_EQ(requests.count(), 0);
}

// Why: transparent parts of a picture are shown on squares of two colours, chosen in the View
// menu, and changing them must show at once. Input: a fully transparent 400 x 400 PNG, shown at
// 100% so a square of 8 picture pixels is 8 screen pixels, on black and white squares, then on
// one mid gray. The truth: two neighbouring squares differ, one black and one white; with the
// same colour twice, they are both that gray.
TEST(ImageView, TransparencyIsShownOnTheChosenSquares) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("clear.png"));
    QImage clear(400, 400, QImage::Format_ARGB32);
    clear.fill(qRgba(200, 40, 20, 0));
    ASSERT_TRUE(clear.save(path));
    ViewFixture fixture;
    fixture.view->setBackdropFirst(Qt::black);
    fixture.view->setBackdropSecond(Qt::white);
    ASSERT_TRUE(fixture.load(path));
    QImage image = fixture.grab();
    // Two squares side by side, sampled in their middles.
    const QColor left = image.pixelColor(196, 196);
    const QColor right = image.pixelColor(204, 196);
    EXPECT_NE(left.red(), right.red());
    EXPECT_EQ(std::min(left.red(), right.red()), 0);
    EXPECT_EQ(std::max(left.red(), right.red()), 255);
    EXPECT_EQ(left.green(), left.red()) << "no colour from under the transparency";

    fixture.view->setBackdropFirst(QColor(128, 128, 128));
    fixture.view->setBackdropSecond(QColor(128, 128, 128));
    image = fixture.grab();
    expectColor(image, 196, 196, QColor(128, 128, 128));
    expectColor(image, 204, 196, QColor(128, 128, 128));
}

// Why: going between the preview and the large view hands the decoded picture over instead of
// reading the file again, whichever of the two views changes first, while a changed file is
// read anew. Input: a picture shown in one view, its file then overwritten with zeros under the
// same size and time, so that only the picture in memory can be shown; then a real change. The
// truth: the other view ready with the picture, and after the change the new size.
TEST(ImageView, HandsThePictureOverToTheNextView) {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("a.jpg"));
    writeJpeg(path);
    const auto file = QFileInfo(path).filesystemFilePath();
    ImageView preview;
    ImageView large;
    preview.setSource(path);
    ASSERT_TRUE(settled(&preview));
    const int width = preview.imageWidth();

    const auto modified = std::filesystem::last_write_time(file);
    iv::test::writeFile(file, std::vector<std::uint8_t>(std::filesystem::file_size(file)));
    std::filesystem::last_write_time(file, modified);
    preview.setSource({});
    large.setSource(path);
    ASSERT_TRUE(settled(&large)) << large.errorString().toStdString();
    EXPECT_EQ(large.imageWidth(), width);
    preview.setSource(path);
    large.setSource({});
    ASSERT_TRUE(settled(&preview)) << preview.errorString().toStdString();

    JpegOptions other;
    other.width = width + 32;
    writeJpeg(path, other);
    preview.setSource({});
    large.setSource(path);
    ASSERT_TRUE(settled(&large));
    EXPECT_EQ(large.imageWidth(), width + 32);
}

// The linear preview path (adjust-colours.md, Preview): tiles in linear light,
// unclipped, which the shaders encode once at the end. These need a GPU, like the tests above.

namespace {

// The viewer page on a picture, at the size of a small window.
struct LinearPreviewWindow {
    BrowseContext context;
    QQuickView window;
    ImageView* view = nullptr;
    bool usable = false;  // false on the software renderer, which has no shaders

    explicit LinearPreviewWindow(const QString& path, bool sharp) {
        window.engine()->addImageProvider(QLatin1StringView(iv::ThumbnailProvider::kProviderId), new iv::ThumbnailProvider);
        window.setInitialProperties({{QStringLiteral("context"), QVariant::fromValue(&context)},
                                     {QStringLiteral("active"), true},
                                     {QStringLiteral("fullScreen"), true}});
        window.setResizeMode(QQuickView::SizeRootObjectToView);
        window.resize(400, 400);
        window.loadFromModule("ImageViewer", "ViewerPage");
        window.show();
        if (!waitUntil([&] { return window.isExposed(); })) {
            return;
        }
        QCoreApplication::processEvents();
        if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
            return;
        }
        view = window.rootObject()->property("view").value<ImageView*>();
        window.rootObject()->setProperty("sharpResampling", sharp);
        context.openPath(path);
        usable = view && waitUntil([&] { return view->status() == ImageView::Status::Ready; });
    }

    // The window once the tiles of the current path have arrived.
    QImage grab() {
        waitUntil([] { return false; }, 500);
        return grabIfShown(window);
    }
};

}  // namespace

// Input: a 16-bit picture of smooth colour ramps, nothing adjusted, shown at 1:1 and reduced by
// sharp resampling. The truth: the encoded path. The linear one encodes once instead of three
// times, so the two may differ by a level of rounding and dither, no more.
TEST(ColorPreview, TheLinearPathShowsWhatTheEncodedPathShows) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 600;
    image.height = 500;
    image.bits = 16;
    image.wide16 = [](int x, int y, int sample) {
        return static_cast<std::uint16_t>(sample == 0 ? x * 109 : sample == 1 ? y * 131 : ((x + y) % 97) * 675);
    };
    const QString path = dir.filePath(QStringLiteral("ramps.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    for (const bool sharp : {false, true}) {
        LinearPreviewWindow shown(path, sharp);
        if (!shown.usable) {
            GTEST_SKIP() << "needs a GPU";
        }
        shown.view->setLinearPreview(false);  // whatever IV_LINEAR_PREVIEW says
        if (!sharp) {
            shown.view->actualSize();
        }
        const QImage encoded = shown.grab();
        shown.view->setLinearPreview(true);
        ASSERT_TRUE(waitUntil([&] { return shown.view->status() == ImageView::Status::Ready && shown.view->linearTiles(); }));
        const QImage linear = shown.grab();
        ASSERT_FALSE(encoded.isNull() || linear.isNull());
        const qreal ratio = shown.window.devicePixelRatio();
        const QRect area = QRectF(shown.view->imageToItem({0, 0}) * ratio, shown.view->imageToItem({600, 500}) * ratio)
                               .toAlignedRect().adjusted(4, 4, -4, -4).intersected(QRect(QPoint(0, 0), encoded.size()).adjusted(4, 4, -4, -4));
        ASSERT_GT(area.width() * area.height(), 10000);
        EXPECT_LE(largestDifference(encoded, linear, area), 2) << (sharp ? "resampled" : "at 1:1");
    }
}

// Input: a float picture, shown without stretching, whose two stripes lie past white, at 1.5
// and 2. Lowering exposure by 3 stops brings them back as two grays on the linear path; the
// encoded path clipped both to white before exposure saw them, so they stay one gray.
TEST(ColorPreview, LoweringExposureBringsBackWhatLiesPastWhiteOnlyOnTheLinearPath) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 300;
    image.height = 200;
    image.bits = 32;
    image.sampleFormat = 3;  // SAMPLEFORMAT_IEEEFP
    image.float32 = [](int x, int, int) { return x < 150 ? 1.5F : 2.0F; };
    const QString path = dir.filePath(QStringLiteral("bright.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    LinearPreviewWindow shown(path, false);
    if (!shown.usable) {
        GTEST_SKIP() << "needs a GPU";
    }
    shown.view->setLinearPreview(false);  // whatever IV_LINEAR_PREVIEW says
    shown.view->setAutoContrast(false);
    shown.view->actualSize();
    const qreal ratio = shown.window.devicePixelRatio();
    const QPoint left = (shown.view->imageToItem({75, 100}) * ratio).toPoint();
    const QPoint right = (shown.view->imageToItem({225, 100}) * ratio).toPoint();
    const auto stripes = [&] {
        shown.view->previewColors({{QStringLiteral("exposure"), -3.0}});
        const QImage grabbed = shown.grab();
        return std::pair{grabbed.pixelColor(left).green(), grabbed.pixelColor(right).green()};
    };
    const auto [encodedLeft, encodedRight] = stripes();
    EXPECT_LE(std::abs(encodedLeft - encodedRight), 2) << "both clipped to white first";
    shown.view->setLinearPreview(true);
    ASSERT_TRUE(waitUntil([&] { return shown.view->status() == ImageView::Status::Ready && shown.view->linearTiles(); }));
    const auto [linearLeft, linearRight] = stripes();
    EXPECT_GT(linearRight - linearLeft, 20) << "two grays, the brighter on the right";
    EXPECT_LT(linearRight, 250) << "below white";
    // Applying keeps what floats hold past white, so the preview must not press it.
    shown.view->previewColors({{QStringLiteral("exposure"), 1.0}});
    EXPECT_EQ(shown.view->colorPreviewShoulder(), 1);
}

// Why: the preview fitted colours to the screen's range where applying fits them to the picture's,
// so a green of Display P3 turned bluish in the preview alone; and a red too bright for sRGB was
// cut off before exposure saw it. Input: a 16-bit picture of P3 ramps reaching its purest
// colours, with each stage that measures or fits a colour, on the linear path, which is the one
// in use unless turned off. The truth: what applying gives.
TEST(ColorPreview, WideColoursArePreviewedAsApplyingGivesThem) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 300;
    image.height = 200;
    image.bits = 16;
    image.iccProfile = iv::makeRgbProfile("P3", {{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}, {0.3127, 0.3290}}, 0);
    // Red against green, with blue rising in bands.
    image.wide16 = [](int x, int y, int sample) {
        return static_cast<std::uint16_t>(sample == 0 ? x * 219 : sample == 1 ? y * 329 : y / 50 * 12000);
    };
    const auto pixel = [&](int x, int y) {
        const auto level = [&](int sample) { return static_cast<std::uint8_t>(image.wide16(x, y, sample) >> 8); };
        return Rgb{level(0), level(1), level(2)};
    };
    const QString path = dir.filePath(QStringLiteral("p3.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    LinearPreviewWindow shown(path, false);
    if (!shown.usable) {
        GTEST_SKIP() << "needs a GPU";
    }
    shown.view->setLinearPreview(true);  // whatever IV_LINEAR_PREVIEW says
    shown.view->setAutoContrast(false);
    shown.view->actualSize();
    ASSERT_TRUE(waitUntil([&] { return shown.view->status() == ImageView::Status::Ready && shown.view->linearTiles(); }));
    for (const QVariantMap& settings : {QVariantMap{{QStringLiteral("exposure"), -2.0}}, QVariantMap{{QStringLiteral("exposure"), 0.8}},
                                        QVariantMap{{QStringLiteral("temperature"), 4000}, {QStringLiteral("tint"), 15}},
                                        QVariantMap{{QStringLiteral("saturation"), 1.5}},
                                        QVariantMap{{QStringLiteral("vibrance"), -0.6}, {QStringLiteral("contrast"), 0.4}},
                                        QVariantMap{{QStringLiteral("haze"), 0.5}, {QStringLiteral("clarity"), 0.5}}}) {
        comparePreviewWithApply(shown.view, shown.window, settings, 300, 200, pixel);
    }
}

// Input: an 8-bit picture of colour ramps, shown 1:1, with the linear path allowed. 8-bit
// pictures keep encoded tiles until Adjust opens; then linear ones are prepared while the
// encoded ones stay, and take over in one frame. The truth: the picture before. No frame of
// the change, grabbed as often as the window draws, differs from it by more than rounding.
TEST(ColorPreview, OpeningAdjustChangesTheTilesWithoutAFlash) {
    QTemporaryDir dir;
    TiffImage image;
    image.width = 600;
    image.height = 500;
    image.pixel = [](int x, int y) {
        return Rgb{static_cast<std::uint8_t>(x * 255 / 600), static_cast<std::uint8_t>(y * 255 / 500), static_cast<std::uint8_t>((x + y) % 256)};
    };
    const QString path = dir.filePath(QStringLiteral("ramps8.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    LinearPreviewWindow shown(path, false);
    if (!shown.usable) {
        GTEST_SKIP() << "needs a GPU";
    }
    shown.view->setLinearPreview(true);
    shown.view->actualSize();
    const QImage before = shown.grab();
    EXPECT_FALSE(shown.view->linearTiles()) << "an 8-bit picture keeps encoded tiles";
    const qreal ratio = shown.window.devicePixelRatio();
    const QRect area = QRectF(shown.view->imageToItem({0, 0}) * ratio, shown.view->imageToItem({600, 500}) * ratio)
                           .toAlignedRect().adjusted(4, 4, -4, -4).intersected(QRect(QPoint(0, 0), before.size()).adjusted(4, 4, -4, -4));
    ASSERT_GT(area.width() * area.height(), 10000);

    shown.view->setPreparingAdjustments(true);
    int frames = 0;
    int worst = 0;
    QElapsedTimer timer;
    timer.start();
    while (!shown.view->linearTiles() && timer.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        const QImage frame = grabIfShown(shown.window);
        ASSERT_FALSE(frame.isNull());
        worst = std::max(worst, largestDifference(before, frame, area));
        ++frames;
    }
    ASSERT_TRUE(shown.view->linearTiles()) << "linear tiles took over";
    worst = std::max(worst, largestDifference(before, shown.grab(), area));
    EXPECT_GT(frames, 0);
    EXPECT_LE(worst, 2) << "over " << frames << " frames";

    // Closing Adjust goes back the same way.
    shown.view->setPreparingAdjustments(false);
    ASSERT_TRUE(waitUntil([&] { return !shown.view->linearTiles(); }));
    EXPECT_LE(largestDifference(before, shown.grab(), area), 2);
}

// A picture of more than 8 bits has half-float tiles anyway, so it is linear from the start,
// with no change when Adjust opens.
TEST(ColorPreview, DeepPicturesAreLinearFromTheStart) {
    QTemporaryDir dir;
    TiffImage image;
    image.bits = 16;
    const QString path = dir.filePath(QStringLiteral("deep.tif"));
    iv::test::writeTiff(QFileInfo(path).filesystemFilePath(), {image});

    LinearPreviewWindow shown(path, false);
    if (!shown.usable) {
        GTEST_SKIP() << "needs a GPU";
    }
    shown.view->setLinearPreview(true);
    ASSERT_TRUE(waitUntil([&] { return shown.view->status() == ImageView::Status::Ready; }));
    EXPECT_TRUE(shown.view->linearTiles());
    shown.view->setPreparingAdjustments(true);
    EXPECT_TRUE(shown.view->linearTiles());
}

// Why: closing a picture with linear tiles did not say that they were gone, so the shaders took the
// encoded tiles of the next 8-bit picture for linear light, encoded them again, and showed it
// lighter and flatter until something else changed the mode. Input: a flat dark gray 8-bit
// picture, shown first of all and then after a 16-bit one was closed. The truth: its first look.
TEST(ColorPreview, APictureOpenedAfterADeepOneWasClosedIsNotShownLighter) {
    QTemporaryDir dir;
    TiffImage plain;
    plain.width = 2400;
    plain.height = 1800;
    plain.pixel = [](int, int) { return Rgb{60, 60, 60}; };
    const QString plainPath = dir.filePath(QStringLiteral("plain.tif"));
    iv::test::writeTiff(QFileInfo(plainPath).filesystemFilePath(), {plain});
    TiffImage deep;
    deep.width = 2400;
    deep.height = 1800;
    deep.bits = 16;
    const QString deepPath = dir.filePath(QStringLiteral("deep.tif"));
    iv::test::writeTiff(QFileInfo(deepPath).filesystemFilePath(), {deep});

    for (const bool sharp : {false, true}) {
        LinearPreviewWindow shown(plainPath, sharp);
        if (!shown.usable) {
            GTEST_SKIP() << "needs a GPU";
        }
        shown.view->setLinearPreview(true);  // whatever IV_LINEAR_PREVIEW says
        const auto ready = [&] { return shown.view->status() == ImageView::Status::Ready; };
        ASSERT_TRUE(waitUntil(ready));
        ASSERT_EQ(shown.view->resampleActive(), sharp);
        const QImage before = shown.grab();
        shown.view->setSource(deepPath);
        ASSERT_TRUE(waitUntil([&] { return ready() && shown.view->linearTiles(); }));
        shown.view->setSource({});
        shown.view->setSource(plainPath);
        ASSERT_TRUE(waitUntil(ready));
        const QImage after = shown.grab();
        ASSERT_FALSE(before.isNull() || after.isNull());
        const QPoint middle = before.rect().center();
        EXPECT_NEAR(before.pixelColor(middle).green(), 60, 1);
        EXPECT_NEAR(after.pixelColor(middle).green(), 60, 1) << (sharp ? "resampled" : "drawn as is");
    }
}
