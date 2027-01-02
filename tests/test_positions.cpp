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
#include <initializer_list>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "core/denigma.h"
#include "core/musx_reader.h"
#include "denigma/formats/mnx.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "formats/musicxml/musicxml_mapping.h"
#include "nlohmann/json.hpp"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace musx::dom;
using musx::util::Fraction;

namespace {

// Measure 3 of this fixture starts with eighth-note triplets on staff 1, with a dynamic and a hairpin both stored at Edu
// 341 for the second note, which starts at 341 1/3. Staff 2 has only an entry at 0 there, and is in the same instrument.
constexpr const char* positionsFixture = "slurs_2voices.musx";
constexpr size_t positionsMeasureIndex = 2;

std::string loadPositionsXml()
{
    std::filesystem::path musxPath;
    copyInputToOutput(positionsFixture, musxPath);
    denigma::DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = musxPath;
    const auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(musxPath, denigmaContext);
    return {inputData.primaryBuffer.begin(), inputData.primaryBuffer.end()};
}

/// @brief Replaces the only occurrence of @p from.
void replacePositionsXmlOnce(std::string& xml, const std::string& from, const std::string& to)
{
    const auto pos = xml.find(from);
    ASSERT_NE(pos, std::string::npos) << from;
    ASSERT_EQ(xml.find(from, pos + 1), std::string::npos) << from;
    xml.replace(pos, from.size(), to);
}

void insertPositionsXmlBefore(std::string& xml, const std::string& needle, const std::string& text)
{
    const auto pos = xml.find(needle);
    ASSERT_NE(pos, std::string::npos) << needle;
    xml.insert(pos, text);
}

/// @brief Makes the two staves separate instruments.
void separatePositionsInstruments(std::string& xml)
{
    const std::string startTag = "<multiStaffInstGroup ";
    const std::string endTag = "</multiStaffGroupID>";
    const auto start = xml.find(startTag);
    ASSERT_NE(start, std::string::npos);
    xml.erase(start, xml.find(endTag, start) + endTag.size() - start);
    const auto uuid = xml.find("<instUuid>", xml.find("<staffSpec cmper=\"2\">"));
    ASSERT_NE(uuid, std::string::npos);
    const auto uuidEnd = xml.find("</instUuid>", uuid);
    xml.replace(uuid, uuidEnd - uuid, "<instUuid>" + std::string(musx::dom::uuid::Violin));
}

musx::dom::DocumentPtr createPositionsDocument(const std::string& xml)
{
    return musx::factory::DocumentFactory::create<denigma::MusxReader>(std::vector<char>(xml.begin(), xml.end()));
}

nlohmann::json exportPositionsMnx(const std::string& xml)
{
    std::ostringstream output;
    denigma::ConverterRegistry registry;
    denigma::formats::mnx::registerConverters(registry);
    const auto* converter = registry.find(denigma::FormatId::EnigmaXml, denigma::FormatId::MnxJson);
    EXPECT_NE(converter, nullptr);
    denigma::formats::mnx::Options options;
    options.common.sourceName = positionsFixture;
    options.includeTempoTool = true;
    converter->convert(std::as_bytes(std::span<const char>(xml.data(), xml.size())), output, denigma::ConversionRequest{&options});
    return nlohmann::json::parse(output.str());
}

Fraction positionFromMnx(const nlohmann::json& position)
{
    return {position["fraction"][0].get<int>(), position["fraction"][1].get<int>()};
}

/// @brief The position of the measure's one dynamic of @p type.
Fraction positionsMeasureDynamic(const nlohmann::json& mnx, const std::string& type)
{
    std::vector<Fraction> positions;
    for (const auto& dynamic : mnx["parts"][0]["measures"][positionsMeasureIndex]["dynamics"]) {
        if (dynamic["type"] == type) {
            positions.push_back(positionFromMnx(dynamic["position"]));
        }
    }
    EXPECT_EQ(positions.size(), 1u) << type;
    return positions.empty() ? Fraction{} : positions.front();
}

std::string positionsTempoAssign(int inci, int edu, int staff)
{
    return "<measExprAssign cmper=\"3\" inci=\"" + std::to_string(inci) + "\"><textExprID>900</textExprID><horzEduOff>" + std::to_string(edu)
           + "</horzEduOff><staffAssign>" + std::to_string(staff) + "</staffAssign></measExprAssign>\n";
}

std::string positionsTempoDef(int inci, int edu)
{
    return "<tempoDef cmper=\"3\" inci=\"" + std::to_string(inci) + "\"><absoluteRatio>55924</absoluteRatio><eldur>" + std::to_string(edu)
           + "</eldur><unit>1000</unit></tempoDef>\n";
}

std::vector<Fraction> positionsMeasureTempos(const nlohmann::json& mnx)
{
    std::vector<Fraction> result;
    const auto& measure = mnx["global"]["measures"][positionsMeasureIndex];
    if (measure.contains("tempos")) {
        for (const auto& tempo : measure["tempos"]) {
            result.push_back(tempo.contains("location") ? positionFromMnx(tempo["location"]) : Fraction{});
        }
    }
    return result;
}

} // namespace

TEST(Positions, MnxDynamicsAndHairpinsMeetTheirTupletNote)
{
    setupTestDataPaths();
    const auto mnx = exportPositionsMnx(loadPositionsXml());
    EXPECT_EQ(positionsMeasureDynamic(mnx, "immediate"), Fraction(1, 12));
    EXPECT_EQ(positionsMeasureDynamic(mnx, "gradual"), Fraction(1, 12));
}

TEST(Positions, MnxSnapsOnlyWithinOneEduOfAnEntry)
{
    setupTestDataPaths();
    const auto xml = loadPositionsXml();
    const auto dynamicStoredAt = [&](int edu) {
        auto edited = xml;
        replacePositionsXmlOnce(edited, "<horzEduOff>341</horzEduOff>", "<horzEduOff>" + std::to_string(edu) + "</horzEduOff>");
        return positionsMeasureDynamic(exportPositionsMnx(edited), "immediate");
    };
    EXPECT_EQ(dynamicStoredAt(683), Fraction(1, 6)); // the third note starts at 682 2/3
    EXPECT_EQ(dynamicStoredAt(1), Fraction{});
    EXPECT_EQ(dynamicStoredAt(345), Fraction::fromEdu(345));
    EXPECT_EQ(dynamicStoredAt(500), Fraction::fromEdu(500));
}

TEST(Positions, MnxTemposAtOneTupletNoteAreOneTempo)
{
    setupTestDataPaths();
    auto xml = loadPositionsXml();
    separatePositionsInstruments(xml);
    insertPositionsXmlBefore(xml, "<textExprDef ", R"xml(<textBlock cmper="900">
      <textID>900</textID>
      <textTag>expression</textTag>
    </textBlock>
    <textExprDef cmper="900">
      <textIDKey>900</textIDKey>
      <categoryID>2</categoryID>
      <value>96</value>
      <auxdata1>1024</auxdata1>
      <playType>time</playType>
    </textExprDef>
    )xml");
    insertPositionsXmlBefore(xml, "</texts>", "<expression number=\"900\">^fontTxt(Times New Roman,4096)^size(12)^nfx(0)Allegro</expression>\n");
    // The second assignment is in the instrument with no entry at the position, so it keeps its stored Edu.
    insertPositionsXmlBefore(xml, "<measExprAssign ", positionsTempoAssign(10, 341, 1) + positionsTempoAssign(11, 341, 2));
    EXPECT_EQ(positionsMeasureTempos(exportPositionsMnx(xml)), (std::vector<Fraction>{Fraction(1, 12)}));

    // The Tempo Tool change at the expression's position loses to it. Two others one Edu apart are both kept.
    insertPositionsXmlBefore(xml, "<measExprAssign ", positionsTempoDef(0, 341) + positionsTempoDef(1, 2000) + positionsTempoDef(2, 2001));
    EXPECT_EQ(
        positionsMeasureTempos(exportPositionsMnx(xml)), (std::vector<Fraction>{Fraction(1, 12), Fraction::fromEdu(2000), Fraction::fromEdu(2001)}));
}

TEST(Positions, MnxTextAtTheFirstEntryOmitsItsPosition)
{
    setupTestDataPaths();
    const auto xml = loadPositionsXml();
    const auto textStoredAt = [&](int edu) {
        auto edited = xml;
        const std::string storedEdu = "2048";
        const auto assignPos = edited.find("<textExprID>10</textExprID>");
        EXPECT_NE(assignPos, std::string::npos);
        const auto eduPos = edited.find("<horzEduOff>" + storedEdu, assignPos);
        EXPECT_NE(eduPos, std::string::npos);
        edited.replace(edited.find(storedEdu, eduPos), storedEdu.size(), std::to_string(edu));
        const auto mnx = exportPositionsMnx(edited);
        const auto& texts = mnx["parts"][0]["measures"][positionsMeasureIndex]["text"];
        EXPECT_EQ(texts.size(), 1u);
        return texts.empty() ? nlohmann::json{} : texts[0];
    };
    EXPECT_FALSE(textStoredAt(1).contains("position"));
    EXPECT_EQ(positionFromMnx(textStoredAt(341)["position"]), Fraction(1, 12));
}

TEST(Positions, QuintupletNotesCanBeStoredAtEvenEdus)
{
    setupTestDataPaths();
    auto xml = loadPositionsXml();
    // Turn the first triplet of measure 3 into five eighths in the time of four, over notes of the triplets after it.
    for (const int entryNumber : {72, 75}) {
        const auto start = xml.find("<tupletDef entnum=\"" + std::to_string(entryNumber) + "\"");
        ASSERT_NE(start, std::string::npos);
        const std::string endTag = "</tupletDef>";
        xml.erase(start, xml.find(endTag, start) + endTag.size() - start);
    }
    const auto replaceInFirstTuplet = [&](const std::string& from, const std::string& to) {
        const auto pos = xml.find(from, xml.find("<tupletDef entnum=\"69\""));
        ASSERT_NE(pos, std::string::npos);
        xml.replace(pos, from.size(), to);
    };
    replaceInFirstTuplet("<symbolicNum>3</symbolicNum>", "<symbolicNum>5</symbolicNum>");
    replaceInFirstTuplet("<refNum>2</refNum>", "<refNum>4</refNum>");

    const auto document = createPositionsDocument(xml);
    const auto measure = document->getOthers()->get<others::Measure>(SCORE_PARTID, Cmper(positionsMeasureIndex + 1));
    ASSERT_TRUE(measure);
    // The second and fourth notes start at 409.6 and 1228.8.
    EXPECT_EQ(measure->calcSnappedGlobalPosition(1, Fraction::fromEdu(410)), Fraction(1, 10));
    EXPECT_EQ(measure->calcSnappedGlobalPosition(1, Fraction::fromEdu(1229)), Fraction(3, 10));
}

TEST(Positions, MusicXmlTicksMeetTheirTupletNoteInFineDivisions)
{
    setupTestDataPaths();
    const auto xml = loadPositionsXml();
    const auto document = createPositionsDocument(xml);
    const auto measure = document->getOthers()->get<others::Measure>(SCORE_PARTID, Cmper(positionsMeasureIndex + 1));
    ASSERT_TRUE(measure);

    // Triplets, quintuplets and septuplets down to 128th notes need this many divisions, over three to an Edu.
    denigma::formats::musicxml::detail::MusicXmlTimingPlan timing;
    timing.divisions = 32 * 3 * 5 * 7;
    const auto stored = Fraction::fromEdu(341);
    EXPECT_NE(timing.calcNearestMusicXmlDivisions(stored), timing.divisions / 3);
    EXPECT_EQ(timing.calcNearestMusicXmlDivisionsForStaff(measure, 1, stored), timing.divisions / 3);
    EXPECT_EQ(timing.calcNearestMusicXmlDivisionsForStaff(measure, 2, stored), timing.divisions / 3);
}

TEST(Positions, MnxDynamicMeetsATupletNoteOnTheInstrumentsOtherStaff)
{
    setupTestDataPaths();
    auto xml = loadPositionsXml();
    const std::string storedAssign = "<staffAssign>1</staffAssign>";
    const auto staffPos = xml.find(storedAssign, xml.find("<horzEduOff>341</horzEduOff>"));
    ASSERT_NE(staffPos, std::string::npos);
    xml.replace(staffPos, storedAssign.size(), "<staffAssign>2</staffAssign>");
    EXPECT_EQ(positionsMeasureDynamic(exportPositionsMnx(xml), "immediate"), Fraction(1, 12));

    separatePositionsInstruments(xml);
    const auto mnx = exportPositionsMnx(xml);
    ASSERT_EQ(mnx["parts"].size(), 2u);
    const auto& dynamics = mnx["parts"][1]["measures"][positionsMeasureIndex]["dynamics"];
    ASSERT_EQ(dynamics.size(), 1u);
    EXPECT_EQ(positionFromMnx(dynamics[0]["position"]), Fraction::fromEdu(341));
}

TEST(Positions, MusicXmlTicksAreNearestWithManyDivisions)
{
    // The least common multiple of 16, 9, 5, 11, 13, 23 and 31, as a score with such tuplets needs.
    denigma::formats::musicxml::detail::MusicXmlTimingPlan timing;
    timing.divisions = 73410480;

    EXPECT_EQ(timing.calcNearestMusicXmlDivisions(Fraction(31, 36)), 252858320);
    EXPECT_EQ(timing.calcNearestMusicXmlDivisions(Fraction::fromEdu(683)), 48964217); // 48964216.64
    EXPECT_EQ(timing.calcNearestMusicXmlDivisions(Fraction::fromEdu(-683)), -48964217);
    EXPECT_EQ(timing.calcNearestMusicXmlDivisions(Fraction::fromEdu(4095)), 293570230); // 293570230.08
    EXPECT_EQ(timing.calcNearestMusicXmlDivisions(Fraction{}), 0);
}

TEST(Positions, MusicXmlDivisionsStayWithinTheMaximum)
{
    using Selector = denigma::formats::musicxml::detail::MusicXmlDivisionsSelector;
    const auto quarter = Fraction(1, 4);
    const auto addTuplets = [&](Selector& selector, std::initializer_list<int> actualNotes) {
        for (const int actual : actualNotes) {
            selector.addLength(quarter * Fraction(8, actual), quarter);
        }
    };

    Selector exact;
    EXPECT_EQ(exact.calcDivisions(), 8);
    addTuplets(exact, {9, 11, 13});
    EXPECT_EQ(exact.calcDivisions(), 8 * 9 * 11 * 13);

    // A short length alone does not call for a fallback.
    Selector fine;
    fine.addLength(Fraction(1, 256), Fraction(1, 256));
    EXPECT_EQ(fine.calcDivisions(), 64);

    Selector coarse;
    addTuplets(coarse, {9, 11, 13, 23, 31});
    coarse.addLength(Fraction(1, 128), Fraction(1, 128));
    EXPECT_EQ(coarse.calcDivisions(), Selector::TUPLET_FALLBACK_DIVISIONS);
    // A dotted 128th is longer than a 128th but not a whole number of them.
    coarse.addLength(Fraction(3, 256), Fraction(3, 256));
    EXPECT_EQ(coarse.calcDivisions(), Selector::EDU_FALLBACK_DIVISIONS);

    // The least common multiple of these exceeds the range of int.
    Selector huge;
    addTuplets(huge, {9, 11, 13, 17, 19, 23, 25, 29, 31});
    EXPECT_EQ(huge.calcDivisions(), Selector::TUPLET_FALLBACK_DIVISIONS);
}

TEST(Positions, MusicXmlRoundedDurationsFillTheirTuplet)
{
    denigma::formats::musicxml::detail::MusicXmlTimingPlan timing;
    timing.divisions = denigma::formats::musicxml::detail::MusicXmlDivisionsSelector::TUPLET_FALLBACK_DIVISIONS;

    for (const int actual : {7, 11, 13, 23, 31}) {
        const Fraction duration(1, actual);
        Fraction start;
        int ticks = 0;
        for (int index = 0; index < actual; ++index) {
            EXPECT_EQ(ticks, timing.calcNearestMusicXmlDivisions(start));
            ticks += timing.calcMusicXmlDurationAt(start, duration);
            start += duration;
        }
        EXPECT_EQ(ticks, 4 * timing.divisions) << actual << " notes";
    }
}
