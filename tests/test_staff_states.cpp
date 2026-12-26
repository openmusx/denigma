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
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"

#include "core/musx_reader.h"
#include "denigma/classify/staff_states.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "test_utils.h"

using namespace denigma::classify;
using namespace musx::dom;
using musx::util::Fraction;

namespace {

/// Builds a four-measure 4/4 document. Staff 1 has a one-line staff style from the middle of
/// measure 2 to its third beat, and again from the middle of measure 3 to the end. Staff 2 has no
/// staff styles.
DocumentPtr makeStaffStyleDocument()
{
    const std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
    <measSpec cmper="1"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <measSpec cmper="2"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <measSpec cmper="3"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <measSpec cmper="4"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <staffSpec cmper="1"><staffLines>5</staffLines><lineSpace>24</lineSpace><hasStyles/></staffSpec>
    <staffSpec cmper="2"><staffLines>5</staffLines><lineSpace>24</lineSpace></staffSpec>
    <staffStyle cmper="1">
      <staffLines>1</staffLines>
      <lineSpace>24</lineSpace>
      <styleName>One line</styleName>
      <mask><staffType/></mask>
    </staffStyle>
    <staffStyleAssign cmper="1" inci="0">
      <style>1</style>
      <startMeas>2</startMeas>
      <startEdu>2048</startEdu>
      <endMeas>2</endMeas>
      <endEdu>3071</endEdu>
    </staffStyleAssign>
    <staffStyleAssign cmper="1" inci="1">
      <style>1</style>
      <startMeas>3</startMeas>
      <startEdu>2048</startEdu>
      <endMeas>4</endMeas>
      <endEdu>4095</endEdu>
    </staffStyleAssign>
  </others>
</finale>
)xml";
    std::vector<char> buffer(xml.begin(), xml.end());
    return musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
}

std::vector<StaffStateChange> collectChanges(const DocumentPtr& document, StaffCmper staffId, const StaffState& baseline = {})
{
    std::vector<StaffStateChange> result;
    const bool completed = iterateStaffStateChanges(document, SCORE_PARTID, staffId, baseline, [&](const StaffStateChange& change) {
        result.push_back(change);
        return true;
    });
    EXPECT_TRUE(completed);
    return result;
}

/// Returns the repeat signs of @p staffId.
std::vector<MeasureRepeat> collectMeasureRepeats(const DocumentPtr& document, StaffCmper staffId)
{
    std::vector<MeasureRepeat> result;
    staff_state::AlternateNotation notation;
    MusicPoint start;
    const auto endNotation = [&](const MusicPoint& end) { appendMeasureRepeats(result, notation, start, end, document, SCORE_PARTID, staffId); };
    for (const auto& change : collectChanges(document, staffId)) {
        endNotation(change.point);
        notation = change.current.alternateNotation;
        start = change.point;
    }
    endNotation(MusicPoint(static_cast<MeasCmper>(document->calcEntireDocument().end.measureId + 1), Fraction{}));
    return result;
}

constexpr int alternateNotationMeasureCount = 6;
constexpr int endOfMeasureEdu = 2147483647;

/// Builds a six-measure document whose staff 1 has each of @p styles over the given range of measures. @p staffNotation is
/// the staff's own alternate notation.
DocumentPtr makeMeasureRepeatDocument(const std::vector<std::pair<std::string, std::pair<int, int>>>& styles, const std::string& staffNotation = {})
{
    std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><finale><others>";
    for (int measure = 1; measure <= alternateNotationMeasureCount; ++measure) {
        xml += "<measSpec cmper=\"" + std::to_string(measure) + "\"><beats>4</beats><divbeat>1024</divbeat></measSpec>";
    }
    xml += "<staffSpec cmper=\"1\"><staffLines>5</staffLines><lineSpace>24</lineSpace><hasStyles/>";
    if (!staffNotation.empty()) {
        xml += "<altNotation>" + staffNotation + "</altNotation>";
    }
    xml += "</staffSpec>";
    int index = 0;
    for (const auto& [style, range] : styles) {
        const auto styleId = std::to_string(index + 1);
        xml += "<staffStyle cmper=\"" + styleId + "\"><staffLines>5</staffLines><lineSpace>24</lineSpace><altNotation>" + style
               + "</altNotation><styleName>" + style + "</styleName><mask><altNotation/></mask></staffStyle>";
        xml += "<staffStyleAssign cmper=\"1\" inci=\"" + std::to_string(index) + "\"><style>" + styleId + "</style><startMeas>"
               + std::to_string(range.first) + "</startMeas><startEdu>0</startEdu><endMeas>" + std::to_string(range.second) + "</endMeas><endEdu>"
               + std::to_string(endOfMeasureEdu) + "</endEdu></staffStyleAssign>";
        ++index;
    }
    xml += "</others></finale>";
    const std::vector<char> buffer(xml.begin(), xml.end());
    return musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
}

/// The start measure and length of each repeat sign on staff 1.
std::vector<std::pair<int, int>> measureRepeatGroups(const DocumentPtr& document)
{
    std::vector<std::pair<int, int>> result;
    for (const auto& repeat : collectMeasureRepeats(document, 1)) {
        result.emplace_back(repeat.startMeasure, repeat.length);
    }
    return result;
}

using MeasureRepeatGroups = std::vector<std::pair<int, int>>;

} // namespace

TEST(StaffStateClassification, DefaultStaffReportsNothing)
{
    const auto document = makeStaffStyleDocument();
    EXPECT_TRUE(collectChanges(document, 2).empty());
}

TEST(StaffStateClassification, ReportsStaffStyleStartsAndEnds)
{
    const auto document = makeStaffStyleDocument();
    const auto changes = collectChanges(document, 1);
    ASSERT_EQ(changes.size(), 3u);

    EXPECT_EQ(changes[0].point, MusicPoint(2, Fraction(1, 2)));
    EXPECT_EQ(changes[0].previous.numberOfLines, 5);
    EXPECT_EQ(changes[0].current.numberOfLines, 1);
    EXPECT_TRUE(changes[0].staff);

    EXPECT_EQ(changes[1].point, MusicPoint(2, Fraction(3, 4)));
    EXPECT_EQ(changes[1].previous.numberOfLines, 1);
    EXPECT_EQ(changes[1].current.numberOfLines, 5);

    // The second range runs to the end of the document, so nothing restores the staff after it.
    EXPECT_EQ(changes[2].point, MusicPoint(3, Fraction(1, 2)));
    EXPECT_EQ(changes[2].current.numberOfLines, 1);

    for (const auto& change : changes) {
        EXPECT_EQ(change.current.lineSpace, change.previous.lineSpace);
        EXPECT_EQ(change.current.staffScaling, Fraction(1));
        EXPECT_EQ(change.current.transposition, change.previous.transposition);
    }
}

TEST(StaffStateClassification, ReportsAlternateNotation)
{
    const auto makeDocument = [](const std::string& staffXml, const std::string& styleXml) {
        const std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
    <measSpec cmper="1"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <measSpec cmper="2"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <staffSpec cmper="1"><staffLines>5</staffLines><lineSpace>24</lineSpace><hasStyles/>)xml"
                                + staffXml + R"xml(</staffSpec>
    <staffStyle cmper="1"><staffLines>5</staffLines><lineSpace>24</lineSpace>)xml"
                                + styleXml + R"xml(<styleName>Alternate</styleName><mask><altNotation/></mask></staffStyle>
    <staffStyleAssign cmper="1" inci="0">
      <style>1</style><startMeas>1</startMeas><startEdu>2048</startEdu><endMeas>1</endMeas><endEdu>4095</endEdu>
    </staffStyleAssign>
  </others>
</finale>
)xml";
        const std::vector<char> buffer(xml.begin(), xml.end());
        return musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    };

    const auto document = makeDocument("", "<altNotation>slashBeats</altNotation><altLayer>1</altLayer><altSlashDots/><altHideOtherNotes/>");
    const auto changes = collectChanges(document, 1);
    ASSERT_EQ(changes.size(), 2u);
    EXPECT_EQ(changes[0].point, MusicPoint(1, Fraction(1, 2)));
    const auto& slashes = changes[0].current.alternateNotation;
    EXPECT_EQ(slashes.style, others::Staff::AlternateNotation::SlashBeats);
    EXPECT_EQ(slashes.layer, LayerIndex(1));
    EXPECT_TRUE(slashes.hideOtherNotes);
    EXPECT_TRUE(slashes.slashDots);
    EXPECT_EQ(changes[1].point.measureId, 2);
    EXPECT_EQ(changes[1].current.alternateNotation, staff_state::AlternateNotation{});

    // The other settings mean nothing in ordinary notation.
    EXPECT_TRUE(collectChanges(makeDocument("", "<altLayer>1</altLayer><altSlashDots/><altHideOtherNotes/>"), 1).empty());
}

TEST(StaffStateClassification, BaselineReplacesDefaults)
{
    const auto document = makeStaffStyleDocument();
    StaffState baseline;
    baseline.numberOfLines = 1;

    const auto defaultStaffChanges = collectChanges(document, 2, baseline);
    ASSERT_EQ(defaultStaffChanges.size(), 1u);
    EXPECT_EQ(defaultStaffChanges[0].point, MusicPoint{});
    EXPECT_EQ(defaultStaffChanges[0].previous, baseline);
    EXPECT_EQ(defaultStaffChanges[0].current.numberOfLines, 5);

    const auto styledStaffChanges = collectChanges(document, 1, calcStaffState(document, SCORE_PARTID, 1, MusicPoint{}));
    ASSERT_FALSE(styledStaffChanges.empty());
    EXPECT_NE(styledStaffChanges[0].point, MusicPoint{});
}

TEST(StaffStateClassification, CalcStaffStateMatchesWalk)
{
    const auto document = makeStaffStyleDocument();
    for (const auto& change : collectChanges(document, 1)) {
        EXPECT_EQ(calcStaffState(document, SCORE_PARTID, 1, change.point), change.current);
    }
    EXPECT_EQ(calcStaffState(document, SCORE_PARTID, 1, MusicPoint(2, Fraction(1, 4))).numberOfLines, 5);
}

TEST(StaffStateClassification, CallbackCanStopWalk)
{
    const auto document = makeStaffStyleDocument();
    int calls = 0;
    const bool completed = iterateStaffStateChanges(document, SCORE_PARTID, 1, {}, [&](const StaffStateChange&) {
        ++calls;
        return false;
    });
    EXPECT_FALSE(completed);
    EXPECT_EQ(calls, 1);
}

TEST(StaffStateClassification, ReportsForceHideStaffVisibilityForPart)
{
    // Staff 1 is hidden in the score only by a style on measure 2. Staff 2 hides itself with a
    // cutaway everywhere.
    const std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
    <measSpec cmper="1"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <measSpec cmper="2"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <measSpec cmper="3"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <staffSpec cmper="1"><staffLines>5</staffLines><lineSpace>24</lineSpace><hasStyles/></staffSpec>
    <staffSpec cmper="2"><staffLines>5</staffLines><lineSpace>24</lineSpace><hideMode>cutaway</hideMode></staffSpec>
    <staffStyle cmper="1">
      <staffLines>5</staffLines>
      <lineSpace>24</lineSpace>
      <hideMode>score</hideMode>
      <styleName>Hide in score</styleName>
      <mask><hideStaff/></mask>
    </staffStyle>
    <staffStyleAssign cmper="1" inci="0">
      <style>1</style>
      <startMeas>2</startMeas>
      <endMeas>2</endMeas>
      <endEdu>4095</endEdu>
    </staffStyleAssign>
    <partDef cmper="1"><partOrder>1</partOrder><extractPart/></partDef>
  </others>
</finale>
)xml";
    const std::vector<char> buffer(xml.begin(), xml.end());
    const auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);

    const auto scoreChanges = collectChanges(document, 1);
    ASSERT_EQ(scoreChanges.size(), 2u);
    EXPECT_EQ(scoreChanges[0].point, MusicPoint(2, Fraction{}));
    EXPECT_EQ(scoreChanges[0].current.visibility, StaffVisibility::Hide);
    EXPECT_EQ(scoreChanges[1].point, MusicPoint(3, Fraction{}));
    EXPECT_EQ(scoreChanges[1].current.visibility, StaffVisibility::Show);

    // A linked part does not hide a staff that only the score hides.
    EXPECT_EQ(calcStaffState(document, 1, 1, MusicPoint(2, Fraction{})).visibility, StaffVisibility::Show);

    const auto ownSettingChanges = collectChanges(document, 2);
    ASSERT_EQ(ownSettingChanges.size(), 1u);
    EXPECT_EQ(ownSettingChanges[0].point, MusicPoint(1, Fraction{}));
    EXPECT_EQ(ownSettingChanges[0].current.visibility, StaffVisibility::Cutaway);
    EXPECT_EQ(calcStaffState(document, 1, 2, MusicPoint(2, Fraction{})).visibility, StaffVisibility::Cutaway);
}

TEST(StaffStateClassification, ReportsForcedClefAndNames)
{
    const std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
    <measSpec cmper="1"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <measSpec cmper="2"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <measSpec cmper="3"><beats>4</beats><divbeat>1024</divbeat></measSpec>
    <staffSpec cmper="1"><staffLines>5</staffLines><lineSpace>24</lineSpace><fullName>7</fullName><hasStyles/></staffSpec>
    <staffStyle cmper="1">
      <staffLines>5</staffLines>
      <lineSpace>24</lineSpace>
      <transposition><setToClef/><keysig><interval>-1</interval><adjust>-2</adjust></keysig></transposition>
      <transposedClef>3</transposedClef>
      <fullName>8</fullName>
      <abbrvName>9</abbrvName>
      <hideStfNameInScore/>
      <styleName>Doubling</styleName>
      <mask><transposition/><fullName/><abrvName/><negNameScore/></mask>
    </staffStyle>
    <staffStyleAssign cmper="1" inci="0">
      <style>1</style>
      <startMeas>2</startMeas>
      <startEdu>0</startEdu>
      <endMeas>2</endMeas>
      <endEdu>4095</endEdu>
    </staffStyleAssign>
  </others>
</finale>
)xml";
    std::vector<char> buffer(xml.begin(), xml.end());
    const auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);

    const auto changes = collectChanges(document, 1, calcStaffState(document, SCORE_PARTID, 1, MusicPoint{}));
    ASSERT_EQ(changes.size(), 2u);

    EXPECT_EQ(changes[0].point, MusicPoint(2, Fraction{}));
    EXPECT_EQ(changes[0].previous.transposition.clef, std::nullopt);
    EXPECT_EQ(changes[0].current.transposition.clef, ClefIndex(3));
    EXPECT_EQ(changes[0].previous.fullNameTextId, Cmper(7));
    EXPECT_EQ(changes[0].current.fullNameTextId, Cmper(8));
    EXPECT_EQ(changes[0].current.abbreviatedNameTextId, Cmper(9));
    EXPECT_TRUE(changes[0].previous.showNames);
    EXPECT_FALSE(changes[0].current.showNames);

    EXPECT_EQ(changes[1].point, MusicPoint(3, Fraction{}));
    EXPECT_EQ(changes[1].current.transposition, staff_state::Transposition{});
    EXPECT_EQ(changes[1].current.fullNameTextId, Cmper(7));
    EXPECT_EQ(changes[1].current.abbreviatedNameTextId, Cmper{});
    EXPECT_TRUE(changes[1].current.showNames);
}

TEST(StaffStateMeasureRepeats, OtherNotationHasNoRepeats)
{
    EXPECT_TRUE(collectMeasureRepeats(makeMeasureRepeatDocument({}), 1).empty());
    for (const char* style : {"slashBeats", "rhythmic", "blank", "blankWithRests"}) {
        EXPECT_TRUE(collectMeasureRepeats(makeMeasureRepeatDocument({{style, {2, 4}}}), 1).empty()) << style;
    }
}

TEST(StaffStateMeasureRepeats, OneBarRepeatsCoverEachMeasure)
{
    EXPECT_EQ(measureRepeatGroups(makeMeasureRepeatDocument({{"oneBarRepeat", {2, 4}}})), (MeasureRepeatGroups{{2, 1}, {3, 1}, {4, 1}}));
}

TEST(StaffStateMeasureRepeats, TwoBarRepeatsPairFromTheFirstMarkedMeasure)
{
    const auto repeats = collectMeasureRepeats(makeMeasureRepeatDocument({{"twoBarRepeat", {3, 5}}}), 1);
    ASSERT_EQ(repeats.size(), 2u);
    EXPECT_EQ(repeats[0].startMeasure, 3);
    EXPECT_EQ(repeats[1].startMeasure, 5);
    for (const auto& repeat : repeats) {
        EXPECT_EQ(repeat.length, 2);
        EXPECT_EQ(repeat.conflictingLength, 0);
        EXPECT_FALSE(repeat.reachesBeforeStart());
        EXPECT_FALSE(repeat.extendsPastEnd);
    }
}

TEST(StaffStateMeasureRepeats, RepeatsOutsideTheDocumentAreReported)
{
    const auto repeats = collectMeasureRepeats(makeMeasureRepeatDocument({{"twoBarRepeat", {2, 2}}, {"twoBarRepeat", {6, 6}}}), 1);
    ASSERT_EQ(repeats.size(), 2u);
    EXPECT_TRUE(repeats[0].reachesBeforeStart());
    EXPECT_FALSE(repeats[0].extendsPastEnd);
    EXPECT_FALSE(repeats[1].reachesBeforeStart());
    EXPECT_TRUE(repeats[1].extendsPastEnd);
}

TEST(StaffStateMeasureRepeats, DifferentRepeatInsideAPairIsAConflict)
{
    const auto repeats = collectMeasureRepeats(makeMeasureRepeatDocument({{"twoBarRepeat", {3, 3}}, {"oneBarRepeat", {4, 5}}}), 1);
    ASSERT_EQ(repeats.size(), 2u);
    EXPECT_EQ(repeats[0].conflictingLength, 1);
    EXPECT_EQ(repeats[1].startMeasure, 5);
    EXPECT_EQ(repeats[1].length, 1);
}

TEST(StaffStateMeasureRepeats, AdjacentStylesContinueThePairs)
{
    EXPECT_EQ(
        measureRepeatGroups(makeMeasureRepeatDocument({{"twoBarRepeat", {3, 3}}, {"twoBarRepeat", {4, 6}}})), (MeasureRepeatGroups{{3, 2}, {5, 2}}));
}

TEST(StaffStateMeasureRepeats, StyleInterruptsTheStaffsOwnRepeats)
{
    EXPECT_EQ(measureRepeatGroups(makeMeasureRepeatDocument({{"slashBeats", {3, 4}}}, "oneBarRepeat")),
        (MeasureRepeatGroups{{1, 1}, {2, 1}, {5, 1}, {6, 1}}));
}

TEST(StaffStateMeasureRepeats, ReportsVisibleLayers)
{
    setupTestDataPaths();
    denigma::DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = getInputPath() / "measure_repeats.musx";
    const auto input = denigma::formats::enigmaxml::detail::extractMusxInputData(context.inputFilePath, context);
    const auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(input.primaryBuffer);
    ASSERT_TRUE(document);

    // Measures 7 and 8 have notes in two layers and a style that leaves the second visible. Measures 12 and 13 hide it.
    bool foundVisible = false;
    bool foundHidden = false;
    for (const auto& repeat : collectMeasureRepeats(document, 1)) {
        if (repeat.startMeasure == 7) {
            foundVisible = true;
            EXPECT_TRUE(repeat.showsOtherLayers);
        } else if (repeat.startMeasure == 12) {
            foundHidden = true;
            EXPECT_FALSE(repeat.showsOtherLayers);
        }
    }
    EXPECT_TRUE(foundVisible);
    EXPECT_TRUE(foundHidden);

    staff_state::AlternateNotation notation;
    notation.layer = 1;
    EXPECT_EQ(calcVisibleVoices(document, SCORE_PARTID, 1, 7, notation), (std::vector<staff_state::VisibleVoice>{{LayerIndex(0), 1}}));
    notation.hideOtherNotes = true;
    EXPECT_TRUE(calcVisibleVoices(document, SCORE_PARTID, 1, 7, notation).empty());
}
