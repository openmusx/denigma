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
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "denigma/classify/articulations.h"
#include "denigma/classify/noteheads.h"
#include "denigma/formats/musicxml.h"
#include "denigma/io/random_access_reader.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "formats/musicxml/musicxml.h"
#include "musicxml_test.h"
#include "musx/util/Fraction.h"
#include "mx/api/MarkDataChoice.h"
#include "mx/api/ScoreData.h"
#include "pugixml.hpp"
#include "test_playback_resources.h"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace denigma;
using namespace denigma::test::musicxml;

namespace {

struct ComparableNoteEvent
{
    size_t partIndex{};
    size_t measureIndex{};
    size_t staffIndex{};
    int voiceIndex{};
    musx::util::Fraction tickTimePosition;
    musx::util::Fraction durationTime;
    bool isRest{};
    bool isMeasureRest{};
    bool isChord{};
    bool isTieStart{};
    bool isTieStop{};
    mx::api::Step step{};
    int alter{};
    int octave{};

    bool operator==(const ComparableNoteEvent&) const = default;
};

struct ComparableStemEvent
{
    size_t partIndex{};
    size_t measureIndex{};
    size_t staffIndex{};
    musx::util::Fraction tickTimePosition;
    musx::util::Fraction durationTime;
    bool isChord{};
    mx::api::Step step{};
    int alter{};
    int octave{};
    mx::api::Stem stem{mx::api::Stem::unspecified};
};

struct ComparableCrossStaffEvent
{
    size_t partIndex{};
    size_t measureIndex{};
    size_t staffIndex{};
    int voiceIndex{};
    musx::util::Fraction tickTimePosition;
    musx::util::Fraction durationTime;
    bool isChord{};
    mx::api::Step step{};
    int alter{};
    int octave{};
    std::optional<int> crossStaffIndex;

    bool operator==(const ComparableCrossStaffEvent&) const = default;
};

struct ComparableGraceSlashEvent
{
    size_t partIndex{};
    size_t measureIndex{};
    size_t staffIndex{};
    int voiceIndex{};
    musx::util::Fraction tickTimePosition;
    mx::api::Step step{};
    int alter{};
    int octave{};
    mx::api::Bool graceSlash{mx::api::Bool::unspecified};

    bool operator==(const ComparableGraceSlashEvent&) const = default;
};

struct ComparableMnxCrossStaffEvent
{
    size_t measureIndex{};
    int sequenceStaff{};
    int noteStaff{};
    mx::api::Step step{};
    int alter{};
    int octave{};

    bool operator==(const ComparableMnxCrossStaffEvent&) const = default;
};

struct ComparableGraceGroup
{
    size_t partIndex{};
    size_t measureIndex{};
    size_t staffIndex{};
    int voiceIndex{};
    bool slashed{};
    std::vector<std::tuple<mx::api::Step, int, int>> pitches;

    bool operator==(const ComparableGraceGroup&) const = default;
};

struct ComparableTremoloEvent
{
    mx::api::MarkType type{};
    int marks{};
    mx::api::DurationName durationName{};
    int durationDots{};
    int timeModificationActualNotes{};
    int timeModificationNormalNotes{};

    bool operator==(const ComparableTremoloEvent&) const = default;
};

struct ComparableLaissezVibrerTie
{
    size_t partIndex{};
    size_t measureIndex{};
    mx::api::Step step{};
    int alter{};
    int octave{};
    mx::api::CurveOrientation orientation{mx::api::CurveOrientation::unspecified};

    bool operator==(const ComparableLaissezVibrerTie&) const = default;
};

mx::api::Step parseStep(const std::string& step)
{
    if (step == "A") {
        return mx::api::Step::a;
    }
    if (step == "B") {
        return mx::api::Step::b;
    }
    if (step == "C") {
        return mx::api::Step::c;
    }
    if (step == "D") {
        return mx::api::Step::d;
    }
    if (step == "E") {
        return mx::api::Step::e;
    }
    if (step == "F") {
        return mx::api::Step::f;
    }
    if (step == "G") {
        return mx::api::Step::g;
    }
    throw std::logic_error("Unexpected MNX pitch step.");
}

std::filesystem::path exportMnxFixture(const std::string& musxFile)
{
    std::filesystem::path inputPath;
    copyInputToOutput(musxFile, inputPath);

    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto outputPath = inputPath;
    outputPath.replace_extension(".mnx");
    EXPECT_TRUE(std::filesystem::exists(outputPath)) << "Missing MNX output " << pathString(outputPath);
    return outputPath;
}

std::filesystem::path exportMusxTestDataFixture(const std::string& fileName, const std::string& converterOption, const std::string& outputExtension)
{
    const auto sourcePath = std::filesystem::path(MUSX_TEST_DATA_PATH) / fileName;
    const auto inputPath = getOutputPath() / fileName;
    if (!std::filesystem::exists(sourcePath)) {
        ADD_FAILURE() << "Missing MUSX test fixture " << pathString(sourcePath);
        return {};
    }
    try {
        std::filesystem::copy_file(sourcePath, inputPath, std::filesystem::copy_options::overwrite_existing);
    } catch (const std::filesystem::filesystem_error& ex) {
        ADD_FAILURE() << "Unable to copy MUSX test fixture " << pathString(sourcePath) << ": " << ex.what();
        return {};
    }

    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), converterOption, "--force"};
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export " << fileName << " to " << converterOption; });

    auto outputPath = inputPath;
    outputPath.replace_extension(outputExtension);
    EXPECT_TRUE(std::filesystem::exists(outputPath)) << "Missing export " << pathString(outputPath);
    return outputPath;
}

std::vector<ComparableLaissezVibrerTie> createComparableMnxLaissezVibrerTies(const nlohmann::json& mnx)
{
    std::vector<ComparableLaissezVibrerTie> result;
    const auto& parts = mnx.at("parts");
    for (size_t partIndex = 0; partIndex < parts.size(); ++partIndex) {
        const auto& measures = parts.at(partIndex).at("measures");
        for (size_t measureIndex = 0; measureIndex < measures.size(); ++measureIndex) {
            for (const auto& sequence : measures.at(measureIndex).at("sequences")) {
                for (const auto& event : sequence.at("content")) {
                    if (!event.contains("notes")) {
                        continue;
                    }
                    for (const auto& note : event.at("notes")) {
                        if (!note.contains("ties")) {
                            continue;
                        }
                        for (const auto& tie : note.at("ties")) {
                            if (!tie.value("lv", false)) {
                                continue;
                            }
                            const auto& pitch = note.at("pitch");
                            const auto side = tie.value("side", std::string{});
                            result.emplace_back(ComparableLaissezVibrerTie{
                                partIndex,
                                measureIndex,
                                parseStep(pitch.at("step").get<std::string>()),
                                pitch.value("alter", 0),
                                pitch.at("octave").get<int>(),
                                side == "up"     ? mx::api::CurveOrientation::overhand
                                : side == "down" ? mx::api::CurveOrientation::underhand
                                                 : mx::api::CurveOrientation::unspecified,
                            });
                        }
                    }
                }
            }
        }
    }
    return result;
}

std::vector<ComparableLaissezVibrerTie> createComparableMusicXmlLaissezVibrerTies(const mx::api::ScoreData& score)
{
    std::vector<ComparableLaissezVibrerTie> result;
    for (size_t partIndex = 0; partIndex < score.parts.size(); ++partIndex) {
        const auto& part = score.parts.at(partIndex);
        for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
            for (const auto& staff : part.measures.at(measureIndex).staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    static_cast<void>(voiceIndex);
                    for (const auto& note : voice.notes) {
                        if (!note.tieLetRing || note.isRest) {
                            continue;
                        }
                        result.emplace_back(ComparableLaissezVibrerTie{
                            partIndex,
                            measureIndex,
                            note.pitchData.step,
                            note.pitchData.alter,
                            note.pitchData.octave,
                            note.tieLetRing->curveOrientation,
                        });
                    }
                }
            }
        }
    }
    return result;
}

std::vector<ComparableTremoloEvent> createComparableTremoloEvents(const mx::api::ScoreData& score)
{
    std::vector<ComparableTremoloEvent> result;
    for (const auto& part : score.parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    (void)voiceIndex;
                    for (const auto& note : voice.notes) {
                        for (const auto& mark : note.noteAttachmentData.marks) {
                            if (mark.markType != mx::api::MarkType::tremoloStart && mark.markType != mx::api::MarkType::tremoloStop) {
                                continue;
                            }
                            result.emplace_back(ComparableTremoloEvent{
                                .type = mark.markType,
                                .marks = mark.choice.tremolo().tremoloMarks.value_or(0),
                                .durationName = note.durationData.durationName,
                                .durationDots = note.durationData.durationDots,
                                .timeModificationActualNotes = note.durationData.timeModificationActualNotes,
                                .timeModificationNormalNotes = note.durationData.timeModificationNormalNotes,
                            });
                        }
                    }
                }
            }
        }
    }
    return result;
}

std::vector<ComparableNoteEvent> createComparableNoteEvents(const mx::api::ScoreData& score)
{
    std::vector<ComparableNoteEvent> result;
    if (score.ticksPerQuarter <= 0) {
        throw std::logic_error("MusicXML test score has invalid ticksPerQuarter.");
    }
    for (size_t partIndex = 0; partIndex < score.parts.size(); ++partIndex) {
        const auto& part = score.parts.at(partIndex);
        for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
            const auto& measure = part.measures.at(measureIndex);
            for (size_t staffIndex = 0; staffIndex < measure.staves.size(); ++staffIndex) {
                const auto& staff = measure.staves.at(staffIndex);
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        result.push_back({
                            partIndex,
                            measureIndex,
                            staffIndex,
                            voiceIndex,
                            musx::util::Fraction(note.tickTimePosition, score.ticksPerQuarter),
                            musx::util::Fraction(note.durationData.durationTimeTicks, score.ticksPerQuarter),
                            note.isRest,
                            note.isMeasureRest,
                            note.isChord,
                            note.isTieStart,
                            note.isTieStop,
                            note.isRest ? mx::api::Step::unspecified : note.pitchData.step,
                            note.isRest ? 0 : note.pitchData.alter,
                            note.isRest ? 0 : note.pitchData.octave,
                        });
                    }
                }
            }
        }
    }
    std::sort(result.begin(), result.end(), [](const ComparableNoteEvent& lhs, const ComparableNoteEvent& rhs) {
        if (lhs.partIndex != rhs.partIndex) {
            return lhs.partIndex < rhs.partIndex;
        }
        if (lhs.measureIndex != rhs.measureIndex) {
            return lhs.measureIndex < rhs.measureIndex;
        }
        if (lhs.staffIndex != rhs.staffIndex) {
            return lhs.staffIndex < rhs.staffIndex;
        }
        if (lhs.voiceIndex != rhs.voiceIndex) {
            return lhs.voiceIndex < rhs.voiceIndex;
        }
        if (lhs.tickTimePosition != rhs.tickTimePosition) {
            return lhs.tickTimePosition < rhs.tickTimePosition;
        }
        if (lhs.durationTime != rhs.durationTime) {
            return lhs.durationTime < rhs.durationTime;
        }
        if (lhs.isRest != rhs.isRest) {
            return lhs.isRest < rhs.isRest;
        }
        if (lhs.isMeasureRest != rhs.isMeasureRest) {
            return lhs.isMeasureRest < rhs.isMeasureRest;
        }
        if (lhs.isChord != rhs.isChord) {
            return lhs.isChord < rhs.isChord;
        }
        if (lhs.isTieStart != rhs.isTieStart) {
            return lhs.isTieStart < rhs.isTieStart;
        }
        if (lhs.isTieStop != rhs.isTieStop) {
            return lhs.isTieStop < rhs.isTieStop;
        }
        if (lhs.step != rhs.step) {
            return lhs.step < rhs.step;
        }
        if (lhs.alter != rhs.alter) {
            return lhs.alter < rhs.alter;
        }
        return lhs.octave < rhs.octave;
    });
    return result;
}

std::vector<ComparableStemEvent> createComparableStemEvents(const mx::api::ScoreData& score)
{
    std::vector<ComparableStemEvent> result;
    if (score.ticksPerQuarter <= 0) {
        throw std::logic_error("MusicXML test score has invalid ticksPerQuarter.");
    }
    for (size_t partIndex = 0; partIndex < score.parts.size(); ++partIndex) {
        const auto& part = score.parts.at(partIndex);
        for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
            const auto& measure = part.measures.at(measureIndex);
            for (size_t staffIndex = 0; staffIndex < measure.staves.size(); ++staffIndex) {
                const auto& staff = measure.staves.at(staffIndex);
                for (const auto& voicePair : staff.voices) {
                    const auto& voice = voicePair.second;
                    for (const auto& note : voice.notes) {
                        if (note.isRest || note.stem == mx::api::Stem::unspecified) {
                            continue;
                        }
                        result.push_back({
                            partIndex,
                            measureIndex,
                            staffIndex,
                            musx::util::Fraction(note.tickTimePosition, score.ticksPerQuarter),
                            musx::util::Fraction(note.durationData.durationTimeTicks, score.ticksPerQuarter),
                            note.isChord,
                            note.pitchData.step,
                            note.pitchData.alter,
                            note.pitchData.octave,
                            note.stem,
                        });
                    }
                }
            }
        }
    }
    return result;
}

std::vector<ComparableMnxCrossStaffEvent> createComparableMnxCrossStaffEvents(const nlohmann::json& mnx)
{
    std::vector<ComparableMnxCrossStaffEvent> result;
    if (!mnx.contains("parts") || mnx["parts"].empty()) {
        return result;
    }
    const auto& measures = mnx["parts"][0]["measures"];
    for (size_t measureIndex = 0; measureIndex < measures.size(); ++measureIndex) {
        const auto& measure = measures.at(measureIndex);
        if (!measure.contains("sequences")) {
            continue;
        }
        for (const auto& sequence : measure["sequences"]) {
            if (!sequence.contains("staff") || !sequence.contains("content")) {
                continue;
            }
            const int sequenceStaff = sequence["staff"];
            for (const auto& item : sequence["content"]) {
                if (!item.contains("notes")) {
                    continue;
                }
                for (const auto& note : item["notes"]) {
                    if (!note.contains("staff")) {
                        continue;
                    }
                    const auto& pitch = note["pitch"];
                    result.push_back({
                        measureIndex,
                        sequenceStaff,
                        note["staff"],
                        parseStep(pitch["step"]),
                        pitch.value("alter", 0),
                        pitch["octave"],
                    });
                }
            }
        }
    }
    std::sort(result.begin(), result.end(), [](const ComparableMnxCrossStaffEvent& lhs, const ComparableMnxCrossStaffEvent& rhs) {
        if (lhs.measureIndex != rhs.measureIndex) {
            return lhs.measureIndex < rhs.measureIndex;
        }
        if (lhs.sequenceStaff != rhs.sequenceStaff) {
            return lhs.sequenceStaff < rhs.sequenceStaff;
        }
        if (lhs.noteStaff != rhs.noteStaff) {
            return lhs.noteStaff < rhs.noteStaff;
        }
        if (lhs.step != rhs.step) {
            return lhs.step < rhs.step;
        }
        if (lhs.alter != rhs.alter) {
            return lhs.alter < rhs.alter;
        }
        return lhs.octave < rhs.octave;
    });
    return result;
}

std::vector<ComparableMnxCrossStaffEvent> createComparableMusicXmlCrossStaffEvents(const std::filesystem::path& path)
{
    pugi::xml_document document;
    const auto loadResult = document.load_file(path.c_str());
    if (!loadResult) {
        throw std::logic_error("Unable to load MusicXML output for cross-staff comparison.");
    }

    std::vector<ComparableMnxCrossStaffEvent> result;
    const auto part = document.child("score-partwise").child("part");
    size_t measureIndex = 0;
    for (auto measure = part.child("measure"); measure; measure = measure.next_sibling("measure"), ++measureIndex) {
        std::vector<pugi::xml_node> eventNotes;
        const auto flushEvent = [&]() {
            if (eventNotes.empty()) {
                return;
            }
            std::vector<std::pair<int, int>> noteStaffCounts;
            for (const auto& note : eventNotes) {
                const auto pitch = note.child("pitch");
                if (!pitch) {
                    continue;
                }
                const int staffNumber = note.child("staff").text().as_int();
                const auto countIt = std::find_if(
                    noteStaffCounts.begin(), noteStaffCounts.end(), [staffNumber](const auto& pair) { return pair.first == staffNumber; });
                if (countIt == noteStaffCounts.end()) {
                    noteStaffCounts.emplace_back(staffNumber, 1);
                } else {
                    ++countIt->second;
                }
            }
            if (noteStaffCounts.size() <= 1) {
                eventNotes.clear();
                return;
            }
            const auto homeStaffIt = std::max_element(noteStaffCounts.begin(), noteStaffCounts.end(), [](const auto& lhs, const auto& rhs) {
                if (lhs.second != rhs.second) {
                    return lhs.second < rhs.second;
                }
                return lhs.first > rhs.first;
            });
            const int homeStaff = homeStaffIt->first;
            for (const auto& note : eventNotes) {
                const auto pitch = note.child("pitch");
                if (!pitch) {
                    continue;
                }
                const int noteStaff = note.child("staff").text().as_int();
                if (noteStaff == homeStaff) {
                    continue;
                }
                result.push_back({
                    measureIndex,
                    homeStaff,
                    noteStaff,
                    parseStep(pitch.child_value("step")),
                    pitch.child("alter").text().as_int(),
                    pitch.child("octave").text().as_int(),
                });
            }
            eventNotes.clear();
        };

        for (auto note = measure.child("note"); note; note = note.next_sibling("note")) {
            if (!note.child("pitch")) {
                flushEvent();
                continue;
            }
            if (!note.child("chord")) {
                flushEvent();
            }
            eventNotes.emplace_back(note);
        }
        flushEvent();
    }
    std::sort(result.begin(), result.end(), [](const ComparableMnxCrossStaffEvent& lhs, const ComparableMnxCrossStaffEvent& rhs) {
        if (lhs.measureIndex != rhs.measureIndex) {
            return lhs.measureIndex < rhs.measureIndex;
        }
        if (lhs.sequenceStaff != rhs.sequenceStaff) {
            return lhs.sequenceStaff < rhs.sequenceStaff;
        }
        if (lhs.noteStaff != rhs.noteStaff) {
            return lhs.noteStaff < rhs.noteStaff;
        }
        if (lhs.step != rhs.step) {
            return lhs.step < rhs.step;
        }
        if (lhs.alter != rhs.alter) {
            return lhs.alter < rhs.alter;
        }
        return lhs.octave < rhs.octave;
    });
    return result;
}

std::vector<ComparableGraceGroup> createComparableMnxGraceGroups(const nlohmann::json& mnx)
{
    std::vector<ComparableGraceGroup> result;
    if (!mnx.contains("parts") || mnx["parts"].empty()) {
        return result;
    }
    const auto& measures = mnx["parts"][0]["measures"];
    for (size_t measureIndex = 0; measureIndex < measures.size(); ++measureIndex) {
        const auto& measure = measures.at(measureIndex);
        if (!measure.contains("sequences")) {
            continue;
        }
        for (const auto& sequence : measure["sequences"]) {
            if (!sequence.contains("content")) {
                continue;
            }
            const size_t staffIndex = static_cast<size_t>(sequence.value("staff", 1) - 1);
            const int voiceIndex = 0;
            for (const auto& item : sequence["content"]) {
                if (item.value("type", "") != "grace") {
                    continue;
                }
                auto group = ComparableGraceGroup{0, measureIndex, staffIndex, voiceIndex, !item.contains("slash"), {}};
                for (const auto& event : item["content"]) {
                    if (!event.contains("notes")) {
                        continue;
                    }
                    for (const auto& note : event["notes"]) {
                        const auto& pitch = note["pitch"];
                        group.pitches.emplace_back(parseStep(pitch["step"]), pitch.value("alter", 0), pitch["octave"]);
                    }
                }
                result.emplace_back(std::move(group));
            }
        }
    }
    return result;
}

std::vector<ComparableGraceGroup> createComparableMusicXmlGraceGroups(const std::filesystem::path& path)
{
    pugi::xml_document document;
    const auto loadResult = document.load_file(path.c_str());
    if (!loadResult) {
        throw std::logic_error("Unable to load MusicXML output for grace comparison.");
    }

    std::vector<ComparableGraceGroup> result;
    const auto part = document.child("score-partwise").child("part");
    size_t measureIndex = 0;
    for (auto measure = part.child("measure"); measure; measure = measure.next_sibling("measure"), ++measureIndex) {
        std::optional<bool> previousSlashed;
        for (auto note = measure.child("note"); note; note = note.next_sibling("note")) {
            const auto grace = note.child("grace");
            if (!grace) {
                previousSlashed.reset();
                continue;
            }
            const auto pitch = note.child("pitch");
            if (!pitch) {
                previousSlashed.reset();
                continue;
            }
            const bool slashed = std::string_view(grace.attribute("slash").as_string()) == "yes";
            if (!previousSlashed || *previousSlashed != slashed) {
                const auto staffNode = note.child("staff");
                const int staffNumber = staffNode ? staffNode.text().as_int() : 1;
                result.push_back({0, measureIndex, static_cast<size_t>(staffNumber - 1), 0, slashed, {}});
            }
            result.back().pitches.emplace_back(
                parseStep(pitch.child_value("step")), pitch.child("alter").text().as_int(), pitch.child("octave").text().as_int());
            previousSlashed = slashed;
        }
    }
    return result;
}

void compareNoteEvents(const mx::api::ScoreData& actual, const mx::api::ScoreData& expected)
{
    const auto actualEvents = createComparableNoteEvents(actual);
    const auto expectedEvents = createComparableNoteEvents(expected);
    ASSERT_EQ(actualEvents.size(), expectedEvents.size()) << "note/rest event count";
    for (size_t eventIndex = 0; eventIndex < expectedEvents.size(); ++eventIndex) {
        EXPECT_EQ(actualEvents[eventIndex], expectedEvents[eventIndex]) << "note/rest event " << eventIndex;
    }
}

void compareStemEventsSetByExporter(const mx::api::ScoreData& actual, const mx::api::ScoreData& expected)
{
    const auto actualEvents = createComparableStemEvents(actual);
    auto expectedEvents = createComparableStemEvents(expected);
    ASSERT_FALSE(actualEvents.empty()) << "expected Denigma to export at least one explicit stem";
    for (const auto& actualEvent : actualEvents) {
        const auto expectedIt = std::find_if(expectedEvents.begin(), expectedEvents.end(), [&actualEvent](const ComparableStemEvent& expectedEvent) {
            return actualEvent.partIndex == expectedEvent.partIndex && actualEvent.measureIndex == expectedEvent.measureIndex
                   && actualEvent.staffIndex == expectedEvent.staffIndex && actualEvent.tickTimePosition == expectedEvent.tickTimePosition
                   && actualEvent.durationTime == expectedEvent.durationTime && actualEvent.isChord == expectedEvent.isChord
                   && actualEvent.step == expectedEvent.step && actualEvent.alter == expectedEvent.alter
                   && actualEvent.octave == expectedEvent.octave;
        });
        ASSERT_NE(expectedIt, expectedEvents.end()) << "missing reference note for exported stem";
        EXPECT_EQ(actualEvent.stem, expectedIt->stem);
        expectedEvents.erase(expectedIt);
    }
}

void compareCrossStaffEventsToMnx(const std::filesystem::path& musicXmlPath, const nlohmann::json& mnx)
{
    const auto musicXmlEvents = createComparableMusicXmlCrossStaffEvents(musicXmlPath);
    const auto mnxEvents = createComparableMnxCrossStaffEvents(mnx);
    ASSERT_EQ(musicXmlEvents.size(), mnxEvents.size()) << "cross-staff event count vs MNX";
    for (size_t eventIndex = 0; eventIndex < mnxEvents.size(); ++eventIndex) {
        EXPECT_EQ(musicXmlEvents[eventIndex], mnxEvents[eventIndex]) << "cross-staff event vs MNX " << eventIndex;
    }
}

void compareGraceGroupsToMnx(const std::filesystem::path& musicXmlPath, const nlohmann::json& mnx)
{
    const auto musicXmlGroups = createComparableMusicXmlGraceGroups(musicXmlPath);
    const auto mnxGroups = createComparableMnxGraceGroups(mnx);
    ASSERT_EQ(musicXmlGroups.size(), mnxGroups.size()) << "grace group count vs MNX";
    for (size_t groupIndex = 0; groupIndex < mnxGroups.size(); ++groupIndex) {
        EXPECT_EQ(musicXmlGroups[groupIndex], mnxGroups[groupIndex]) << "grace group vs MNX " << groupIndex;
    }
}

std::vector<ComparableNoteEvent> createComparableTieEvents(const mx::api::ScoreData& score)
{
    auto events = createComparableNoteEvents(score);
    events.erase(std::remove_if(events.begin(), events.end(), [](const ComparableNoteEvent& event) { return !event.isTieStart && !event.isTieStop; }),
        events.end());
    return events;
}

std::vector<ComparableNoteEvent> createComparablePairedTieEvents(const mx::api::ScoreData& score)
{
    struct TieKey
    {
        size_t partIndex{};
        size_t staffIndex{};
        int voiceIndex{};
        mx::api::Step step{};
        int alter{};
        int octave{};

        bool operator==(const TieKey&) const = default;
    };

    const auto makeKey = [](const ComparableNoteEvent& event) {
        return TieKey{event.partIndex, event.staffIndex, event.voiceIndex, event.step, event.alter, event.octave};
    };

    const auto allTieEvents = createComparableTieEvents(score);
    std::vector<ComparableNoteEvent> result;
    std::vector<std::pair<TieKey, ComparableNoteEvent>> pendingStarts;
    for (const auto& event : allTieEvents) {
        if (event.isTieStop) {
            const auto key = makeKey(event);
            const auto startIt =
                std::find_if(pendingStarts.begin(), pendingStarts.end(), [&key](const auto& pendingStart) { return pendingStart.first == key; });
            if (startIt != pendingStarts.end()) {
                result.push_back(startIt->second);
                result.push_back(event);
                pendingStarts.erase(startIt);
            }
        }
        if (event.isTieStart) {
            pendingStarts.emplace_back(makeKey(event), event);
        }
    }
    return result;
}

void compareTieEvents(const mx::api::ScoreData& actual, const mx::api::ScoreData& expected)
{
    const auto actualEvents = createComparablePairedTieEvents(actual);
    const auto expectedEvents = createComparablePairedTieEvents(expected);
    ASSERT_EQ(actualEvents.size(), createComparableTieEvents(actual).size()) << "exported tie events should all be paired";
    ASSERT_EQ(actualEvents.size(), expectedEvents.size()) << "tie event count";
    for (size_t eventIndex = 0; eventIndex < expectedEvents.size(); ++eventIndex) {
        EXPECT_EQ(actualEvents[eventIndex], expectedEvents[eventIndex]) << "tie event " << eventIndex;
    }
}

void expectNotesUseStaffQualifiedVoiceNumbers(const mx::api::ScoreData& score)
{
    for (size_t partIndex = 0; partIndex < score.parts.size(); ++partIndex) {
        const auto& part = score.parts.at(partIndex);
        for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
            const auto& measure = part.measures.at(measureIndex);
            for (size_t staffIndex = 0; staffIndex < measure.staves.size(); ++staffIndex) {
                const auto& staff = measure.staves.at(staffIndex);
                const int firstVoiceIndex = denigma::formats::musicxml::detail::musicXmlVoiceNumber(staffIndex, 0, 1) - 1;
                const int nextStaffFirstVoiceIndex = denigma::formats::musicxml::detail::musicXmlVoiceNumber(staffIndex + 1, 0, 1) - 1;
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        (void)note;
                        EXPECT_GE(voiceIndex, firstVoiceIndex) << "part " << partIndex << " measure " << measureIndex << " staff " << staffIndex;
                        EXPECT_LT(voiceIndex, nextStaffFirstVoiceIndex)
                            << "part " << partIndex << " measure " << measureIndex << " staff " << staffIndex;
                    }
                }
            }
        }
    }
}

std::vector<const mx::api::NoteData*> measureRestsInBar(const mx::api::ScoreData& score, size_t barNumber)
{
    constexpr size_t firstBarNumber = 1;
    std::vector<const mx::api::NoteData*> result;
    if (score.parts.empty()) {
        ADD_FAILURE() << "score has no parts";
        return result;
    }
    const auto& measures = score.parts.front().measures;
    if (measures.size() < barNumber) {
        ADD_FAILURE() << "score has " << measures.size() << " measures, expected at least " << barNumber;
        return result;
    }
    const auto& measure = measures.at(barNumber - firstBarNumber);
    for (const auto& staff : measure.staves) {
        for (const auto& [voiceIndex, voice] : staff.voices) {
            (void)voiceIndex;
            for (const auto& note : voice.notes) {
                if (note.isMeasureRest) {
                    result.emplace_back(&note);
                }
            }
        }
    }
    return result;
}

void expectMeasureRestPosition(const mx::api::NoteData& note, std::optional<std::pair<mx::api::Step, int>> expectedPosition)
{
    EXPECT_EQ(note.isDisplayStepOctaveSpecified, expectedPosition.has_value());
    if (expectedPosition) {
        EXPECT_EQ(note.pitchData.step, expectedPosition->first);
        EXPECT_EQ(note.pitchData.octave, expectedPosition->second);
    }
}

std::vector<std::pair<mx::api::Step, int>> positionedRestDisplayPitches(const mx::api::ScoreData& score)
{
    std::vector<std::pair<mx::api::Step, int>> result;
    for (const auto& part : score.parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    (void)voiceIndex;
                    for (const auto& note : voice.notes) {
                        if (note.isRest && note.isDisplayStepOctaveSpecified) {
                            result.emplace_back(note.pitchData.step, note.pitchData.octave);
                        }
                    }
                }
            }
        }
    }
    return result;
}

// One note of an artificial-harmonic chord, with the <harmonic> detail Denigma should attach to it.
struct ExpectedHarmonicNote
{
    mx::api::Step step;
    int alter;
    int octave;
    mx::api::Notehead notehead;
    mx::api::Bool noteheadFilled;
    mx::api::HarmonicPitch harmonicPitch;
};

// Checks the first measure's pitched notes against expectedNotes, requiring each to carry exactly one
// artificial <harmonic> mark naming the pitch that note's own notehead states. Rests are skipped, so
// expectedNotes lists only the harmonic chords' notes even when rests separate the chords.
void expectArtificialHarmonicNotes(const mx::api::ScoreData& score, const std::vector<ExpectedHarmonicNote>& expectedNotes)
{
    ASSERT_FALSE(score.parts.empty());
    ASSERT_FALSE(score.parts.front().measures.empty());
    const auto& measure = score.parts.front().measures.front();
    ASSERT_FALSE(measure.staves.empty());
    ASSERT_FALSE(measure.staves.front().voices.empty());

    std::vector<const mx::api::NoteData*> pitchedNotes;
    for (const auto& note : measure.staves.front().voices.begin()->second.notes) {
        if (!note.isRest) {
            pitchedNotes.push_back(&note);
        }
    }

    ASSERT_EQ(pitchedNotes.size(), expectedNotes.size());
    for (size_t noteIndex = 0; noteIndex < expectedNotes.size(); ++noteIndex) {
        const auto& expected = expectedNotes[noteIndex];
        const auto& note = *pitchedNotes[noteIndex];
        EXPECT_EQ(note.pitchData.step, expected.step) << "note " << noteIndex;
        EXPECT_EQ(note.pitchData.alter, expected.alter) << "note " << noteIndex;
        EXPECT_EQ(note.pitchData.octave, expected.octave) << "note " << noteIndex;
        EXPECT_EQ(note.notehead, expected.notehead) << "note " << noteIndex;
        EXPECT_EQ(note.noteheadFilled, expected.noteheadFilled) << "note " << noteIndex;
        const auto& marks = note.noteAttachmentData.marks;
        const auto isHarmonicMark = [](const auto& mark) { return mark.markType == mx::api::MarkType::harmonic; };
        ASSERT_EQ(std::count_if(marks.begin(), marks.end(), isHarmonicMark), 1) << "note " << noteIndex;
        const auto harmonicMark = std::find_if(marks.begin(), marks.end(), isHarmonicMark);
        ASSERT_TRUE(harmonicMark->choice.isHarmonic()) << "note " << noteIndex;
        const auto expectedHarmonic = mx::api::HarmonicMarkData{mx::api::HarmonicKind::artificial, expected.harmonicPitch};
        EXPECT_EQ(harmonicMark->choice.harmonic(), expectedHarmonic) << "note " << noteIndex;
    }
}

} // namespace

TEST(MusicXmlNotes, ChangingTimeSignaturesNotesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("timesigs_changing.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/timesigs_changing-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    compareNoteEvents(*actualScore, *expectedScore);
}

TEST(MusicXmlNotes, WholeRestPositionsMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("whole_rests.musx", true);
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/whole_rests-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    const std::vector<std::pair<mx::api::Step, int>> expectedPositions{
        {mx::api::Step::f, 5},
        {mx::api::Step::d, 5},
        {mx::api::Step::b, 4},
        {mx::api::Step::g, 4},
        {mx::api::Step::e, 4},
        {mx::api::Step::c, 4},
        {mx::api::Step::g, 4},
    };
    EXPECT_EQ(positionedRestDisplayPitches(*expectedScore), expectedPositions);
    EXPECT_EQ(positionedRestDisplayPitches(*actualScore), expectedPositions);
}

TEST(MusicXmlNotes, WholeRestPositionsUseSmuflConventionByDefault)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("whole_rests.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    const std::vector<std::pair<mx::api::Step, int>> expectedPositions{
        {mx::api::Step::a, 5},
        {mx::api::Step::f, 5},
        {mx::api::Step::d, 5},
        {mx::api::Step::b, 4},
        {mx::api::Step::g, 4},
        {mx::api::Step::e, 4},
        {mx::api::Step::b, 4},
    };
    EXPECT_EQ(positionedRestDisplayPitches(*actualScore), expectedPositions);
}

TEST(MusicXmlNotes, LegacyZeroNoteFixedRestExportsDisplayPosition)
{
    setupTestDataPaths();

    const auto sourcePath = std::filesystem::path(MUSX_TEST_DATA_PATH) / "zero_tuplet.enigmaxml";
    pugi::xml_document document;
    ASSERT_TRUE(document.load_file(sourcePath.c_str()));
    auto restEntry = document.select_node("//*[local-name()='entry' and @entnum='5']").node();
    ASSERT_TRUE(restEntry);
    ASSERT_TRUE(restEntry.remove_child("floatRest"));

    const auto fixedRestPath = getOutputPath() / "zero_tuplet-fixed-rest.enigmaxml";
    ASSERT_TRUE(document.save_file(fixedRestPath.c_str()));

    ArgList args = {DENIGMA_NAME, "export", pathString(fixedRestPath), "--force"};
    EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0);
    auto fixedRestMusxPath = fixedRestPath;
    fixedRestMusxPath.replace_extension(".musx");
    ASSERT_TRUE(std::filesystem::exists(fixedRestMusxPath));

    const auto floatingScore = createScoreDataFromMusxPath(std::filesystem::path(MUSX_TEST_DATA_PATH) / "zero_tuplet.musx");
    const auto fixedScore = createScoreDataFromMusxPath(fixedRestMusxPath);
    ASSERT_TRUE(floatingScore);
    ASSERT_TRUE(fixedScore);

    EXPECT_TRUE(positionedRestDisplayPitches(*floatingScore).empty());
    const std::vector<std::pair<mx::api::Step, int>> expectedPositions{
        {mx::api::Step::b, 4},
    };
    EXPECT_EQ(positionedRestDisplayPitches(*fixedScore), expectedPositions);
}

TEST(MusicXmlNotes, ArtificialHarmonicsExportSmoke)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("harmonics_artificial.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/harmonics_artificial-ref.musicxml");
    ASSERT_TRUE(expectedScore);

    // Notated pitches, durations, and chord structure should match Finale's own reference export exactly.
    compareNoteEvents(*actualScore, *expectedScore);

    // Both notes of each pair should carry a <harmonic> technical mark naming the pitch that note's own
    // notehead states: base pitch on the stopped note, touching pitch on the diamond note. Finale's own
    // MusicXML export (the reference file) emits no <harmonic> at all -- it relies on notehead shape and
    // interval alone -- but Denigma's classifier identifies the pattern, so Denigma adds the marks as a
    // semantic enrichment beyond what Finale itself exports.
    // The touched notes are hollow diamonds on quarter notes, so they must override MusicXML's
    // duration-based fill default. Finale's reference export writes the same filled="no".
    using mx::api::Bool;
    using mx::api::HarmonicPitch;
    using mx::api::Notehead;
    using mx::api::Step;
    const std::vector<ExpectedHarmonicNote> expectedNotes = {
        {Step::e, -1, 3, Notehead::normal, Bool::unspecified, HarmonicPitch::basePitch},      // stopped (major third touch)
        {Step::g, 0, 3, Notehead::diamond, Bool::no, HarmonicPitch::touchingPitch},           // touched
        {Step::b, 0, 3, Notehead::normal, Bool::unspecified, HarmonicPitch::basePitch},       // stopped (fourth touch)
        {Step::e, 0, 4, Notehead::diamond, Bool::no, HarmonicPitch::touchingPitch},           // touched
        {Step::f, 0, 3, Notehead::normal, Bool::unspecified, HarmonicPitch::basePitch},       // stopped (fifth touch)
        {Step::c, 0, 4, Notehead::diamond, Bool::no, HarmonicPitch::touchingPitch},           // touched
    };

    expectArtificialHarmonicNotes(*actualScore, expectedNotes);
}

TEST(MusicXmlNotes, NoteheadParenthesesFromEnclosingArticulations)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("notehead_enclosures.enigmaxml");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score);

    // The fixture's cases occupy entries 60 to 102 and 190; see test_articulations.cpp. The hidden enclosure (entry 93)
    // is not written, and the brackets (entry 70) and the rest cases (entries 94 to 102 and 190) are written as levels; see
    // LevelFromEnclosingArticulations.
    const std::set<std::string> expectedIds = {
        "ev60n1", // legacy Maestro parentheses
        "ev61n1", // closing delimiter at the vertical tolerance from the opening
        "ev63n1", // at the bottom of the note's window
        "ev65n1", // just under the top of the note's window
        "ev74n1", // lower note of a chord with a second
        "ev74n2", // upper note of a chord with a second
        "ev75n1", // SMuFL notehead parentheses
        "ev76n1", // SMuFL accidental parentheses
        "ev78n1", // closing delimiter assigned first
        "ev79n1", // grace note
        "ev80n1", // closing delimiter right of a grace-size notehead's center
        "ev82n1", // lower note of a chord with a second, closer to the handle than the upper note
        "ev83n1", // delimiters centered on the notehead and offset
        "ev85n1", // centered delimiters on a second drawn left of the primary notehead column
        "ev87n1", // closing delimiter right of a whole notehead's center
        "ev89n1", // closing delimiter right of a double whole notehead's center
        "ev91n1", // manually positioned delimiters on a second drawn left of the primary notehead column
    };
    std::set<std::string> actualIds;
    for (const auto& part : score->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceNumber, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        if (note.noteheadParentheses == mx::api::Bool::yes) {
                            ASSERT_TRUE(note.id);
                            actualIds.insert(note.id->value());
                        }
                    }
                }
            }
        }
    }
    EXPECT_EQ(actualIds, expectedIds);
}

TEST(MusicXmlNotes, LevelFromEnclosingArticulations)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("notehead_enclosures.enigmaxml");
    const auto score = loadScoreData(outputPath);
    ASSERT_TRUE(score);

    // Brackets around a note, and any enclosure around a rest, are written as <level>, which keeps brackets as
    // brackets. Parentheses around a note stay notehead parentheses. One end of an enclosure around several entries is
    // a level that starts or stops on the entry's first note.
    enum class Kind {
        Parentheses,
        Brackets
    };
    const std::map<std::string, Kind> expectedLevels = {
        {"ev70n1", Kind::Brackets},   // brackets around a note
        {"ev94", Kind::Parentheses},  // parentheses around a floating rest
        {"ev95", Kind::Parentheses},  // parentheses around a positioned rest
        {"ev96", Kind::Brackets},     // brackets around a rest
        {"ev97", Kind::Parentheses},  // at the bottom of the rest's window
        {"ev99", Kind::Parentheses},  // just under the top of the rest's window
        {"ev102", Kind::Parentheses}, // delimiters centered on the rest and offset
        {"ev190", Kind::Parentheses}, // parentheses around a full-measure rest
        {"ev69n1", Kind::Parentheses}, // lone opening delimiter
        {"ev72n1", Kind::Parentheses}, // visible opening delimiter whose closing delimiter is hidden
    };
    const std::set<std::string> spanningStarts = {"ev69n1", "ev72n1"};
    std::map<std::string, Kind> actualLevels;
    for (const auto& part : score->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceNumber, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        if (!note.level) {
                            continue;
                        }
                        ASSERT_TRUE(note.id);
                        EXPECT_EQ(note.noteheadParentheses, mx::api::Bool::unspecified) << note.id->value();
                        EXPECT_TRUE(note.level->text.empty()) << note.id->value();
                        const bool parentheses = note.level->parentheses == mx::api::Bool::yes;
                        const bool brackets = note.level->bracket == mx::api::Bool::yes;
                        EXPECT_NE(parentheses, brackets) << note.id->value();
                        const bool isSpanningStart = spanningStarts.contains(note.id->value());
                        EXPECT_TRUE(brackets || note.isRest || isSpanningStart) << note.id->value();
                        EXPECT_EQ(note.level->type, isSpanningStart ? mx::api::LevelType::start : mx::api::LevelType::unspecified)
                            << note.id->value();
                        actualLevels.emplace(note.id->value(), brackets ? Kind::Brackets : Kind::Parentheses);
                    }
                }
            }
        }
    }
    EXPECT_EQ(actualLevels, expectedLevels);
}

TEST(MusicXmlNotes, ArtificialHarmonicsWithWrittenSoundingPitch)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("harmonics_sounding.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/harmonics_sounding-ref.musicxml");
    ASSERT_TRUE(expectedScore);

    // Notated pitches, durations, and chord structure should match Finale's own reference export exactly.
    compareNoteEvents(*actualScore, *expectedScore);

    // Both chords write the theoretical sounding pitch as an explicit third note, so all three notes
    // carry a mark: G4 stopped under a C5 diamond sounds G6 (fourth touch, two octaves up), and G4
    // stopped under a D5 diamond sounds D6 (fifth touch, an octave and a fifth up). Finale writes the
    // sounding note cue-sized; Denigma cannot yet express that (see the symbol-size entry in
    // mx-api-gaps.md), which is why only its pitch and harmonic detail are asserted here.
    using mx::api::Bool;
    using mx::api::HarmonicPitch;
    using mx::api::Notehead;
    using mx::api::Step;
    const std::vector<ExpectedHarmonicNote> expectedNotes = {
        {Step::g, 0, 4, Notehead::normal, Bool::unspecified, HarmonicPitch::basePitch},       // stopped (fourth touch)
        {Step::c, 0, 5, Notehead::diamond, Bool::no, HarmonicPitch::touchingPitch},           // touched
        {Step::g, 0, 6, Notehead::normal, Bool::unspecified, HarmonicPitch::soundingPitch},   // written sounding pitch
        {Step::g, 0, 4, Notehead::normal, Bool::unspecified, HarmonicPitch::basePitch},       // stopped (fifth touch)
        {Step::d, 0, 5, Notehead::diamond, Bool::no, HarmonicPitch::touchingPitch},           // touched
        {Step::d, 0, 6, Notehead::normal, Bool::unspecified, HarmonicPitch::soundingPitch},   // written sounding pitch
    };

    expectArtificialHarmonicNotes(*actualScore, expectedNotes);
}

TEST(MusicXmlNotes, LargeOrchestraTiesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("large_orchestra.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/large_orchestra-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    compareTieEvents(*actualScore, *expectedScore);
}

TEST(MusicXmlNotes, TieTargetTypesExportSmoke)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("tie_target_types.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    const auto findBarlineIndex = [](const mx::api::MeasureData& measure, mx::api::HorizontalAlignment location) -> std::optional<size_t> {
        for (size_t barlineIndex = 0; barlineIndex < measure.barlines.size(); ++barlineIndex) {
            if (measure.barlines.at(barlineIndex).location == location) {
                return barlineIndex;
            }
        }
        return std::nullopt;
    };

    ASSERT_FALSE(actualScore->parts.empty());
    const auto& measures = actualScore->parts.front().measures;
    ASSERT_GE(measures.size(), 4u);

    const auto& firstEndingMeasure = measures.at(2);
    const auto firstEndingStartIndex = findBarlineIndex(firstEndingMeasure, mx::api::HorizontalAlignment::left);
    const auto firstEndingStopIndex = findBarlineIndex(firstEndingMeasure, mx::api::HorizontalAlignment::right);
    ASSERT_TRUE(firstEndingStartIndex);
    ASSERT_TRUE(firstEndingStopIndex);
    EXPECT_LT(*firstEndingStartIndex, *firstEndingStopIndex);
    EXPECT_EQ(firstEndingMeasure.barlines.at(*firstEndingStartIndex).barlineType, mx::api::BarlineType::unspecified);
    ASSERT_TRUE(firstEndingMeasure.barlines.at(*firstEndingStartIndex).ending);
    EXPECT_EQ(firstEndingMeasure.barlines.at(*firstEndingStartIndex).ending->type, mx::api::EndingType::start);
    EXPECT_EQ(firstEndingMeasure.barlines.at(*firstEndingStartIndex).ending->numbers, (std::vector<int>{1}));
    // The document has no custom ending text, but its "Add Period" repeat option makes Finale draw
    // the label as "1.", which differs from the number and therefore travels as the ending's text.
    EXPECT_EQ(firstEndingMeasure.barlines.at(*firstEndingStartIndex).ending->text, "1.");
    EXPECT_EQ(firstEndingMeasure.barlines.at(*firstEndingStopIndex).barlineType, mx::api::BarlineType::lightHeavy);
    ASSERT_TRUE(firstEndingMeasure.barlines.at(*firstEndingStopIndex).ending);
    EXPECT_EQ(firstEndingMeasure.barlines.at(*firstEndingStopIndex).ending->type, mx::api::EndingType::stop);
    EXPECT_EQ(firstEndingMeasure.barlines.at(*firstEndingStopIndex).ending->numbers, (std::vector<int>{1}));

    const auto& secondEndingMeasure = measures.at(3);
    const auto secondEndingStartIndex = findBarlineIndex(secondEndingMeasure, mx::api::HorizontalAlignment::left);
    const auto secondEndingStopIndex = findBarlineIndex(secondEndingMeasure, mx::api::HorizontalAlignment::right);
    ASSERT_TRUE(secondEndingStartIndex);
    ASSERT_TRUE(secondEndingStopIndex);
    EXPECT_LT(*secondEndingStartIndex, *secondEndingStopIndex);
    EXPECT_EQ(secondEndingMeasure.barlines.at(*secondEndingStartIndex).barlineType, mx::api::BarlineType::unspecified);
    ASSERT_TRUE(secondEndingMeasure.barlines.at(*secondEndingStartIndex).ending);
    EXPECT_EQ(secondEndingMeasure.barlines.at(*secondEndingStartIndex).ending->type, mx::api::EndingType::start);
    EXPECT_EQ(secondEndingMeasure.barlines.at(*secondEndingStartIndex).ending->numbers, (std::vector<int>{2}));
    EXPECT_EQ(secondEndingMeasure.barlines.at(*secondEndingStopIndex).barlineType, mx::api::BarlineType::unspecified);
    ASSERT_TRUE(secondEndingMeasure.barlines.at(*secondEndingStopIndex).ending);
    EXPECT_EQ(secondEndingMeasure.barlines.at(*secondEndingStopIndex).ending->type, mx::api::EndingType::discontinue);
    EXPECT_EQ(secondEndingMeasure.barlines.at(*secondEndingStopIndex).ending->numbers, (std::vector<int>{2}));
}

TEST(MusicXmlNotes, TieTargetTypesArpeggiatedTiesExportSmoke)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("tie_target_types.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    const auto tieEvents = createComparableTieEvents(*actualScore);
    const auto findTieEvent = [&](size_t measureIndex, mx::api::Step step, int octave, bool isTieStart) -> const ComparableNoteEvent* {
        for (const auto& event : tieEvents) {
            if (event.measureIndex == measureIndex && event.step == step && event.octave == octave && event.isTieStart == isTieStart
                && event.isTieStop == !isTieStart) {
                return &event;
            }
        }
        return nullptr;
    };

    // The E4/G4 chord tones in measure 3 (first ending) are separate single-note entries stacked
    // into a chord across layers, so Finale cannot connect them to measure 2 with an ordinary
    // entry-based tie. It uses arpeggiated-tie smart shapes instead. Measure indices below are
    // zero-based (measure "2" and "3" in the 1-based MusicXML output).
    constexpr size_t arpeggiatedTieStartMeasureIndex = 1;
    constexpr size_t firstEndingMeasureIndex = 2;

    EXPECT_TRUE(findTieEvent(arpeggiatedTieStartMeasureIndex, mx::api::Step::e, 4, true)) << "expected an E4 arpeggiated tie start in measure 2";
    EXPECT_TRUE(findTieEvent(arpeggiatedTieStartMeasureIndex, mx::api::Step::g, 4, true)) << "expected a G4 arpeggiated tie start in measure 2";
    EXPECT_TRUE(findTieEvent(firstEndingMeasureIndex, mx::api::Step::e, 4, false))
        << "expected an E4 arpeggiated tie stop in measure 3 (first ending)";
    EXPECT_TRUE(findTieEvent(firstEndingMeasureIndex, mx::api::Step::g, 4, false))
        << "expected a G4 arpeggiated tie stop in measure 3 (first ending)";
}

TEST(MusicXmlNotes, TiesIntoASecondEndingArePartialTies)
{
    setupTestDataPaths();

    const auto collectIncoming = [](const mx::api::MeasureData& measure) {
        std::vector<std::pair<mx::api::Step, int>> result;
        for (const auto& staff : measure.staves) {
            for (const auto& [voiceIndex, voice] : staff.voices) {
                static_cast<void>(voiceIndex);
                for (const auto& note : voice.notes) {
                    EXPECT_FALSE(note.outgoingPartialTie);
                    if (note.incomingPartialTie) {
                        EXPECT_FALSE(note.isTieStop);
                        result.emplace_back(note.pitchData.step, note.pitchData.octave);
                    }
                }
            }
        }
        std::sort(result.begin(), result.end());
        return result;
    };

    // Measure 4 is the second ending. Each of its notes is held from measure 2, before the first
    // ending, so Finale draws a tie into it from the left.
    const auto targetTypes = loadScoreData(exportMusicXmlFixture("tie_target_types.musx"));
    ASSERT_TRUE(targetTypes);
    const auto& targetMeasures = targetTypes->parts.at(0).measures;
    ASSERT_GE(targetMeasures.size(), 4u);
    for (size_t measureIndex = 0; measureIndex < targetMeasures.size(); ++measureIndex) {
        const auto incoming = collectIncoming(targetMeasures[measureIndex]);
        if (measureIndex == 3) {
            using Step = mx::api::Step;
            EXPECT_EQ(incoming, (std::vector<std::pair<Step, int>>{{Step::c, 5}, {Step::e, 4}, {Step::g, 4}}));
        } else {
            EXPECT_TRUE(incoming.empty()) << "measure " << measureIndex + 1;
        }
    }

    // The B4 that starts the second ending is held from before the first ending and tied on to measure 5.
    const auto continuation = loadScoreData(exportMusicXmlFixture("tie_continuation.musx"));
    ASSERT_TRUE(continuation);
    const auto& continuationMeasures = continuation->parts.at(0).measures;
    ASSERT_GE(continuationMeasures.size(), 4u);
    EXPECT_EQ(collectIncoming(continuationMeasures[3]), (std::vector<std::pair<mx::api::Step, int>>{{mx::api::Step::b, 4}}));
    const auto& secondEndingNote = continuationMeasures[3].staves.at(0).voices.begin()->second.notes.at(0);
    EXPECT_TRUE(secondEndingNote.isTieStart);
}

TEST(MusicXmlNotes, NonArpeggioMarksUseTopAndBottomEndpoints)
{
    const auto score = createScoreDataFromMusxPath(std::filesystem::path(MUSX_TEST_DATA_PATH) / "nonArpeggios.musx");
    ASSERT_TRUE(score);

    std::vector<mx::api::NonArpeggiatePlacement> placements;
    for (const auto& part : score->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    static_cast<void>(voiceIndex);
                    for (const auto& note : voice.notes) {
                        for (const auto& mark : note.noteAttachmentData.marks) {
                            if (mark.markType == mx::api::MarkType::nonArpeggiate) {
                                ASSERT_TRUE(mark.choice.isNonArpeggiate());
                                placements.emplace_back(mark.choice.nonArpeggiate().placement);
                            }
                        }
                    }
                }
            }
        }
    }

    ASSERT_FALSE(placements.empty());
    EXPECT_EQ(std::count(placements.begin(), placements.end(), mx::api::NonArpeggiatePlacement::top),
        std::count(placements.begin(), placements.end(), mx::api::NonArpeggiatePlacement::bottom));
}

TEST(MusicXmlNotes, ArrowsBesideAChordExportAsArpeggiosOrStrumArrows)
{
    setupTestDataPaths();
    const auto score = createScoreDataFromMusxPath(getInputPath() / "arrow_glyphs.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 1u);
    const auto& measures = score->parts.front().measures;
    ASSERT_EQ(measures.size(), 2u);

    // Each measure has four chords, and only the first has its arrow beside it: a wavy arrow in measure 1 and a
    // straight one in measure 2.
    const auto collectMarks = [](const mx::api::MeasureData& measure, mx::api::MarkType markType) {
        std::vector<mx::api::MarkData> marks;
        for (const auto& staff : measure.staves) {
            for (const auto& [voiceIndex, voice] : staff.voices) {
                static_cast<void>(voiceIndex);
                for (const auto& note : voice.notes) {
                    for (const auto& mark : note.noteAttachmentData.marks) {
                        if (mark.markType == markType) {
                            marks.push_back(mark);
                        }
                    }
                }
            }
        }
        return marks;
    };
    const auto rolled = collectMarks(measures[0], mx::api::MarkType::arpeggiateUp);
    EXPECT_EQ(rolled.size(), 4u) << "every note of the first chord in measure 1";
    EXPECT_TRUE(collectMarks(measures[0], mx::api::MarkType::arrow).empty());

    const auto arrows = collectMarks(measures[1], mx::api::MarkType::arrow);
    ASSERT_EQ(arrows.size(), 1u);
    EXPECT_EQ(arrows.front().name, "arrowOpenUp");
    EXPECT_EQ(arrows.front().positionData.placement, mx::api::Placement::unspecified);
    // arrowUpShort is a Finale optional glyph, which a reader could not look up by name.
    EXPECT_FALSE(arrows.front().choice.arrow().smufl);
    EXPECT_TRUE(collectMarks(measures[1], mx::api::MarkType::arpeggiateUp).empty());
}

TEST(MusicXmlNotes, StrumArrowsNameOnlyStandardSmuflGlyphs)
{
    setupTestDataPaths();
    const auto inputPath = getInputPath() / "arpeggio_arrows.enigmaxml";
    DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = inputPath;
    const auto inputData = formats::enigmaxml::detail::readEnigmaXmlInputData(inputPath, denigmaContext);
    const auto score = formats::musicxml::detail::createMusicXmlDocument(inputData, denigmaContext);
    std::set<std::optional<std::string>> smuflNames;
    for (const auto& part : score.parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    static_cast<void>(voiceIndex);
                    for (const auto& note : voice.notes) {
                        for (const auto& mark : note.noteAttachmentData.marks) {
                            if (mark.markType == mx::api::MarkType::arrow) {
                                smuflNames.insert(mark.choice.arrow().smufl);
                            }
                        }
                    }
                }
            }
        }
    }
    // The fixture's strum arrows include SMuFL's black up and open down arrows, its strum-direction glyphs, and
    // Finale's optional arrows.
    const std::set<std::optional<std::string>> expected = {std::nullopt, "arrowBlackUp", "arrowOpenDown", "guitarStrumDown", "guitarStrumUp"};
    EXPECT_EQ(smuflNames, expected);
}

TEST(MusicXmlNotes, UnrecognizedArticulationsExportAsWordsOrSymbols)
{
    setupTestDataPaths();
    const auto collectDirectionRuns = [](const mx::api::ScoreData& score) {
        std::vector<std::vector<mx::api::WordsChoice>> runs;
        for (const auto& part : score.parts) {
            for (const auto& measure : part.measures) {
                for (const auto& staff : measure.staves) {
                    for (const auto& direction : staff.directions) {
                        for (const auto& directionType : direction.directionTypes) {
                            if (directionType.isWordsRun()) {
                                runs.push_back(directionType.wordsRun());
                            }
                        }
                    }
                }
            }
        }
        return runs;
    };

    // The arrows that are neither arpeggios nor strum arrows are Finale optional glyphs, so each is the character in
    // its own font.
    const auto finaleScore = createScoreDataFromMusxPath(getInputPath() / "arrow_glyphs.musx");
    ASSERT_TRUE(finaleScore);
    const auto finaleRuns = collectDirectionRuns(*finaleScore);
    ASSERT_EQ(finaleRuns.size(), 6u);
    for (const auto& run : finaleRuns) {
        ASSERT_EQ(run.size(), 1u);
        ASSERT_TRUE(run.front().isWords());
        EXPECT_EQ(run.front().words().fontData.fontFamily.front(), "Engraver Text T");
    }

    // A standard SMuFL arrow right of its note is unrecognized too, and its glyph name makes it a symbol.
    const auto inputPath = getInputPath() / "arpeggio_arrows.enigmaxml";
    DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = inputPath;
    const auto inputData = formats::enigmaxml::detail::readEnigmaXmlInputData(inputPath, denigmaContext);
    const auto smuflScore = formats::musicxml::detail::createMusicXmlDocument(inputData, denigmaContext);
    const auto smuflRuns = collectDirectionRuns(smuflScore);
    const auto symbol = std::ranges::find_if(smuflRuns, [](const auto& run) { return run.size() == 1 && run.front().isSymbol(); });
    ASSERT_NE(symbol, smuflRuns.end());
    EXPECT_EQ(symbol->front().symbol().smufl, "arrowBlackUp");

    // Dropping unknown articulations leaves the unrecognized arrow out.
    denigmaContext.dropUnknownArticulations = true;
    const auto droppedSmuflScore = formats::musicxml::detail::createMusicXmlDocument(inputData, denigmaContext);
    const auto droppedRuns = collectDirectionRuns(droppedSmuflScore);
    EXPECT_EQ(std::ranges::find_if(droppedRuns,
                  [](const auto& run) { return run.size() == 1 && run.front().isSymbol() && run.front().symbol().smufl == "arrowBlackUp"; }),
        droppedRuns.end());
    EXPECT_LT(droppedRuns.size(), smuflRuns.size());
}

TEST(MusicXmlNotes, ArpeggioMarksCoverEveryNoteOfTheRolledChord)
{
    const auto score = createScoreDataFromMusxPath(std::filesystem::path(MUSX_TEST_DATA_PATH) / "arpeggios.musx");
    ASSERT_TRUE(score);

    size_t markCount = 0;
    size_t crossEntryMarkCount = 0;
    for (const auto& part : score->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    static_cast<void>(voiceIndex);
                    std::map<int, std::pair<size_t, size_t>> chordNoteAndMarkCounts;
                    for (const auto& note : voice.notes) {
                        auto& counts = chordNoteAndMarkCounts[note.tickTimePosition];
                        ++counts.first;
                        for (const auto& mark : note.noteAttachmentData.marks) {
                            if (!isMarkArpeggiate(mark.markType)) {
                                continue;
                            }
                            // The fixture rolls every chord with Finale's vertical arpeggio segment,
                            // which carries no arrowhead and so takes no direction.
                            EXPECT_EQ(mark.markType, mx::api::MarkType::arpeggiate);
                            ASSERT_TRUE(mark.choice.isArpeggiate());
                            const auto arpeggiateData = mark.choice.arpeggiate();
                            if (arpeggiateData.unbroken == mx::api::Bool::yes) {
                                EXPECT_TRUE(arpeggiateData.number.has_value()) << "an unbroken arpeggio needs a number to identify its other end";
                                ++crossEntryMarkCount;
                            } else {
                                EXPECT_FALSE(arpeggiateData.number.has_value());
                            }
                            ++counts.second;
                            ++markCount;
                        }
                    }
                    for (const auto& [tickTimePosition, counts] : chordNoteAndMarkCounts) {
                        if (counts.second != 0) {
                            EXPECT_EQ(counts.second, counts.first) << "every note of the chord at tick " << tickTimePosition << " should be rolled";
                        }
                    }
                }
            }
        }
    }

    EXPECT_GT(markCount, 0u);
    EXPECT_GT(crossEntryMarkCount, 0u) << "the fixture contains an arpeggio spanning two entries of one part";
}

TEST(MusicXmlNotes, CaesuraVariantsMapToMusicXml)
{
    using CaesuraType = classify::articulation::Caesura::Type;
    const auto convert = [](CaesuraType type) { return formats::musicxml::detail::enumConvert<mx::api::MarkType>(type); };

    EXPECT_EQ(convert(CaesuraType::Normal), mx::api::MarkType::caesura);
    EXPECT_EQ(convert(CaesuraType::Curved), mx::api::MarkType::caesuraCurved);
    EXPECT_EQ(convert(CaesuraType::Short), mx::api::MarkType::caesuraShort);
    EXPECT_EQ(convert(CaesuraType::Thick), mx::api::MarkType::caesuraThick);
    EXPECT_EQ(convert(CaesuraType::SingleStroke), mx::api::MarkType::caesuraSingle);
    EXPECT_EQ(convert(CaesuraType::Chant), mx::api::MarkType::caesura);
}

TEST(MusicXmlNotes, SlashedAndCircledNoteheadsMapToMusicXml)
{
    using Shape = classify::notehead::Shape;
    const auto convert = [](Shape shape) { return formats::musicxml::detail::enumConvert<mx::api::Notehead>(shape); };

    EXPECT_EQ(convert(Shape::Circled), mx::api::Notehead::circled);
    EXPECT_EQ(convert(Shape::LargeCircled), mx::api::Notehead::circled);
    EXPECT_EQ(convert(Shape::Round), mx::api::Notehead::other);
    EXPECT_EQ(convert(Shape::Slashed), mx::api::Notehead::slashed);
    EXPECT_EQ(convert(Shape::BackSlashed), mx::api::Notehead::backSlashed);
}

TEST(MusicXmlNotes, UnmappedTechniquesCarryTheirSmuflGlyph)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("techniques.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    std::vector<std::pair<std::string, std::optional<std::string>>> otherMarks;
    for (const auto& part : actualScore->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& voice : staff.voices) {
                    for (const auto& note : voice.second.notes) {
                        for (const auto& mark : note.noteAttachmentData.marks) {
                            if (mark.markType == mx::api::MarkType::otherArticulation || mark.markType == mx::api::MarkType::otherTechnical) {
                                otherMarks.emplace_back(mark.name, mark.choice.otherMark().smufl);
                            }
                        }
                    }
                }
            }
        }
    }

    // A technique with no MusicXML element of its own keeps its identity in the `smufl` attribute
    // and leaves the element text empty, rather than displaying the glyph name.
    const std::vector<std::pair<std::string, std::optional<std::string>>> expected = {
        {"", std::optional<std::string>{"brassMuteClosed"}},
    };
    EXPECT_EQ(otherMarks, expected);
}

TEST(MusicXmlNotes, PseudoLaissezVibrerTiesMatchMnxAfterMusicXmlRoundTrip)
{
    setupTestDataPaths();

    for (const std::string fixture : {"lvslurs.musx", "lvshapes.musx"}) {
        const auto musicXmlPath = exportMusxTestDataFixture(fixture, "--musicxml", ".musicxml");
        const auto mnxPath = exportMusxTestDataFixture(fixture, "--mnx", ".mnx");
        const auto musicXmlScore = loadScoreData(musicXmlPath);
        ASSERT_TRUE(musicXmlScore) << fixture;

        nlohmann::json mnx;
        openJson(mnxPath, mnx);
        EXPECT_EQ(createComparableMusicXmlLaissezVibrerTies(*musicXmlScore), createComparableMnxLaissezVibrerTies(mnx)) << fixture;
    }
}

TEST(MusicXmlNotes, VoicesStemsMatchFinaleWhereExported)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("voices.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto expectedScore = loadScoreData(getInputPath() / "musicxml/voices-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(expectedScore);

    compareStemEventsSetByExporter(*actualScore, *expectedScore);
}

TEST(MusicXmlNotes, SyntheticRestVoiceUsesLowestRealVoiceOnStaff)
{
    auto part = mx::api::PartData{};
    part.measures.resize(2);
    for (auto& measure : part.measures) {
        measure.staves.resize(2);
    }

    constexpr int layer4VoiceIndex = 6;
    part.measures[1].staves[0].voices[layer4VoiceIndex].notes.emplace_back(mx::api::NoteData{});
    EXPECT_EQ(formats::musicxml::detail::syntheticRestVoiceNumber(part, 0), layer4VoiceIndex + 1);

    constexpr size_t secondStaffIndex = 1;
    EXPECT_EQ(formats::musicxml::detail::syntheticRestVoiceNumber(part, secondStaffIndex),
        formats::musicxml::detail::musicXmlVoiceNumber(secondStaffIndex, 0, 1));
}

TEST(MusicXmlNotes, CrossStaffNotesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("cross_staffs.musx");
    const auto mnxPath = exportMnxFixture("cross_staffs.musx");
    nlohmann::json mnx;
    openJson(mnxPath, mnx);

    compareCrossStaffEventsToMnx(outputPath, mnx);
}

TEST(MusicXmlNotes, GraceSlashStatesMatchFinale)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("grace_beamed.musx");
    const auto mnxPath = exportMnxFixture("grace_beamed.musx");
    nlohmann::json mnx;
    openJson(mnxPath, mnx);

    compareGraceGroupsToMnx(outputPath, mnx);
}

TEST(MusicXmlNotes, VoicesKeyboardUsesStaffQualifiedVoiceNumbers)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("voices_keyboard.musx", true);
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    expectNotesUseStaffQualifiedVoiceNumbers(*actualScore);

    constexpr size_t unpositionedMeasureRestBar = 3;
    const auto bar3Rests = measureRestsInBar(*actualScore, unpositionedMeasureRestBar);
    ASSERT_EQ(bar3Rests.size(), 2);
    expectMeasureRestPosition(*bar3Rests[0], std::nullopt);
    expectMeasureRestPosition(*bar3Rests[1], std::nullopt);

    constexpr size_t positionedMeasureRestBar = 6;
    const auto bar6Rests = measureRestsInBar(*actualScore, positionedMeasureRestBar);
    ASSERT_EQ(bar6Rests.size(), 2);
    expectMeasureRestPosition(*bar6Rests[0], std::pair{mx::api::Step::b, 5});
    expectMeasureRestPosition(*bar6Rests[1], std::nullopt);
}

TEST(MusicXmlNotes, ShapeNoteNoteheadsExportSmoke)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("note_shapes.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    // note_shapes.musx assigns Finale shape-note noteheads (square and triangle) to some staves. Both
    // have MusicXML values of their own. Any notehead that exports as "other" carries no visual
    // information by itself, so it must also name its SMuFL glyph.
    //
    // The fixture also assigns the hollow half-note glyph as the quarter-note shape on some staves.
    // MusicXML would otherwise draw those solid, from the duration, so they must say filled="no".
    size_t squareNoteheadCount = 0;
    size_t triangleNoteheadCount = 0;
    size_t hollowShortNoteCount = 0;
    for (const auto& part : actualScore->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    (void)voiceIndex;
                    for (const auto& note : voice.notes) {
                        if (note.notehead == mx::api::Notehead::square) {
                            ++squareNoteheadCount;
                        }
                        if (note.notehead == mx::api::Notehead::triangle) {
                            ++triangleNoteheadCount;
                        }
                        if (note.notehead == mx::api::Notehead::other) {
                            ASSERT_TRUE(note.noteheadSmufl.has_value());
                            EXPECT_FALSE(note.noteheadSmufl->empty());
                        }
                        const bool isShort = note.durationData.durationName >= mx::api::DurationName::quarter;
                        if (isShort && note.noteheadFilled == mx::api::Bool::no) {
                            ++hollowShortNoteCount;
                        }
                        // Wherever the glyph agrees with MusicXML's duration-based default, the
                        // attribute stays out of the file.
                        if (note.notehead == mx::api::Notehead::normal && note.noteheadFilled == mx::api::Bool::unspecified) {
                            EXPECT_FALSE(note.noteheadSmufl.has_value());
                        }
                    }
                }
            }
        }
    }
    EXPECT_GT(squareNoteheadCount, 0u) << "expected at least one shape-note notehead to export as mx::api::Notehead::square";
    EXPECT_GT(triangleNoteheadCount, 0u) << "expected at least one shape-note notehead to export as mx::api::Notehead::triangle";
    EXPECT_GT(hollowShortNoteCount, 0u) << "expected at least one hollow notehead on a quarter note or shorter";
}

TEST(MusicXmlNotes, MeasuredTremolosExportStartStopMarks)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("tremolos.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    std::vector<std::pair<mx::api::MarkType, int>> tremoloMarks;
    for (const auto& part : actualScore->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    (void)voiceIndex;
                    for (const auto& note : voice.notes) {
                        for (const auto& mark : note.noteAttachmentData.marks) {
                            if (mark.markType != mx::api::MarkType::tremoloStart && mark.markType != mx::api::MarkType::tremoloStop) {
                                continue;
                            }
                            ASSERT_TRUE(mark.choice.isTremolo());
                            ASSERT_TRUE(mark.choice.tremolo().tremoloMarks);
                            tremoloMarks.emplace_back(mark.markType, *mark.choice.tremolo().tremoloMarks);
                        }
                    }
                }
            }
        }
    }

    EXPECT_EQ(tremoloMarks, (std::vector<std::pair<mx::api::MarkType, int>>{{mx::api::MarkType::tremoloStart, 3}, {mx::api::MarkType::tremoloStop, 3},
                                {mx::api::MarkType::tremoloStart, 2}, {mx::api::MarkType::tremoloStop, 2}}));
}

TEST(MusicXmlNotes, TwoNoteTremolosMatchFinaleReference)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("termolos_twonotes.musx");
    const auto actualScore = loadScoreData(outputPath);
    const auto referenceScore = loadScoreData(getInputPath() / "musicxml/termolos_twonotes-ref.musicxml");
    ASSERT_TRUE(actualScore);
    ASSERT_TRUE(referenceScore);

    EXPECT_EQ(createComparableTremoloEvents(*actualScore), createComparableTremoloEvents(*referenceScore));
}

TEST(MusicXmlNotes, UnmeasuredTremolosCarryTheirSmuflGlyph)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("tremolo_unmeasured.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    std::vector<std::pair<mx::api::MarkType, std::optional<std::string>>> tremolos;
    for (const auto& part : actualScore->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    (void)voiceIndex;
                    for (const auto& note : voice.notes) {
                        for (const auto& mark : note.noteAttachmentData.marks) {
                            if (!mx::api::isMarkTremolo(mark.markType)) {
                                continue;
                            }
                            tremolos.emplace_back(mark.markType, mark.choice.isTremolo() ? mark.choice.tremolo().smufl : std::nullopt);
                        }
                    }
                }
            }
        }
    }

    // The measured control keeps its slash count in the mark type and carries no glyph name. The
    // custom-stem measures contribute nothing: see the stem entry in roadmap.md.
    EXPECT_EQ(
        tremolos, (std::vector<std::pair<mx::api::MarkType, std::optional<std::string>>>{{mx::api::MarkType::tremoloUnmeasured, "buzzRoll"},
                      {mx::api::MarkType::tremoloUnmeasured, "pendereckiTremolo"}, {mx::api::MarkType::tremoloUnmeasured, "stemPendereckiTremolo"},
                      {mx::api::MarkType::tremoloUnmeasured, "unmeasuredTremolo"}, {mx::api::MarkType::tremoloUnmeasured, "unmeasuredTremoloSimple"},
                      {mx::api::MarkType::tremoloUnmeasured, "stockhausenTremolo"}, {mx::api::MarkType::tremoloSingleThree, std::nullopt}}));
}

TEST(MusicXmlNotes, HiddenCustomStemsExportAsStemNone)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("tremolo_unmeasured.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);

    std::vector<mx::api::Stem> halfNoteStems;
    for (const auto& part : actualScore->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    (void)voiceIndex;
                    for (const auto& note : voice.notes) {
                        // The half notes are the custom-stem cases; the quarter notes carry the tremolos.
                        if (!note.isRest && note.durationData.durationName == mx::api::DurationName::half) {
                            halfNoteStems.emplace_back(note.stem);
                        }
                    }
                }
            }
        }
    }

    // Both hidden-stem spellings report as hidden through CustomStem::calcIsHiddenStem: an assigned
    // empty shape, and the zero shape id that plugins write. The shape-replaced stem keeps its
    // ordinary direction, which is unspecified here because nothing forces it. Finale's own export
    // in musicxml/tremolo_unmeasured-ref.musicxml agrees on all three.
    EXPECT_EQ(halfNoteStems, (std::vector<mx::api::Stem>{mx::api::Stem::unspecified, mx::api::Stem::none, mx::api::Stem::none}));
}

TEST(MusicXmlNotes, NoteAndMeasureIdsUseMnxScheme)
{
    setupTestDataPaths();

    const auto outputPath = exportMusicXmlFixture("voices.musx");
    const auto actualScore = loadScoreData(outputPath);
    ASSERT_TRUE(actualScore);
    ASSERT_FALSE(actualScore->parts.empty());

    std::set<std::string> noteIds;
    std::set<std::string> measureIds;
    for (const auto& part : actualScore->parts) {
        for (const auto& measure : part.measures) {
            ASSERT_TRUE(measure.id.has_value());
            // Part-measure ids are the part id, a dot, then the bare measure id (e.g. "P1.m1"),
            // matching MNX's part::Measure id scheme for the same musx Cmper.
            EXPECT_EQ(measure.id->value().rfind(part.uniqueId + ".m", 0), 0u) << measure.id->value();
            EXPECT_TRUE(measureIds.insert(measure.id->value()).second) << "duplicate measure id " << measure.id->value();

            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    (void)voiceIndex;
                    for (const auto& note : voice.notes) {
                        ASSERT_TRUE(note.id.has_value());
                        // Event/note ids follow "ev<entryNumber>" or "ev<entryNumber>n<noteId>",
                        // matching MNX's calcEventId/calcNoteId for the same musx entry/note.
                        EXPECT_EQ(note.id->value().rfind("ev", 0), 0u) << note.id->value();
                        if (!note.isRest) {
                            EXPECT_NE(note.id->value().find('n'), std::string::npos) << note.id->value();
                        }
                        // Note ids are unique; a rest's event id may repeat across tied/synthetic
                        // rest paths, so only pitched notes are checked for uniqueness here.
                        if (!note.isRest) {
                            EXPECT_TRUE(noteIds.insert(note.id->value()).second) << "duplicate note id " << note.id->value();
                        }
                    }
                }
            }
        }
    }
}

TEST(MusicXmlNotes, NotesShorterThan1024thExportWithoutType)
{
    setupTestDataPaths();

    // Layer 4 holds hidden 4096th notes (a trill-playback trick), layer 1 a visible triplet of
    // 2048ths. MusicXML's note-type-value stops at 1024th, so both export without <type>, as
    // Finale's own export in musicxml/note-4096th-ref.musicxml does. MX can write the tuplet
    // notation without naming its durations. The hidden entries deserve no warning, so they log at
    // Info; the visible notes log at Warning.
    denigma::ConverterRegistry registry;
    denigma::formats::musicxml::registerConverters(registry);
    const auto* converter = registry.findReaderMultiOutput(denigma::FormatId::Musx, denigma::FormatId::MusicXml);
    ASSERT_NE(converter, nullptr);

    denigma::FileRandomAccessReader input(getInputPath() / "note-4096th.musx");
    std::string xmlText;
    denigma::formats::musicxml::Options options;
    options.common.sourceName = "note-4096th.musx";
    // Only warnings and errors reach the conversion result; the log callback sees every level.
    std::vector<denigma::Diagnostic> diagnostics;
    options.common.logCallback = [&](denigma::MessageSeverity severity, std::string_view message) {
        diagnostics.push_back({severity, std::string(message)});
    };
    const auto result = converter->convert(
        input, [&](std::string_view, std::span<const std::byte> data) { xmlText.assign(reinterpret_cast<const char*>(data.data()), data.size()); },
        denigma::ConversionRequest{&options});
    ASSERT_FALSE(result.hasError());

    size_t infoCount = 0;
    size_t warningCount = 0;
    size_t tupletWarningCount = 0;
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.message.find("MusicXML cannot name") == std::string::npos) {
            continue;
        }
        const bool isTuplet = diagnostic.message.find("starts a tuplet") != std::string::npos;
        if (diagnostic.severity == denigma::MessageSeverity::Info) {
            EXPECT_FALSE(isTuplet) << diagnostic.message;
            EXPECT_NE(diagnostic.message.find("Layer 4"), std::string::npos) << diagnostic.message;
            EXPECT_NE(diagnostic.message.find("4096th"), std::string::npos) << diagnostic.message;
            ++infoCount;
        } else {
            EXPECT_EQ(diagnostic.severity, denigma::MessageSeverity::Warning) << diagnostic.message;
            EXPECT_NE(diagnostic.message.find("Layer 1"), std::string::npos) << diagnostic.message;
            if (isTuplet) {
                ++tupletWarningCount;
            } else {
                EXPECT_NE(diagnostic.message.find("2048th"), std::string::npos) << diagnostic.message;
                ++warningCount;
            }
        }
    }
    EXPECT_EQ(infoCount, 8u);
    EXPECT_EQ(warningCount, 3u);
    EXPECT_EQ(tupletWarningCount, 0u);

    pugi::xml_document document;
    ASSERT_TRUE(document.load_string(xmlText.c_str()));
    const auto part = document.child("score-partwise").child("part");
    ASSERT_TRUE(part);
    const int divisions = part.child("measure").child("attributes").child("divisions").text().as_int();
    ASSERT_GT(divisions, 0);
    const int ticksPer1024th = divisions * 4 / 1024;
    ASSERT_GT(ticksPer1024th, 0);

    size_t typelessCount = 0;
    size_t typelessInTuplet = 0;
    size_t tupletNotations = 0;
    for (const auto measure : part.children("measure")) {
        for (const auto note : measure.children("note")) {
            tupletNotations += note.child("notations").child("tuplet") ? 1 : 0;
            const bool hasType = bool(note.child("type"));
            const int duration = note.child("duration").text().as_int();
            const bool inTuplet = bool(note.child("time-modification"));
            // A tuplet member's <duration> is scaled by the ratio, so compare the nominal length.
            const int nominalDuration = inTuplet ? duration * note.child("time-modification").child("actual-notes").text().as_int()
                                                       / note.child("time-modification").child("normal-notes").text().as_int()
                                                 : duration;
            EXPECT_EQ(hasType, nominalDuration >= ticksPer1024th) << measure.attribute("number").value() << ": " << nominalDuration;
            if (!hasType) {
                EXPECT_FALSE(note.child("dot"));
                ++typelessCount;
                typelessInTuplet += inTuplet ? 1 : 0;
            }
        }
    }
    EXPECT_EQ(typelessCount, 11u);
    EXPECT_EQ(typelessInTuplet, 3u);
    // The 2048th triplet keeps its notation even though MusicXML cannot name its durations.
    EXPECT_EQ(tupletNotations, 2u);
}

TEST(MusicXmlNotes, KitPiecesPlayTheirDeviceKeys)
{
    setupTestDataPaths();

    // The instrument each kit note in drumset.musx names, and the <midi-unpitched> of every declared instrument.
    struct Expected
    {
        std::vector<std::pair<std::string, int>> unpitchedByInstrument;
        std::map<std::string, std::string> instrumentByNote;
    };
    const auto exportWith = [](const std::optional<std::vector<std::pair<int, int>>>& keysByNoteType) {
        return createScoreDataFromMusicXmlFixture(
            "drumset.musx", denigma::test::createSyntheticPlaybackResources(denigma::test::DRUMSET_SOUND_UUID, keysByNoteType));
    };
    const auto check = [](const std::optional<mx::api::ScoreData>& score, const Expected& expected, const std::string& label) {
        ASSERT_TRUE(score) << label;
        ASSERT_EQ(score->parts.size(), 1u) << label;
        const auto& part = score->parts[0];
        std::vector<std::pair<std::string, int>> unpitchedByInstrument;
        for (const auto& instrument : part.additionalInstruments) {
            unpitchedByInstrument.emplace_back(instrument.uniqueId, instrument.midiData.unpitched);
        }
        EXPECT_EQ(unpitchedByInstrument, expected.unpitchedByInstrument) << label;
        std::map<std::string, std::string> instrumentByNote;
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceNumber, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        if (note.id && expected.instrumentByNote.contains(note.id->value())) {
                            EXPECT_TRUE(note.isUnpitched) << label << " " << note.id->value();
                            ASSERT_EQ(note.instruments.size(), 1u) << label << " " << note.id->value();
                            instrumentByNote.emplace(note.id->value(), note.instruments.front());
                        }
                    }
                }
            }
        }
        EXPECT_EQ(instrumentByNote, expected.instrumentByNote) << label;
    };

    // The device's keys replace General MIDI's (kick 36, low woodblock 77), and the low woodblock, which the
    // device does not list, plays its parent instrument, the high woodblock (note type 10).
    check(exportWith({{{2, 40}, {10, 50}}}), {{{"P1-pn2", 41}, {"P1-pn11", 51}, {"P1-M75", 76}}, {{"ev125n1", "P1-pn2"}, {"ev126n1", "P1-pn11"}}},
        "parent instrument");
    // A device that lists neither the woodblock nor its parent plays no kit piece for it, so the staff's
    // instrument stands for it.
    check(exportWith({{{2, 40}}}), {{{"P1-pn2", 41}, {"P1-M75", 76}}, {{"ev125n1", "P1-pn2"}, {"ev126n1", "P1-I1"}}}, "unlisted");
    // A sound with no percussion map leaves General MIDI's keys in place.
    check(exportWith(std::nullopt), {{{"P1-pn2", 37}, {"P1-pn11", 78}, {"P1-M75", 76}}, {{"ev125n1", "P1-pn2"}, {"ev126n1", "P1-pn11"}}},
        "no percussion map");
}

TEST(MusicXmlNotes, PercussionKitNotesAreUnpitchedKitPieces)
{
    setupTestDataPaths();

    const auto score = createScoreDataFromMusicXmlFixture("drumset.musx");
    ASSERT_TRUE(score);
    ASSERT_EQ(score->parts.size(), 1u);
    const auto& part = score->parts[0];

    // The staff's own instrument stays first, and each kit piece a note plays follows it. Kit pieces are
    // named by note type, and an instrument for a key no map assigns by that key.
    EXPECT_EQ(part.instrumentData.uniqueId, "P1-I1");
    EXPECT_EQ(part.instrumentData.soundID, mx::api::SoundID::drumGroupSet);
    std::vector<std::string> additionalIds;
    for (const auto& instrument : part.additionalInstruments) {
        additionalIds.emplace_back(instrument.uniqueId);
    }
    EXPECT_EQ(additionalIds, (std::vector<std::string>{"P1-pn2", "P1-pn11", "P1-M75"}));

    // Finale's own export of drumset.musx is the reference for every note: whether it is unpitched, where it
    // is displayed, and which instrument plays it. The instrument ids differ, so instruments are compared by
    // name and MIDI key.
    const auto reference = loadScoreData(getInputPath() / "musicxml/drumset-ref.musicxml");
    ASSERT_TRUE(reference);
    ASSERT_EQ(reference->parts.size(), 1u);
    const auto& referencePart = reference->parts[0];

    struct PlayedNote
    {
        bool isUnpitched{};
        mx::api::Step step{};
        int alter{};
        int octave{};
        std::string instrumentName;
        int midiUnpitched{};
        bool operator==(const PlayedNote&) const = default;
    };
    const auto collectNotes = [](const mx::api::PartData& musicXmlPart) {
        std::map<std::string, const mx::api::InstrumentData*> instruments{{musicXmlPart.instrumentData.uniqueId, &musicXmlPart.instrumentData}};
        for (const auto& instrument : musicXmlPart.additionalInstruments) {
            instruments.emplace(instrument.uniqueId, &instrument);
        }
        std::vector<PlayedNote> result;
        for (const auto& measure : musicXmlPart.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceNumber, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        if (note.isRest) {
                            continue;
                        }
                        PlayedNote played{note.isUnpitched, note.pitchData.step, note.pitchData.alter, note.pitchData.octave, {}, {}};
                        if (note.instruments.size() == 1) {
                            if (const auto it = instruments.find(note.instruments.front()); it != instruments.end()) {
                                played.instrumentName = it->second->name;
                                played.midiUnpitched = it->second->midiData.unpitched;
                            }
                        }
                        result.emplace_back(played);
                    }
                }
            }
        }
        return result;
    };
    const auto actualNotes = collectNotes(part);
    const auto expectedNotes = collectNotes(referencePart);
    ASSERT_EQ(actualNotes.size(), expectedNotes.size());
    for (size_t index = 0; index < actualNotes.size(); ++index) {
        EXPECT_EQ(actualNotes[index], expectedNotes[index]) << "note " << index;
    }
    // Every note names one instrument, and the reference confirms which.
    for (const auto& note : actualNotes) {
        EXPECT_FALSE(note.instrumentName.empty());
    }
}

TEST(MusicXmlNotes, ParenthesizedAccidentalArticulationsBecomeTheNotesAccidental)
{
    setupTestDataPaths();
    const auto score = createScoreDataFromMusxPath(getInputPath() / "artic_accis.musx");
    ASSERT_TRUE(score);
    std::map<std::string, mx::api::NoteData> notes;
    size_t directionCount = 0;
    for (const auto& part : score->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                directionCount += staff.directions.size();
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        if (note.id) {
                            notes.emplace(note.id->value(), note);
                        }
                    }
                }
            }
        }
    }
    // The glyphs are the notes' accidentals, not text.
    EXPECT_EQ(directionCount, 0u);
    const auto expectAccidental = [&](const std::string& id, bool expectedCautionary) {
        ASSERT_TRUE(notes.contains(id)) << id;
        const auto& pitch = notes.at(id).pitchData;
        EXPECT_EQ(pitch.accidental, mx::api::Accidental::flat) << id;
        EXPECT_TRUE(pitch.isAccidentalParenthetical) << id;
        EXPECT_EQ(pitch.isAccidentalCautionary, expectedCautionary) << id;
    };
    expectAccidental("ev5n1", true);   // courtesy from the key signature
    expectAccidental("ev13n1", false); // needed after a B-natural, with its own accidental frozen off
    // The B-natural's accidental is Finale's own and not frozen, so it is left to the reader.
    ASSERT_TRUE(notes.contains("ev12n1"));
    EXPECT_EQ(notes.at("ev12n1").pitchData.accidental, mx::api::Accidental::none);
}

TEST(MusicXmlNotes, SpanningEnclosuresBecomeLevelStartAndStop)
{
    setupTestDataPaths();
    const auto score = createScoreDataFromMusxPath(getInputPath() / "artic_enclosures.musx");
    ASSERT_TRUE(score);
    std::map<std::string, mx::api::NoteData> notes;
    for (const auto& part : score->parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    for (const auto& note : voice.notes) {
                        if (note.id) {
                            notes.emplace(note.id->value(), note);
                        }
                    }
                }
            }
        }
    }
    const auto expectLevel = [&](const std::string& id, mx::api::LevelType expectedType) {
        ASSERT_TRUE(notes.contains(id)) << id;
        const auto& level = notes.at(id).level;
        ASSERT_TRUE(level.has_value()) << id;
        EXPECT_EQ(level->type, expectedType) << id;
        EXPECT_EQ(level->parentheses, mx::api::Bool::yes) << id;
    };
    expectLevel("ev5n1", mx::api::LevelType::start);
    expectLevel("ev7n1", mx::api::LevelType::stop);
    for (const auto* id : {"ev6n1", "ev13n1", "ev14n1", "ev15n1"}) {
        ASSERT_TRUE(notes.contains(id)) << id;
        EXPECT_FALSE(notes.at(id).level.has_value()) << id;
    }
}

TEST(MusicXmlNotes, ParenthesizedNoteheadGlyphWritesNoteheadParentheses)
{
    setupTestDataPaths();
    const auto inputPath = getInputPath() / "beamovers.musx";
    DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = inputPath;
    auto inputData = formats::enigmaxml::detail::extractMusxInputData(inputPath, denigmaContext);
    std::string xml(inputData.primaryBuffer.begin(), inputData.primaryBuffer.end());
    // Entry 128 is an eighth note. Give its note an override that draws noteheadBlackParens (U+F5D1).
    const std::string entry = "<entry entnum=\"128\"";
    const auto entryPos = xml.find(entry);
    ASSERT_NE(entryPos, std::string::npos);
    const auto isNotePos = xml.find("<isNote/>", entryPos);
    ASSERT_NE(isNotePos, std::string::npos);
    xml.insert(isNotePos + std::string("<isNote/>").size(), "<noteDetail/>");
    const auto alterPos = xml.find("<noteAlter ");
    ASSERT_NE(alterPos, std::string::npos);
    xml.insert(alterPos, R"(<noteAlter entnum="128" inci="0"><noteID>1</noteID><percent>100</percent><altNhead>62929</altNhead></noteAlter>)");
    inputData.primaryBuffer.assign(xml.begin(), xml.end());

    const auto score = formats::musicxml::detail::createMusicXmlDocument(inputData, denigmaContext);
    std::optional<mx::api::NoteData> found;
    for (const auto& part : score.parts) {
        for (const auto& measure : part.measures) {
            for (const auto& staff : measure.staves) {
                for (const auto& [voiceIndex, voice] : staff.voices) {
                    static_cast<void>(voiceIndex);
                    for (const auto& note : voice.notes) {
                        if (note.id && note.id->value() == "ev128n1") {
                            found = note;
                        }
                    }
                }
            }
        }
    }
    ASSERT_TRUE(found);
    EXPECT_EQ(found->notehead, mx::api::Notehead::normal);
    EXPECT_EQ(found->noteheadParentheses, mx::api::Bool::yes);
    EXPECT_FALSE(found->noteheadSmufl);
}
