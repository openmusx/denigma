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
#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "core/denigma.h"
#include "core/musx_reader.h"
#include "denigma/formats/musicxml.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "formats/musicxml/musicxml.h"
#include "musicxml_test.h"
#include "musx/dom/InstrumentUuids.h"
#include "mx/api/Diagnostics.h"
#include "mx/api/MusicXml.h"
#include "mx/api/ScoreData.h"
#include "pugixml.hpp"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace denigma;
using namespace denigma::test::musicxml;

namespace {

struct PartGroupFixture
{
    std::string musxFile;
    std::string referenceMusicXmlFile;
};

struct ComparablePartGroup
{
    int firstPartIndex{};
    int lastPartIndex{};
    mx::api::BracketType bracketType{};
    mx::api::GroupBarline groupBarline{};

    auto operator<=>(const ComparablePartGroup&) const = default;
};

const std::vector<PartGroupFixture>& partGroupFixtures()
{
    static const std::vector<PartGroupFixture> fixtures{
        {"large_orchestra.musx", "musicxml/large_orchestra-ref.musicxml"},
    };
    return fixtures;
}

std::vector<ComparablePartGroup> createComparablePartGroups(const std::vector<mx::api::PartGroupData>& partGroups)
{
    std::vector<ComparablePartGroup> result;
    result.reserve(partGroups.size());
    for (const auto& group : partGroups) {
        result.push_back({
            group.firstPartIndex,
            group.lastPartIndex,
            group.bracketType,
            group.groupBarline,
        });
    }
    std::sort(result.begin(), result.end());
    return result;
}

void comparePartGroups(const mx::api::ScoreData& actual, const mx::api::ScoreData& expected)
{
    const auto actualGroups = createComparablePartGroups(actual.partGroups);
    const auto expectedGroups = createComparablePartGroups(expected.partGroups);
    ASSERT_EQ(actualGroups.size(), expectedGroups.size()) << "part-group count";

    for (size_t i = 0; i < expectedGroups.size(); ++i) {
        EXPECT_EQ(actualGroups[i].firstPartIndex, expectedGroups[i].firstPartIndex) << "part-group[" << i << "].firstPartIndex";
        EXPECT_EQ(actualGroups[i].lastPartIndex, expectedGroups[i].lastPartIndex) << "part-group[" << i << "].lastPartIndex";
        EXPECT_EQ(actualGroups[i].bracketType, expectedGroups[i].bracketType) << "part-group[" << i << "].bracketType";
        EXPECT_EQ(actualGroups[i].groupBarline, expectedGroups[i].groupBarline) << "part-group[" << i << "].groupBarline";
    }
}

void expectInitialTransposition(const mx::api::PartData& part, int chromatic, int diatonic, const char* label)
{
    ASSERT_TRUE(part.transposition) << label << " transposition";
    EXPECT_EQ(part.transposition->chromatic, chromatic) << label << ".chromatic";
    EXPECT_EQ(part.transposition->diatonic, diatonic) << label << ".diatonic";
}

/// Checks the transposition Denigma writes at the start of a part's first measure.
void expectStartingTransposition(const mx::api::PartData& part, int chromatic, int diatonic, const char* label)
{
    ASSERT_FALSE(part.measures.empty()) << label;
    const auto& transpositions = part.measures.front().transpositions;
    ASSERT_EQ(transpositions.size(), 1u) << label << " transposition count";
    EXPECT_EQ(transpositions.front().tickTimePosition, 0) << label << ".tickTimePosition";
    EXPECT_EQ(transpositions.front().chromatic, chromatic) << label << ".chromatic";
    EXPECT_EQ(transpositions.front().diatonic, diatonic) << label << ".diatonic";
}

mx::api::BarlineType effectiveRightBarlineType(const mx::api::MeasureData& measure)
{
    for (const auto& barline : measure.barlines) {
        if (barline.location == mx::api::HorizontalAlignment::right || barline.tickTimePosition == mx::api::TICK_TIME_INFINITY) {
            return barline.barlineType;
        }
    }
    return mx::api::BarlineType::normal;
}

struct ComparableTimeSignature
{
    std::vector<std::pair<std::string, std::string>> fractions;
    mx::api::ComplexTimeSymbol symbol{};
    bool isImplicit{};
    mx::api::Bool display{};

    auto operator<=>(const ComparableTimeSignature&) const = default;
};

struct ComparableKeySignature
{
    int fifths{};
    mx::api::KeyMode mode{};

    auto operator<=>(const ComparableKeySignature&) const = default;
};

struct ComparableTranspositionEvent
{
    size_t partIndex{};
    size_t measureIndex{};
    int tickTimePosition{};
    int staffIndex{};
    int chromatic{};
    int diatonic{};

    auto operator<=>(const ComparableTranspositionEvent&) const = default;
};

mx::api::ComplexTimeSymbol complexSymbolFromSimple(mx::api::TimeSignatureSymbol symbol)
{
    switch (symbol) {
    case mx::api::TimeSignatureSymbol::common: return mx::api::ComplexTimeSymbol::common;
    case mx::api::TimeSignatureSymbol::cut: return mx::api::ComplexTimeSymbol::cut;
    case mx::api::TimeSignatureSymbol::unspecified: break;
    }
    return mx::api::ComplexTimeSymbol::unspecified;
}

ComparableTimeSignature createComparableTimeSignature(const mx::api::TimeChoice& timeChoice)
{
    ComparableTimeSignature result;
    result.isImplicit = timeChoice.isImplicit;
    result.display = timeChoice.display;
    if (timeChoice.isSimple()) {
        const auto simple = timeChoice.simple();
        result.fractions.emplace_back(simple.fraction.beats, simple.fraction.beatType);
        result.symbol = complexSymbolFromSimple(simple.symbol);
    } else {
        const auto complex = timeChoice.complex();
        if (complex.isMetered()) {
            const auto metered = complex.metered();
            for (const auto& fraction : metered.fractions) {
                result.fractions.emplace_back(fraction.beats, fraction.beatType);
            }
            result.symbol = metered.symbol;
        }
    }
    return result;
}

ComparableTimeSignature simpleTime(std::string beats, std::string beatType,
    mx::api::ComplexTimeSymbol symbol = mx::api::ComplexTimeSymbol::unspecified, mx::api::Bool display = mx::api::Bool::unspecified)
{
    ComparableTimeSignature result;
    result.fractions.emplace_back(std::move(beats), std::move(beatType));
    result.symbol = symbol;
    result.isImplicit = false;
    result.display = display;
    return result;
}

using PerStaff = std::map<int, ComparableTimeSignature>;

struct ExpectedTimeSignatureMeasure
{
    std::optional<ComparableTimeSignature> partWide;
    PerStaff perStaff;
};

void checkTimeSignatureExpectations(
    const std::vector<mx::api::MeasureData>& measures, const std::map<size_t, ExpectedTimeSignatureMeasure>& expectedByMeasure, const char* partLabel)
{
    SCOPED_TRACE(partLabel);
    for (size_t measureIndex = 0; measureIndex < measures.size(); ++measureIndex) {
        SCOPED_TRACE("measure " + std::to_string(measureIndex + 1));
        const auto& measure = measures[measureIndex];
        const auto expectedIt = expectedByMeasure.find(measureIndex);
        const auto* expected = expectedIt != expectedByMeasure.end() ? &expectedIt->second : nullptr;

        if (expected && expected->partWide) {
            EXPECT_EQ(createComparableTimeSignature(measure.timeSignature), *expected->partWide);
        } else {
            EXPECT_TRUE(measure.timeSignature.isImplicit) << "unexpected part-wide time signature";
        }

        PerStaff actualPerStaff;
        for (const auto& [staffIndex, staffTime] : measure.staffTimeSignatures) {
            if (!staffTime.isImplicit) { // the mx reader carries implicit per-staff entries forward
                actualPerStaff.emplace(staffIndex, createComparableTimeSignature(staffTime));
            }
        }
        const PerStaff expectedPerStaff = expected ? expected->perStaff : PerStaff{};
        EXPECT_EQ(actualPerStaff, expectedPerStaff);
    }
}

ComparableKeySignature createComparableKeySignature(const mx::api::KeyData& key)
{
    return {
        key.fifths,
        key.mode,
    };
}

std::vector<std::vector<ComparableKeySignature>> createEffectiveKeySignatureTracks(const mx::api::ScoreData& score)
{
    std::vector<std::vector<ComparableKeySignature>> result;
    for (const auto& part : score.parts) {
        size_t staffCount = 1;
        for (const auto& measure : part.measures) {
            staffCount = (std::max)(staffCount, measure.staves.size());
        }

        std::vector<std::vector<ComparableKeySignature>> partTracks(staffCount);
        std::vector<std::optional<ComparableKeySignature>> currentKeys(staffCount);
        for (const auto& measure : part.measures) {
            for (const auto& key : measure.keys) {
                const auto comparableKey = createComparableKeySignature(key);
                if (key.staffIndex < 0) {
                    for (auto& currentKey : currentKeys) {
                        currentKey = comparableKey;
                    }
                } else if (static_cast<size_t>(key.staffIndex) < currentKeys.size()) {
                    currentKeys[static_cast<size_t>(key.staffIndex)] = comparableKey;
                }
            }

            for (size_t staffIndex = 0; staffIndex < staffCount; ++staffIndex) {
                partTracks[staffIndex].push_back(currentKeys[staffIndex].value_or(ComparableKeySignature{}));
            }
        }

        result.insert(result.end(), partTracks.begin(), partTracks.end());
    }
    return result;
}

std::vector<ComparableTranspositionEvent> collectTranspositionEvents(const mx::api::ScoreData& score)
{
    std::vector<ComparableTranspositionEvent> result;
    for (size_t partIndex = 0; partIndex < score.parts.size(); ++partIndex) {
        const auto& part = score.parts[partIndex];
        for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
            const auto& measure = part.measures[measureIndex];
            for (const auto& transposition : measure.transpositions) {
                result.push_back({
                    partIndex,
                    measureIndex,
                    transposition.tickTimePosition,
                    transposition.staffIndex,
                    transposition.chromatic,
                    transposition.diatonic,
                });
            }
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

void compareTimeSignatures(const mx::api::ScoreData& actual, const mx::api::ScoreData& expected)
{
    ASSERT_EQ(actual.parts.size(), expected.parts.size()) << "part count";
    for (size_t partIndex = 0; partIndex < expected.parts.size(); ++partIndex) {
        SCOPED_TRACE("part " + std::to_string(partIndex + 1));
        const auto& actualMeasures = actual.parts.at(partIndex).measures;
        const auto& expectedMeasures = expected.parts.at(partIndex).measures;
        ASSERT_EQ(actualMeasures.size(), expectedMeasures.size()) << "measure count";
        for (size_t measureIndex = 0; measureIndex < expectedMeasures.size(); ++measureIndex) {
            SCOPED_TRACE("measure " + std::to_string(measureIndex + 1));
            const auto& actualMeasure = actualMeasures.at(measureIndex);
            const auto& expectedMeasure = expectedMeasures.at(measureIndex);
            EXPECT_EQ(createComparableTimeSignature(actualMeasure.timeSignature), createComparableTimeSignature(expectedMeasure.timeSignature))
                << "part-wide time signature";

            ASSERT_EQ(actualMeasure.staffTimeSignatures.size(), expectedMeasure.staffTimeSignatures.size()) << "per-staff time signature count";
            for (const auto& [staffIndex, expectedStaffTime] : expectedMeasure.staffTimeSignatures) {
                const auto actualStaffTimeIt = actualMeasure.staffTimeSignatures.find(staffIndex);
                ASSERT_NE(actualStaffTimeIt, actualMeasure.staffTimeSignatures.end()) << "missing time signature for staff index " << staffIndex;
                EXPECT_EQ(createComparableTimeSignature(actualStaffTimeIt->second), createComparableTimeSignature(expectedStaffTime))
                    << "staff index " << staffIndex;
            }
        }
    }
}

void compareKeySignatures(const mx::api::ScoreData& actual, const mx::api::ScoreData& expected)
{
    const auto actualTracks = createEffectiveKeySignatureTracks(actual);
    const auto expectedTracks = createEffectiveKeySignatureTracks(expected);
    ASSERT_EQ(actualTracks.size(), expectedTracks.size()) << "key-signature staff track count";
    for (size_t trackIndex = 0; trackIndex < expectedTracks.size(); ++trackIndex) {
        SCOPED_TRACE("key-signature staff track " + std::to_string(trackIndex + 1));
        ASSERT_EQ(actualTracks[trackIndex].size(), expectedTracks[trackIndex].size()) << "measure count";
        for (size_t measureIndex = 0; measureIndex < expectedTracks[trackIndex].size(); ++measureIndex) {
            EXPECT_EQ(actualTracks[trackIndex][measureIndex], expectedTracks[trackIndex][measureIndex]) << "measure " << (measureIndex + 1);
        }
    }
}

void compareTranspositions(const mx::api::ScoreData& actual, const mx::api::ScoreData& expected)
{
    const auto actualEvents = collectTranspositionEvents(actual);
    const auto expectedEvents = collectTranspositionEvents(expected);
    ASSERT_EQ(actualEvents.size(), expectedEvents.size()) << "transposition event count";
    for (size_t index = 0; index < expectedEvents.size(); ++index) {
        EXPECT_EQ(actualEvents[index], expectedEvents[index]) << "transposition event " << index;
    }
}

struct ComparableForPartEvent
{
    size_t partIndex{};
    size_t measureIndex{};
    int tickTimePosition{};
    int staffIndex{};
    int chromatic{};
    int diatonic{};
    bool hasPartClef{};

    auto operator<=>(const ComparableForPartEvent&) const = default;
};

std::vector<ComparableForPartEvent> collectForPartEvents(const mx::api::ScoreData& score, size_t partIndex)
{
    std::vector<ComparableForPartEvent> result;
    const auto& part = score.parts.at(partIndex);
    for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
        for (const auto& forPart : part.measures[measureIndex].forParts) {
            result.push_back({
                partIndex,
                measureIndex,
                forPart.tickTimePosition,
                forPart.staffIndex,
                forPart.chromatic,
                forPart.diatonic,
                forPart.partClef.has_value(),
            });
        }
    }
    return result;
}

struct ComparableInstrumentChange
{
    size_t measureIndex{};
    int tickTimePosition{};
    mx::api::SoundID soundId{};

    auto operator<=>(const ComparableInstrumentChange&) const = default;
};

std::vector<ComparableInstrumentChange> collectInstrumentChanges(const mx::api::PartData& part)
{
    std::vector<ComparableInstrumentChange> result;
    for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
        for (const auto& staff : part.measures[measureIndex].staves) {
            for (const auto& direction : staff.directions) {
                if (direction.soundData.instrumentChange) {
                    result.push_back({measureIndex, direction.tickTimePosition, direction.soundData.instrumentChange->soundID});
                }
            }
        }
    }
    return result;
}

/// Renders a name display as text, spelling each accidental-text run as mx::api::toPlainText does, such as "b" for a flat.
std::string nameDisplayText(const mx::api::NameDisplayData& display)
{
    return display.plainText();
}

std::vector<std::pair<size_t, std::string>> collectPartNameDisplays(const mx::api::PartData& part)
{
    std::vector<std::pair<size_t, std::string>> result;
    for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
        if (const auto& display = part.measures[measureIndex].partNameDisplay) {
            result.emplace_back(measureIndex, nameDisplayText(*display));
        }
    }
    return result;
}

/// Removes the score's "Display in Concert Pitch is unchecked" flag from EnigmaXML text.
void makeScoreConcertPitch(std::string& xml)
{
    const std::string scoreGlobals = "<partGlobals cmper=\"65534\">";
    const auto scoreGlobalsPos = xml.find(scoreGlobals);
    ASSERT_NE(scoreGlobalsPos, std::string::npos);
    const std::string scoreTransposed = "<showTransposed/>";
    const auto scoreTransposedPos = xml.find(scoreTransposed, scoreGlobalsPos);
    ASSERT_NE(scoreTransposedPos, std::string::npos);
    const auto scoreGlobalsEnd = xml.find("</partGlobals>", scoreGlobalsPos);
    ASSERT_LT(scoreTransposedPos, scoreGlobalsEnd);
    xml.erase(scoreTransposedPos, scoreTransposed.size());
}

/// Exports a fixture's score as Finale would show it with "Display in Concert Pitch" checked.
std::optional<mx::api::ScoreData> createConcertPitchScoreData(const std::string& musxFile)
{
    const auto inputPath = getInputPath() / musxFile;
    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    auto inputData = formats::enigmaxml::detail::extractMusxInputData(inputPath, context);
    std::string xml(inputData.primaryBuffer.begin(), inputData.primaryBuffer.end());
    makeScoreConcertPitch(xml);
    if (::testing::Test::HasFatalFailure()) {
        return std::nullopt;
    }
    inputData.primaryBuffer.assign(xml.begin(), xml.end());
    return formats::musicxml::detail::createMusicXmlDocument(inputData, context);
}

/// Writes @p score through mx and returns the messages of any diagnostics with @p code.
std::vector<std::string> collectWriteDiagnostics(const mx::api::ScoreData& score, mx::api::DiagnosticCode code)
{
    std::vector<std::string> result;
    auto diagnostics = mx::api::Diagnostics([&](const mx::api::Diagnostic& diagnostic) {
        if (diagnostic.code == code) {
            result.emplace_back(mx::api::formatDiagnostic(diagnostic));
        }
    });
    auto documentResult = mx::api::fromScore(score, diagnostics);
    EXPECT_TRUE(documentResult.ok());
    if (documentResult.ok()) {
        std::ostringstream output;
        EXPECT_TRUE(documentResult.value().writeToStream(output, diagnostics).ok());
    }
    return result;
}

} // namespace

TEST(MusicXmlParts, PartGroupBracketsMatchFinaleSpans)
{
    setupTestDataPaths();

    for (const auto& fixture : partGroupFixtures()) {
        const auto outputPath = exportMusicXmlFixture(fixture.musxFile);
        const auto actualScore = loadScoreData(outputPath);
        const auto expectedScore = loadScoreData(getInputPath() / fixture.referenceMusicXmlFile);
        ASSERT_TRUE(actualScore);
        ASSERT_TRUE(expectedScore);

        SCOPED_TRACE(fixture.musxFile);
        comparePartGroups(*actualScore, *expectedScore);
    }
}

TEST(MusicXmlParts, PipeOrganExportsThreeStaffPartWithManualsBrace)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("musicxml/pipe-organ.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_EQ(actualScore->parts.size(), 1);

    const auto& organPart = actualScore->parts.front();
    ASSERT_EQ(organPart.measures.size(), 1);
    const auto& firstMeasure = organPart.measures.front();
    ASSERT_EQ(firstMeasure.staves.size(), 3);
    ASSERT_TRUE(firstMeasure.partSymbol);
    EXPECT_EQ(firstMeasure.partSymbol->value, mx::api::BracketType::brace);
    EXPECT_EQ(firstMeasure.partSymbol->topStaff, 1);
    EXPECT_EQ(firstMeasure.partSymbol->bottomStaff, 2);
}

TEST(MusicXmlParts, LargeOrchestraExportsInitialTranspositions)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("large_orchestra.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_GT(actualScore->parts.size(), 15);

    expectInitialTransposition(actualScore->parts.at(0), 12, 7, "piccolo");
    expectInitialTransposition(actualScore->parts.at(9), -2, -1, "clarinet in Bb");
    expectInitialTransposition(actualScore->parts.at(15), -7, -4, "horn in F");
}

TEST(MusicXmlParts, LinkedPartUsesPartTranspositionView)
{
    setupTestDataPaths();

    Buffer buffer;
    const auto inputPath = getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml");
    readFile(inputPath, buffer);
    std::string xml(buffer.begin(), buffer.end());

    ASSERT_NO_FATAL_FAILURE(makeScoreConcertPitch(xml));

    const std::string staffNeedle = "<staffSpec cmper=\"1\">";
    const auto staffPos = xml.find(staffNeedle);
    ASSERT_NE(staffPos, std::string::npos);
    xml.insert(
        staffPos + staffNeedle.size(), "<transposition><setToClef/><keysig><interval>3</interval><adjust>-1</adjust></keysig></transposition>");

    CommandInputData inputData;
    inputData.primaryBuffer.assign(xml.begin(), xml.end());
    auto sourceDocument = musx::factory::DocumentFactory::create<MusxReader>(inputData.primaryBuffer);
    const auto linkedPart = sourceDocument->getOthers()->get<musx::dom::others::PartDefinition>(musx::dom::SCORE_PARTID, 1);
    ASSERT_TRUE(linkedPart);

    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    const auto scoreView = formats::musicxml::detail::createMusicXmlDocument(inputData, context);
    ASSERT_EQ(scoreView.parts.size(), 1u);
    EXPECT_TRUE(scoreView.concertScore);
    EXPECT_TRUE(scoreView.parts.front().measures.front().transpositions.empty());
    // The forced clef is stated although it matches the score's treble clef.
    const auto& forParts = scoreView.parts.front().measures.front().forParts;
    ASSERT_EQ(forParts.size(), 1u);
    EXPECT_EQ(forParts.front().chromatic, -5);
    EXPECT_EQ(forParts.front().diatonic, -3);
    ASSERT_TRUE(forParts.front().partClef);
    EXPECT_EQ(forParts.front().partClef->symbol, mx::api::ClefSymbol::g);

    const auto partView = formats::musicxml::detail::createMusicXmlDocument(inputData, context, linkedPart);
    ASSERT_EQ(partView.parts.size(), 1u);
    expectStartingTransposition(partView.parts.front(), -5, -3, "alto flute in G linked part");
}

TEST(MusicXmlParts, BarlinesOverrideCorrectTypes)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("barline_types.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_FALSE(actualScore->parts.empty());

    const auto& measures = actualScore->parts.front().measures;
    ASSERT_GE(measures.size(), 10) << "should be at least ten measures";

    constexpr std::array<mx::api::BarlineType, 10> expected = {
        mx::api::BarlineType::lightLight,
        mx::api::BarlineType::normal,
        mx::api::BarlineType::lightHeavy,
        mx::api::BarlineType::heavy,
        mx::api::BarlineType::dashed,
        mx::api::BarlineType::dashed,
        mx::api::BarlineType::none,
        mx::api::BarlineType::short_,
        mx::api::BarlineType::tick,
        mx::api::BarlineType::lightLight,
    };

    for (size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(effectiveRightBarlineType(measures[i]), expected[i]) << "measure " << (i + 1);
    }
}

TEST(MusicXmlParts, ShortBarlineStyleAppliesPerPart)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("barline_short_normal.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_GE(actualScore->parts.size(), 2);

    const auto& topPartMeasures = actualScore->parts.at(0).measures;
    const auto& secondPartMeasures = actualScore->parts.at(1).measures;
    ASSERT_GE(topPartMeasures.size(), 3);
    ASSERT_GE(secondPartMeasures.size(), 3);

    EXPECT_EQ(effectiveRightBarlineType(topPartMeasures.at(0)), mx::api::BarlineType::short_) << "top part measure 1";
    EXPECT_EQ(effectiveRightBarlineType(topPartMeasures.at(1)), mx::api::BarlineType::short_) << "top part measure 2";
    EXPECT_EQ(effectiveRightBarlineType(topPartMeasures.at(2)), mx::api::BarlineType::lightHeavy) << "top part measure 3";

    EXPECT_EQ(effectiveRightBarlineType(secondPartMeasures.at(0)), mx::api::BarlineType::normal) << "second part measure 1";
    EXPECT_EQ(effectiveRightBarlineType(secondPartMeasures.at(1)), mx::api::BarlineType::normal) << "second part measure 2";
    EXPECT_EQ(effectiveRightBarlineType(secondPartMeasures.at(2)), mx::api::BarlineType::lightHeavy) << "second part measure 3";
}

TEST(MusicXmlParts, RepeatsExportSmoke)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("repeats.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    const auto authoredScore = createScoreDataFromMusicXmlFixture("repeats.musx");
    ASSERT_TRUE(authoredScore);
    ASSERT_FALSE(authoredScore->parts.empty());

    bool foundForward = false;
    bool foundBackward = false;
    for (const auto& measure : authoredScore->parts.front().measures) {
        for (const auto& barline : measure.barlines) {
            if (!barline.repeat) {
                continue;
            }
            EXPECT_EQ(barline.repeatWinged, mx::api::RepeatWinged::none);
            foundForward = foundForward || barline.repeatDirection == mx::api::RepeatDirection::forward;
            foundBackward = foundBackward || barline.repeatDirection == mx::api::RepeatDirection::backward;
        }
    }
    EXPECT_TRUE(foundForward);
    EXPECT_TRUE(foundBackward);
}

/// Compares exported multimeasure rest attributes against a Finale reference export.
///
/// @p singleMeasureRestFromExpressionIndex identifies the one measure that deliberately diverges:
/// it carries its rest count in a centered expression rather than a multimeasure rest record.
/// Finale does not recognize its own expression and exports the number as a direction with no
/// measure style, while denigma classifies it and exports a single-measure rest instead. Symbol
/// style keeps the measure's whole rest rather than turning it into an H-bar.
static void expectMultimeasureRestsMatchFinale(
    const std::string& musxFile, const std::string& referenceFile, size_t singleMeasureRestFromExpressionIndex)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture(musxFile);
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / referenceFile);
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);
    ASSERT_EQ(actualScore->parts.size(), expectedScore->parts.size());

    for (size_t partIndex = 0; partIndex < expectedScore->parts.size(); ++partIndex) {
        SCOPED_TRACE("part " + std::to_string(partIndex + 1));
        const auto& actualMeasures = actualScore->parts[partIndex].measures;
        const auto& expectedMeasures = expectedScore->parts[partIndex].measures;
        ASSERT_EQ(actualMeasures.size(), expectedMeasures.size());
        for (size_t measureIndex = 0; measureIndex < expectedMeasures.size(); ++measureIndex) {
            SCOPED_TRACE("measure " + std::to_string(measureIndex + 1));
            if (measureIndex == singleMeasureRestFromExpressionIndex) {
                ASSERT_TRUE(actualMeasures[measureIndex].multiMeasureRest);
                EXPECT_EQ(actualMeasures[measureIndex].multiMeasureRest->measures, 1);
                EXPECT_EQ(actualMeasures[measureIndex].multiMeasureRest->useSymbols, mx::api::Bool::yes);
                continue;
            }
            const auto& actualRest = actualMeasures[measureIndex].multiMeasureRest;
            const auto& expectedRest = expectedMeasures[measureIndex].multiMeasureRest;
            ASSERT_EQ(actualRest.has_value(), expectedRest.has_value());
            if (expectedRest) {
                EXPECT_EQ(actualRest->measures, expectedRest->measures);
                EXPECT_EQ(actualRest->useSymbols, expectedRest->useSymbols);
            }
        }
    }
}

TEST(MusicXmlParts, MultimeasureRestsMatchFinale)
{
    expectMultimeasureRestsMatchFinale("multimeas_rests.musx", "musicxml/multimeas_rests-ref.musicxml", 30);
}

TEST(MusicXmlParts, MultimeasureRestsInMusicFontMatchFinale)
{
    // Same score with the rest numbers set in the default music font. The number is a SMuFL
    // timeSig glyph rather than an ASCII digit, and the multimeasure rest font option is stored as
    // the default music font id rather than a concrete id.
    expectMultimeasureRestsMatchFinale("multimeas_rests_musfont.musx", "musicxml/multimeas_rests_musfont-ref.musicxml", 30);
}

TEST(MusicXmlParts, RepeatsExportJumpSound)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("repeats.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_FALSE(actualScore->parts.empty());

    constexpr size_t jumpMeasureIndex = 9;
    const auto& measures = actualScore->parts.front().measures;
    ASSERT_GT(measures.size(), jumpMeasureIndex);
    ASSERT_FALSE(measures.at(jumpMeasureIndex).staves.empty());

    const auto& directions = measures.at(jumpMeasureIndex).staves.front().directions;
    const auto jumpDirectionIt = std::find_if(directions.begin(), directions.end(),
        [](const auto& direction) { return direction.isSoundDataSpecified && direction.soundData.dalsegno == "12"; });
    ASSERT_NE(jumpDirectionIt, directions.end());
    EXPECT_EQ(jumpDirectionIt->tickTimePosition, 0);
    const auto words = directionWords(*jumpDirectionIt);
    ASSERT_FALSE(words.empty());
    EXPECT_EQ(words.front().text, "Segno");
    EXPECT_EQ(words.front().positionData.horizontalAlignment, mx::api::HorizontalAlignment::right);
}

TEST(MusicXmlParts, RepeatsExportEndingBrackets)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("repeats.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    auto endingTypeCount = [&](mx::api::EndingType endingType) {
        size_t result = 0;
        for (const auto& part : actualScore->parts) {
            for (const auto& measure : part.measures) {
                for (const auto& barline : measure.barlines) {
                    if (barline.ending && barline.ending->type == endingType) {
                        ++result;
                    }
                }
            }
        }
        return result;
    };

    EXPECT_GE(endingTypeCount(mx::api::EndingType::start), 2u) << "volta starts";
    EXPECT_GE(endingTypeCount(mx::api::EndingType::stop), 2u) << "closed volta stops";

    ASSERT_FALSE(actualScore->parts.empty());
    const auto& measures = actualScore->parts.front().measures;
    ASSERT_GE(measures.size(), 11u);
    const auto findBarline = [](const mx::api::MeasureData& measure, mx::api::HorizontalAlignment location) -> const mx::api::BarlineData* {
        for (const auto& barline : measure.barlines) {
            if (barline.location == location) {
                return &barline;
            }
        }
        return nullptr;
    };

    // The first ending is played on passes 1, 2, and 3 and carries the custom Finale text "1. 2. 3.",
    // which differs from the number list MusicXML would otherwise display.
    const auto* firstEndingStart = findBarline(measures.at(3), mx::api::HorizontalAlignment::left);
    ASSERT_NE(firstEndingStart, nullptr);
    ASSERT_TRUE(firstEndingStart->ending);
    EXPECT_EQ(firstEndingStart->ending->type, mx::api::EndingType::start);
    EXPECT_EQ(firstEndingStart->ending->numbers, (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(firstEndingStart->ending->text, "1. 2. 3.");

    const auto* firstEndingStop = findBarline(measures.at(5), mx::api::HorizontalAlignment::right);
    ASSERT_NE(firstEndingStop, nullptr);
    ASSERT_TRUE(firstEndingStop->ending);
    EXPECT_EQ(firstEndingStop->ending->type, mx::api::EndingType::stop);
    EXPECT_EQ(firstEndingStop->ending->numbers, (std::vector<int>{1, 2, 3}));
    EXPECT_TRUE(firstEndingStop->ending->text.empty()) << "the label belongs to the opening bracket only";

    const auto* fourthEndingStart = findBarline(measures.at(6), mx::api::HorizontalAlignment::left);
    ASSERT_NE(fourthEndingStart, nullptr);
    ASSERT_TRUE(fourthEndingStart->ending);
    EXPECT_EQ(fourthEndingStart->ending->type, mx::api::EndingType::start);
    EXPECT_EQ(fourthEndingStart->ending->numbers, (std::vector<int>{4}));
    EXPECT_EQ(fourthEndingStart->ending->text, "to continue");

    const auto* fourthEndingStop = findBarline(measures.at(10), mx::api::HorizontalAlignment::right);
    ASSERT_NE(fourthEndingStop, nullptr);
    ASSERT_TRUE(fourthEndingStop->ending);
    EXPECT_EQ(fourthEndingStop->ending->type, mx::api::EndingType::stop);
    EXPECT_EQ(fourthEndingStop->ending->numbers, (std::vector<int>{4}));
    EXPECT_TRUE(fourthEndingStop->ending->text.empty()) << "the label belongs to the opening bracket only";
}

TEST(MusicXmlParts, IndependentKeySignaturesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("keysigs_independent.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/keysigs_independent-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    compareKeySignatures(*actualScore, *expectedScore);
}

TEST(MusicXmlParts, InstrumentMetadataUsesPlaybackRouteAndMatchesFinale)
{
    setupTestDataPaths();

    const auto score = createScoreDataFromMusxPath(std::filesystem::path(MUSX_TEST_DATA_PATH) / "keysigs.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 1);
    const auto& instrument = score->parts.front().instrumentData;
    EXPECT_EQ(instrument.soundID, mx::api::SoundID::unspecified);
    EXPECT_EQ(instrument.name, "SmartMusic SoftSynth 1");
    EXPECT_EQ(instrument.soloOrEnsemble, mx::api::SoloOrEnsemble::unspecified);

    const auto actualScore = createScoreDataFromMusicXmlFixture("transposition.musx");
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/transposition-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);
    ASSERT_EQ(actualScore->parts.size(), expectedScore->parts.size());
    for (size_t index = 0; index < expectedScore->parts.size(); ++index) {
        const auto& actual = actualScore->parts[index].instrumentData;
        const auto& expected = expectedScore->parts[index].instrumentData;
        EXPECT_EQ(actual.name, expected.name);
        EXPECT_EQ(actual.soundID, expected.soundID);
    }
}

TEST(MusicXmlParts, SoloOrEnsembleMatchesFinale)
{
    setupTestDataPaths();

    static constexpr auto fixtures = std::to_array<std::pair<std::string_view, std::string_view>>({
        {"harmonics_artificial.musx", "musicxml/harmonics_artificial-ref.musicxml"},
        {"harmonics_sounding.musx", "musicxml/harmonics_sounding-ref.musicxml"},
        {"large_orchestra.musx", "musicxml/large_orchestra-ref.musicxml"},
        {"measnums_topbottom.musx", "musicxml/measnums_topbottom-ref.musicxml"},
        {"techniques.musx", "musicxml/techniques-ref.musicxml"},
        {"tempo_varied_staves.musx", "musicxml/tempo_varied_staves-ref.musicxml"},
        {"zwei_gesange.musx", "musicxml/zwei_gesange-ref.musicxml"},
    });

    for (const auto& [musxFile, referenceFile] : fixtures) {
        const auto actualScore = createScoreDataFromMusicXmlFixture(std::string(musxFile));
        const auto expectedScore = loadScoreData(getInputPath() / referenceFile);
        ASSERT_TRUE(actualScore);
        ASSERT_TRUE(expectedScore);
        ASSERT_EQ(actualScore->parts.size(), expectedScore->parts.size());
        for (size_t index = 0; index < expectedScore->parts.size(); ++index) {
            SCOPED_TRACE(std::string(musxFile) + " part " + std::to_string(index + 1));
            EXPECT_EQ(actualScore->parts[index].instrumentData.soloOrEnsemble, expectedScore->parts[index].instrumentData.soloOrEnsemble);
        }
    }
}

TEST(MusicXmlParts, FinaleMusicXmlUuidsMapToSoundIds)
{
    static constexpr auto mappings = std::to_array<std::pair<std::string_view, mx::api::SoundID>>({
        {musx::dom::uuid::MusicXmlDrumGroup, mx::api::SoundID::drumGroup},
        {musx::dom::uuid::MusicXmlDrumGroupSet, mx::api::SoundID::drumGroupSet},
        {musx::dom::uuid::MusicXmlTabor, mx::api::SoundID::drumTabor},
        {musx::dom::uuid::MusicXmlAccordion, mx::api::SoundID::keyboardAccordion},
        {musx::dom::uuid::MusicXmlSuspendedCymbal, mx::api::SoundID::metalCymbalSuspended},
        {musx::dom::uuid::MusicXmlHandchimes, mx::api::SoundID::pitchedPercussionHandchimes},
        {musx::dom::uuid::MusicXmlMusicBox, mx::api::SoundID::pitchedPercussionMusicBox},
        {musx::dom::uuid::MusicXmlCavaquinho, mx::api::SoundID::pluckCavaquinho},
        {musx::dom::uuid::MusicXmlVocals, mx::api::SoundID::voiceVocals},
        {musx::dom::uuid::MusicXmlCalliope, mx::api::SoundID::windFlutesCalliope},
        {musx::dom::uuid::MusicXmlAlbogue, mx::api::SoundID::windReedAlbogue},
    });

    for (const auto& [uuid, expectedSoundId] : mappings) {
        const auto actualSound = formats::musicxml::detail::musicXmlInstrumentSoundFromUuid(uuid);
        ASSERT_TRUE(actualSound) << uuid;
        EXPECT_EQ(actualSound->soundId, expectedSoundId) << uuid;
    }
}

TEST(MusicXmlParts, SoloOrEnsembleOnlyDisambiguatesSharedSoundIds)
{
    using musx::dom::SoloOrEnsemble;

    static constexpr auto mappings = std::to_array<std::pair<std::string_view, SoloOrEnsemble>>({
        {musx::dom::uuid::Violin, SoloOrEnsemble::Solo},
        {musx::dom::uuid::ViolinSection, SoloOrEnsemble::Ensemble},
        {musx::dom::uuid::Voice, SoloOrEnsemble::Solo},
        {musx::dom::uuid::Vocals, SoloOrEnsemble::Ensemble},
        {musx::dom::uuid::Piano, SoloOrEnsemble::Unspecified},
        {musx::dom::uuid::PianoNoName, SoloOrEnsemble::Unspecified},
        {musx::dom::uuid::Flute, SoloOrEnsemble::Unspecified},
    });

    for (const auto& [uuid, expected] : mappings) {
        const auto sound = formats::musicxml::detail::musicXmlInstrumentSoundFromUuid(uuid);
        ASSERT_TRUE(sound) << uuid;
        EXPECT_EQ(sound->soloOrEnsemble, expected) << uuid;
    }
}

TEST(MusicXmlParts, StandardDiatonicModesUseMusicXmlModes)
{
    const std::array expected{
        std::pair{music_theory::DiatonicMode::Ionian, mx::api::KeyMode::ionian},
        std::pair{music_theory::DiatonicMode::Dorian, mx::api::KeyMode::dorian},
        std::pair{music_theory::DiatonicMode::Phrygian, mx::api::KeyMode::phrygian},
        std::pair{music_theory::DiatonicMode::Lydian, mx::api::KeyMode::lydian},
        std::pair{music_theory::DiatonicMode::Mixolydian, mx::api::KeyMode::mixolydian},
        std::pair{music_theory::DiatonicMode::Aeolian, mx::api::KeyMode::aeolian},
        std::pair{music_theory::DiatonicMode::Locrian, mx::api::KeyMode::locrian},
    };
    for (const auto& [musxMode, musicXmlMode] : expected) {
        EXPECT_EQ(formats::musicxml::detail::enumConvert<mx::api::KeyMode>(musxMode), musicXmlMode);
    }
}

TEST(MusicXmlParts, CustomLinearKeySignaturesExportDiatonicModes)
{
    setupTestDataPaths();

    const auto score = createScoreDataFromMusxPath(std::filesystem::path(MUSX_TEST_DATA_PATH) / "keysigs.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 1);

    const auto& measures = score->parts.front().measures;
    const std::array expectedModes{
        mx::api::KeyMode::major,
        mx::api::KeyMode::minor,
        mx::api::KeyMode::lydian,
        mx::api::KeyMode::phrygian,
    };
    ASSERT_GE(measures.size(), expectedModes.size());
    for (size_t measureIndex = 0; measureIndex < expectedModes.size(); ++measureIndex) {
        SCOPED_TRACE("measure " + std::to_string(measureIndex + 1));
        ASSERT_EQ(measures[measureIndex].keys.size(), 1);
        EXPECT_EQ(measures[measureIndex].keys.front().mode, expectedModes[measureIndex]);
    }
}

TEST(MusicXmlParts, NonTraditional12EdoKeySignaturesPreserveAccidentalOrder)
{
    setupTestDataPaths();

    const auto score = createScoreDataFromMusxPath(std::filesystem::path(MUSX_TEST_DATA_PATH) / "keysigs.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 1);

    constexpr size_t nonTraditionalKeyMeasureIndex = 4;
    const auto& measures = score->parts.front().measures;
    ASSERT_GT(measures.size(), nonTraditionalKeyMeasureIndex);
    ASSERT_EQ(measures[nonTraditionalKeyMeasureIndex].keys.size(), 1);
    const auto& components = measures[nonTraditionalKeyMeasureIndex].keys.front().nonTraditional;
    const std::vector expected{
        mx::api::KeyComponent{mx::api::Step::b, -1, 0.0, mx::api::Accidental::flat},
        mx::api::KeyComponent{mx::api::Step::e, -1, 0.0, mx::api::Accidental::flat},
        mx::api::KeyComponent{mx::api::Step::f, 1, 0.0, mx::api::Accidental::sharp},
    };
    EXPECT_EQ(components, expected);

    auto documentResult = mx::api::fromScore(*score);
    ASSERT_TRUE(documentResult.ok()) << documentResult.error().message;
    std::ostringstream output;
    const auto writeResult = documentResult.value().writeToStream(output);
    ASSERT_TRUE(writeResult.ok()) << writeResult.error().message;

    pugi::xml_document document;
    ASSERT_TRUE(document.load_string(output.str().c_str()));
    const auto keySteps = document.select_nodes("(//measure)[5]/attributes/key/key-step");
    const auto keyAlters = document.select_nodes("(//measure)[5]/attributes/key/key-alter");
    const auto keyAccidentals = document.select_nodes("(//measure)[5]/attributes/key/key-accidental");
    ASSERT_EQ(keySteps.size(), expected.size());
    ASSERT_EQ(keyAlters.size(), expected.size());
    ASSERT_EQ(keyAccidentals.size(), expected.size());
    const std::array expectedSteps{"B", "E", "F"};
    const std::array expectedAlters{"-1", "-1", "1"};
    const std::array expectedAccidentals{"flat", "flat", "sharp"};
    for (size_t index = 0; index < expected.size(); ++index) {
        EXPECT_STREQ(keySteps[index].node().child_value(), expectedSteps[index]);
        EXPECT_STREQ(keyAlters[index].node().child_value(), expectedAlters[index]);
        EXPECT_STREQ(keyAccidentals[index].node().child_value(), expectedAccidentals[index]);
    }
}

TEST(MusicXmlParts, KeylessAndHiddenKeySignaturesExportNone)
{
    setupTestDataPaths();

    const auto score = createScoreDataFromMusxPath(std::filesystem::path(MUSX_TEST_DATA_PATH) / "hidden_keysigs.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 5);

    const auto keyTracks = createEffectiveKeySignatureTracks(*score);
    ASSERT_EQ(keyTracks.size(), score->parts.size());
    constexpr size_t keyChangeMeasureIndex = 2;
    constexpr size_t hiddenKeySignaturePartIndex = 3;
    for (size_t partIndex = 0; partIndex < keyTracks.size(); ++partIndex) {
        SCOPED_TRACE("part " + std::to_string(partIndex + 1));
        ASSERT_GT(keyTracks[partIndex].size(), keyChangeMeasureIndex);
        EXPECT_EQ(keyTracks[partIndex][0].fifths, 0);
        EXPECT_EQ(keyTracks[partIndex][0].mode, mx::api::KeyMode::none);

        if (partIndex == hiddenKeySignaturePartIndex) {
            EXPECT_EQ(keyTracks[partIndex][keyChangeMeasureIndex].fifths, 0);
            EXPECT_EQ(keyTracks[partIndex][keyChangeMeasureIndex].mode, mx::api::KeyMode::none);
        } else {
            EXPECT_NE(keyTracks[partIndex][keyChangeMeasureIndex].fifths, 0);
            EXPECT_EQ(keyTracks[partIndex][keyChangeMeasureIndex].mode, mx::api::KeyMode::major);
        }
    }
}

TEST(MusicXmlParts, IndependentTranspositionsMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("transposition.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/transposition-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    compareTranspositions(*actualScore, *expectedScore);
}

TEST(MusicXmlParts, ChangingTimeSignaturesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("timesigs_changing.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/timesigs_changing-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    compareTimeSignatures(*actualScore, *expectedScore);
}

TEST(MusicXmlParts, CompositeTimeSignaturesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("timesigs_composite.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/timesigs_composite-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    compareTimeSignatures(*actualScore, *expectedScore);

    ASSERT_EQ(actualScore->parts.size(), 1u);
    ASSERT_EQ(expectedScore->parts.size(), 1u);
    EXPECT_EQ(actualScore->parts.front().groups, expectedScore->parts.front().groups);

    const auto& actualFirstMeasure = actualScore->parts.front().measures.front();
    const auto& expectedFirstMeasure = expectedScore->parts.front().measures.front();
    EXPECT_EQ(actualFirstMeasure.measureNumbering, expectedFirstMeasure.measureNumbering);
    EXPECT_EQ(actualFirstMeasure.measureNumberingMultipleRestAlways, expectedFirstMeasure.measureNumberingMultipleRestAlways);
    EXPECT_EQ(actualFirstMeasure.measureNumberingMultipleRestRange, expectedFirstMeasure.measureNumberingMultipleRestRange);
    // Finale emits only-top for this visible staff. Denigma preserves the staff's own number and
    // adds the top-system number, which MusicXML models as also-top.
    EXPECT_EQ(actualFirstMeasure.measureNumberingSystemRelation, mx::api::SystemRelation::alsoTop);
}

TEST(MusicXmlParts, MeasureNumberStaffOverrideUsesScrollViewPositions)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("measnums_staffoverride.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_EQ(actualScore->parts.size(), 4u);

    struct Expectation
    {
        mx::api::MeasureNumbering numbering;
        mx::api::SystemRelation relation;
        mx::api::Bool multipleRestAlways;
        mx::api::Bool multipleRestRange;
    };
    const std::array<Expectation, 4> expected = {
        {{mx::api::MeasureNumbering::none, mx::api::SystemRelation::unspecified, mx::api::Bool::unspecified, mx::api::Bool::unspecified},
            {mx::api::MeasureNumbering::measure, mx::api::SystemRelation::alsoBottom, mx::api::Bool::yes, mx::api::Bool::yes},
            {mx::api::MeasureNumbering::none, mx::api::SystemRelation::unspecified, mx::api::Bool::unspecified, mx::api::Bool::unspecified},
            {mx::api::MeasureNumbering::measure, mx::api::SystemRelation::alsoBottom, mx::api::Bool::yes, mx::api::Bool::yes}}};
    for (size_t partIndex = 0; partIndex < expected.size(); ++partIndex) {
        const auto& measure = actualScore->parts[partIndex].measures.front();
        EXPECT_EQ(measure.measureNumbering, expected[partIndex].numbering) << "part " << partIndex + 1;
        EXPECT_EQ(measure.measureNumberingSystemRelation, expected[partIndex].relation) << "part " << partIndex + 1;
        EXPECT_EQ(measure.measureNumberingMultipleRestAlways, expected[partIndex].multipleRestAlways) << "part " << partIndex + 1;
        EXPECT_EQ(measure.measureNumberingMultipleRestRange, expected[partIndex].multipleRestRange) << "part " << partIndex + 1;
        // Every part here has a single staff, so the reference staff is always the implied top one.
        EXPECT_FALSE(measure.measureNumberingStaffIndex.has_value()) << "part " << partIndex + 1;
    }
}

TEST(MusicXmlParts, MeasureNumberingStaffOmittedWhenTopStaffShowsNumbers)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("multistaff_inst.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_FALSE(actualScore->parts.empty());

    size_t multiStaffParts = 0;
    for (size_t partIndex = 0; partIndex < actualScore->parts.size(); ++partIndex) {
        const auto& part = actualScore->parts[partIndex];
        ASSERT_FALSE(part.measures.empty()) << "part " << partIndex + 1;
        const auto& measure = part.measures.front();
        if (measure.staves.size() > 1) {
            multiStaffParts++;
        }
        // These staves all display measure numbers, so the top staff is the reference staff and
        // MusicXML infers it rather than spelling it out.
        EXPECT_FALSE(measure.measureNumberingStaffIndex.has_value()) << "part " << partIndex + 1;
    }
    EXPECT_GT(multiStaffParts, 0u);
}

TEST(MusicXmlParts, MeasureNumberingStaffPointsAtLowerStaffThatShowsNumbers)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("measnums_topbottom.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto referenceScore = loadScoreData(getInputPath() / "musicxml/measnums_topbottom-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(referenceScore);
    ASSERT_EQ(actualScore->parts.size(), 5u);
    ASSERT_EQ(referenceScore->parts.size(), actualScore->parts.size());

    for (size_t partIndex = 0; partIndex < actualScore->parts.size(); ++partIndex) {
        const auto& actual = actualScore->parts[partIndex].measures.front();
        const auto& reference = referenceScore->parts[partIndex].measures.front();
        EXPECT_EQ(actual.measureNumbering, reference.measureNumbering) << "part " << partIndex + 1;
        EXPECT_EQ(actual.measureNumberingSystemRelation, reference.measureNumberingSystemRelation) << "part " << partIndex + 1;
        EXPECT_EQ(actual.measureNumberingMultipleRestAlways, reference.measureNumberingMultipleRestAlways) << "part " << partIndex + 1;
        EXPECT_EQ(actual.measureNumberingMultipleRestRange, reference.measureNumberingMultipleRestRange) << "part " << partIndex + 1;
    }

    // Only the piano carries a second staff, and its numbers sit on that lower staff. Finale omits
    // the staff attribute entirely, so this is the one field the reference cannot corroborate.
    const auto& pianoMeasure = actualScore->parts.back().measures.front();
    ASSERT_EQ(pianoMeasure.staves.size(), 2u);
    ASSERT_TRUE(pianoMeasure.measureNumberingStaffIndex.has_value());
    EXPECT_EQ(*pianoMeasure.measureNumberingStaffIndex, 1);
    EXPECT_FALSE(referenceScore->parts.back().measures.front().measureNumberingStaffIndex.has_value());

    for (size_t partIndex = 0; partIndex + 1 < actualScore->parts.size(); ++partIndex) {
        EXPECT_FALSE(actualScore->parts[partIndex].measures.front().measureNumberingStaffIndex.has_value()) << "part " << partIndex + 1;
    }
}

TEST(MusicXmlParts, MeasureNumberDisplayTextFollowsNumberRegion)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("rehearsal_marks.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_FALSE(actualScore->parts.empty());

    const auto& measures = actualScore->parts.front().measures;
    ASSERT_GT(measures.size(), 16u);

    // The region numbers measures 1-16 starting at 123, and hides the number on its first measure.
    EXPECT_EQ(measures[0].implicit, mx::api::Bool::yes);
    EXPECT_FALSE(measures[0].displayedNumber.has_value());

    // MX drops the round-tripped `number` when it matches the measure's position, so only the
    // displayed number is worth asserting here.
    for (size_t measureIndex = 1; measureIndex < 16u; ++measureIndex) {
        const auto& measure = measures[measureIndex];
        ASSERT_TRUE(measure.displayedNumber.has_value()) << "measure " << measureIndex + 1;
        EXPECT_EQ(*measure.displayedNumber, std::to_string(measureIndex + 123)) << "measure " << measureIndex + 1;
    }

    // The remaining measures are excluded from numbering altogether.
    for (size_t measureIndex = 16u; measureIndex < measures.size(); ++measureIndex) {
        const auto& measure = measures[measureIndex];
        EXPECT_EQ(measure.implicit, mx::api::Bool::yes) << "measure " << measureIndex + 1;
        EXPECT_FALSE(measure.displayedNumber.has_value()) << "measure " << measureIndex + 1;
    }
}

TEST(MusicXmlParts, PerStaffTimeSignaturesAndVisibility)
{
    setupTestDataPaths();

    // Finale's own export of this fixture splits the independent-time staves into separate
    // parts (it cannot write <time number=>) and drops hidden meter changes entirely, so the
    // -ref file is not directly comparable. The expectations here assert Denigma's per-staff
    // and visibility semantics explicitly.
    const auto outputPath = exportMusicXmlFixture("timesigs_independent.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_EQ(actualScore->parts.size(), 2u);

    constexpr auto common = mx::api::ComplexTimeSymbol::common;
    constexpr auto cut = mx::api::ComplexTimeSymbol::cut;
    constexpr auto hidden = mx::api::Bool::no;
    constexpr auto forcedShown = mx::api::Bool::yes;

    const auto& fluteMeasures = actualScore->parts.at(0).measures;
    const auto& pianoMeasures = actualScore->parts.at(1).measures;
    ASSERT_GE(fluteMeasures.size(), 13u);
    ASSERT_GE(pianoMeasures.size(), 13u);

    // Flute: staff-level "Display Time Signatures in Score" is off, so every emitted time
    // signature is print-object="no", and the measure-13 "always show" does not override it.
    const std::map<size_t, ExpectedTimeSignatureMeasure> expectedFlute = {
        {0, {simpleTime("4", "4", {}, hidden), {}}},
        {2, {simpleTime("3", "4", {}, hidden), {}}},
        {5, {simpleTime("4", "4", common, hidden), {}}},
        {6, {simpleTime("2", "2", cut, hidden), {}}},
        {7, {simpleTime("2", "4", {}, hidden), {}}},
        {8, {simpleTime("5", "8", {}, hidden), {}}},
        {10, {simpleTime("3", "4", {}, hidden), {}}},
    };
    checkTimeSignatureExpectations(fluteMeasures, expectedFlute, "flute");

    // Piano: staff 2 has an independent time signature. Polymeter at measure 3 goes per-staff,
    // convergence at measure 5 resets with one unnumbered signature, the measure-9 meter change
    // is set to never show, measure 10 changes only the independent staff while a staff style
    // hides it, and measure 13 forces a restatement of the unchanged meter.
    const std::map<size_t, ExpectedTimeSignatureMeasure> expectedPiano = {
        {0, {simpleTime("4", "4"), {}}},
        {2, {std::nullopt, PerStaff{{0, simpleTime("3", "4")}, {1, simpleTime("6", "8")}}}},
        {4, {simpleTime("3", "4"), {}}},
        {5, {simpleTime("4", "4", common), {}}},
        {6, {simpleTime("2", "2", cut), {}}},
        {7, {simpleTime("2", "4"), {}}},
        {8, {simpleTime("5", "8", {}, hidden), {}}},
        {9, {std::nullopt, PerStaff{{1, simpleTime("7", "8", {}, hidden)}}}},
        {10, {simpleTime("3", "4"), {}}},
        {12, {simpleTime("3", "4", {}, forcedShown), {}}},
    };
    checkTimeSignatureExpectations(pianoMeasures, expectedPiano, "piano");
}

TEST(MusicXmlParts, TimeSignaturesVisibleInLinkedPart)
{
    setupTestDataPaths();

    // The flute staff hides time signatures in the score but not in parts, so the linked part
    // must show them. The measure-9 "never show" still hides, and the measure-13 "always show"
    // now restates, because staff-level hiding no longer suppresses it in the part.
    std::filesystem::path inputPath;
    copyInputToOutput("timesigs_independent.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--musicxml", "--part", "Flute", "--force"};
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export flute part: " << pathString(inputPath); });

    const auto outputPath = inputPath.parent_path() / "timesigs_independent.Flute.musicxml";
    ASSERT_TRUE(std::filesystem::exists(outputPath)) << "Missing MusicXML output " << pathString(outputPath);
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_EQ(actualScore->parts.size(), 1u);
    EXPECT_EQ(actualScore->parts.front().groups, std::vector<std::string>{"part"});

    const auto& fluteMeasures = actualScore->parts.at(0).measures;
    ASSERT_GE(fluteMeasures.size(), 13u);

    const std::map<size_t, ExpectedTimeSignatureMeasure> expectedFlute = {
        {0, {simpleTime("4", "4"), {}}},
        {2, {simpleTime("3", "4"), {}}},
        {5, {simpleTime("4", "4", mx::api::ComplexTimeSymbol::common), {}}},
        {6, {simpleTime("2", "2", mx::api::ComplexTimeSymbol::cut), {}}},
        {7, {simpleTime("2", "4"), {}}},
        {8, {simpleTime("5", "8", {}, mx::api::Bool::no), {}}},
        {10, {simpleTime("3", "4"), {}}},
        {12, {simpleTime("3", "4", {}, mx::api::Bool::yes), {}}},
    };
    checkTimeSignatureExpectations(fluteMeasures, expectedFlute, "flute part");
}

TEST(MusicXmlParts, VoicedPartsApplyVoicingToLinkedParts)
{
    setupTestDataPaths();

    std::filesystem::path inputPath;
    copyInputToOutput("voiced_parts.musx", inputPath);

    // Per measure: the sounding note groups (chords or single notes) after part voicing is
    // applied; rests are skipped, so an empty measure means voicing excluded every entry.
    // The expected values mirror musxdom's PartVoicing.EntryDetection ground truth.
    struct VoicedPartExpectation
    {
        std::string partName;
        std::vector<std::vector<std::vector<std::string>>> measures;
    };
    const std::vector<VoicedPartExpectation> expectations = {
        {"Layer 1", {{{"C5"}}, {{"C5"}}, {{"C5"}}, {{"A4", "C5"}}, {{"A4"}, {"C5"}}}},
        {"Layer 2", {{{"F4"}}, {{"F4"}}, {{"F4"}}, {{"F4"}}, {{"A4"}}}},
        {"Layer 3", {{{"A4"}}, {{"A4"}}, {{"A4"}}, {}, {{"A4"}, {"A4"}}}},
        {"Layer 2 Only", {{{"F4"}}, {{"F4", "A4", "C5"}}, {}, {{"F4"}}, {}}},
    };

    const auto pitchName = [](const mx::api::PitchData& pitch) {
        constexpr std::array<char, 7> stepLetters = {'C', 'D', 'E', 'F', 'G', 'A', 'B'};
        std::string result(1, stepLetters.at(static_cast<size_t>(pitch.step)));
        if (pitch.alter > 0) {
            result += std::string(static_cast<size_t>(pitch.alter), '#');
        } else if (pitch.alter < 0) {
            result += std::string(static_cast<size_t>(-pitch.alter), 'b');
        }
        result += std::to_string(pitch.octave);
        return result;
    };

    for (const auto& expectation : expectations) {
        SCOPED_TRACE(expectation.partName);
        ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--musicxml", "--part", expectation.partName, "--force"};
        checkStderr({"Processing", pathString(inputPath.filename())},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export part " << expectation.partName; });

        const auto outputPath = inputPath.parent_path() / ("voiced_parts." + expectation.partName + ".musicxml");
        ASSERT_TRUE(std::filesystem::exists(outputPath)) << "Missing MusicXML output " << pathString(outputPath);
        const auto actualScore = loadScoreData(outputPath);
        ASSERT_TRUE(actualScore);
        ASSERT_EQ(actualScore->parts.size(), 1u);

        const auto& measures = actualScore->parts.at(0).measures;
        ASSERT_EQ(measures.size(), expectation.measures.size());
        for (size_t measureIndex = 0; measureIndex < measures.size(); ++measureIndex) {
            SCOPED_TRACE("measure " + std::to_string(measureIndex + 1));
            std::vector<std::vector<std::string>> actualGroups;
            for (const auto& staff : measures[measureIndex].staves) {
                for (const auto& voice : staff.voices) {
                    std::optional<int> lastGroupTick;
                    for (const auto& note : voice.second.notes) {
                        if (note.isRest) {
                            lastGroupTick = std::nullopt;
                            continue;
                        }
                        if (note.isChord && lastGroupTick == note.tickTimePosition && !actualGroups.empty()) {
                            actualGroups.back().emplace_back(pitchName(note.pitchData));
                        } else {
                            actualGroups.emplace_back(std::vector<std::string>{pitchName(note.pitchData)});
                            lastGroupTick = note.tickTimePosition;
                        }
                    }
                }
            }
            EXPECT_EQ(actualGroups, expectation.measures[measureIndex]);
        }
    }
}

namespace {

// Each clef, direction and chord symbol after the start of its measure, as its part and measure, what it is, and how
// far through the measure it falls, in order. The fraction does not depend on whether a file counts a staff's measure
// in the staff's own time or in the measure's time.
std::vector<std::tuple<size_t, size_t, std::string, musx::util::Fraction>> midMeasurePlacements(const mx::api::ScoreData& score)
{
    std::vector<std::tuple<size_t, size_t, std::string, musx::util::Fraction>> result;
    for (size_t partIndex = 0; partIndex < score.parts.size(); ++partIndex) {
        const auto& measures = score.parts[partIndex].measures;
        for (size_t measureIndex = 0; measureIndex < measures.size(); ++measureIndex) {
            for (const auto& staff : measures[measureIndex].staves) {
                int measureEnd = 0;
                for (const auto& [voiceNumber, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        measureEnd = (std::max)(measureEnd, note.tickTimePosition + note.durationData.durationTimeTicks);
                    }
                }
                const auto add = [&](int tick, std::string kind) {
                    if (tick > 0 && measureEnd > 0) {
                        result.emplace_back(partIndex, measureIndex, std::move(kind), musx::util::Fraction(tick, measureEnd));
                    }
                };
                for (const auto& clef : staff.clefs) {
                    add(clef.tickTimePosition, "clef " + std::to_string(int(clef.symbol)));
                }
                for (const auto& direction : staff.directions) {
                    add(directionDrawnTick(direction), direction.chords.empty() ? "direction" : "chord");
                }
            }
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

} // namespace

TEST(MusicXmlParts, IndependentTimeSignaturesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("indtime_clefchange.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/indtime_clefchange-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    compareTimeSignatures(*actualScore, *expectedScore);

    // On a staff with its own time signature, a clef, an expression, a dynamic, a chord symbol and measure text fall
    // between the same notes as in Finale's export.
    const auto actualPlacements = midMeasurePlacements(*actualScore);
    ASSERT_FALSE(actualPlacements.empty());
    EXPECT_EQ(actualPlacements, midMeasurePlacements(*expectedScore));
}

TEST(MusicXmlParts, SystemStaffScalingSetsStaffSize)
{
    setupTestDataPaths();
    const auto score = createScoreDataFromMusicXmlFixture("piano3staff.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 3u);

    // The first two staves are reduced to 80% in the system's staff list; the third is not.
    for (size_t partIndex = 0; partIndex < 2; ++partIndex) {
        const auto staffDetails = staffDetailsAtMeasureEnd(score->parts.at(partIndex).measures.at(0).staves.at(0));
        EXPECT_EQ(staffDetails.staffSize, std::optional<double>(80.0)) << "part " << partIndex;
        EXPECT_EQ(staffDetails.staffScaling, std::optional<double>(80.0)) << "part " << partIndex;
    }
    const auto unscaled = staffDetailsAtMeasureEnd(score->parts.at(2).measures.at(0).staves.at(0));
    EXPECT_FALSE(unscaled.staffSize.has_value());
}

TEST(MusicXmlParts, StaffLinesChangeAtEachChange)
{
    setupTestDataPaths();

    Buffer buffer;
    const auto inputPath = getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml");
    readFile(inputPath, buffer);
    std::string xml(buffer.begin(), buffer.end());

    const std::string staffNeedle = "<staffSpec cmper=\"1\">";
    const auto staffPos = xml.find(staffNeedle);
    ASSERT_NE(staffPos, std::string::npos);
    xml.insert(staffPos + staffNeedle.size(), "<hasStyles/>");

    // One staff line during beat 2 of measure 1, and again from beat 4 of measure 1 to the end.
    const std::string partNeedle = "<partDef cmper=\"0\">";
    const auto partPos = xml.find(partNeedle);
    ASSERT_NE(partPos, std::string::npos);
    xml.insert(partPos, R"xml(<staffStyle cmper="1">
      <staffLines>1</staffLines>
      <lineSpace>24</lineSpace>
      <styleName>One line</styleName>
      <mask><staffType/></mask>
    </staffStyle>
    <staffStyleAssign cmper="1" inci="0">
      <style>1</style>
      <startMeas>1</startMeas>
      <startEdu>1024</startEdu>
      <endMeas>1</endMeas>
      <endEdu>2047</endEdu>
    </staffStyleAssign>
    <staffStyleAssign cmper="1" inci="1">
      <style>1</style>
      <startMeas>1</startMeas>
      <startEdu>3072</startEdu>
      <endMeas>2</endMeas>
      <endEdu>4095</endEdu>
    </staffStyleAssign>
    )xml");

    CommandInputData inputData;
    inputData.primaryBuffer.assign(xml.begin(), xml.end());
    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    const auto score = formats::musicxml::detail::createMusicXmlDocument(inputData, context);
    ASSERT_EQ(score.parts.size(), 1u);
    const auto& measures = score.parts.front().measures;
    ASSERT_EQ(measures.size(), 2u);

    // Each change is written where it happens: one line on beat 2, five on beat 3, one again on beat 4.
    const auto& measure1 = measures[0].staves.at(0).staffDetails;
    ASSERT_EQ(measure1.size(), 3u);
    const std::vector<std::pair<int, int>> expected = {{1, 1}, {2, 5}, {3, 1}};
    for (size_t index = 0; index < expected.size(); ++index) {
        EXPECT_EQ(measure1[index].tickTimePosition, expected[index].first * score.ticksPerQuarter) << "change " << index;
        EXPECT_EQ(measure1[index].staffLines, std::optional<int>(expected[index].second)) << "change " << index;
    }
    EXPECT_TRUE(measures[1].staves.at(0).staffDetails.empty());
}

TEST(MusicXmlParts, StaffHiddenByItsOwnSettingIsHiddenFromTheStart)
{
    setupTestDataPaths();

    Buffer buffer;
    const auto inputPath = getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml");
    readFile(inputPath, buffer);
    std::string xml(buffer.begin(), buffer.end());

    const std::string staffNeedle = "<staffSpec cmper=\"1\">";
    const auto staffPos = xml.find(staffNeedle);
    ASSERT_NE(staffPos, std::string::npos);
    xml.insert(staffPos + staffNeedle.size(), "<hideMode>scoreParts</hideMode>");

    CommandInputData inputData;
    inputData.primaryBuffer.assign(xml.begin(), xml.end());
    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    const auto score = formats::musicxml::detail::createMusicXmlDocument(inputData, context);
    ASSERT_EQ(score.parts.size(), 1u);
    const auto& measures = score.parts.front().measures;
    ASSERT_FALSE(measures.empty());

    const auto& firstChanges = measures.front().staves.at(0).staffDetails;
    ASSERT_FALSE(firstChanges.empty());
    EXPECT_EQ(firstChanges.front().tickTimePosition, 0);
    EXPECT_EQ(firstChanges.front().printObject, mx::api::Bool::no);
    EXPECT_EQ(firstChanges.front().printSpacing, mx::api::Bool::no);
    for (size_t index = 1; index < measures.size(); ++index) {
        for (const auto& staffDetails : measures[index].staves.at(0).staffDetails) {
            EXPECT_EQ(staffDetails.printObject, mx::api::Bool::unspecified) << "measure " << index + 1;
        }
    }
}

TEST(MusicXmlParts, InstrumentChangesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("instchange.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/instchange-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);
    ASSERT_EQ(actualScore->parts.size(), 1u);
    ASSERT_EQ(expectedScore->parts.size(), 1u);

    EXPECT_FALSE(actualScore->concertScore);
    compareTranspositions(*actualScore, *expectedScore);
    EXPECT_EQ(collectInstrumentChanges(actualScore->parts.front()), collectInstrumentChanges(expectedScore->parts.front()));
    EXPECT_EQ(collectInstrumentChanges(actualScore->parts.front()), (std::vector<ComparableInstrumentChange>{
                                                                        {3, 0, mx::api::SoundID::windReedClarinetBflat},
                                                                        {6, 0, mx::api::SoundID::windReedEnglishHorn},
                                                                    }));

    const auto& actualPart = actualScore->parts.front();
    EXPECT_EQ(collectPartNameDisplays(actualPart), collectPartNameDisplays(expectedScore->parts.front()));
    EXPECT_EQ(collectPartNameDisplays(actualPart), (std::vector<std::pair<size_t, std::string>>{
                                                       {3, "Clarinet in Bb"},
                                                       {6, "English Horn"},
                                                   }));
    // The flat is an accidental-text run between two display-text runs, as Finale writes it.
    const auto& clarinetAbbreviation = actualPart.measures.at(3).partAbbreviationDisplay;
    ASSERT_TRUE(clarinetAbbreviation);
    EXPECT_EQ(clarinetAbbreviation->segments, (std::vector<mx::api::NameDisplaySegment>{
                                                  mx::api::NameDisplaySegment("B"),
                                                  mx::api::NameDisplaySegment(mx::api::Accidental::flat),
                                                  mx::api::NameDisplaySegment(" Cl."),
                                              }));
    ASSERT_TRUE(actualPart.measures.at(6).partAbbreviationDisplay);
    EXPECT_EQ(nameDisplayText(*actualPart.measures.at(6).partAbbreviationDisplay), "E. Hn.");
}

TEST(MusicXmlParts, AccidentalsInPartNamesAreAccidentalTextRuns)
{
    setupTestDataPaths();

    const auto actualScore = loadScoreData(exportMusicXmlFixture("large_orchestra.musx"));
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/large_orchestra-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);
    ASSERT_EQ(actualScore->parts.size(), expectedScore->parts.size());

    // Finale writes a display only where a shown name has an accidental or a line break, and Denigma's displays match its runs.
    // Finale writes none for a hidden name, where Denigma writes a hidden display.
    for (size_t partIndex = 0; partIndex < actualScore->parts.size(); ++partIndex) {
        const auto& actual = actualScore->parts[partIndex];
        const auto& expected = expectedScore->parts[partIndex];
        SCOPED_TRACE(actual.name);
        if (actual.namePrintObject != mx::api::Bool::no) {
            EXPECT_EQ(actual.displayName, expected.displayName);
        }
        if (actual.abbreviationPrintObject != mx::api::Bool::no) {
            EXPECT_EQ(actual.displayAbbreviation, expected.displayAbbreviation);
        }
    }

    const auto findPart = [&](const std::string& name) -> const mx::api::PartData* {
        const auto it = std::find_if(actualScore->parts.begin(), actualScore->parts.end(), [&](const auto& part) { return part.name == name; });
        return it == actualScore->parts.end() ? nullptr : &*it;
    };
    // The part name itself is plain text and keeps the Unicode flat.
    const auto* clarinet = findPart("Clarinet in E\u266D");
    ASSERT_TRUE(clarinet);
    ASSERT_TRUE(clarinet->displayName);
    EXPECT_EQ(clarinet->displayName->segments, (std::vector<mx::api::NameDisplaySegment>{
                                                   mx::api::NameDisplaySegment("Clarinet in E"),
                                                   mx::api::NameDisplaySegment(mx::api::Accidental::flat),
                                               }));
    EXPECT_EQ(clarinet->displayName->printObject, mx::api::Bool::unspecified);
    ASSERT_TRUE(clarinet->displayAbbreviation);
    EXPECT_EQ(clarinet->displayAbbreviation->plainText(), "Cl. (Eb)");

    // A hidden name keeps its accidental runs in a display that is hidden too.
    const auto* hiddenClarinet = findPart("Clarinet in B\u266D 1");
    ASSERT_TRUE(hiddenClarinet);
    EXPECT_EQ(hiddenClarinet->namePrintObject, mx::api::Bool::no);
    ASSERT_TRUE(hiddenClarinet->displayName);
    EXPECT_EQ(hiddenClarinet->displayName->segments, (std::vector<mx::api::NameDisplaySegment>{
                                                         mx::api::NameDisplaySegment("Clarinet in B"),
                                                         mx::api::NameDisplaySegment(mx::api::Accidental::flat),
                                                         mx::api::NameDisplaySegment(" 1"),
                                                     }));
    EXPECT_EQ(hiddenClarinet->displayName->printObject, mx::api::Bool::no);
    ASSERT_TRUE(hiddenClarinet->displayAbbreviation);
    EXPECT_EQ(hiddenClarinet->displayAbbreviation->printObject, mx::api::Bool::no);
}

TEST(MusicXmlParts, AccidentalsInPartGroupNamesAreAccidentalTextRuns)
{
    setupTestDataPaths();

    const auto actualScore = loadScoreData(exportMusicXmlFixture("large_orchestra.musx"));
    ASSERT_TRUE(actualScore);

    const auto group = std::find_if(actualScore->partGroups.begin(), actualScore->partGroups.end(),
        [](const mx::api::PartGroupData& item) { return item.name == "Clarinets in B♭"; });
    ASSERT_NE(group, actualScore->partGroups.end());
    EXPECT_EQ(group->abbreviation, "Cl. (B♭)");
    ASSERT_TRUE(group->displayName);
    EXPECT_EQ(group->displayName->segments, (std::vector<mx::api::NameDisplaySegment>{
                                                mx::api::NameDisplaySegment("Clarinets in B"),
                                                mx::api::NameDisplaySegment(mx::api::Accidental::flat),
                                            }));
    ASSERT_TRUE(group->displayAbbreviation);
    EXPECT_EQ(group->displayAbbreviation->segments, (std::vector<mx::api::NameDisplaySegment>{
                                                        mx::api::NameDisplaySegment("Cl. (B"),
                                                        mx::api::NameDisplaySegment(mx::api::Accidental::flat),
                                                        mx::api::NameDisplaySegment(")"),
                                                    }));
}

TEST(MusicXmlParts, ConcertPitchInstrumentChangesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("instchange_concert.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/instchange_concert-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);
    ASSERT_EQ(actualScore->parts.size(), 1u);
    ASSERT_EQ(expectedScore->parts.size(), 1u);

    EXPECT_TRUE(actualScore->concertScore);
    EXPECT_TRUE(expectedScore->concertScore);
    compareTranspositions(*actualScore, *expectedScore);
    EXPECT_EQ(collectInstrumentChanges(actualScore->parts.front()), collectInstrumentChanges(expectedScore->parts.front()));
    EXPECT_EQ(collectPartNameDisplays(actualScore->parts.front()), (std::vector<std::pair<size_t, std::string>>{
                                                                       {3, "Clarinet in Bb"},
                                                                       {6, "English Horn"},
                                                                       {9, "Piccolo"},
                                                                       {11, "Alto Flute"},
                                                                       {15, "Flute"},
                                                                   }));

    EXPECT_EQ(collectForPartEvents(*actualScore, 0), collectForPartEvents(*expectedScore, 0));
    EXPECT_TRUE(collectWriteDiagnostics(*actualScore, mx::api::DiagnosticCode::specConflict).empty());
}

TEST(MusicXmlParts, ConcertPitchTranspositionsUseForPart)
{
    setupTestDataPaths();

    const auto score = createConcertPitchScoreData("transposition.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 2u);
    EXPECT_TRUE(score->concertScore);

    // The piccolo's octave is one Finale keeps written in concert pitch, so the score shows it, and
    // the clarinet in A's for-part that follows replaces it.
    EXPECT_EQ(collectTranspositionEvents(*score), (std::vector<ComparableTranspositionEvent>{
                                                      {0, 1, 0, mx::api::INDEX_UNSPECIFIED, 12, 7},
                                                  }));
    EXPECT_EQ(collectForPartEvents(*score, 0), (std::vector<ComparableForPartEvent>{
                                                   {0, 2, 0, mx::api::INDEX_UNSPECIFIED, -3, -2, false},
                                               }));
    EXPECT_EQ(collectForPartEvents(*score, 1), (std::vector<ComparableForPartEvent>{
                                                   {1, 0, 0, mx::api::INDEX_UNSPECIFIED, -7, -4, false},
                                                   {1, 1, 0, mx::api::INDEX_UNSPECIFIED, -9, -5, false},
                                                   {1, 2, 0, mx::api::INDEX_UNSPECIFIED, -10, -6, false},
                                               }));
    EXPECT_TRUE(collectWriteDiagnostics(*score, mx::api::DiagnosticCode::specConflict).empty());
}

TEST(MusicXmlParts, ConcertPitchLargeOrchestraStatesPartClefs)
{
    setupTestDataPaths();

    const auto score = createConcertPitchScoreData("large_orchestra.musx");
    ASSERT_TRUE(score);
    ASSERT_GT(score->parts.size(), 15u);
    EXPECT_TRUE(score->concertScore);

    expectStartingTransposition(score->parts.at(0), 12, 7, "piccolo");
    EXPECT_TRUE(collectForPartEvents(*score, 0).empty()) << "piccolo";
    EXPECT_TRUE(score->parts.at(9).measures.front().transpositions.empty()) << "clarinet in Bb";
    EXPECT_EQ(collectForPartEvents(*score, 9), (std::vector<ComparableForPartEvent>{
                                                   {9, 0, 0, mx::api::INDEX_UNSPECIFIED, -2, -1, false},
                                               }));

    bool hasPartClef = false;
    for (size_t partIndex = 0; partIndex < score->parts.size(); ++partIndex) {
        for (const auto& event : collectForPartEvents(*score, partIndex)) {
            hasPartClef = hasPartClef || event.hasPartClef;
        }
    }
    EXPECT_TRUE(hasPartClef);
    EXPECT_TRUE(collectWriteDiagnostics(*score, mx::api::DiagnosticCode::specConflict).empty());
}

TEST(MusicXmlParts, NameVisibilityChangeRestatesBothNames)
{
    setupTestDataPaths();

    const auto inputPath = getInputPath() / "instchange.musx";
    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = inputPath;
    auto inputData = formats::enigmaxml::detail::extractMusxInputData(inputPath, context);
    std::string xml(inputData.primaryBuffer.begin(), inputData.primaryBuffer.end());

    // A staff style that hides the names in the score over measure 2 and changes nothing else.
    const auto assignPos = xml.find("<staffStyleAssign ");
    ASSERT_NE(assignPos, std::string::npos);
    xml.insert(assignPos, "<staffStyle cmper=\"3\"><hideStfNameInScore/><styleName>Hide names</styleName><mask><negNameScore/></mask></staffStyle>"
                          "<staffStyleAssign cmper=\"1\" inci=\"2\"><style>3</style><startMeas>2</startMeas><endMeas>2</endMeas>"
                          "<endEdu>2147483647</endEdu></staffStyleAssign>");
    inputData.primaryBuffer.assign(xml.begin(), xml.end());

    const auto score = formats::musicxml::detail::createMusicXmlDocument(inputData, context);
    ASSERT_EQ(score.parts.size(), 1u);
    const auto& measures = score.parts.front().measures;
    ASSERT_GT(measures.size(), 3u);

    const auto expectDisplays = [&](size_t measureIndex, const std::string& fullName, const std::string& abbreviatedName, mx::api::Bool printObject) {
        SCOPED_TRACE("measure " + std::to_string(measureIndex + 1));
        const auto& measure = measures.at(measureIndex);
        ASSERT_TRUE(measure.partNameDisplay);
        ASSERT_TRUE(measure.partAbbreviationDisplay);
        EXPECT_EQ(nameDisplayText(*measure.partNameDisplay), fullName);
        EXPECT_EQ(nameDisplayText(*measure.partAbbreviationDisplay), abbreviatedName);
        EXPECT_EQ(measure.partNameDisplay->printObject, printObject);
        EXPECT_EQ(measure.partAbbreviationDisplay->printObject, printObject);
    };
    expectDisplays(1, "Flute", "Fl.", mx::api::Bool::no);
    expectDisplays(2, "Flute", "Fl.", mx::api::Bool::unspecified);
    expectDisplays(3, "Clarinet in Bb", "Bb Cl.", mx::api::Bool::unspecified);
}

TEST(MusicXmlParts, ConcertOverrideRetainsUnisonClefWithOctavePreference)
{
    setupTestDataPaths();
    Buffer buffer;
    readFile(getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml"), buffer);
    for (const bool retainOctaves : {false, true}) {
        SCOPED_TRACE(retainOctaves);
        pugi::xml_document document;
        ASSERT_TRUE(document.load_buffer(buffer.data(), buffer.size()));
        auto staff = document.select_node("//staffSpec[@cmper='1']").node();
        ASSERT_TRUE(staff);
        staff.append_child("transposedClef").text().set(static_cast<musx::dom::ClefIndex>(musx::dom::DefaultClefType::Bass));
        auto transposition = staff.append_child("transposition");
        transposition.append_child("setToClef");
        auto key = transposition.append_child("keysig");
        key.append_child("interval").text().set(0);
        key.append_child("adjust").text().set(0);
        auto misc = document.select_node("//miscOptions").node();
        ASSERT_TRUE(misc);
        misc.remove_child("retainOctaveTransInConcertPitch");
        if (retainOctaves) {
            misc.append_child("retainOctaveTransInConcertPitch");
        }
        std::ostringstream stream;
        document.save(stream);
        const auto xml = stream.str();
        CommandInputData input;
        input.primaryBuffer.assign(xml.begin(), xml.end());
        DenigmaContext context(DENIGMA_NAME);
        context.pitchDisplayMode = PitchDisplayMode::Concert;
        const auto concert = formats::musicxml::detail::createMusicXmlDocument(input, context);
        EXPECT_TRUE(concert.concertScore);
        const auto& measure = concert.parts.front().measures.front();
        const auto& clefs = measure.staves.front().clefs;
        ASSERT_FALSE(clefs.empty());
        EXPECT_EQ(clefs.front().symbol, retainOctaves ? mx::api::ClefSymbol::f : mx::api::ClefSymbol::g);
        EXPECT_EQ(measure.forParts.empty(), retainOctaves);
        context.pitchDisplayMode = PitchDisplayMode::Written;
        const auto written = formats::musicxml::detail::createMusicXmlDocument(input, context);
        EXPECT_FALSE(written.concertScore);
        const auto& concertVoices = measure.staves.front().voices;
        for (const auto& [voiceId, voice] : written.parts.front().measures.front().staves.front().voices) {
            const auto& concertNotes = concertVoices.at(voiceId).notes;
            ASSERT_EQ(voice.notes.size(), concertNotes.size());
            for (size_t index = 0; index < voice.notes.size(); ++index) {
                if (voice.notes[index].isRest) {
                    continue;
                }
                EXPECT_EQ(voice.notes[index].pitchData.step, concertNotes[index].pitchData.step);
                EXPECT_EQ(voice.notes[index].pitchData.alter, concertNotes[index].pitchData.alter);
                EXPECT_EQ(voice.notes[index].pitchData.octave, concertNotes[index].pitchData.octave);
            }
        }
    }
}

// nokey-transp.musx has a Bass Clarinet in B-flat and a Horn in F that ignore key signatures, in a score in D
// major. Each reads its notes in concert C major, so each is written in C major transposed: D major and G major,
// with its notes transposed to match, as Finale shows them.
TEST(MusicXmlParts, StaffThatIgnoresKeySignaturesIsInCMajor)
{
    setupTestDataPaths();

    const auto score = createScoreDataFromMusicXmlFixture("nokey-transp.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 2u);

    const auto firstMeasure = [&](size_t partIndex) {
        const auto& measure = score->parts[partIndex].measures.front();
        std::vector<std::string> pitches;
        for (const auto& [voiceNumber, voice] : measure.staves.front().voices) {
            for (const auto& note : voice.notes) {
                if (!note.isRest) {
                    pitches.push_back(std::to_string(int(note.pitchData.step)) + "/" + std::to_string(note.pitchData.alter) + "/"
                                      + std::to_string(note.pitchData.octave));
                }
            }
        }
        return std::make_pair(measure.keys.empty() ? -99 : measure.keys.front().fifths, pitches);
    };
    const auto pitch = [](mx::api::Step step, int alter, int octave) {
        return std::to_string(int(step)) + "/" + std::to_string(alter) + "/" + std::to_string(octave);
    };
    using mx::api::Step;

    const auto [clarinetFifths, clarinetPitches] = firstMeasure(0);
    EXPECT_EQ(clarinetFifths, 2);
    EXPECT_EQ(clarinetPitches, (std::vector<std::string>{pitch(Step::a, 0, 5), pitch(Step::g, 1, 5), pitch(Step::f, 1, 5), pitch(Step::e, 0, 5)}));

    const auto [hornFifths, hornPitches] = firstMeasure(1);
    EXPECT_EQ(hornFifths, 1);
    EXPECT_EQ(hornPitches, (std::vector<std::string>{pitch(Step::c, 0, 5), pitch(Step::b, 0, 4), pitch(Step::a, 0, 4), pitch(Step::g, 0, 4)}));
}

TEST(MusicXmlParts, RepeatedStaffIsOnePart)
{
    setupTestDataPaths();
    const auto unedited = convertEditedMusicXmlFixture("multistaff_inst.musx", [](pugi::xml_document&) {});
    const auto edited = convertEditedMusicXmlFixture("multistaff_inst.musx", [](pugi::xml_document& source) {
        auto others = source.child("finale").child("others");
        auto staffUsed = others.append_child("instUsed");
        staffUsed.append_attribute("cmper").set_value(0);
        staffUsed.append_attribute("inci").set_value(int(others.select_nodes("instUsed[@cmper='0' and not(@part)]").size()) - 1);
        staffUsed.append_child("inst").text().set(4); // the upper staff of a two-staff instrument
    });
    EXPECT_NE(edited.find("<score-part "), std::string::npos);
    EXPECT_EQ(edited, unedited);
}

TEST(MusicXmlParts, RepeatedStaffIsReported)
{
    setupTestDataPaths();
    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = getInputPath() / "voiced_parts.musx";
    const auto input = formats::enigmaxml::detail::extractMusxInputData(context.inputFilePath, context);
    std::string xml(input.primaryBuffer.begin(), input.primaryBuffer.end());
    const auto othersEnd = xml.find("</others>");
    ASSERT_NE(othersEnd, std::string::npos);
    xml.insert(othersEnd, "<instUsed cmper=\"0\" inci=\"1\"><inst>1</inst></instUsed>");

    std::vector<Diagnostic> diagnostics;
    formats::musicxml::Options options;
    options.common.logCallback = [&](MessageSeverity severity, std::string_view message) { diagnostics.push_back({severity, std::string(message)}); };
    const auto result = formats::musicxml::EnigmaXmlToMusicXmlMultiOutputConverter{}.convert(
        std::as_bytes(std::span(xml)), [](std::string_view, std::span<const std::byte>) {}, options);
    EXPECT_FALSE(result.hasError());
    const auto isReport = [](const Diagnostic& diagnostic) { return diagnostic.message.find("Staff 1 appears 2 times") != std::string::npos; };
    ASSERT_EQ(std::count_if(diagnostics.begin(), diagnostics.end(), isReport), 1);
    EXPECT_EQ(std::find_if(diagnostics.begin(), diagnostics.end(), isReport)->severity, MessageSeverity::Info);
}
