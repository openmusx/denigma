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

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "musicxml_test.h"
#include "mx/api/ScoreData.h"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace denigma;
using namespace denigma::test::musicxml;

namespace {

/// The open tuning of a staff, from the top line down, as "step/alter/octave".
std::vector<std::string> staffTuningNames(const mx::api::StaffData& staff)
{
    std::vector<std::string> result;
    const auto staffTunings = staffDetailsAtMeasureEnd(staff).staffTunings;
    for (auto tuning = staffTunings.rbegin(); tuning != staffTunings.rend(); ++tuning) {
        result.push_back(
            std::to_string(int(tuning->tuningStep)) + "/" + std::to_string(tuning->tuningAlter) + "/" + std::to_string(tuning->tuningOctave));
    }
    return result;
}

/// The string and fret marks of a note, or an empty pair when it has neither.
std::pair<std::string, std::string> stringAndFret(const mx::api::NoteData& note)
{
    std::pair<std::string, std::string> result;
    for (const auto& mark : note.noteAttachmentData.marks) {
        if (mark.markType == mx::api::MarkType::string_) {
            result.first = mark.name;
        } else if (mark.markType == mx::api::MarkType::fret) {
            result.second = mark.name;
        }
    }
    return result;
}

const std::vector<mx::api::NoteData>& firstVoiceNotes(const mx::api::PartData& part, size_t measureIndex)
{
    return part.measures.at(measureIndex).staves.front().voices.begin()->second.notes;
}

const std::vector<std::string> standardGuitarTuning = {"2/0/4", "6/0/3", "4/0/3", "1/0/3", "5/0/2", "2/0/2"};

} // namespace

// tablature.musx was made in Finale. The strings and frets are the ones Finale displays, the tuning is that of the
// open strings without the capo, and the fret counts from the capo, as Finale's own export writes them.
TEST(MusicXmlTablature, StavesMatchFinale)
{
    setupTestDataPaths();
    const auto score = createScoreDataFromMusicXmlFixture("tablature.musx");
    ASSERT_TRUE(score);
    ASSERT_GE(score->parts.size(), 6u);

    const auto& guitar = score->parts[0];
    const auto& guitarStaff = guitar.measures.front().staves.front();
    ASSERT_FALSE(guitarStaff.clefs.empty());
    EXPECT_EQ(guitarStaff.clefs.front().symbol, mx::api::ClefSymbol::tab);
    const auto guitarDetails = staffDetailsAtMeasureEnd(guitarStaff);
    EXPECT_EQ(guitarDetails.staffLines, std::optional<int>(6));
    EXPECT_EQ(staffTuningNames(guitarStaff), standardGuitarTuning);
    EXPECT_FALSE(guitarDetails.capo.has_value());
    EXPECT_EQ(guitarDetails.showFrets, mx::api::ShowFrets::unspecified);
    const auto& guitarNotes = firstVoiceNotes(guitar, 0);
    ASSERT_GE(guitarNotes.size(), 3u);
    EXPECT_EQ(stringAndFret(guitarNotes[0]), std::make_pair(std::string("6"), std::string("0")));
    EXPECT_EQ(stringAndFret(guitarNotes[2]), std::make_pair(std::string("4"), std::string("2")));

    const auto& capo = score->parts[1];
    const auto& capoStaff = capo.measures.front().staves.front();
    EXPECT_EQ(staffTuningNames(capoStaff), standardGuitarTuning);
    EXPECT_EQ(staffDetailsAtMeasureEnd(capoStaff).capo, std::optional<int>(2));
    const auto& capoNotes = firstVoiceNotes(capo, 0);
    ASSERT_GE(capoNotes.size(), 2u);
    EXPECT_EQ(stringAndFret(capoNotes[0]), std::make_pair(std::string(), std::string()));
    EXPECT_EQ(stringAndFret(capoNotes[1]), std::make_pair(std::string("6"), std::string("3")));

    const auto& dulcimer = score->parts[3];
    const auto& dulcimerStaff = dulcimer.measures.front().staves.front();
    EXPECT_EQ(staffTuningNames(dulcimerStaff), (std::vector<std::string>{"1/0/3", "5/0/3", "1/0/4"}));
    const auto& dulcimerNotes = firstVoiceNotes(dulcimer, 0);
    ASSERT_GE(dulcimerNotes.size(), 3u);
    EXPECT_EQ(stringAndFret(dulcimerNotes[1]), std::make_pair(std::string("1"), std::string("4")));
    EXPECT_EQ(stringAndFret(dulcimerNotes[2]), std::make_pair(std::string("1"), std::string("7")));

    // A staff style turns the last staff into tablature from its third measure.
    const auto& styled = score->parts[5];
    EXPECT_TRUE(staffDetailsAtMeasureEnd(styled.measures.front().staves.front()).staffTunings.empty());
    const auto& styledStaff = styled.measures.at(2).staves.front();
    EXPECT_EQ(staffTuningNames(styledStaff), standardGuitarTuning);
    ASSERT_FALSE(styledStaff.clefs.empty());
    EXPECT_EQ(styledStaff.clefs.front().symbol, mx::api::ClefSymbol::tab);
    EXPECT_EQ(stringAndFret(firstVoiceNotes(styled, 0).front()), std::make_pair(std::string(), std::string()));
}
