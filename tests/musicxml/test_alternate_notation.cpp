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

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"

#include "musicxml_test.h"
#include "mx/api/ScoreData.h"
#include "pugixml.hpp"
#include "test_utils.h"

using namespace denigma::test::musicxml;

namespace {

/// The number of measures in the repeat sign of each measure of the first staff, or none where it has no sign.
std::vector<std::optional<int>> alternateNotationRepeatLengths(const mx::api::ScoreData& score)
{
    std::vector<std::optional<int>> result;
    for (const auto& measure : score.parts.at(0).measures) {
        const auto& repeat = measure.staves.at(0).measureRepeat;
        result.push_back(repeat ? std::optional(repeat->measures) : std::nullopt);
    }
    return result;
}

/// A staff style applied to part of the first staff of slurs_2voices.musx, which has four 4/4 measures and two staves
/// that form one part. Its first staff has notes in two layers.
struct AlternateNotationStyle
{
    std::string xml;               ///< The alternate notation elements of the staff style.
    int startMeas{1};              ///< First measure of the range.
    int startEdu{};                ///< Where the range starts in its first measure.
    int endMeas{1};                ///< Last measure of the range.
    std::string endEdu{"2147483647"}; ///< Where the range ends in its last measure.
};

/// Exports the fixture with @p styles on its first staff, whose own alternate notation is @p staffNotation if not empty.
pugi::xml_document exportAlternateNotation(const std::vector<AlternateNotationStyle>& styles, const std::string& staffNotation = {})
{
    const auto xml = convertEditedMusicXmlFixture("slurs_2voices.musx", [&](pugi::xml_document& source) {
        auto staff = source.select_node("//others/staffSpec[@cmper='1']").node();
        ASSERT_TRUE(staff);
        staff.append_child("hasStyles");
        if (!staffNotation.empty()) {
            staff.append_child("altNotation").text().set(staffNotation.c_str());
        }
        auto others = staff.parent();
        std::string xml;
        for (size_t index = 0; index < styles.size(); ++index) {
            const auto& style = styles[index];
            const auto styleId = std::to_string(900 + index);
            xml += "<staffStyle cmper=\"" + styleId + "\"><staffLines>5</staffLines><lineSpace>24</lineSpace>" + style.xml
                   + "<styleName>Test</styleName><mask><altNotation/></mask></staffStyle>";
            xml += "<staffStyleAssign cmper=\"1\" inci=\"" + std::to_string(index) + "\"><style>" + styleId + "</style><startMeas>"
                   + std::to_string(style.startMeas) + "</startMeas><startEdu>" + std::to_string(style.startEdu) + "</startEdu><endMeas>"
                   + std::to_string(style.endMeas) + "</endMeas><endEdu>" + style.endEdu + "</endEdu></staffStyleAssign>";
        }
        ASSERT_TRUE(others.append_buffer(xml.data(), xml.size()));
    });
    pugi::xml_document result;
    EXPECT_TRUE(result.load_string(xml.c_str()));
    return result;
}

/// Each measure style as "measure:staff:type", in document order.
std::vector<std::string> alternateNotationStyleEvents(const pugi::xml_document& document)
{
    std::vector<std::string> result;
    for (const auto& selected : document.select_nodes("//measure-style")) {
        const auto style = selected.node();
        const auto measure = style.parent().parent();
        result.push_back(std::string(measure.attribute("number").value()) + ":" + style.attribute("number").value() + ":"
                         + style.first_child().attribute("type").value());
    }
    return result;
}

pugi::xml_document exportAlternateNotation(const AlternateNotationStyle& style)
{
    return exportAlternateNotation(std::vector{style});
}

} // namespace

TEST(MusicXmlAlternateNotation, MeasureRepeatsCoverTheirGroups)
{
    setupTestDataPaths();
    const auto score = createScoreDataFromMusicXmlFixture("measure_repeats.musx");
    ASSERT_TRUE(score);

    const std::vector<std::optional<int>> expected = {
        std::nullopt, // m1
        std::nullopt, // m2: dropped, reaches back before the start
        std::nullopt, // m3: second measure of the group beginning in m2
        2,            // m4
        2,            // m5: second measure of the m4 group, unflagged in Finale
        std::nullopt, // m6
        std::nullopt, // m7: layer 2 stays visible
        std::nullopt, // m8: second measure of the m7 group
        1,            // m9
        std::nullopt, // m10: layer 2 stays visible
        std::nullopt, // m11
        2,            // m12
        2,            // m13
        std::nullopt, // m14: dropped, extends past the end
    };
    EXPECT_EQ(alternateNotationRepeatLengths(*score), expected);
}

TEST(MusicXmlAlternateNotation, MeasureRepeatsAreWrittenOverTheirNotes)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("measure_repeats.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--musicxml"};
    checkStderr(
        {
            "2-bar repeat in measure 2 that would reach back before the first measure",
            "2-bar repeat in measure 14 that would extend past the last measure",
            "2-bar repeat in measure 7 that leaves the notes of other layers visible",
            "2-bar repeat in measure 10 that leaves the notes of other layers visible",
            "1-bar repeat in measure 8 that falls inside the 2-bar repeat beginning in measure 7",
        },
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0); });

    pugi::xml_document document;
    ASSERT_TRUE(document.load_file((inputPath.parent_path() / "measure_repeats.musicxml").c_str()));
    const std::vector<std::string> expected = {"4::start", "6::stop", "9::start", "10::stop", "12::start", "14::stop"};
    EXPECT_EQ(alternateNotationStyleEvents(document), expected);
    for (const char* measure : {"4", "5", "9", "12", "13"}) {
        const auto query = std::string("//part[1]/measure[@number='") + measure + "']/note/pitch";
        EXPECT_FALSE(document.select_nodes(query.c_str()).empty()) << "measure " << measure;
    }
}

TEST(MusicXmlAlternateNotation, RepeatCountersStayText)
{
    setupTestDataPaths();
    const auto score = createScoreDataFromMusicXmlFixture("measure_repeat_counters.musx");
    ASSERT_TRUE(score);
    const auto lengths = alternateNotationRepeatLengths(*score);
    ASSERT_EQ(lengths.size(), 31u);
    for (size_t index = 0; index < lengths.size(); ++index) {
        const size_t measure = index + 1;
        const bool isRepeat = (measure >= 2 && measure <= 11) || (measure >= 13 && measure <= 19);
        EXPECT_EQ(lengths[index], isRepeat ? std::optional(1) : std::nullopt) << "measure " << measure;
        std::string text;
        for (const auto& direction : score->parts[0].measures[index].staves[0].directions) {
            text += directionRunText(direction);
        }
        if (isRepeat) {
            EXPECT_EQ(text, std::to_string(measure <= 11 ? measure : measure - 11)) << "measure " << measure;
        }
    }
}

TEST(MusicXmlAlternateNotation, SlashesRunAcrossMeasuresOnTheirStaff)
{
    setupTestDataPaths();
    const auto document = exportAlternateNotation({"<altNotation>slashBeats</altNotation><altHideOtherNotes/>", 2, 0, 3});
    EXPECT_EQ(alternateNotationStyleEvents(document), (std::vector<std::string>{"2:1:start", "4:1:stop"}));
    const auto slash = document.select_node("//measure-style/slash[@type='start']").node();
    EXPECT_STREQ(slash.attribute("use-stems").value(), "no");
    EXPECT_FALSE(slash.attribute("use-dots"));
    EXPECT_FALSE(slash.first_child());
}

TEST(MusicXmlAlternateNotation, SlashDotsAreWritten)
{
    setupTestDataPaths();
    const auto document = exportAlternateNotation({"<altNotation>slashBeats</altNotation><altSlashDots/><altHideOtherNotes/>"});
    EXPECT_STREQ(document.select_node("//slash[@type='start']").node().attribute("use-dots").value(), "yes");
}

TEST(MusicXmlAlternateNotation, RhythmicNotationHasStems)
{
    setupTestDataPaths();
    const auto document = exportAlternateNotation({"<altNotation>rhythmic</altNotation><altHideOtherNotes/>"});
    const auto slash = document.select_node("//slash[@type='start']").node();
    EXPECT_STREQ(slash.attribute("use-stems").value(), "yes");
    EXPECT_FALSE(slash.child("except-voice"));
}

TEST(MusicXmlAlternateNotation, VisibleLayersAreExcepted)
{
    setupTestDataPaths();
    for (const char* style : {"slashBeats", "rhythmic"}) {
        const auto notation = "<altNotation>" + std::string(style) + "</altNotation>";
        // Layer 1 is voice 1 and layer 2 is voice 3.
        for (const auto& [layerXml, voice] : {std::pair{"", "3"}, std::pair{"<altLayer>1</altLayer>", "1"}}) {
            const auto document = exportAlternateNotation({notation + layerXml});
            const auto excepted = document.select_nodes("//slash[@type='start']/except-voice");
            ASSERT_EQ(excepted.size(), 1u) << style << layerXml;
            EXPECT_STREQ(excepted[0].node().child_value(), voice) << style << layerXml;
            const auto query = std::string("//measure[@number='1']/note[voice='") + voice + "']";
            EXPECT_FALSE(document.select_nodes(query.c_str()).empty());
        }
    }
}

TEST(MusicXmlAlternateNotation, SlashesStartAndStopInsideAMeasure)
{
    setupTestDataPaths();
    // From the second beat to the third, where notes of both layers begin.
    const auto xml = AlternateNotationStyle{"<altNotation>slashBeats</altNotation><altHideOtherNotes/>", 2, 1024, 2, "2047"};
    const auto document = exportAlternateNotation(xml);
    EXPECT_EQ(alternateNotationStyleEvents(document), (std::vector<std::string>{"2:1:start", "2:1:stop"}));

    const auto path = getOutputPath() / "alternate_notation_mid_measure.musicxml";
    ASSERT_TRUE(document.save_file(path.c_str()));
    const auto score = loadScoreData(path);
    ASSERT_TRUE(score);
    const auto& slashes = score->parts.at(0).measures.at(1).staves.at(0).slashNotation;
    ASSERT_EQ(slashes.size(), 1u);
    EXPECT_EQ(slashes[0].tickTimePosition, score->ticksPerQuarter);
    EXPECT_EQ(slashes[0].stopTickTimePosition, 2 * score->ticksPerQuarter);
}

TEST(MusicXmlAlternateNotation, StyleInterruptsTheStaffsOwnSlashes)
{
    setupTestDataPaths();
    const auto document = exportAlternateNotation({{"<altNotation>blank</altNotation>", 2, 1024, 3, "2047"}}, "slashBeats");
    EXPECT_EQ(alternateNotationStyleEvents(document), (std::vector<std::string>{"1:1:start", "2:1:stop", "3:1:start"}));
    EXPECT_EQ(document.select_nodes("//measure-style/slash").size(), 3u);
}

TEST(MusicXmlAlternateNotation, TwoBarRepeatReplacesSlashesInItsSecondMeasure)
{
    setupTestDataPaths();
    const auto document = exportAlternateNotation({
        {"<altNotation>twoBarRepeat</altNotation><altHideOtherNotes/>", 3, 0, 3},
        {"<altNotation>slashBeats</altNotation><altHideOtherNotes/>", 4, 0, 4},
    });
    EXPECT_TRUE(document.select_node("//measure[@number='3']//measure-repeat[@type='start']"));
    EXPECT_FALSE(document.select_node("//measure-style/slash"));
}

TEST(MusicXmlAlternateNotation, BlankNotationWritesNoMeasureStyle)
{
    setupTestDataPaths();
    for (const char* style : {"blank", "blankWithRests"}) {
        const auto document = exportAlternateNotation({"<altNotation>" + std::string(style) + "</altNotation>"});
        EXPECT_TRUE(document.select_nodes("//measure-style").empty()) << style;
    }
}
