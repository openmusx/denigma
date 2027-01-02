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

#include "core/denigma.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "formats/musicxml/musicxml.h"
#include "musicxml_test.h"
#include "gtest/gtest.h"

#include <algorithm>
#include <filesystem>
#include <ostream>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "mx/api/CurveData.h"
#include "mx/api/Diagnostics.h"
#include "mx/api/GlissandoData.h"
#include "mx/api/MusicXml.h"
#include "mx/api/NoteData.h"
#include "mx/api/ScoreData.h"
#include "mx/api/WavyLineData.h"
#include "pugixml.hpp"
#include "test_utils.h"

using namespace denigma::test::musicxml;

namespace {

struct ComparableSlurEvent
{
    std::string endpoint;
    size_t partIndex{};
    size_t measureIndex{};
    size_t staffIndex{};
    size_t noteIndex{};
    bool isChord{};
    mx::api::Step step{};
    int alter{};
    int octave{};
    int numberLevel{};
    mx::api::CurveOrientation curveOrientation{};
    mx::api::LineType lineType{};

    bool operator==(const ComparableSlurEvent&) const = default;
};

std::ostream& operator<<(std::ostream& os, const ComparableSlurEvent& event)
{
    return os << event.endpoint << " part=" << event.partIndex << " measure=" << event.measureIndex << " staff=" << event.staffIndex
              << " note=" << event.noteIndex << " chord=" << event.isChord << " step=" << static_cast<int>(event.step) << " alter=" << event.alter
              << " octave=" << event.octave << " number=" << event.numberLevel << " orientation=" << static_cast<int>(event.curveOrientation)
              << " lineType=" << static_cast<int>(event.lineType);
}

std::vector<ComparableSlurEvent> createComparableSlurEvents(const mx::api::ScoreData& score)
{
    std::vector<ComparableSlurEvent> result;
    std::unordered_map<int, int> normalizedNumberLevels;
    int nextNumberLevel = 1;
    const auto normalizeNumberLevel = [&](int numberLevel) {
        if (numberLevel <= 0) {
            return numberLevel;
        }
        const auto [numberIt, inserted] = normalizedNumberLevels.emplace(numberLevel, nextNumberLevel);
        if (inserted) {
            ++nextNumberLevel;
        }
        return numberIt->second;
    };

    for (size_t partIndex = 0; partIndex < score.parts.size(); ++partIndex) {
        const auto& part = score.parts.at(partIndex);
        for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
            const auto& measure = part.measures.at(measureIndex);
            for (size_t staffIndex = 0; staffIndex < measure.staves.size(); ++staffIndex) {
                const auto& staff = measure.staves.at(staffIndex);
                for (const auto& voicePair : staff.voices) {
                    const auto& voice = voicePair.second;
                    for (size_t noteIndex = 0; noteIndex < voice.notes.size(); ++noteIndex) {
                        const auto& note = voice.notes.at(noteIndex);
                        const auto appendEvent = [&](std::string endpoint, int numberLevel, mx::api::CurveOrientation curveOrientation,
                                                     mx::api::LineType lineType) {
                            result.push_back({
                                std::move(endpoint),
                                partIndex,
                                measureIndex,
                                staffIndex,
                                noteIndex,
                                note.isChord,
                                note.isRest ? mx::api::Step::unspecified : note.pitchData.step,
                                note.isRest ? 0 : note.pitchData.alter,
                                note.isRest ? 0 : note.pitchData.octave,
                                normalizeNumberLevel(numberLevel),
                                curveOrientation,
                                lineType,
                            });
                        };

                        for (const auto& start : note.noteAttachmentData.curveStarts) {
                            if (start.curveType == mx::api::CurveType::slur) {
                                appendEvent("start", start.number.level(), start.curveOrientation, start.lineData.lineType);
                            }
                        }
                        for (const auto& stop : note.noteAttachmentData.curveStops) {
                            if (stop.curveType == mx::api::CurveType::slur) {
                                appendEvent("stop", stop.number.level(), mx::api::CurveOrientation::unspecified, mx::api::LineType::unspecified);
                            }
                        }
                    }
                }
            }
        }
    }
    return result;
}

} // namespace

TEST(MusicXmlSmartShapes, SlursTwoStavesExportsSmoke)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("slurs_2staves.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
}

TEST(MusicXmlSmartShapes, SlursTwoStavesMatchReference)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("slurs_2staves.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore.has_value());

    const auto referenceScore = loadScoreData(std::filesystem::path("inputs") / "musicxml" / "slurs_2staves-ref.musicxml");
    ASSERT_TRUE(referenceScore.has_value());

    auto expected = createComparableSlurEvents(*referenceScore);
    // Automatic contours are explicit in this export; the reference leaves them unspecified.
    const std::vector<mx::api::CurveOrientation> orientations{
        mx::api::CurveOrientation::overhand,
        mx::api::CurveOrientation::underhand,
    };
    size_t startIndex = 0;
    for (auto& event : expected) {
        if (event.endpoint == "start") {
            ASSERT_LT(startIndex, orientations.size());
            event.curveOrientation = orientations.at(startIndex++);
        }
    }
    EXPECT_EQ(startIndex, orientations.size());
    EXPECT_EQ(expected, createComparableSlurEvents(*actualScore));
}

TEST(MusicXmlSmartShapes, SlursTwoVoicesMatchReference)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("slurs_2voices.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore.has_value());

    const auto referenceScore = loadScoreData(std::filesystem::path("inputs") / "musicxml" / "slurs_2voices-ref.musicxml");
    ASSERT_TRUE(referenceScore.has_value());

    auto expected = createComparableSlurEvents(*referenceScore);
    // Automatic contours are explicit in this export; the reference leaves them unspecified.
    const std::vector<mx::api::CurveOrientation> orientations{
        mx::api::CurveOrientation::overhand,
        mx::api::CurveOrientation::underhand,
        mx::api::CurveOrientation::overhand,
        mx::api::CurveOrientation::underhand,
    };
    size_t startIndex = 0;
    for (auto& event : expected) {
        if (event.endpoint == "start") {
            ASSERT_LT(startIndex, orientations.size());
            event.curveOrientation = orientations.at(startIndex++);
        }
    }
    EXPECT_EQ(startIndex, orientations.size());
    EXPECT_EQ(expected, createComparableSlurEvents(*actualScore));
}

TEST(MusicXmlSmartShapes, SlursOverbarsMatchReference)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("slurs_overbars.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore.has_value());

    const auto referenceScore = loadScoreData(std::filesystem::path("inputs") / "musicxml" / "slurs_overbars-ref.musicxml");
    ASSERT_TRUE(referenceScore.has_value());

    auto expected = createComparableSlurEvents(*referenceScore);
    // Automatic contours are explicit in this export; the reference leaves them unspecified.
    const std::vector<mx::api::CurveOrientation> orientations{
        mx::api::CurveOrientation::underhand,
        mx::api::CurveOrientation::underhand,
        mx::api::CurveOrientation::overhand,
    };
    size_t startIndex = 0;
    for (auto& event : expected) {
        if (event.endpoint == "start") {
            ASSERT_LT(startIndex, orientations.size());
            event.curveOrientation = orientations.at(startIndex++);
        }
    }
    EXPECT_EQ(startIndex, orientations.size());
    EXPECT_EQ(expected, createComparableSlurEvents(*actualScore));
}

/// MusicXML's number-level contract: two slurs of the same part that overlap in
/// document order must carry distinct numbers. Readers pair slur starts and stops
/// by number within the part, so a collision mispairs them (typically visible as
/// slurs jumping between the staves of a multistaff instrument). The fixture's
/// staff-1 slur (m5-m6) is open when the staff-2 slur (m6) starts, so they must
/// take different numbers. This pins the part-scoped spanner number pools from
/// mx issue #350 and PR #351.
TEST(MusicXmlSmartShapes, OverlappingSlursAcrossStavesCarryDistinctNumbers)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("cross_staffs.musx");

    pugi::xml_document document;
    ASSERT_TRUE(document.load_file(outputPath.c_str()));

    // A slur with no number attribute defaults to 1 per the MusicXML spec.
    constexpr int kDefaultSlurNumber = 1;
    bool sawDocumentOrderOverlap = false;
    for (auto part = document.child("score-partwise").child("part"); part; part = part.next_sibling("part")) {
        std::set<int> openNumbers;
        for (auto measure = part.child("measure"); measure; measure = measure.next_sibling("measure")) {
            for (auto note = measure.child("note"); note; note = note.next_sibling("note")) {
                for (auto notations = note.child("notations"); notations; notations = notations.next_sibling("notations")) {
                    for (auto slur = notations.child("slur"); slur; slur = slur.next_sibling("slur")) {
                        const int number = slur.attribute("number").as_int(kDefaultSlurNumber);
                        const std::string type = slur.attribute("type").as_string();
                        if (type == "start") {
                            if (!openNumbers.empty()) {
                                sawDocumentOrderOverlap = true;
                            }
                            EXPECT_TRUE(openNumbers.insert(number).second)
                                << "slur number " << number << " started in measure " << measure.attribute("number").as_string()
                                << " while a slur with the same number was still open";
                        } else if (type == "stop") {
                            openNumbers.erase(number);
                        }
                    }
                }
            }
        }
    }
    EXPECT_TRUE(sawDocumentOrderOverlap) << "fixture contains no slurs that overlap in document order, so the number-level "
                                            "contract was not exercised";
}

/// Beat-attached slurs whose endpoints coincide with no entry anchor to synthesized
/// hidden rests at the endpoint tick (in the reserved anchor voice), because MusicXML
/// curve notations can only hang off a <note>. Short same-position hooks that coincide
/// with an entry classify as pseudo lv ties and export as <tied type="let-ring">.
TEST(MusicXmlSmartShapes, BeatAttachedSlursAnchorToHiddenRests)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("slurs_beatattached.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_GE(score->parts.size(), 2u);

    struct SlurEndpointCounts
    {
        int onHiddenRestAnchors{};
        int onVisibleNotes{};
        int onHiddenNotes{};
        int letRingTies{};
    };
    const auto countPart = [](const mx::api::PartData& part) {
        SlurEndpointCounts counts;
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& voicePair : staff.voices) {
                    for (const auto& note : voicePair.second.notes) {
                        if (note.tieLetRing) {
                            ++counts.letRingTies;
                        }
                        int slurEndpoints = 0;
                        for (const auto& start : note.noteAttachmentData.curveStarts) {
                            slurEndpoints += start.curveType == mx::api::CurveType::slur ? 1 : 0;
                        }
                        for (const auto& stop : note.noteAttachmentData.curveStops) {
                            slurEndpoints += stop.curveType == mx::api::CurveType::slur ? 1 : 0;
                        }
                        if (slurEndpoints == 0) {
                            continue;
                        }
                        if (note.isRest && note.printData.printObject == mx::api::Bool::no) {
                            counts.onHiddenRestAnchors += slurEndpoints;
                        } else if (note.printData.printObject == mx::api::Bool::no) {
                            counts.onHiddenNotes += slurEndpoints;
                        } else {
                            counts.onVisibleNotes += slurEndpoints;
                        }
                    }
                }
            }
        }
        return counts;
    };

    // Part 1: three chained slur pairs across empty measures (m1-m2, m2-m3, m3-m4),
    // stacked three high, all floating; plus three same-position hooks on the m1
    // notes that classify as lv ties.
    const auto part1 = countPart(score->parts.at(0));
    EXPECT_EQ(part1.onHiddenRestAnchors, 18);
    EXPECT_EQ(part1.onVisibleNotes, 0);
    EXPECT_EQ(part1.onHiddenNotes, 0);
    EXPECT_EQ(part1.letRingTies, 3);

    // Part 2: one slur attached to hidden entries in m1 (hidden entries export with
    // print-object="no" and remain valid attachment points), one real note-attached
    // slur in m2, one floating slur inside m2, and two floating slurs spanning m3-m4.
    const auto part2 = countPart(score->parts.at(1));
    EXPECT_EQ(part2.onHiddenRestAnchors, 6);
    EXPECT_EQ(part2.onVisibleNotes, 2);
    EXPECT_EQ(part2.onHiddenNotes, 2);
    EXPECT_EQ(part2.letRingTies, 0);
}

TEST(MusicXmlSmartShapes, OverlappingOttavas)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("ottavas.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_FALSE(score->parts.empty());

    const auto& part = score->parts.at(0);
    ASSERT_GE(part.measures.size(), 2);
    ASSERT_FALSE(part.measures.at(0).staves.empty());
    ASSERT_FALSE(part.measures.at(1).staves.empty());

    const auto& measure1Staff = part.measures.at(0).staves.at(0);
    const auto measure1Directions = drawnDirections(measure1Staff);
    ASSERT_GE(measure1Directions.size(), 2);
    const auto firstStarts = directionOttavaStarts(measure1Directions.at(0));
    ASSERT_EQ(firstStarts.size(), 1);
    EXPECT_EQ(measure1Directions.at(0).placement, mx::api::Placement::above);
    EXPECT_EQ(firstStarts.front().ottavaType, mx::api::OttavaType::o15ma);
    const auto secondStarts = directionOttavaStarts(measure1Directions.at(1));
    ASSERT_EQ(secondStarts.size(), 1);
    EXPECT_EQ(measure1Directions.at(1).placement, mx::api::Placement::below);
    EXPECT_EQ(secondStarts.front().ottavaType, mx::api::OttavaType::o8vb);

    const auto& measure2Staff = part.measures.at(1).staves.at(0);
    ASSERT_GE(measure2Staff.directions.size(), 2);
    ASSERT_EQ(directionOttavaStops(measure2Staff.directions.at(0)).size(), 1);
    ASSERT_EQ(directionOttavaStops(measure2Staff.directions.at(1)).size(), 1);

    const auto& voice2 = measure2Staff.voices.at(0);
    ASSERT_GE(voice2.notes.size(), 3);
    const auto secondMeasure2NoteEnd = voice2.notes.at(1).tickTimePosition + voice2.notes.at(1).durationData.durationTimeTicks;
    EXPECT_EQ(directionDrawnTick(measure2Staff.directions.at(0)), secondMeasure2NoteEnd);
    EXPECT_EQ(directionDrawnTick(measure2Staff.directions.at(1)), secondMeasure2NoteEnd);

    const auto& voice1 = measure1Staff.voices.at(0);
    ASSERT_GE(voice1.notes.size(), 4);
    EXPECT_EQ(voice1.notes.at(0).pitchData.octave, 7);
    EXPECT_EQ(voice1.notes.at(1).pitchData.octave, 7);
    EXPECT_EQ(voice1.notes.at(2).pitchData.octave, 6);
    EXPECT_EQ(voice1.notes.at(3).pitchData.octave, 6);
    EXPECT_EQ(voice2.notes.at(0).pitchData.octave, 6);
    EXPECT_EQ(voice2.notes.at(1).pitchData.octave, 6);
    EXPECT_EQ(voice2.notes.at(2).pitchData.octave, 5);
}

TEST(MusicXmlSmartShapes, OttavaEndOfBar)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("ottava_end_of_bar.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_FALSE(score->parts.empty());

    const auto& part = score->parts.at(0);
    ASSERT_GE(part.measures.size(), 2);
    ASSERT_FALSE(part.measures.at(0).staves.empty());
    ASSERT_FALSE(part.measures.at(1).staves.empty());

    const auto& measure1Staff = part.measures.at(0).staves.at(0);
    ASSERT_FALSE(measure1Staff.directions.empty());
    const auto starts = directionOttavaStarts(measure1Staff.directions.back());
    ASSERT_EQ(starts.size(), 1);
    EXPECT_EQ(starts.front().ottavaType, mx::api::OttavaType::o8va);

    const auto& measure2Staff = part.measures.at(1).staves.at(0);
    ASSERT_FALSE(measure2Staff.directions.empty());
    ASSERT_EQ(directionOttavaStops(measure2Staff.directions.front()).size(), 1);
    const auto& voice = measure2Staff.voices.at(0);
    ASSERT_FALSE(voice.notes.empty());
    const auto firstNoteEnd = voice.notes.front().tickTimePosition + voice.notes.front().durationData.durationTimeTicks;
    EXPECT_EQ(directionDrawnTick(measure2Staff.directions.front()), firstNoteEnd);
}

static void expectOttava(const mx::api::PartData& part, size_t startMeasureIdx, size_t startNoteIdx, mx::api::OttavaType ottavaType,
    mx::api::Placement placement, size_t endMeasureIdx, size_t endNoteIdx){{const auto& staff = part.measures.at(startMeasureIdx).staves.at(0);
const auto directions = drawnDirections(staff);
ASSERT_FALSE(directions.empty());
const auto starts = directionOttavaStarts(directions.front());
ASSERT_EQ(starts.size(), 1);
EXPECT_EQ(directions.front().placement, placement);
EXPECT_EQ(starts.front().ottavaType, ottavaType);
const bool expectsDefaultSize = ottavaType == mx::api::OttavaType::o8va || ottavaType == mx::api::OttavaType::o8vb;
EXPECT_EQ(starts.front().writeDefaultSize, expectsDefaultSize);
const auto& voice = staff.voices.at(0);
ASSERT_GT(voice.notes.size(), startNoteIdx);
const auto expectedStartTick = voice.notes.at(startNoteIdx).tickTimePosition;
EXPECT_EQ(directionDrawnTick(directions.front()), expectedStartTick);
}

{
    const auto& staff = part.measures.at(endMeasureIdx).staves.at(0);
    ASSERT_FALSE(staff.directions.empty());
    const auto stops = directionOttavaStops(staff.directions.back());
    ASSERT_FALSE(stops.empty());
    EXPECT_EQ(staff.directions.back().placement, placement);
    const auto& voice = staff.voices.at(0);
    ASSERT_GT(voice.notes.size(), endNoteIdx);
    const auto expectedStopTick = voice.notes.at(endNoteIdx).tickTimePosition + voice.notes.at(endNoteIdx).durationData.durationTimeTicks;
    EXPECT_EQ(directionDrawnTick(staff.directions.back()), expectedStopTick);
}
}
;

TEST(MusicXmlSmartShapes, OttavasSimpleMatchesExpectedOttavas)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("ottavas_simple.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_FALSE(score->parts.empty());

    const auto& part = score->parts.at(0);
    ASSERT_GE(part.measures.size(), 4);

    expectOttava(part, 0, 0, mx::api::OttavaType::o8va, mx::api::Placement::above, 0, 2);
    expectOttava(part, 1, 0, mx::api::OttavaType::o8vb, mx::api::Placement::below, 1, 2);
    expectOttava(part, 2, 0, mx::api::OttavaType::o15ma, mx::api::Placement::above, 2, 1);
    expectOttava(part, 3, 0, mx::api::OttavaType::o15mb, mx::api::Placement::below, 3, 1);
}

TEST(MusicXmlSmartShapes, OttavasEdgeMatchesExpectedOttavas)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("ottavas_edge.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_FALSE(score->parts.empty());

    const auto& part = score->parts.at(0);
    ASSERT_GE(part.measures.size(), 4);

    expectOttava(part, 0, 1, mx::api::OttavaType::o8va, mx::api::Placement::above, 1, 0);
    expectOttava(part, 2, 1, mx::api::OttavaType::o8va, mx::api::Placement::above, 2, 2);
    expectOttava(part, 4, 0, mx::api::OttavaType::o8va, mx::api::Placement::above, 4, 3);
    expectOttava(part, 5, 1, mx::api::OttavaType::o15mb, mx::api::Placement::below, 5, 4);
}

TEST(MusicXmlSmartShapes, BlankLinePedalExportsAsSignOnlyMarks)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("pedal_custom_lines.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());

    bool foundPedalStart = false;
    bool foundPedalStop = false;
    for (const auto& part : score->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& direction : staff.directions) {
                    for (const auto& mark : directionMarks(direction)) {
                        foundPedalStart = foundPedalStart || mark.markType == mx::api::MarkType::pedal;
                        foundPedalStop = foundPedalStop || mark.markType == mx::api::MarkType::damp;
                    }
                }
            }
        }
    }
    EXPECT_TRUE(foundPedalStart);
    EXPECT_TRUE(foundPedalStop);
}

namespace {

/// Exports pedal_custom_lines.musx after editing its pedal line, whose style 5 draws the Ped. and *
/// glyphs with a blank line. @p visibleLine draws it as a solid line instead; @p shortForm replaces
/// the Ped. glyph with the single-letter P glyph.
mx::api::ScoreData exportEditedPedalFixture(bool visibleLine, bool shortForm)
{
    const auto inputPath = getInputPath() / "pedal_custom_lines.musx";
    denigma::DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(inputPath, context);
    std::string xml(inputData.primaryBuffer.begin(), inputData.primaryBuffer.end());

    if (visibleLine) {
        const auto stylePos = xml.find("<ssLineStyle cmper=\"5\">");
        EXPECT_NE(stylePos, std::string::npos);
        const auto bodyStart = xml.find("<lineStyle>char</lineStyle>", stylePos);
        const std::string charParamsEnd = "</charParams>";
        const auto bodyEnd = xml.find(charParamsEnd, stylePos);
        EXPECT_NE(bodyStart, std::string::npos);
        EXPECT_NE(bodyEnd, std::string::npos);
        if (stylePos != std::string::npos && bodyStart != std::string::npos && bodyEnd != std::string::npos && bodyStart < bodyEnd) {
            xml.replace(bodyStart, bodyEnd + charParamsEnd.size() - bodyStart,
                "<lineStyle>solid</lineStyle><solidParams><lineWidth>141</lineWidth></solidParams>");
        }
    }
    if (shortForm) {
        const std::string pedGlyph = "\xEE\x99\x90"; // U+E650 keyboardPedalPed
        const std::string pGlyph = "\xEE\x99\x91";   // U+E651 keyboardPedalP
        const auto textPos = xml.find("<smartShapeText number=\"3\">");
        const auto glyphPos = textPos == std::string::npos ? std::string::npos : xml.find(pedGlyph, textPos);
        EXPECT_NE(glyphPos, std::string::npos);
        if (glyphPos != std::string::npos) {
            xml.replace(glyphPos, pedGlyph.size(), pGlyph);
        }
    }
    inputData.primaryBuffer.assign(xml.begin(), xml.end());
    return denigma::formats::musicxml::detail::createMusicXmlDocument(inputData, context);
}

struct PedalDirections
{
    std::vector<mx::api::PedalLineData> lines;
    std::vector<mx::api::MarkData> marks;
};

/// Writes @p score through mx and returns the <pedal> elements of the result.
std::vector<std::string> writtenPedalElements(const mx::api::ScoreData& score)
{
    std::vector<std::string> result;
    auto diagnostics = mx::api::Diagnostics([](const mx::api::Diagnostic&) {});
    auto documentResult = mx::api::fromScore(score, diagnostics);
    EXPECT_TRUE(documentResult.ok());
    if (!documentResult.ok()) {
        return result;
    }
    std::ostringstream output;
    EXPECT_TRUE(documentResult.value().writeToStream(output, diagnostics).ok());
    pugi::xml_document document;
    const std::string xml = output.str();
    EXPECT_TRUE(document.load_buffer(xml.data(), xml.size()));
    for (const auto& node : document.select_nodes("//pedal")) {
        std::ostringstream element;
        node.node().print(element, "", pugi::format_raw);
        result.emplace_back(element.str());
    }
    return result;
}

PedalDirections collectPedalDirections(const mx::api::ScoreData& score)
{
    PedalDirections result;
    for (const auto& part : score.parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& direction : staff.directions) {
                    for (const auto& choice : direction.directionTypes) {
                        if (choice.isPedal()) {
                            result.lines.emplace_back(choice.pedal());
                        }
                    }
                    for (const auto& mark : directionMarks(direction)) {
                        if (mark.markType == mx::api::MarkType::pedal || mark.markType == mx::api::MarkType::damp) {
                            result.marks.emplace_back(mark);
                        }
                    }
                }
            }
        }
    }
    return result;
}

} // namespace

TEST(MusicXmlSmartShapes, VisiblePedalLineWithSignTextExportsSigns)
{
    setupTestDataPaths();
    const auto pedals = collectPedalDirections(exportEditedPedalFixture(true, false));
    EXPECT_TRUE(pedals.marks.empty());
    ASSERT_EQ(pedals.lines.size(), 2u);
    EXPECT_EQ(pedals.lines[0].kind, mx::api::PedalLineKind::start);
    EXPECT_EQ(pedals.lines[0].sign, mx::api::Bool::yes);
    EXPECT_EQ(pedals.lines[0].abbreviated, mx::api::Bool::unspecified);
    EXPECT_EQ(pedals.lines[1].kind, mx::api::PedalLineKind::stop);
    EXPECT_EQ(pedals.lines[1].sign, mx::api::Bool::yes);
}

TEST(MusicXmlSmartShapes, ShortFormPedalGlyphExportsAbbreviated)
{
    setupTestDataPaths();

    const auto lineScore = exportEditedPedalFixture(true, true);
    const auto linePedals = collectPedalDirections(lineScore);
    ASSERT_EQ(linePedals.lines.size(), 2u);
    EXPECT_EQ(linePedals.lines[0].sign, mx::api::Bool::yes);
    EXPECT_EQ(linePedals.lines[0].abbreviated, mx::api::Bool::yes);
    EXPECT_EQ(linePedals.lines[1].abbreviated, mx::api::Bool::unspecified);

    const auto writtenLines = writtenPedalElements(lineScore);
    ASSERT_EQ(writtenLines.size(), 2u);
    EXPECT_NE(writtenLines[0].find("abbreviated=\"yes\""), std::string::npos) << writtenLines[0];

    const auto markScore = exportEditedPedalFixture(false, true);
    const auto markPedals = collectPedalDirections(markScore);
    const auto writtenMarks = writtenPedalElements(markScore);
    ASSERT_EQ(writtenMarks.size(), 2u);
    EXPECT_NE(writtenMarks[0].find("abbreviated=\"yes\""), std::string::npos) << writtenMarks[0];
    EXPECT_EQ(writtenMarks[1].find("abbreviated"), std::string::npos) << writtenMarks[1];
    EXPECT_TRUE(markPedals.lines.empty());
    ASSERT_EQ(markPedals.marks.size(), 2u);
    EXPECT_EQ(markPedals.marks[0].markType, mx::api::MarkType::pedal);
    ASSERT_TRUE(markPedals.marks[0].choice.isPedal());
    EXPECT_EQ(markPedals.marks[0].choice.pedal().abbreviated, mx::api::Bool::yes);
    EXPECT_EQ(markPedals.marks[1].markType, mx::api::MarkType::damp);
    EXPECT_FALSE(markPedals.marks[1].choice.isPedal());
}

namespace {

size_t countOttavaStarts(const mx::api::StaffData& staff)
{
    size_t count = 0;
    for (const auto& direction : staff.directions) {
        count += directionOttavaStarts(direction).size();
    }
    return count;
}

std::optional<mx::api::OttavaStart> firstOttavaStart(const mx::api::StaffData& staff)
{
    for (const auto& direction : staff.directions) {
        const auto starts = directionOttavaStarts(direction);
        if (!starts.empty()) {
            return starts.front();
        }
    }
    return std::nullopt;
}

std::optional<mx::api::OttavaStop> firstOttavaStop(const mx::api::StaffData& staff)
{
    for (const auto& direction : staff.directions) {
        const auto stops = directionOttavaStops(direction);
        if (!stops.empty()) {
            return stops.front();
        }
    }
    return std::nullopt;
}

std::optional<mx::api::SpannerStart> firstBracketStart(const mx::api::StaffData& staff)
{
    for (const auto& direction : staff.directions) {
        const auto starts = directionBracketStarts(direction);
        if (!starts.empty()) {
            return starts.front();
        }
    }
    return std::nullopt;
}

std::optional<mx::api::SpannerStop> firstBracketStop(const mx::api::StaffData& staff)
{
    for (const auto& direction : staff.directions) {
        const auto stops = directionBracketStops(direction);
        if (!stops.empty()) {
            return stops.front();
        }
    }
    return std::nullopt;
}

std::vector<int> noteOctaves(const mx::api::StaffData& staff)
{
    std::vector<int> result;
    const auto voiceIt = staff.voices.find(0);
    if (voiceIt == staff.voices.end()) {
        return result;
    }
    for (const auto& note : voiceIt->second.notes) {
        result.push_back(note.pitchData.octave);
    }
    return result;
}

} // namespace

TEST(MusicXmlSmartShapes, OttavaCoversItsOwnGraceNotesAndNotTheNextOnes)
{
    setupTestDataPaths();
    const auto inputPath = getInputPath() / "ottavas_simple.musx";
    denigma::DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(inputPath, context);
    std::string xml(inputData.primaryBuffer.begin(), inputData.primaryBuffer.end());

    // Measure 1 holds entries 9 through 12. Entries 9 and 11 become grace notes to the entries after them, and the
    // measure's ottava ends on entry 10.
    for (const std::string entry : {"<entry entnum=\"9\" ", "<entry entnum=\"11\" "}) {
        const auto entryPos = xml.find(entry);
        ASSERT_NE(entryPos, std::string::npos);
        const auto flagPos = xml.find("<isValid/>", entryPos);
        ASSERT_NE(flagPos, std::string::npos);
        xml.insert(flagPos, "<graceNote/>");
    }
    const auto shapePos = xml.find("<smartShape cmper=\"1\">");
    ASSERT_NE(shapePos, std::string::npos);
    const std::string endPosition = "<edu>2048</edu>";
    const auto endPositionPos = xml.find(endPosition, shapePos);
    ASSERT_NE(endPositionPos, std::string::npos);
    xml.erase(endPositionPos, endPosition.size());
    inputData.primaryBuffer.assign(xml.begin(), xml.end());

    std::string written;
    context.allPartsAndScore = false;
    denigma::formats::musicxml::detail::convert(inputData, context,
        [&](std::string_view, std::span<const std::byte> data) { written.assign(reinterpret_cast<const char*>(data.data()), data.size()); });
    pugi::xml_document document;
    ASSERT_TRUE(document.load_buffer(written.data(), written.size()));
    std::vector<std::string> order;
    for (const auto& node : document.select_node("//measure[1]").node().children()) {
        if (const auto octaveShift = node.select_node("direction-type/octave-shift")) {
            order.emplace_back(octaveShift.node().attribute("type").value());
        } else if (std::string_view(node.name()) == "note") {
            order.emplace_back(node.child("grace") ? "grace" : "note");
        }
    }
    EXPECT_EQ(order, (std::vector<std::string>{"down", "grace", "note", "stop", "grace", "note"}));
}

TEST(MusicXmlSmartShapes, SmartShapeLinesOttavaCarriers)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("smartshape_lines.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_GE(score->parts.size(), 3u);

    const auto& staff1 = score->parts.at(0);
    ASSERT_GE(staff1.measures.size(), 28u);

    // The hidden quindicesima (m14-m23) is the semantic carrier; its two visual
    // segments (m14-m15 and m16-m18) must not emit additional octave-shifts.
    {
        const auto& m14 = staff1.measures.at(13).staves.at(0);
        ASSERT_EQ(countOttavaStarts(m14), 1u);
        const auto start = firstOttavaStart(m14);
        ASSERT_TRUE(start.has_value());
        EXPECT_EQ(m14.directions.front().placement, mx::api::Placement::above);
        EXPECT_EQ(start->ottavaType, mx::api::OttavaType::o15ma);
        EXPECT_EQ(countOttavaStarts(staff1.measures.at(14).staves.at(0)), 0u);
        EXPECT_EQ(countOttavaStarts(staff1.measures.at(15).staves.at(0)), 0u);
        const auto stop = firstOttavaStop(staff1.measures.at(22).staves.at(0));
        ASSERT_TRUE(stop.has_value());
        EXPECT_EQ(noteOctaves(m14), (std::vector<int>{6, 6, 6, 7}));
    }

    // The unpaired "8vb" line inside the quindicesima is its own carrier; where the
    // two overlap, the displacements sum.
    {
        const auto start = firstOttavaStart(staff1.measures.at(18).staves.at(0));
        ASSERT_TRUE(start.has_value());
        EXPECT_EQ(start->ottavaType, mx::api::OttavaType::o8vb);
        EXPECT_EQ(noteOctaves(staff1.measures.at(18).staves.at(0)), (std::vector<int>{6, 6, 5, 6}));
        EXPECT_EQ(noteOctaves(staff1.measures.at(19).staves.at(0)), (std::vector<int>{5, 5, 5, 6}));
    }

    // The canonical pair: the hidden octaveUp emits despite hidden; its visible
    // custom line emits nothing.
    {
        const auto& m26 = staff1.measures.at(25).staves.at(0);
        ASSERT_EQ(countOttavaStarts(m26), 1u);
        const auto start = firstOttavaStart(m26);
        ASSERT_TRUE(start.has_value());
        EXPECT_EQ(start->ottavaType, mx::api::OttavaType::o8va);
        const auto stop = firstOttavaStop(staff1.measures.at(27).staves.at(0));
        ASSERT_TRUE(stop.has_value());
        EXPECT_EQ(noteOctaves(m26), (std::vector<int>{5, 5, 5, 6}));
        EXPECT_EQ(noteOctaves(staff1.measures.at(27).staves.at(0)), (std::vector<int>{5, 5, 4, 5}));
    }

    // The unpaired "8vb" line on staff 3 is a carrier.
    {
        const auto& staff3 = score->parts.at(2);
        ASSERT_GE(staff3.measures.size(), 23u);
        const auto start = firstOttavaStart(staff3.measures.at(20).staves.at(0));
        ASSERT_TRUE(start.has_value());
        EXPECT_EQ(start->ottavaType, mx::api::OttavaType::o8vb);
        // Staff 3 is written A4 B4 C5 D5 per measure; m22 sounds an octave lower.
        EXPECT_EQ(noteOctaves(staff3.measures.at(21).staves.at(0)), (std::vector<int>{3, 3, 4, 4}));
    }
}

TEST(MusicXmlSmartShapes, SmartShapeLinesOttavaNumberLevels)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("smartshape_lines.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_GE(score->parts.size(), 3u);

    const auto expectNumberLevels = [](const mx::api::StaffData& startStaff, const mx::api::StaffData& stopStaff, int expectedNumberLevel,
                                        const char* which) {
        const auto start = firstOttavaStart(startStaff);
        ASSERT_TRUE(start.has_value()) << which;
        EXPECT_EQ(start->spannerStart.number.level(), expectedNumberLevel) << which << " start";
        const auto stop = firstOttavaStop(stopStaff);
        ASSERT_TRUE(stop.has_value()) << which;
        EXPECT_EQ(stop->spannerStop.number.level(), expectedNumberLevel) << which << " stop";
    };

    const auto& staff1 = score->parts.at(0);
    ASSERT_GE(staff1.measures.size(), 28u);
    const auto staff1At = [&](size_t measureIndex) -> const mx::api::StaffData& { return staff1.measures.at(measureIndex).staves.at(0); };
    expectNumberLevels(staff1At(13), staff1At(22), 1, "hidden quindicesima m14-m23");
    expectNumberLevels(staff1At(18), staff1At(19), 2, "8vb line m19-m20");
    // The suppressed visual proxy of this pair emits nothing, so it holds no number
    // and the writer-side assigner reuses 1 once the quindicesima has closed.
    expectNumberLevels(staff1At(25), staff1At(27), 1, "paired ottava m26-m28");

    const auto& staff3 = score->parts.at(2);
    ASSERT_GE(staff3.measures.size(), 23u);
    expectNumberLevels(staff3.measures.at(20).staves.at(0), staff3.measures.at(22).staves.at(0), 1, "8vb line staff 3 m21-m23");
}

TEST(MusicXmlSmartShapes, SmartShapeLinesGeneralLineBrackets)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("smartshape_lines.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_GE(score->parts.size(), 5u);

    // Built-in lines take their hook length from the document's smart shape options
    // (20 Evpu in this fixture). The comparison tolerance absorbs the decimal
    // precision of the written XML attribute.
    const double expectedHookTenths = 20.0 * (40.0 / 96.0);
    constexpr double kEndLengthTolerance = 0.0001;

    // Built-in solidLineDown2 on staff 1, m1-m2: solid bracket with down hooks at
    // both ends.
    {
        const auto& staff1 = score->parts.at(0);
        const auto start = firstBracketStart(staff1.measures.at(0).staves.at(0));
        ASSERT_TRUE(start.has_value());
        EXPECT_EQ(start->lineData.lineType, mx::api::LineType::solid);
        EXPECT_EQ(start->lineData.lineHook, mx::api::LineHook::down);
        ASSERT_TRUE(start->lineData.isStopLengthSpecified);
        EXPECT_NEAR(start->lineData.endLength, expectedHookTenths, kEndLengthTolerance);
        const auto stop = firstBracketStop(staff1.measures.at(1).staves.at(0));
        ASSERT_TRUE(stop.has_value());
        EXPECT_EQ(stop->lineData.lineHook, mx::api::LineHook::down);
        ASSERT_TRUE(stop->lineData.isStopLengthSpecified);
        EXPECT_NEAR(stop->lineData.endLength, expectedHookTenths, kEndLengthTolerance);
    }

    // Custom line with an end hook on staff 2, m1-m2: no start hook, up hook at the
    // end with its length expressed in tenths (1536 Efix = 24 Evpu = 10 tenths).
    {
        const auto& staff2 = score->parts.at(1);
        const auto start = firstBracketStart(staff2.measures.at(0).staves.at(0));
        ASSERT_TRUE(start.has_value());
        EXPECT_EQ(start->lineData.lineType, mx::api::LineType::solid);
        EXPECT_EQ(start->lineData.lineHook, mx::api::LineHook::none);
        const auto stop = firstBracketStop(staff2.measures.at(1).staves.at(0));
        ASSERT_TRUE(stop.has_value());
        EXPECT_EQ(stop->lineData.lineHook, mx::api::LineHook::up);
        ASSERT_TRUE(stop->lineData.isStopLengthSpecified);
        EXPECT_DOUBLE_EQ(stop->lineData.endLength, 10.0);
    }

    // Built-in dashLineDown2 on staff 4, m1-m3: dashed bracket with dash lengths from
    // the document's smart shape options (18 Evpu = 7.5 tenths).
    {
        const auto& staff4 = score->parts.at(3);
        const auto start = firstBracketStart(staff4.measures.at(0).staves.at(0));
        ASSERT_TRUE(start.has_value());
        EXPECT_EQ(start->lineData.lineType, mx::api::LineType::dashed);
        EXPECT_EQ(start->lineData.lineHook, mx::api::LineHook::down);
        ASSERT_TRUE(start->lineData.isStopLengthSpecified);
        EXPECT_NEAR(start->lineData.endLength, expectedHookTenths, kEndLengthTolerance);
        ASSERT_TRUE(start->lineData.isDashLengthSpecified);
        EXPECT_DOUBLE_EQ(start->lineData.dashLength, 7.5);
    }

    // Neutral wiggle char line on staff 5, m9-m11: wavy bracket with no hooks.
    {
        const auto& staff5 = score->parts.at(4);
        const auto start = firstBracketStart(staff5.measures.at(8).staves.at(0));
        ASSERT_TRUE(start.has_value());
        EXPECT_EQ(start->lineData.lineType, mx::api::LineType::wavy);
        EXPECT_EQ(start->lineData.lineHook, mx::api::LineHook::none);
    }
}

TEST(MusicXmlSmartShapes, SmartShapeLinesTrillMark)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("smartshape_lines.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_GE(score->parts.size(), 3u);

    // Built-in trill on staff 3 starting at beat 2 of m11 emits a trill-mark on the
    // associated note.
    const auto& staff3 = score->parts.at(2);
    ASSERT_GE(staff3.measures.size(), 11u);
    const auto& m11 = staff3.measures.at(10).staves.at(0);
    const auto voiceIt = m11.voices.find(0);
    ASSERT_NE(voiceIt, m11.voices.end());
    ASSERT_GE(voiceIt->second.notes.size(), 2u);
    const auto& note = voiceIt->second.notes.at(1);
    const auto trillIt = std::ranges::find_if(
        note.noteAttachmentData.marks, [](const mx::api::MarkData& mark) { return mark.markType == mx::api::MarkType::trillMark; });
    EXPECT_NE(trillIt, note.noteAttachmentData.marks.end());

    // Counts the wavy-line ends across every voice of one measure's staff, so the assertions do
    // not depend on which note or voice an endpoint resolved to.
    const auto wavyLineEnds = [](const mx::api::StaffData& staff) {
        struct Counts
        {
            size_t starts{};
            size_t continues{};
            size_t stops{};
        };
        Counts counts;
        for (const auto& [voiceIndex, voice] : staff.voices) {
            static_cast<void>(voiceIndex);
            for (const auto& voiceNote : voice.notes) {
                counts.starts += voiceNote.noteAttachmentData.wavyLineStarts.size();
                counts.continues += voiceNote.noteAttachmentData.wavyLineContinuations.size();
                counts.stops += voiceNote.noteAttachmentData.wavyLineStops.size();
            }
        }
        return counts;
    };

    // The trill's own extension line spans m11-m13, so the tr symbol's note also starts a
    // wavy line. MusicXML wants both inside one <ornaments>, the mark first.
    EXPECT_EQ(note.noteAttachmentData.wavyLineStarts.size(), 1u);
    EXPECT_EQ(wavyLineEnds(staff3.measures.at(12).staves.at(0)).stops, 1u);

    // The built-in trill extension (staff 3, m3-m6) carries no tr symbol. It is a wavy-line pair
    // and nothing else.
    ASSERT_GE(staff3.measures.size(), 7u);
    const auto m3Counts = wavyLineEnds(staff3.measures.at(2).staves.at(0));
    EXPECT_EQ(m3Counts.starts, 1u);
    EXPECT_EQ(m3Counts.stops, 0u);
    const auto m6Counts = wavyLineEnds(staff3.measures.at(5).staves.at(0));
    EXPECT_EQ(m6Counts.starts, 0u);
    EXPECT_EQ(m6Counts.stops, 1u);
    for (const auto& [voiceIndex, voice] : staff3.measures.at(2).staves.at(0).voices) {
        static_cast<void>(voiceIndex);
        for (const auto& m3Note : voice.notes) {
            EXPECT_TRUE(std::ranges::none_of(
                m3Note.noteAttachmentData.marks, [](const mx::api::MarkData& mark) { return mark.markType == mx::api::MarkType::trillMark; }));
        }
    }
}

TEST(MusicXmlSmartShapes, SmartShapeLinesEntryAttachedGlissando)
{
    setupTestDataPaths();
    const auto outputPath = exportMusicXmlFixture("smartshape_lines.musx");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score.has_value());
    ASSERT_GE(score->parts.size(), 1u);

    // The fixture's entry-attached glissando runs from m12 to m13 of staff 1. It was drawn with
    // the glissando tool, so it is a <glissando> even though its line style is dashed; the dash
    // geometry travels separately in line-type.
    const auto& staff1 = score->parts.at(0);
    ASSERT_GE(staff1.measures.size(), 13u);

    const auto findGlissando = [](const mx::api::StaffData& staff, bool wantStart) {
        std::vector<std::pair<mx::api::GlissandoType, mx::api::LineType>> found;
        for (const auto& [voiceIndex, voice] : staff.voices) {
            static_cast<void>(voiceIndex);
            for (const auto& note : voice.notes) {
                if (wantStart) {
                    for (const auto& start : note.noteAttachmentData.glissandoStarts) {
                        found.emplace_back(start.glissandoType, start.lineData.lineType);
                    }
                } else {
                    for (const auto& stop : note.noteAttachmentData.glissandoStops) {
                        found.emplace_back(stop.glissandoType, stop.lineData.lineType);
                    }
                }
            }
        }
        return found;
    };

    const auto starts = findGlissando(staff1.measures.at(11).staves.at(0), true);
    ASSERT_EQ(starts.size(), 1u);
    EXPECT_EQ(starts.front().first, mx::api::GlissandoType::glissando);
    EXPECT_EQ(starts.front().second, mx::api::LineType::dashed);

    const auto stops = findGlissando(staff1.measures.at(12).staves.at(0), false);
    ASSERT_EQ(stops.size(), 1u);
    EXPECT_EQ(stops.front().first, mx::api::GlissandoType::glissando);
    EXPECT_EQ(stops.front().second, mx::api::LineType::dashed);
}

namespace {

// One end of a note-attached spanner, keyed by where it lands rather than by note index, so that a
// synthesized anchor rest on one side of the comparison cannot shift the alignment.
struct ComparableSpanEvent
{
    std::string element;    ///< "glissando", "slide", or "wavy-line".
    std::string endpoint;   ///< "start", "continue", or "stop".
    size_t partIndex{};
    std::string measureNumber;
    mx::api::Step step{};
    int octave{};
    int numberLevel{};
    mx::api::LineType lineType{};

    // Ordering exists only so the two sides can be compared as sorted sets; the member order it
    // falls out of carries no meaning.
    bool operator==(const ComparableSpanEvent&) const = default;
    auto operator<=>(const ComparableSpanEvent&) const = default;
};

std::ostream& operator<<(std::ostream& os, const ComparableSpanEvent& event)
{
    return os << event.element << ' ' << event.endpoint << " part=" << event.partIndex << " measure=" << event.measureNumber
              << " step=" << static_cast<int>(event.step) << " octave=" << event.octave << " number=" << event.numberLevel
              << " lineType=" << static_cast<int>(event.lineType);
}

std::vector<ComparableSpanEvent> createComparableSpanEvents(const mx::api::ScoreData& score)
{
    std::vector<ComparableSpanEvent> result;
    for (size_t partIndex = 0; partIndex < score.parts.size(); ++partIndex) {
        const auto& part = score.parts.at(partIndex);
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    static_cast<void>(voiceIndex);
                    for (const auto& note : voice.notes) {
                        const auto append = [&](std::string element, std::string endpoint, int numberLevel, mx::api::LineType lineType) {
                            result.push_back({std::move(element), std::move(endpoint), partIndex, measure.number,
                                note.isRest ? mx::api::Step::unspecified : note.pitchData.step, note.isRest ? 0 : note.pitchData.octave, numberLevel,
                                lineType});
                        };
                        const auto glissandoElement = [](mx::api::GlissandoType type) {
                            return type == mx::api::GlissandoType::slide ? "slide" : "glissando";
                        };
                        for (const auto& start : note.noteAttachmentData.glissandoStarts) {
                            append(glissandoElement(start.glissandoType), "start", start.number.level(), start.lineData.lineType);
                        }
                        for (const auto& stop : note.noteAttachmentData.glissandoStops) {
                            append(glissandoElement(stop.glissandoType), "stop", stop.number.level(), stop.lineData.lineType);
                        }
                        for (const auto& start : note.noteAttachmentData.wavyLineStarts) {
                            append("wavy-line", "start", start.number.level(), mx::api::LineType::unspecified);
                        }
                        for (const auto& cont : note.noteAttachmentData.wavyLineContinuations) {
                            append("wavy-line", "continue", cont.number.level(), mx::api::LineType::unspecified);
                        }
                        for (const auto& stop : note.noteAttachmentData.wavyLineStops) {
                            append("wavy-line", "stop", stop.number.level(), mx::api::LineType::unspecified);
                        }
                    }
                }
            }
        }
    }
    std::ranges::sort(result);
    return result;
}

std::vector<ComparableSpanEvent> comparableSpanEventsForFixture(const std::string& musxFile)
{
    const auto score = loadScoreData(exportMusicXmlFixture(musxFile));
    EXPECT_TRUE(score.has_value()) << musxFile;
    return score ? createComparableSpanEvents(*score) : std::vector<ComparableSpanEvent>{};
}

std::vector<ComparableSpanEvent> comparableSpanEventsForReference(const std::string& referenceFile)
{
    const auto score = loadScoreData(std::filesystem::path("inputs") / "musicxml" / referenceFile);
    EXPECT_TRUE(score.has_value()) << referenceFile;
    return score ? createComparableSpanEvents(*score) : std::vector<ComparableSpanEvent>{};
}

} // namespace

TEST(MusicXmlSmartShapes, GlissandiMatchReference)
{
    setupTestDataPaths();

    // Every shape in the fixture is drawn with the glissando or tab slide tool. The element choice
    // follows the tool, so this agrees with Finale on all of them; see design-decisions.md.
    // Compared as a sorted set, because the events are gathered back through mx::api, which
    // groups a note's starts and stops into separate vectors and so cannot report document order.
    // SingleNoteGlissandoWritesStartBeforeStop below reads the XML itself to check that order.
    const auto ours = comparableSpanEventsForFixture("glissando.musx");
    const auto reference = comparableSpanEventsForReference("glissando-ref.musicxml");
    ASSERT_FALSE(reference.empty());
    EXPECT_EQ(reference, ours);
}

TEST(MusicXmlSmartShapes, WavyLinesMatchReference)
{
    setupTestDataPaths();

    // Beat-attached trills, trill extensions, and vibrato lines. Compared as a sorted set: one
    // note both stops one wavy line and starts another, and mx writes stops before starts, so the
    // two appear in the opposite order from Finale. The numbers differ, so either order reads
    // unambiguously.
    const auto ours = comparableSpanEventsForFixture("wavy_lines.musx");
    const auto reference = comparableSpanEventsForReference("wavy_lines-ref.musicxml");
    ASSERT_FALSE(reference.empty());
    EXPECT_EQ(reference, ours);
}

TEST(MusicXmlSmartShapes, GlissToRestMatchesReference)
{
    setupTestDataPaths();

    // A glissando or slide drawn to a rest. Finale offers only beat- or notehead-attachment for
    // custom lines, so it cannot attach one to a rest: both ends anchor to the notehead and the
    // line merely extends toward the rest. Each shape therefore begins and ends on one note.
    const auto ours = comparableSpanEventsForFixture("gliss_to_rest.musx");
    const auto reference = comparableSpanEventsForReference("gliss_to_rest-ref.musicxml");
    ASSERT_FALSE(reference.empty());
    EXPECT_EQ(reference, ours);
}

// gliss_to_rest.musx holds one glissando and one tab slide, each drawn to a rest and so each
// beginning and ending on a single note. Finale writes start then stop for both, and mx does the
// same since webern/mx#429: NotationsWriter still writes stops before starts on a note that chains
// two spanners, but emits a span contained in one note start-first. Same rule covers the
// single-note tuplet in test_tuplets.cpp.
TEST(MusicXmlSmartShapes, SingleNoteGlissandoWritesStartBeforeStop)
{
    setupTestDataPaths();
    pugi::xml_document document;
    ASSERT_TRUE(document.load_file(exportMusicXmlFixture("gliss_to_rest.musx").c_str()));

    size_t notesChecked = 0;
    for (const auto node : document.select_nodes(".//note")) {
        std::vector<std::string> types;
        for (auto notations = node.node().child("notations"); notations; notations = notations.next_sibling("notations")) {
            for (auto child = notations.first_child(); child; child = child.next_sibling()) {
                const std::string name = child.name();
                if (name == "glissando" || name == "slide") {
                    types.emplace_back(child.attribute("type").value());
                }
            }
        }
        if (types.size() < 2) {
            continue;
        }
        ++notesChecked;
        EXPECT_EQ(types.front(), "start") << "note " << node.node().attribute("id").value();
        EXPECT_EQ(types.back(), "stop") << "note " << node.node().attribute("id").value();
    }
    EXPECT_EQ(notesChecked, 2u) << "expected one glissando and one slide, each on a single note";
}

TEST(MusicXmlSmartShapes, HiddenOttavaOverNoWrittenNotesIsDropped)
{
    setupTestDataPaths();
    // Staff 2 of measure 2 holds only cue notes, which the score hides and the export therefore leaves out; staff 1
    // has notes of its own. Give each a hidden ottava over the whole measure, and staff 2 a visible one as well.
    // Measure 1 of staff 1 gets hidden notes under a hidden ottava; MusicXML writes those notes, so it is kept.
    const auto inputPath = getInputPath() / "multimeas_cue.musx";
    denigma::DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(inputPath, context);
    std::string xml(inputData.primaryBuffer.begin(), inputData.primaryBuffer.end());
    const std::string measure = "<measSpec cmper=\"2\">";
    const auto measurePos = xml.find(measure);
    ASSERT_NE(measurePos, std::string::npos);
    xml.insert(measurePos + measure.size(), "<hasSmartShape/>");
    const auto othersEnd = xml.find("</others>");
    ASSERT_NE(othersEnd, std::string::npos);
    std::string shapes;
    for (const int staff : {1, 2}) {
        const auto id = std::to_string(staff);
        shapes += "<smartShape cmper=\"" + id + "\"><shapeType>octaveUp</shapeType><startTermSeg><endPt><inst>" + id
                  + "</inst><meas>2</meas></endPt></startTermSeg><endTermSeg><endPt><inst>" + id
                  + "</inst><meas>2</meas><edu>4096</edu></endPt></endTermSeg><hidden/></smartShape>";
        shapes += "<smartShapeMeasMark cmper=\"2\" inci=\"" + std::to_string(staff - 1) + "\"><shapeNum>" + id + "</shapeNum></smartShapeMeasMark>";
    }
    // A visible ottava over the same cues on staff 2.
    shapes += "<smartShape cmper=\"3\"><shapeType>octaveUp</shapeType><startTermSeg><endPt><inst>2</inst><meas>2</meas></endPt></startTermSeg>"
              "<endTermSeg><endPt><inst>2</inst><meas>2</meas><edu>4096</edu></endPt></endTermSeg></smartShape>"
              "<smartShapeMeasMark cmper=\"2\" inci=\"2\"><shapeNum>3</shapeNum></smartShapeMeasMark>";
    xml.insert(othersEnd, shapes);
    // Hide staff 1's notes in measure 1 and give them a hidden ottava.
    const std::string measure1 = "<measSpec cmper=\"1\">";
    xml.insert(xml.find(measure1) + measure1.size(), "<hasSmartShape/>");
    xml.insert(xml.find("</others>"),
        "<smartShape cmper=\"4\"><shapeType>octaveUp</shapeType><startTermSeg><endPt><inst>1</inst><meas>1</meas></endPt></startTermSeg>"
        "<endTermSeg><endPt><inst>1</inst><meas>1</meas><edu>4096</edu></endPt></endTermSeg><hidden/></smartShape>"
        "<smartShapeMeasMark cmper=\"1\" inci=\"0\"><shapeNum>4</shapeNum></smartShapeMeasMark>");
    for (const int entry : {13, 14, 15}) {
        const auto entryPos = xml.find("<entry entnum=\"" + std::to_string(entry) + "\"");
        ASSERT_NE(entryPos, std::string::npos);
        xml.insert(xml.find("<isNote/>", entryPos), "<ignore/>");
    }
    inputData.primaryBuffer.assign(xml.begin(), xml.end());

    const auto score = denigma::formats::musicxml::detail::createMusicXmlDocument(inputData, context);
    ASSERT_EQ(score.parts.size(), 2u);
    EXPECT_EQ(countOttavaStarts(score.parts[0].measures.at(1).staves.at(0)), 1u);
    EXPECT_EQ(countOttavaStarts(score.parts[1].measures.at(1).staves.at(0)), 1u) << "only the visible ottava over the cues";
    EXPECT_EQ(countOttavaStarts(score.parts[0].measures.at(0).staves.at(0)), 1u) << "MusicXML writes hidden notes";
}
