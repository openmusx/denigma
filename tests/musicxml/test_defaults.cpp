/*
 * Copyright (C) 2026, Robert Patterson
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "core/denigma.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "formats/musicxml/musicxml.h"
#include "musicxml_test.h"
#include "mx/api/Diagnostics.h"
#include "mx/api/MusicXml.h"
#include "mx/api/ScoreData.h"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace denigma;
using namespace denigma::test::musicxml;

namespace {

struct LayoutFixture
{
    std::string musxFile;
    std::string referenceMusicXmlFile;
    // Finale appears to emit an incorrect defaults-level top-system-distance; compare against Denigma's value instead.
    long expectedTopSystemDistance;
};

const std::vector<LayoutFixture>& layoutFixtures()
{
    static const std::vector<LayoutFixture> fixtures{
        {"musicxml/page70-staff82ev.musx", "musicxml/page70-staff82ev-ref.musicxml", 211},
        {"musicxml/page70nohold-staff82ev.musx", "musicxml/page70nohold-staff82ev-ref.musicxml", 211},
    };
    return fixtures;
}

void compareMargins(const mx::api::MarginsData& actual, const mx::api::MarginsData& expected, const char* label)
{
    expectRoundedValue(actual.left, expected.left, (std::string(label) + ".left").c_str());
    expectRoundedValue(actual.right, expected.right, (std::string(label) + ".right").c_str());
    expectRoundedValue(actual.top, expected.top, (std::string(label) + ".top").c_str());
    expectRoundedValue(actual.bottom, expected.bottom, (std::string(label) + ".bottom").c_str());
}

void comparePageLayout(const mx::api::DefaultsData& actual, const mx::api::DefaultsData& expected)
{
    ASSERT_EQ(actual.pageLayout.size.has_value(), expected.pageLayout.size.has_value()) << "Presence mismatch for page size";
    if (expected.pageLayout.size) {
        expectRoundedValue(actual.pageLayout.size->height, expected.pageLayout.size->height, "page-layout.size.height");
        expectRoundedValue(actual.pageLayout.size->width, expected.pageLayout.size->width, "page-layout.size.width");
    }

    ASSERT_EQ(actual.pageLayout.margins.odd.has_value(), expected.pageLayout.margins.odd.has_value()) << "Presence mismatch for odd page margins";
    if (expected.pageLayout.margins.odd) {
        compareMargins(*actual.pageLayout.margins.odd, *expected.pageLayout.margins.odd, "page-layout.margins.odd");
    }

    ASSERT_EQ(actual.pageLayout.margins.even.has_value(), expected.pageLayout.margins.even.has_value()) << "Presence mismatch for even page margins";
    if (expected.pageLayout.margins.even) {
        compareMargins(*actual.pageLayout.margins.even, *expected.pageLayout.margins.even, "page-layout.margins.even");
    }
}

void compareSystemLayout(const mx::api::DefaultsData& actual, const mx::api::DefaultsData& expected, long expectedTopSystemDistance)
{
    ASSERT_EQ(actual.systemLayout.margins.has_value(), expected.systemLayout.margins.has_value()) << "Presence mismatch for system margins";
    if (expected.systemLayout.margins) {
        expectRoundedValue(actual.systemLayout.margins->left, expected.systemLayout.margins->left, "system-layout.margins.left");
        expectRoundedValue(actual.systemLayout.margins->right, expected.systemLayout.margins->right, "system-layout.margins.right");
    }

    expectOptionalValue(actual.systemLayout.systemDistance, expected.systemLayout.systemDistance, "system-layout.system-distance");
    ASSERT_TRUE(actual.systemLayout.topSystemDistance) << "Missing system-layout.top-system-distance";
    expectRoundedValue(*actual.systemLayout.topSystemDistance, expectedTopSystemDistance, "system-layout.top-system-distance");
}

using AppearanceKey = std::pair<mx::api::AppearanceType, std::string>;
using AppearanceMap = std::map<AppearanceKey, double>;
constexpr double APPEARANCE_VALUE_TOLERANCE = 0.00005;
constexpr double FONT_SIZE_ONE_DECIMAL_TOLERANCE = 0.05;

AppearanceMap createAppearanceMap(const std::vector<mx::api::AppearanceData>& appearance)
{
    AppearanceMap result;
    for (const auto& data : appearance) {
        const auto [it, inserted] = result.emplace(AppearanceKey{data.appearanceType, data.appearanceSubType}, data.value);
        EXPECT_TRUE(inserted) << "Duplicate appearance entry: " << data.appearanceSubType;
    }
    return result;
}

void compareAppearance(const mx::api::DefaultsData& actual, const mx::api::DefaultsData& expected)
{
    const auto actualAppearance = createAppearanceMap(actual.appearance);
    const auto expectedAppearance = createAppearanceMap(expected.appearance);
    EXPECT_GE(actualAppearance.size(), expectedAppearance.size()) << "Missing appearance entries";
    for (const auto& [key, expectedValue] : expectedAppearance) {
        const auto actualIt = actualAppearance.find(key);
        ASSERT_NE(actualIt, actualAppearance.end()) << "Missing appearance entry: " << key.second;
        EXPECT_NEAR(actualIt->second, expectedValue, APPEARANCE_VALUE_TOLERANCE) << "Mismatch for " << key.second;
    }
}

bool isGenericFontFamilyFallback(const std::string& fontFamily)
{
    return fontFamily == "music" || fontFamily == "engraved" || fontFamily == "handwritten" || fontFamily == "text" || fontFamily == "serif"
           || fontFamily == "sans-serif" || fontFamily == "cursive" || fontFamily == "fantasy" || fontFamily == "monospace";
}

mx::api::FontStyle explicitFontStyle(mx::api::FontStyle style)
{
    return style == mx::api::FontStyle::unspecified ? mx::api::FontStyle::normal : style;
}

mx::api::FontWeight explicitFontWeight(mx::api::FontWeight weight)
{
    return weight == mx::api::FontWeight::unspecified ? mx::api::FontWeight::normal : weight;
}

void compareFontData(const mx::api::FontData& actual, const mx::api::FontData& expected, const char* label)
{
    ASSERT_GE(actual.fontFamily.size(), expected.fontFamily.size()) << label << ".font-family";
    for (size_t i = 0; i < expected.fontFamily.size(); ++i) {
        EXPECT_EQ(actual.fontFamily[i], expected.fontFamily[i]) << label << ".font-family[" << i << "]";
    }
    for (size_t i = expected.fontFamily.size(); i < actual.fontFamily.size(); ++i) {
        EXPECT_TRUE(isGenericFontFamilyFallback(actual.fontFamily[i])) << label << ".font-family[" << i << "]";
    }
    EXPECT_EQ(actual.sizeType, expected.sizeType) << label << ".font-size-type";
    if (expected.sizeType == mx::api::FontSizeType::point) {
        EXPECT_NEAR(actual.sizePoint, expected.sizePoint, FONT_SIZE_ONE_DECIMAL_TOLERANCE) << label << ".font-size";
    } else {
        EXPECT_EQ(actual.sizePoint, expected.sizePoint) << label << ".font-size";
    }
    EXPECT_EQ(actual.sizeCss, expected.sizeCss) << label << ".font-size-css";
    EXPECT_EQ(explicitFontStyle(actual.style), explicitFontStyle(expected.style)) << label << ".font-style";
    EXPECT_EQ(explicitFontWeight(actual.weight), explicitFontWeight(expected.weight)) << label << ".font-weight";
    EXPECT_EQ(actual.underline, expected.underline) << label << ".underline";
    EXPECT_EQ(actual.overline, expected.overline) << label << ".overline";
    EXPECT_EQ(actual.lineThrough, expected.lineThrough) << label << ".line-through";
}

void compareOptionalFontData(const std::optional<mx::api::FontData>& actual, const std::optional<mx::api::FontData>& expected, const char* label)
{
    ASSERT_EQ(actual.has_value(), expected.has_value()) << "Presence mismatch for " << label;
    if (expected) {
        compareFontData(*actual, *expected, label);
    }
}

void compareDefaultFonts(const mx::api::DefaultsData& actual, const mx::api::DefaultsData& expected)
{
    compareOptionalFontData(actual.musicFont, expected.musicFont, "music-font");
    compareOptionalFontData(actual.wordFont, expected.wordFont, "word-font");

    ASSERT_EQ(actual.lyricFonts.size(), expected.lyricFonts.size()) << "lyric-font count";
    for (size_t i = 0; i < expected.lyricFonts.size(); ++i) {
        const auto label = "lyric-font[" + std::to_string(i) + "]";
        EXPECT_EQ(actual.lyricFonts[i].number, expected.lyricFonts[i].number) << label << ".number";
        EXPECT_EQ(actual.lyricFonts[i].name, expected.lyricFonts[i].name) << label << ".name";
        compareFontData(actual.lyricFonts[i].font, expected.lyricFonts[i].font, label.c_str());
    }
}

} // namespace

TEST(MusicXmlDefaults, PageAndSystemLayoutMatchFinaleRoundedTenths)
{
    setupTestDataPaths();

    for (const auto& fixture : layoutFixtures()) {
        const auto outputPath = exportMusicXmlFixture(fixture.musxFile);
        const auto actualScore = loadScoreData(outputPath);
        const auto expectedScore = loadScoreData(getInputPath() / fixture.referenceMusicXmlFile);
        ASSERT_TRUE(actualScore);
        ASSERT_TRUE(expectedScore);

        SCOPED_TRACE(fixture.musxFile);
        comparePageLayout(actualScore->defaults, expectedScore->defaults);
        compareSystemLayout(actualScore->defaults, expectedScore->defaults, fixture.expectedTopSystemDistance);
    }
}

TEST(MusicXmlDefaults, AppearanceMatchesFinaleToFourDecimals)
{
    setupTestDataPaths();

    for (const auto& fixture : layoutFixtures()) {
        const auto outputPath = exportMusicXmlFixture(fixture.musxFile);
        const auto actualScore = loadScoreData(outputPath);
        const auto expectedScore = loadScoreData(getInputPath() / fixture.referenceMusicXmlFile);
        ASSERT_TRUE(actualScore);
        ASSERT_TRUE(expectedScore);

        SCOPED_TRACE(fixture.musxFile);
        compareAppearance(actualScore->defaults, expectedScore->defaults);
    }
}

TEST(MusicXmlDefaults, FontsMatchFinaleWithinOneDecimalPlace)
{
    setupTestDataPaths();

    for (const auto& fixture : layoutFixtures()) {
        const auto outputPath = exportMusicXmlFixture(fixture.musxFile);
        const auto actualScore = loadScoreData(outputPath);
        const auto expectedScore = loadScoreData(getInputPath() / fixture.referenceMusicXmlFile);
        ASSERT_TRUE(actualScore);
        ASSERT_TRUE(expectedScore);

        SCOPED_TRACE(fixture.musxFile);
        compareDefaultFonts(actualScore->defaults, expectedScore->defaults);
    }
}

// Finale can save a linked part whose page layout was never calculated, leaving zero-valued
// placeholders in others::StaffSystem and others::Page. zwei_gesange.musx is such a document: its
// score resolves fully, while all three linked parts degrade partway through (part 1 has real
// startMeas values for systems 1-8 and zeros for 9-12). System locks are not shared, so the parts
// hold none of their own and inherit none from the score; the score's seven locks stay put.
TEST(MusicXmlDefaults, UncalculatedPartLayoutKeepsScoreSystemBreaks)
{
    setupTestDataPaths();

    std::filesystem::path inputPath;
    copyInputToOutput("zwei_gesange.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--musicxml", "--all-parts"};
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to musicxml: " << pathString(inputPath); });

    struct SystemCounts
    {
        int breaks = -1;       ///< Systems that begin after the first measure.
        int keptTogether = -1; ///< Systems that keep their measures on one line.
    };
    const auto countSystems = [](const std::filesystem::path& path) -> SystemCounts {
        const auto score = loadScoreData(path);
        EXPECT_TRUE(score) << "Missing MusicXML output " << pathString(path);
        if (!score) {
            return {};
        }
        // A page break also starts a system, so the systems list includes every page start.
        return SystemCounts{
            static_cast<int>(
                std::count_if(score->systems.begin(), score->systems.end(), [](const auto& system) { return system.firstMeasureIndex > 0; })),
            static_cast<int>(std::count_if(score->systems.begin(), score->systems.end(), [](const auto& system) { return system.keepTogether; })),
        };
    };

    auto scorePath = inputPath;
    scorePath.replace_extension(".musicxml");
    // The score's layout is calculated, so its seven locks still produce breaks, and its four page
    // starts after the first add two more where they do not coincide with a lock. MusicXML has no
    // break at the first measure. Each lock spans several measures, so all seven keep together.
    const auto scoreCounts = countSystems(scorePath);
    EXPECT_EQ(scoreCounts.breaks, 9);
    EXPECT_EQ(scoreCounts.keptTogether, 7);

    for (const auto& partName : {"Alto", "Viola", "Piano"}) {
        auto partPath = inputPath;
        partPath.replace_extension("");
        partPath += std::string(".") + partName + ".musicxml";
        SCOPED_TRACE(partName);
        const auto partCounts = countSystems(partPath);
        EXPECT_EQ(partCounts.breaks, 0);
        EXPECT_EQ(partCounts.keptTogether, 0);
    }
}

TEST(MusicXmlDefaults, ExportsAuthoredPageBreaks)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("musicxml/page70-staff82ev.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score);

    const auto pageBreaks = std::count_if(score->pages.begin(), score->pages.end(), [](const auto& page) { return page.firstMeasureIndex > 0; });
    EXPECT_EQ(pageBreaks, 1);
    // A page begins a line of music, so each page start is also a listed system.
    for (const auto& page : score->pages) {
        EXPECT_TRUE(std::any_of(
            score->systems.begin(), score->systems.end(), [&](const auto& system) { return system.firstMeasureIndex == page.firstMeasureIndex; }))
            << "page at measure index " << page.firstMeasureIndex << " does not begin a system";
    }
}

TEST(MusicXmlDefaults, ExportsEveryPageStartWithPageNumber)
{
    setupTestDataPaths();

    std::filesystem::path inputPath;
    copyInputToOutput("zwei_gesange.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--musicxml"};
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to musicxml: " << pathString(inputPath); });

    auto scorePath = inputPath;
    scorePath.replace_extension(".musicxml");
    const auto score = loadScoreData(scorePath);
    ASSERT_TRUE(score);

    std::vector<std::string> pageNumbers;
    for (const auto& page : score->pages) {
        ASSERT_TRUE(page.pageNumber) << "page without page-number at measure index " << page.firstMeasureIndex;
        pageNumbers.push_back(*page.pageNumber);
    }
    EXPECT_EQ(pageNumbers, (std::vector<std::string>{"1", "2", "3", "4", "5"}));
    ASSERT_FALSE(score->pages.empty());
    EXPECT_EQ(score->pages.front().firstMeasureIndex, 0);
}

// The systems and pages Denigma lists must reach mx in order, one per measure, with every page
// start also listed as a system, or mx repairs them and reports each repair.
TEST(MusicXmlDefaults, SystemsAndPagesWriteWithoutDiagnostics)
{
    setupTestDataPaths();

    const auto inputPath = getInputPath() / "zwei_gesange.musx";
    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    const auto inputData = formats::enigmaxml::detail::extractMusxInputData(inputPath, context);
    const auto score = formats::musicxml::detail::createMusicXmlDocument(inputData, context);
    ASSERT_FALSE(score.systems.empty());
    ASSERT_FALSE(score.pages.empty());

    std::vector<std::string> messages;
    auto diagnostics =
        mx::api::Diagnostics([&](const mx::api::Diagnostic& diagnostic) { messages.emplace_back(mx::api::formatDiagnostic(diagnostic)); });
    auto documentResult = mx::api::fromScore(score, diagnostics);
    ASSERT_TRUE(documentResult.ok());
    std::ostringstream output;
    ASSERT_TRUE(documentResult.value().writeToStream(output, diagnostics).ok());
    EXPECT_TRUE(messages.empty()) << messages.front();
    // The score's system locks keep their measures together.
    EXPECT_NE(output.str().find(R"(new-system="no")"), std::string::npos);
}
