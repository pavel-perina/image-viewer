// The names a batch gives its files (core/util/output_names.h). The sources are made up; the disk
// is not touched, as what is in the folder is given by name. The truth is the names a reader of the
// pattern would expect, and that no two files, nor a file and one already there, get the same one.

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

#include "core/util/output_names.h"

using namespace iv;

namespace {

using Names = std::vector<std::string>;
using Problems = std::vector<NameProblem>;

NamedSource photo(std::string stem, std::string time = "2026-12-24 18:05:09") { return {std::move(stem), std::move(time), "jpg"}; }

std::vector<OutputName> plan(const std::vector<NamedSource>& sources, const NamingRule& rule, const Names& existing = {}, const Names& originals = {}) {
    return outputNames(sources, rule, existing, originals);
}

Names namesOf(const std::vector<OutputName>& outputs) {
    Names names;
    for (const OutputName& output : outputs) {
        names.push_back(output.name);
    }
    return names;
}

Problems problemsOf(const std::vector<OutputName>& outputs) {
    Problems problems;
    for (const OutputName& output : outputs) {
        problems.push_back(output.problem);
    }
    return problems;
}

}  // namespace

// Why: the pattern itself. Input: every part, text around them and doubled braces. The truth: each
// part in place, times with their leading zeros, and the extension of the format.
TEST(OutputNames, ThePartsOfThePatternAreFilledIn) {
    const NamingRule rule{.pattern = "{year}-{month}-{day}_{hour}{minute}{second} {name} #{counter} {{x}}", .counterStart = 9, .counterDigits = 3};
    EXPECT_EQ(namesOf(plan({photo("P1026736"), photo("b")}, rule)),
              (Names{"2026-12-24_180509 P1026736 #009 {x}.jpg", "2026-12-24_180509 b #010 {x}.jpg"}));
    EXPECT_EQ(namesOf(plan({photo("a")}, {.pattern = "{counter}", .counterStart = 1234, .counterDigits = 2})), (Names{"1234.jpg"}));
    for (const std::string_view part : namingParts()) {
        EXPECT_FALSE(patternProblem("{" + std::string(part) + "}")) << part;
    }
}

// Why: a mistake in the pattern must be told while typing, not met as odd file names. The truth:
// each of these has a problem, and the good ones have none.
TEST(OutputNames, APatternThatCannotBeUsedSaysWhy) {
    for (const char* bad : {"", "   ", "{nme}", "{name", "name}", "{}", "a/b", "a:b", "{name}?", "a\tb"}) {
        EXPECT_TRUE(patternProblem(bad)) << bad;
    }
    for (const char* good : {"{name}", "{{", "Vánoce {counter}", "a.b"}) {
        EXPECT_FALSE(patternProblem(good)) << good;
    }
    EXPECT_TRUE(patternUsesTime("{name} {hour}"));
    EXPECT_FALSE(patternUsesTime("{name} {counter} {{hour}}"));
}

// Why: a.png and a.tif both become a.jpg, as do photos of one second named by the time, and one
// would replace the other. Case is ignored, as Windows and memory cards ignore it. The truth: each
// of those that clash is marked, and only those.
TEST(OutputNames, NamesSharedInTheBatchAreMarkedOnEach) {
    EXPECT_EQ(problemsOf(plan({photo("a"), photo("b"), photo("A"), photo("a")}, {})),
              (Problems{NameProblem::Shared, NameProblem::None, NameProblem::Shared, NameProblem::Shared}));
    EXPECT_EQ(problemsOf(plan({photo("a"), photo("b")}, {.pattern = "{hour}{minute}{second}"})), (Problems{NameProblem::Shared, NameProblem::Shared}));
    auto png = photo("a");
    png.extension = "png";
    EXPECT_EQ(problemsOf(plan({photo("a"), png}, {})), (Problems{NameProblem::None, NameProblem::None})) << "other extensions, other files";
}

// Why: nothing on disk may be replaced, least of all an original. Input: a folder with an original,
// another file and one of neither's name. The truth: the first two are told apart and refused.
TEST(OutputNames, NamesAlreadyInTheFolderAreMarked) {
    EXPECT_EQ(problemsOf(plan({photo("a"), photo("b"), photo("c")}, {}, {"A.JPG", "b.jpg", "notes.txt"}, {"A.JPG"})),
              (Problems{NameProblem::Original, NameProblem::Exists, NameProblem::None}));
}

// Why: one check box settles every clash. Input: three of one name, one taken in the folder with
// its first number as well, and one that is already called like a numbered one. The truth: all
// differ, none is there yet, and the first of each keeps the plain name where it is free.
TEST(OutputNames, NumbersSettleEveryClash) {
    const auto outputs = plan({photo("a"), photo("a"), photo("a (1)"), photo("B")}, {.numberTaken = true}, {"b.jpg", "b (1).jpg"});
    EXPECT_EQ(namesOf(outputs), (Names{"a.jpg", "a (1).jpg", "a (1) (1).jpg", "B (2).jpg"}));
    EXPECT_EQ(problemsOf(outputs), Problems(4, NameProblem::None));
}

// Why: a photo with a problem must not shift the numbers of those after it, so that fixing it leaves
// them as shown. Input: a photo without a time between two with one. The truth: 1, none, 3.
TEST(OutputNames, APhotoWithoutATimeKeepsItsPlaceInTheCount) {
    const std::vector<NamedSource> sources{photo("a"), photo("b", ""), photo("c")};
    const auto outputs = plan(sources, {.pattern = "{year} {counter}", .counterDigits = 1});
    EXPECT_EQ(namesOf(outputs), (Names{"2026 1.jpg", "", "2026 3.jpg"}));
    EXPECT_EQ(outputs[1].problem, NameProblem::NoTime);
    EXPECT_EQ(problemsOf(plan(sources, {})), Problems(3, NameProblem::None)) << "not needed, so not missed";
}

// Why: names good on Linux fail on Windows and on cards. Input: an original with a colon, one named
// as a device, and one of 260 letters. The truth: the first is made usable, the others are marked.
TEST(OutputNames, NamesOtherSystemsRefuseAreMendedOrMarked) {
    const auto outputs = plan({photo("12:30?"), photo("Aux"), photo("com1.x"), photo(std::string(260, 'x')), photo("console")}, {});
    EXPECT_EQ(outputs[0].name, "12_30_.jpg");
    EXPECT_EQ(problemsOf(outputs),
              (Problems{NameProblem::None, NameProblem::Unusable, NameProblem::Unusable, NameProblem::Unusable, NameProblem::None}));
}

// Why: core folds only A to Z, and the interface must be able to give a better key. Input: É and é
// with a key that knows them. The truth: they clash with that key.
TEST(OutputNames, TheKeyDecidesWhichNamesAreTheSame) {
    const std::vector<NamedSource> sources{photo("É"), photo("é")};
    EXPECT_EQ(problemsOf(plan(sources, {})), Problems(2, NameProblem::None));
    const auto same = [](std::string_view) { return std::string("same"); };
    EXPECT_EQ(problemsOf(outputNames(sources, {}, {}, {}, same)), Problems(2, NameProblem::Shared));
}
