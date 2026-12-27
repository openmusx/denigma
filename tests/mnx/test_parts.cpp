/*
 * Copyright (C) 2025, Robert Patterson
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
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/denigma.h"
#include "core/musx_reader.h"
#include "denigma/classify/staff_states.h"
#include "denigma/formats/mnx.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "formats/mnx/mnx.h"
#include "mnxdom.h"
#include "pugixml.hpp"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace denigma;

namespace {

std::optional<unsigned> dynamicGraceIndex(const mnx::part::DynamicGroupBase& dynamic)
{
    if (dynamic.type() == mnx::part::DynamicImmediate::ContentTypeValue) {
        return dynamic.get<mnx::part::DynamicImmediate>().position().graceIndex();
    }
    if (dynamic.type() == mnx::part::DynamicRelative::ContentTypeValue) {
        return dynamic.get<mnx::part::DynamicRelative>().position().graceIndex();
    }
    if (dynamic.type() == mnx::part::DynamicAccent::ContentTypeValue) {
        return dynamic.get<mnx::part::DynamicAccent>().position().graceIndex();
    }
    ADD_FAILURE() << "Unexpected dynamic type: " << dynamic.type();
    return std::nullopt;
}

void checkMeasure1MidMeasureClefs(const mnx::Part& part)
{
    auto measures = part.measures();
    ASSERT_GE(measures.size(), 1);

    for (size_t i = 1; i < measures.size(); ++i) {
        EXPECT_FALSE(measures[i].clefs().has_value()) << measures[i].dump(4);
    }

    auto measure1 = measures[0];
    ASSERT_TRUE(measure1.clefs().has_value()) << measure1.dump(4);

    auto clefs = measure1.clefs().value();
    std::vector<size_t> staff1Clefs;
    for (size_t i = 0; i < clefs.size(); ++i) {
        if (clefs[i].staff() == 1) {
            staff1Clefs.push_back(i);
        }
    }
    ASSERT_EQ(staff1Clefs.size(), 3) << measure1.dump(4);

    auto clef0 = clefs[staff1Clefs[0]];
    EXPECT_EQ(clef0.clef().sign(), mnx::ClefSign::GClef);
    EXPECT_FALSE(clef0.position().has_value());

    auto clef1 = clefs[staff1Clefs[1]];
    EXPECT_EQ(clef1.clef().sign(), mnx::ClefSign::FClef);
    ASSERT_TRUE(clef1.position().has_value());
    EXPECT_EQ(clef1.position()->fraction().numerator(), 1);
    EXPECT_EQ(clef1.position()->fraction().denominator(), 8);

    auto clef2 = clefs[staff1Clefs[2]];
    EXPECT_EQ(clef2.clef().sign(), mnx::ClefSign::CClef);
    ASSERT_TRUE(clef2.position().has_value());
    EXPECT_EQ(clef2.position()->fraction().numerator(), 1);
    EXPECT_EQ(clef2.position()->fraction().denominator(), 2);

    std::vector<size_t> staff2Clefs;
    for (size_t i = 0; i < clefs.size(); ++i) {
        if (clefs[i].staff() == 2) {
            staff2Clefs.push_back(i);
        }
    }
    ASSERT_EQ(staff2Clefs.size(), 1) << measure1.dump(4);

    auto staff2Clef = clefs[staff2Clefs[0]];
    EXPECT_FALSE(staff2Clef.position().has_value());
}

} // namespace

TEST(MnxParts, Measure1MidMeasureClefs)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("meas1_midmeasureclef.musx", inputPath);

    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "meas1_midmeasureclef.mnx");
    auto parts = doc.parts();
    ASSERT_GE(parts.size(), 1);
    checkMeasure1MidMeasureClefs(parts[0]);

    nlohmann::json mnx;
    openJson(inputPath.parent_path() / "meas1_midmeasureclef.mnx", mnx);
    EXPECT_TRUE(mnx.contains("scores")) << mnx.dump(4);
    EXPECT_TRUE(mnx.contains("layouts")) << mnx.dump(4);

    // The piano changes instrument at measure 5 and back at measure 9, each inside a system, so each system changes both
    // staves' part there.
    std::map<std::string, nlohmann::json> staffChangesByLayout;
    for (const auto& page : mnx["scores"][0]["pages"]) {
        for (const auto& system : page["systems"]) {
            if (system.contains("staffChanges")) {
                staffChangesByLayout[system["layout"].get<std::string>()] = system["staffChanges"];
            }
        }
    }
    ASSERT_EQ(staffChangesByLayout.size(), 2u) << mnx["scores"][0].dump(4);
    EXPECT_EQ(staffChangesByLayout["S0-Sys2"], nlohmann::json::parse(R"([
        {"sources": [{"part": "P2", "staff": 1}], "staff": "S0-Sys2.slot1", "start": {"measure": "m5", "position": {"fraction": [0, 1]}}},
        {"sources": [{"part": "P2", "staff": 2}], "staff": "S0-Sys2.slot2", "start": {"measure": "m5", "position": {"fraction": [0, 1]}}}
    ])"));
    EXPECT_EQ(staffChangesByLayout["S0-Sys3"], nlohmann::json::parse(R"([
        {"sources": [{"part": "P1", "staff": 1}], "staff": "S0-Sys3.slot1", "start": {"measure": "m9", "position": {"fraction": [0, 1]}}},
        {"sources": [{"part": "P1", "staff": 2}], "staff": "S0-Sys3.slot2", "start": {"measure": "m9", "position": {"fraction": [0, 1]}}}
    ])"));
}

TEST(MnxParts, MultiInstrumentTest)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("piano3staff.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "piano3staff.mnx");
    auto parts = doc.parts();
    ASSERT_GE(parts.size(), 3);

    EXPECT_EQ(parts.size(), 3);
    EXPECT_EQ(parts[0].name(), "Piccolo");
    EXPECT_EQ(parts[1].name(), "Cello");
    EXPECT_EQ(parts[2].name(), "Piano");
}

TEST(MnxParts, ForcedClef)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("forced_bass_clef_smufl.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "forced_bass_clef_smufl.mnx");
    auto parts = doc.parts();
    ASSERT_GE(parts.size(), 1);

    auto measures = parts[0].measures();
    ASSERT_GE(measures.size(), 2);
    auto measure2 = measures[1];

    /// check whole rest position
    auto m2seqs = measure2.sequences();
    ASSERT_GE(m2seqs.size(), 2);
    auto layer1 = m2seqs[0];
    EXPECT_EQ(layer1.content().size(), 0u);
    ASSERT_TRUE(layer1.fullMeasure().has_value());
    auto fullMeasure = layer1.fullMeasure().value();
    ASSERT_TRUE(fullMeasure.staffPosition().has_value());
    EXPECT_EQ(fullMeasure.staffPosition().value(), 4);

    /// check clefs
    ASSERT_TRUE(measure2.clefs().has_value()) << measure2.dump(4);
    auto clefs = measure2.clefs().value();
    ASSERT_GE(clefs.size(), 1);
    EXPECT_EQ(clefs.size(), 1);
    auto clef = clefs[0];
    EXPECT_EQ(clef.clef().sign(), mnx::ClefSign::FClef);
    EXPECT_EQ(clef.clef().octave(), mnx::OttavaAmountOrZero::NoTransposition);
    EXPECT_FALSE(clef.position().has_value());
}

// clef_forced_after_barline.musx changes to bass clef in measure 5, then restates the same bass
// clef in measure 6 with Finale's forced ("Always") clef display. MNX has no counterpart to
// MusicXML's clef@additional, so the restatement can only be carried by emitting the clef again.
TEST(MnxParts, ForcedClefRestatesPrevailingClef)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("clef_forced_after_barline.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "clef_forced_after_barline.mnx");
    auto parts = doc.parts();
    ASSERT_GE(parts.size(), 1);

    auto measures = parts[0].measures();
    ASSERT_GE(measures.size(), 6);

    // Measure 5 is the clef change itself; measure 6 is the forced restatement of that clef.
    for (size_t measureIndex : {size_t(4), size_t(5)}) {
        SCOPED_TRACE("measure " + std::to_string(measureIndex + 1));
        auto measure = measures[measureIndex];
        ASSERT_TRUE(measure.clefs().has_value()) << measure.dump(4);
        auto clefs = measure.clefs().value();
        ASSERT_EQ(clefs.size(), 1);
        auto clef = clefs[0];
        EXPECT_EQ(clef.clef().sign(), mnx::ClefSign::FClef);
        EXPECT_EQ(clef.clef().octave(), mnx::OttavaAmountOrZero::NoTransposition);
        EXPECT_FALSE(clef.position().has_value());
    }
}

TEST(MnxParts, PartiallyHiddenCue)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("multimeas_cue.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error", "!Semantic validation errors"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });
}

TEST(MnxParts, CueLayer)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("forced_bass_clef.musx", inputPath);
    // The cue notifications are verbose-only, so --verbose is required to observe them.
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx", "--cue-layer", "1", "--no-validate", "--verbose"};
    checkStderr(
        std::vector<std::string>{
            "discarded cue material detected by --cue-layer in measure 2, staff 1, layer 1; MNX does not currently support cues.",
            "discarded 1 cue frames because MNX does not currently support cues.",
        },
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx with cue layer: " << pathString(inputPath); });
}

TEST(MnxParts, MeasureRepeats)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("measure_repeats.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr(
        {
            "Processing",
            pathString(inputPath.filename()),
            "!validation error",
        // A 2-bar repeat in measure 2 would repeat measures 0 and 1, and one in measure 14 would
        // occupy a measure 15 that does not exist. Both are semantic violations in MNX.
            "has a 2-bar repeat in measure 2 that would reach back before the first measure",
            "has a 2-bar repeat in measure 14 that would extend past the last measure",
        // Measure 8 asks for a 1-bar repeat while already covered by the 2-bar repeat in measure 7.
            "has a 1-bar repeat in measure 8 that falls inside the 2-bar repeat beginning in measure 7",
        },
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "measure_repeats.mnx");
    auto parts = doc.parts();
    ASSERT_GE(parts.size(), 1);
    auto measures = parts[0].measures();
    ASSERT_EQ(measures.size(), 14);

    // Finale flags every measure a repeat region covers, but MNX declares a repeat only on the first
    // measure of each group. The 2-bar region over measures 2..4 is an odd number of measures, so its
    // second group begins in measure 4 and takes measure 5, which carries no alternate notation, as
    // its second measure.
    const std::array<std::optional<int>, 14> expectedRepeats = {
        std::nullopt,       // m1
        std::nullopt,       // m2: dropped, reaches back before the start
        std::nullopt,       // m3: second measure of the group beginning in m2
        2,                  // m4
        std::nullopt,       // m5: second measure of the m4 group, unflagged in Finale
        std::nullopt,       // m6
        2,                  // m7
        std::nullopt,       // m8: its own 1-bar repeat is dropped, see above
        1,                  // m9
        2,                  // m10
        std::nullopt,       // m11
        2,                  // m12
        std::nullopt,       // m13
        std::nullopt,        // m14: dropped, extends past the end
    };
    for (size_t x = 0; x < expectedRepeats.size(); x++) {
        const auto measureRepeat = measures[x].measureRepeat();
        const std::string label = "measure " + std::to_string(x + 1);
        if (!expectedRepeats[x]) {
            EXPECT_FALSE(measureRepeat.has_value()) << label << " should have no measure repeat";
            continue;
        }
        ASSERT_TRUE(measureRepeat.has_value()) << label << " should have a measure repeat";
        EXPECT_EQ(measureRepeat->number(), expectedRepeats[x].value()) << label;
    }

    // Alternate notation replaces the entries of the layers it hides, so those layers are not
    // exported in the measures of an exported repeat. The fixture applies repeat styles both with and
    // without "hide other layers", so such a measure is either emptied entirely or keeps the layers
    // the style leaves alone. The repeat in measure 14 is dropped, so its layers are all exported.
    // Measures 1 through 3 hold no entries in the source at all; only measure 1, which has no
    // alternate notation, gets a full-measure rest.
    const std::array<size_t, 14> expectedSequenceCounts = {1, 0, 0, 0, 1, 2, 1, 1, 0, 1, 1, 0, 0, 2};
    for (size_t x = 0; x < expectedSequenceCounts.size(); x++) {
        EXPECT_EQ(measures[x].sequences().size(), expectedSequenceCounts[x]) << "measure " << (x + 1) << " sequence count";
    }
    ASSERT_EQ(measures[0].sequences().size(), 1);
    EXPECT_TRUE(measures[0].sequences()[0].fullMeasure().has_value()) << "measure 1 should be a full-measure rest";
}

namespace {

/// Exports slurs_2voices.musx, lengthened to eight measures, with two-bar repeats on the given measures of each of its
/// two staves, which form one part. A staff whose range is {0, 0} has none.
mnx::Document exportTwoStaffMeasureRepeats(const std::string& outputName, const std::array<std::pair<int, int>, 2>& ranges)
{
    constexpr int measureCount = 8;
    denigma::DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = getInputPath() / "slurs_2voices.musx";
    const auto input = denigma::formats::enigmaxml::detail::extractMusxInputData(context.inputFilePath, context);
    pugi::xml_document source;
    EXPECT_TRUE(source.load_buffer(input.primaryBuffer.data(), input.primaryBuffer.size()));
    auto lastMeasure = source.select_node("//others/measSpec[@cmper='4' and not(@part)]").node();
    EXPECT_TRUE(lastMeasure);
    auto others = lastMeasure.parent();
    for (int measure = 5; measure <= measureCount; ++measure) {
        lastMeasure = others.insert_copy_after(lastMeasure, lastMeasure);
        lastMeasure.attribute("cmper").set_value(measure);
    }
    std::string stylesXml = "<staffStyle cmper=\"900\"><staffLines>5</staffLines><lineSpace>24</lineSpace><altNotation>twoBarRepeat</altNotation>"
                            "<altHideOtherNotes/><styleName>Test</styleName><mask><altNotation/></mask></staffStyle>";
    for (size_t index = 0; index < ranges.size(); ++index) {
        if (ranges[index].first == 0) {
            continue;
        }
        const auto staffId = std::to_string(index + 1);
        others.select_node(("staffSpec[@cmper='" + staffId + "']").c_str()).node().append_child("hasStyles");
        stylesXml += "<staffStyleAssign cmper=\"" + staffId + "\" inci=\"0\"><style>900</style><startMeas>" + std::to_string(ranges[index].first)
                     + "</startMeas><startEdu>0</startEdu><endMeas>" + std::to_string(ranges[index].second)
                     + "</endMeas><endEdu>2147483647</endEdu></staffStyleAssign>";
    }
    EXPECT_TRUE(others.append_buffer(stylesXml.data(), stylesXml.size()));
    const auto path = getOutputPath() / (outputName + ".enigmaxml");
    std::filesystem::create_directories(path.parent_path());
    EXPECT_TRUE(source.save_file(path.c_str()));

    ArgList args = {DENIGMA_NAME, "export", pathString(path), "--mnx"};
    checkStderr(std::vector<std::string>{"!validation error"}, [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0); });
    return mnx::Document::create(getOutputPath() / (outputName + ".mnx"));
}

/// Returns the number of measures in the repeat that each measure of the only part declares, or 0 for none.
std::vector<int> measureRepeatLengths(const mnx::Document& doc)
{
    std::vector<int> result;
    EXPECT_EQ(doc.parts().size(), 1u);
    for (const auto measure : doc.parts()[0].measures()) {
        const auto repeat = measure.measureRepeat();
        result.push_back(repeat ? repeat->number() : 0);
    }
    return result;
}

} // namespace

TEST(MnxParts, MeasureRepeatsNeedTheSameSignOnEveryStaff)
{
    setupTestDataPaths();
    EXPECT_EQ(
        measureRepeatLengths(exportTwoStaffMeasureRepeats("measure_repeats_same", {{{4, 7}, {4, 7}}})), (std::vector<int>{0, 0, 0, 2, 0, 2, 0, 0}));
    // The second pair covers measure 7 on both staves, though only one marks it.
    EXPECT_EQ(
        measureRepeatLengths(exportTwoStaffMeasureRepeats("measure_repeats_odd", {{{4, 6}, {4, 7}}})), (std::vector<int>{0, 0, 0, 2, 0, 2, 0, 0}));
    // Both staves mark measures 5 to 7, but no sign on one covers the same measures as a sign on the other.
    EXPECT_EQ(measureRepeatLengths(exportTwoStaffMeasureRepeats("measure_repeats_offset", {{{4, 7}, {5, 8}}})), (std::vector<int>(8, 0)));
}

TEST(MnxParts, NotesAreExportedWhereTheirMeasureRepeatIsNot)
{
    setupTestDataPaths();
    // Finale lets a layer's stem direction depend on whether other layers show, so the stems and slurs of a measure can
    // face differently behind a repeat sign.
    const auto measuresJson = [](const mnx::Document& doc) {
        auto measures = doc.root().at("parts").at(0).at("measures");
        const auto removeDirections = [](auto& value, auto&& self) -> void {
            if (value.is_object()) {
                value.erase("directionHint");
                value.erase("side");
            }
            if (value.is_structured()) {
                for (auto& child : value) {
                    self(child, self);
                }
            }
        };
        removeDirections(measures, removeDirections);
        return measures;
    };
    const auto plain = measuresJson(exportTwoStaffMeasureRepeats("measure_repeats_none", {{{0, 0}, {0, 0}}}));
    for (size_t index = 0; index < 4; ++index) {
        ASSERT_FALSE(plain.at(index).at("sequences").empty()) << "measure " << index + 1;
    }

    // Measures 3 and 4 have a repeat on both staves, so the notes it replaces are left out.
    const auto same = measuresJson(exportTwoStaffMeasureRepeats("measure_repeats_notes_same", {{{3, 4}, {3, 4}}}));
    EXPECT_TRUE(same.at(2).at("sequences").empty());
    EXPECT_TRUE(same.at(3).at("sequences").empty());

    // None of these repeats can be exported: only one staff has it, the staves are a measure apart, or it reaches back
    // before the first measure.
    const std::array<std::array<std::pair<int, int>, 2>, 3> notExported = {{
        {{{3, 4}, {0, 0}}},
        {{{3, 4}, {4, 5}}},
        {{{1, 2}, {1, 2}}},
    }};
    for (size_t test = 0; test < notExported.size(); ++test) {
        const auto measures = measuresJson(exportTwoStaffMeasureRepeats("measure_repeats_notes_" + std::to_string(test), notExported[test]));
        for (size_t index = 0; index < 4; ++index) {
            SCOPED_TRACE("case " + std::to_string(test) + ", measure " + std::to_string(index + 1));
            EXPECT_FALSE(measures.at(index).contains("measureRepeat"));
            EXPECT_EQ(measures.at(index).at("sequences"), plain.at(index).at("sequences"));
            EXPECT_EQ(measures.at(index).value("beams", nlohmann::ordered_json()), plain.at(index).value("beams", nlohmann::ordered_json()));
        }
    }
}

TEST(MnxParts, MeasureRepeatCounters)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("measure_repeat_counters.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr(
        {
            "Processing",
            pathString(inputPath.filename()),
            "!validation error",
            "!counter ",
        },
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "measure_repeat_counters.mnx");
    auto parts = doc.parts();
    ASSERT_GE(parts.size(), 1);
    auto measures = parts[0].measures();
    ASSERT_EQ(measures.size(), 31);

    // Finale supplies no counter of its own, so the fixture numbers the iterations with text
    // expressions centered over the repeated measures. Two runs of one-bar repeats, each counting
    // from 2 because the measure holding the music being repeated is iteration 1.
    const auto expectedCount = [](size_t measureNumber) -> std::optional<int> {
        if (measureNumber >= 2 && measureNumber <= 11) {
            return static_cast<int>(measureNumber);         // m1 is the music, m2..m11 count 2..11
        }
        if (measureNumber >= 13 && measureNumber <= 19) {
            return static_cast<int>(measureNumber) - 11;    // m12 is the music, m13..m19 count 2..8
        }
        return std::nullopt;
    };
    for (size_t x = 0; x < measures.size(); x++) {
        const size_t measureNumber = x + 1;
        const auto expected = expectedCount(measureNumber);
        const auto measureRepeat = measures[x].measureRepeat();
        const std::string label = "measure " + std::to_string(measureNumber);
        if (!expected) {
            EXPECT_FALSE(measureRepeat.has_value()) << label << " should have no measure repeat";
            continue;
        }
        ASSERT_TRUE(measureRepeat.has_value()) << label << " should have a measure repeat";
        EXPECT_EQ(measureRepeat->number(), 1) << label;
        const auto counter = measureRepeat->counter();
        ASSERT_TRUE(counter.has_value()) << label << " should have a counter";
        EXPECT_EQ(counter->count(), expected.value()) << label;
        // The fixture's counters sit above the staff.
        EXPECT_EQ(counter->placement(), mnx::MultiStaffPlacement::Above) << label;
    }
}

TEST(MnxParts, CountersWithoutTheirRepeatAreText)
{
    setupTestDataPaths();
    denigma::DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = getInputPath() / "measure_repeat_counters.musx";
    const auto input = denigma::formats::enigmaxml::detail::extractMusxInputData(context.inputFilePath, context);
    pugi::xml_document source;
    ASSERT_TRUE(source.load_buffer(input.primaryBuffer.data(), input.primaryBuffer.size()));
    // As two-bar repeats, the signs start in measures 2, 4, 6, 8 and 10. The first would reach back before measure 1.
    int styleCount = 0;
    for (const auto& selected : source.select_nodes("//staffStyle/altNotation[text()='oneBarRepeat']")) {
        selected.node().text().set("twoBarRepeat");
        ++styleCount;
    }
    ASSERT_GT(styleCount, 0);
    const auto path = getOutputPath() / "measure_repeat_counters_as_text.enigmaxml";
    std::filesystem::create_directories(path.parent_path());
    ASSERT_TRUE(source.save_file(path.c_str()));
    ArgList args = {DENIGMA_NAME, "export", pathString(path), "--mnx"};
    checkStderr(std::vector<std::string>{"!validation error", "!counter "}, [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0); });
    const auto doc = mnx::Document::create(getOutputPath() / "measure_repeat_counters_as_text.mnx");

    const auto measures = doc.root().at("parts").at(0).at("measures");
    for (int measureNumber = 2; measureNumber <= 11; ++measureNumber) {
        SCOPED_TRACE("measure " + std::to_string(measureNumber));
        const auto& measure = measures.at(size_t(measureNumber - 1));
        const bool declaresRepeat = measureNumber >= 4 && measureNumber % 2 == 0;
        ASSERT_EQ(measure.contains("measureRepeat"), declaresRepeat);
        EXPECT_EQ(measure.contains("text"), !declaresRepeat);
        if (declaresRepeat) {
            EXPECT_EQ(measure.at("measureRepeat").at("counter").at("count"), measureNumber);
        } else {
            ASSERT_EQ(measure.at("text").size(), 1u);
            EXPECT_NE(measure.at("text").at(0).dump().find(std::to_string(measureNumber)), std::string::npos) << measure.at("text").dump();
        }
    }
}

namespace {

/// The length of an MNX note value quantity, as a fraction of a whole note.
musx::util::Fraction quantityLength(const nlohmann::json& quantity)
{
    static const std::map<std::string, int> wholesPerBase = {
        {"breve", -2}, {"whole", 1}, {"half", 2}, {"quarter", 4}, {"eighth", 8}, {"16th", 16}, {"32nd", 32}};
    const int divisor = wholesPerBase.at(quantity["duration"]["base"].get<std::string>());
    musx::util::Fraction value = divisor < 0 ? musx::util::Fraction(-divisor) : musx::util::Fraction(1, divisor);
    musx::util::Fraction dotValue = value;
    for (int dot = 0; dot < quantity["duration"].value("dots", 0); dot++) {
        dotValue /= 2;
        value += dotValue;
    }
    return value * quantity.value("multiple", 1);
}

/// The factor by which a tuplet scales its content.
musx::util::Fraction tupletScale(const nlohmann::json& tuplet)
{
    return quantityLength(tuplet["outer"]) / quantityLength(tuplet["inner"]);
}

} // namespace

TEST(MnxParts, StaffPositionsAreInMeasureTime)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("indtime_clefchange.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    nlohmann::json mnx;
    openJson(inputPath.parent_path() / "indtime_clefchange.mnx", mnx);
    const auto& measures = mnx["parts"][1]["measures"];
    ASSERT_GE(measures.size(), 3u);
    const auto fraction = [](const nlohmann::json& position) {
        return musx::util::Fraction(position["fraction"][0].get<int>(), position["fraction"][1].get<int>());
    };

    // The 6/8 staff's entries go in an invisible tuplet that fits its 3 quarters into the 2/4 measure's 2.
    for (size_t index = 1; index <= 2; index++) {
        const auto& content = measures[index]["sequences"][0]["content"];
        ASSERT_EQ(content.size(), 1u) << "measure " << index + 1;
        const auto& tuplet = content[0];
        EXPECT_EQ(tuplet["type"], "tuplet");
        EXPECT_EQ(quantityLength(tuplet["inner"]), musx::util::Fraction(3, 4));
        EXPECT_EQ(quantityLength(tuplet["outer"]), musx::util::Fraction(1, 2));
        EXPECT_EQ(tuplet["bracket"], "no");
        EXPECT_EQ(tuplet.value("showNumber", "noNumber"), "noNumber");
        EXPECT_EQ(tuplet.value("showValue", "noNumber"), "noNumber");
        EXPECT_FALSE(tuplet.contains("placement"));
    }

    // The 6/8 staff's positions are its own (3072 Edus to the measure) scaled into the 2/4 measure (2048 Edus).
    // Measure 2: one line from staff Edu 512 to 2048.
    const auto& staffConfigs = measures[1]["staffConfigs"];
    ASSERT_EQ(staffConfigs.size(), 2u);
    EXPECT_EQ(fraction(staffConfigs[0]["position"]), musx::util::Fraction(1, 12));
    EXPECT_EQ(fraction(staffConfigs[1]["position"]), musx::util::Fraction(1, 3));
    // Measure 3: a clef and a dynamic at staff Edu 1024, an expression at 1536, and measure text at 2156.
    ASSERT_EQ(measures[2]["clefs"].size(), 1u);
    EXPECT_EQ(fraction(measures[2]["clefs"][0]["position"]), musx::util::Fraction(1, 6));
    ASSERT_EQ(measures[2]["dynamics"].size(), 1u);
    EXPECT_EQ(fraction(measures[2]["dynamics"][0]["position"]), musx::util::Fraction(1, 6));
    std::vector<musx::util::Fraction> textPositions;
    for (const auto& text : measures[2]["text"]) {
        textPositions.push_back(fraction(text["position"]));
    }
    std::sort(textPositions.begin(), textPositions.end());
    EXPECT_EQ(textPositions,
        (std::vector<musx::util::Fraction>{musx::util::Fraction(1, 4), musx::util::Fraction::fromEdu(2156) * musx::util::Fraction(2, 3)}));
}

TEST(MnxParts, IndependentTimeMatchesHiddenMeasureTuplet)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("indtime_fake2real.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    nlohmann::json mnx;
    openJson(inputPath.parent_path() / "indtime_fake2real.mnx", mnx);
    const auto& measures = mnx["parts"][1]["measures"];
    ASSERT_EQ(measures.size(), 2u);

    // Measure 1 is 4/4 with a 12/8 display time signature and a hidden tuplet of 4 dotted quarters in the time of 4 quarters.
    // Measure 2 is a real 12/8. Both should export as the same music.
    const std::function<nlohmann::json(const nlohmann::json&)> withoutIds = [&](const nlohmann::json& value) {
        if (value.is_object()) {
            nlohmann::json result = nlohmann::json::object();
            for (const auto& [key, member] : value.items()) {
                if (key != "id") {
                    result[key] = withoutIds(member);
                }
            }
            return result;
        }
        if (value.is_array()) {
            nlohmann::json result = nlohmann::json::array();
            for (const auto& member : value) {
                result.push_back(withoutIds(member));
            }
            return result;
        }
        return value;
    };
    // The two tuplets may state their ratios in different note values, so they are compared by the factor they scale by.
    auto first = withoutIds(measures[0]["sequences"]);
    auto second = withoutIds(measures[1]["sequences"]);
    ASSERT_EQ(first.size(), 1u);
    ASSERT_EQ(second.size(), 1u);
    auto& firstTuplet = first[0]["content"][0];
    auto& secondTuplet = second[0]["content"][0];
    ASSERT_EQ(firstTuplet["type"], "tuplet");
    ASSERT_EQ(secondTuplet["type"], "tuplet");
    EXPECT_EQ(tupletScale(firstTuplet), tupletScale(secondTuplet));
    EXPECT_EQ(tupletScale(firstTuplet), musx::util::Fraction(2, 3));
    for (auto* tuplet : {&firstTuplet, &secondTuplet}) {
        tuplet->erase("inner");
        tuplet->erase("outer");
    }
    EXPECT_EQ(first, second) << first.dump(4) << "\n" << second.dump(4);
}

TEST(MnxParts, DynamicAccentAffixes)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("slurs_2voices.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "slurs_2voices.mnx");
    auto parts = doc.parts();
    ASSERT_GE(parts.size(), 1);
    auto measures = parts[0].measures();
    ASSERT_GE(measures.size(), 2);

    // Measure 2 carries an "fz". MNX defaults accentPrefix to "s" and accentSuffix to "z", so an
    // accent that leaves them out reads as "sfz". Both must be written for this to say "fz".
    ASSERT_TRUE(measures[1].dynamics().has_value());
    auto dynamics = measures[1].dynamics().value();
    ASSERT_GE(dynamics.size(), 1);
    ASSERT_EQ(dynamics[0].type(), mnx::part::DynamicAccent::ContentTypeValue) << "the fz should export as an accent";
    auto accent = dynamics[0].get<mnx::part::DynamicAccent>();
    EXPECT_EQ(accent.value(), mnx::DynamicValue::f);
    EXPECT_EQ(accent.accentPrefix(), mnx::DynamicPrefix::None);
    EXPECT_EQ(accent.accentSuffix(), mnx::DynamicSuffix::z);
    EXPECT_FALSE(accent.residualValue().has_value());
}

TEST(MnxParts, MultistaffTextAndDynamicPositions)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("slurs_2staves.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "slurs_2staves.mnx");
    auto measures = doc.parts()[0].measures();
    ASSERT_GE(measures.size(), 3);

    // Measure 1 has a dynamic above staff 2, and measure 3 one below staff 1: both are between the staves.
    ASSERT_TRUE(measures[0].dynamics().has_value());
    EXPECT_EQ(measures[0].dynamics().value()[0].staff(), 2);
    EXPECT_EQ(measures[0].dynamics().value()[0].placement(), mnx::MultiStaffPlacement::Between);
    ASSERT_TRUE(measures[2].dynamics().has_value());
    EXPECT_FALSE(measures[2].dynamics().value()[0].staff().has_value());
    EXPECT_EQ(measures[2].dynamics().value()[0].placement(), mnx::MultiStaffPlacement::Between);

    // Expression text follows the same rule as dynamics: staff 1 is omitted.
    ASSERT_TRUE(measures[2].text().has_value());
    auto texts = measures[2].text().value();
    ASSERT_EQ(texts.size(), 2);
    EXPECT_EQ(texts[0].id_or(""), "m3.textExp4.inci2");
    EXPECT_FALSE(texts[0].staff().has_value());
    EXPECT_EQ(texts[0].placement(), mnx::MultiStaffPlacement::Between);
    EXPECT_EQ(texts[1].id_or(""), "m3.textExp2.inci0");
    EXPECT_EQ(texts[1].staff(), 2);
    EXPECT_EQ(texts[1].placement(), mnx::MultiStaffPlacement::Below);
}

TEST(MnxParts, StaffPolicies)
{
    using namespace denigma::formats::mnx::detail;
    const auto positioned = [](std::optional<int> staff, VerticalPlacement placement, std::optional<std::string> voice, MnxStaffPolicy policy) {
        mnx::Document doc;
        auto measure = doc.parts().append().measures().append();
        auto text = measure.ensure_text().append();
        setMultiStaffPosition(text, staff, placement, voice, policy);
        return nlohmann::json::parse(text.dump());
    };
    using enum MnxStaffPolicy;

    auto json = positioned(1, VerticalPlacement::Below, std::nullopt, OmitFirstUnlessVoiced);
    EXPECT_FALSE(json.contains("staff"));
    EXPECT_EQ(json["placement"], "between");

    json = positioned(1, VerticalPlacement::Above, std::nullopt, AlwaysInMultistaff);
    EXPECT_EQ(json["staff"], 1);
    EXPECT_EQ(json["placement"], "above");

    json = positioned(2, VerticalPlacement::Above, std::nullopt, AlwaysInMultistaff);
    EXPECT_EQ(json["staff"], 2);
    EXPECT_EQ(json["placement"], "between");

    // A single-staff part never names its staff unless a voice is named.
    json = positioned(std::nullopt, VerticalPlacement::Below, std::nullopt, AlwaysInMultistaff);
    EXPECT_FALSE(json.contains("staff"));
    EXPECT_EQ(json["placement"], "below");

    json = positioned(1, VerticalPlacement::Above, "v1", OmitFirstUnlessVoiced);
    EXPECT_EQ(json["staff"], 1);
    EXPECT_EQ(json["voice"], "v1");
}

TEST(MnxParts, DynamicsGraceIndices)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("grace_indices.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "grace_indices.mnx");
    auto parts = doc.parts();
    ASSERT_GE(parts.size(), 1);

    auto measures = parts[0].measures();
    ASSERT_GE(measures.size(), 4);

    {
        auto measure = measures[1];
        ASSERT_TRUE(measure.dynamics().has_value());
        auto dynamics = measure.dynamics().value();
        ASSERT_GE(dynamics.size(), 2);
        EXPECT_EQ(dynamicGraceIndex(dynamics[0]), std::nullopt);
        EXPECT_EQ(dynamicGraceIndex(dynamics[1]), unsigned{0});
    }

    {
        auto measure = measures[2];
        ASSERT_TRUE(measure.dynamics().has_value());
        auto dynamics = measure.dynamics().value();
        ASSERT_GE(dynamics.size(), 4);
        EXPECT_EQ(dynamicGraceIndex(dynamics[0]), unsigned{3});
        EXPECT_EQ(dynamicGraceIndex(dynamics[1]), unsigned{2});
        EXPECT_EQ(dynamicGraceIndex(dynamics[2]), unsigned{1});
        EXPECT_EQ(dynamicGraceIndex(dynamics[3]), unsigned{0});
    }

    {
        auto measure = measures[3];
        ASSERT_TRUE(measure.dynamics().has_value());
        auto dynamics = measure.dynamics().value();
        ASSERT_GE(dynamics.size(), 1);
        EXPECT_EQ(dynamicGraceIndex(dynamics[0]), unsigned{0});
    }
}

TEST(MnxParts, PercussionClef)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("drumset.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    nlohmann::json mnx;
    openJson(inputPath.parent_path() / "drumset.mnx", mnx);
    // The staff changes from drum set to violin in measure 2, so the drum set is the first of two parts.
    ASSERT_EQ(mnx["parts"].size(), 2u);
    const auto& part = mnx["parts"][0];
    EXPECT_FALSE(part.contains("smuflFont")) << "a music font belongs at the global level, not on a part";

    const auto& clefs = part["measures"][0]["clefs"];
    ASSERT_EQ(clefs.size(), 1u) << part["measures"][0].dump(4);
    const auto& clef = clefs[0]["clef"];
    EXPECT_EQ(clef["sign"], "P");
    EXPECT_EQ(clef["staffPosition"], 0);
    EXPECT_EQ(clef.value("glyph", ""), "unpitchedPercussionClef1");
    EXPECT_FALSE(clef.contains("hide"));

    // Finale's Part 1 has one system, covering measure 1 only. The MNX system runs to the end of the piece, so it
    // carries the change to the violin in measure 2.
    ASSERT_EQ(mnx["scores"].size(), 2u);
    const auto& partScore = mnx["scores"][1];
    ASSERT_EQ(partScore["pages"].size(), 1u);
    const auto& systems = partScore["pages"][0]["systems"];
    ASSERT_EQ(systems.size(), 1u) << partScore.dump(4);
    EXPECT_EQ(systems[0]["staffChanges"], nlohmann::json::parse(R"([
        {"staff": "S1-Sys1.slot1", "start": {"measure": "m2", "position": {"fraction": [0, 1]}}, "sources": [{"part": "P2"}]}
    ])"))
        << systems[0].dump(4);
}

TEST(MnxParts, TablatureStringsAndFrets)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("tablature.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    nlohmann::json doc;
    openJson(inputPath.parent_path() / "tablature.mnx", doc);
    const auto& parts = doc["parts"];
    ASSERT_GE(parts.size(), 6u);
    const auto stringNames = [](const nlohmann::json& measure) {
        std::vector<std::string> result;
        for (const auto& string : measure["stringConfigs"][0]["config"]["strings"]) {
            const auto& pitch = string["pitch"];
            result.push_back(pitch["step"].get<std::string>() + std::to_string(pitch.value("alter", 0)) + std::to_string(pitch["octave"].get<int>()));
        }
        return result;
    };
    const auto firstNotes = [](const nlohmann::json& measure) {
        std::vector<nlohmann::json> result;
        for (const auto& event : measure["sequences"][0]["content"]) {
            for (const auto& note : event.value("notes", nlohmann::json::array())) {
                result.push_back(note);
            }
        }
        return result;
    };

    // Chromatic frets: the reader works out each fret from the string config, so only the string is written.
    const auto& guitar = parts[0]["measures"][0];
    EXPECT_EQ(stringNames(guitar), (std::vector<std::string>{"E04", "B03", "G03", "D03", "A02", "E02"}));
    const auto guitarNotes = firstNotes(guitar);
    ASSERT_GE(guitarNotes.size(), 3u);
    EXPECT_EQ(guitarNotes[0]["tab"], nlohmann::json({{"string", 6}}));
    EXPECT_EQ(guitarNotes[2]["tab"], nlohmann::json({{"string", 4}}));

    // A capo raises every string of the config, and a note below the capo has no string.
    const auto& capo = parts[1]["measures"][0];
    EXPECT_EQ(stringNames(capo), (std::vector<std::string>{"F14", "C14", "A03", "E03", "B02", "F12"}));
    const auto capoNotes = firstNotes(capo);
    ASSERT_GE(capoNotes.size(), 2u);
    EXPECT_FALSE(capoNotes[0].contains("tab"));
    EXPECT_EQ(capoNotes[1]["tab"], nlohmann::json({{"string", 6}}));

    // Diatonic frets cannot be worked out from the pitch, so the fret is written.
    const auto& dulcimer = parts[3]["measures"][0];
    EXPECT_EQ(stringNames(dulcimer), (std::vector<std::string>{"D03", "A03", "D04"}));
    const auto dulcimerNotes = firstNotes(dulcimer);
    ASSERT_GE(dulcimerNotes.size(), 3u);
    EXPECT_EQ(dulcimerNotes[1]["tab"], nlohmann::json({{"fret", 4}, {"string", 1}}));
    EXPECT_EQ(dulcimerNotes[2]["tab"], nlohmann::json({{"fret", 7}, {"string", 1}}));

    // A staff style that turns a staff into tablature changes it to the guitar's part, which starts a string config where
    // the style begins. The part of the instrument the staff plays before it has none.
    ASSERT_GE(parts.size(), 7u);
    for (const auto& measure : parts[5]["measures"]) {
        EXPECT_FALSE(measure.contains("stringConfigs")) << measure.dump(4);
    }
    const auto& styled = parts[6]["measures"];
    EXPECT_FALSE(styled[0].contains("stringConfigs"));
    ASSERT_TRUE(styled[2].contains("stringConfigs"));
    EXPECT_EQ(stringNames(styled[2]), (std::vector<std::string>{"E04", "B03", "G03", "D03", "A02", "E02"}));
}

TEST(MnxParts, StaffConfigsFollowStaffStyles)
{
    setupTestDataPaths();

    Buffer buffer;
    readFile(getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml"), buffer);
    std::string xml(buffer.begin(), buffer.end());

    const std::string staffNeedle = "<staffSpec cmper=\"1\">";
    const auto staffPos = xml.find(staffNeedle);
    ASSERT_NE(staffPos, std::string::npos);
    xml.insert(staffPos + staffNeedle.size(), "<hasStyles/>");

    // Style 1 draws one staff line: all of measure 1, then the third beat of measure 2. Style 2
    // changes only the transposition, on the first beat of measure 2.
    const std::string partNeedle = "<partDef cmper=\"0\">";
    const auto partPos = xml.find(partNeedle);
    ASSERT_NE(partPos, std::string::npos);
    xml.insert(partPos, R"xml(<staffStyle cmper="1">
      <staffLines>1</staffLines>
      <lineSpace>24</lineSpace>
      <styleName>One line</styleName>
      <mask><staffType/></mask>
    </staffStyle>
    <staffStyle cmper="2">
      <staffLines>5</staffLines>
      <lineSpace>24</lineSpace>
      <transposition><keysig><interval>3</interval><adjust>-1</adjust></keysig></transposition>
      <styleName>Transposed</styleName>
      <mask><transposition/></mask>
    </staffStyle>
    <staffStyleAssign cmper="1" inci="0">
      <style>1</style>
      <startMeas>1</startMeas>
      <startEdu>0</startEdu>
      <endMeas>1</endMeas>
      <endEdu>4095</endEdu>
    </staffStyleAssign>
    <staffStyleAssign cmper="1" inci="1">
      <style>1</style>
      <startMeas>2</startMeas>
      <startEdu>2048</startEdu>
      <endMeas>2</endMeas>
      <endEdu>3071</endEdu>
    </staffStyleAssign>
    <staffStyleAssign cmper="1" inci="2">
      <style>2</style>
      <startMeas>2</startMeas>
      <startEdu>0</startEdu>
      <endMeas>2</endMeas>
      <endEdu>1023</endEdu>
    </staffStyleAssign>
    )xml");

    // The transposition style must take effect for its missing staff config to mean anything.
    std::vector<char> xmlBuffer(xml.begin(), xml.end());
    const auto musxDocument = musx::factory::DocumentFactory::create<MusxReader>(xmlBuffer);
    const auto transposedState = classify::calcStaffState(musxDocument, musx::dom::SCORE_PARTID, 1, musx::dom::MusicPoint(2, {}));
    EXPECT_NE(transposedState.transposition, classify::staff_state::Transposition{});

    denigma::ConverterRegistry registry;
    denigma::formats::mnx::registerConverters(registry);
    const auto* converter = registry.find(denigma::FormatId::EnigmaXml, denigma::FormatId::MnxJson);
    ASSERT_NE(converter, nullptr);

    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = "staff_configs.enigmaxml";
    const auto result =
        converter->convert(std::as_bytes(std::span<const char>(xml.data(), xml.size())), output, denigma::ConversionRequest{&options});
    for (const auto& diagnostic : result.diagnostics()) {
        ADD_FAILURE() << diagnostic.message;
    }

    const auto mnx = nlohmann::json::parse(output.str());
    ASSERT_EQ(mnx["parts"].size(), 1u);
    const auto& measures = mnx["parts"][0]["measures"];
    ASSERT_EQ(measures.size(), 2u);

    const auto& measure1 = measures[0];
    ASSERT_TRUE(measure1.contains("staffConfigs")) << measure1.dump(4);
    ASSERT_EQ(measure1["staffConfigs"].size(), 1u) << measure1.dump(4);
    EXPECT_EQ(measure1["staffConfigs"][0], nlohmann::json::parse(R"({"config":{"lines":1}})"));

    // A return to five lines states the count. The transposition ending on the second beat changes
    // nothing a staff config carries, so it writes no config.
    const auto& measure2 = measures[1];
    ASSERT_TRUE(measure2.contains("staffConfigs")) << measure2.dump(4);
    EXPECT_EQ(measure2["staffConfigs"], nlohmann::json::parse(R"([
        {"config":{"lines":5}},
        {"config":{"lines":1},"position":{"fraction":[1,2]}},
        {"config":{"lines":5},"position":{"fraction":[3,4]}}
    ])"))
        << measure2.dump(4);
}

// techniques.musx changes staff 1 from violin to viola at the start of measure 4. Moved to the third beat, the change
// still starts at the beginning of measure 4: the viola's part has all of it, and the system's staff changes part there.
TEST(MnxParts, MidMeasureInstrumentChangeStartsAtTheBarline)
{
    setupTestDataPaths();
    std::filesystem::path musxPath;
    copyInputToOutput("techniques.musx", musxPath);
    denigma::DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = musxPath;
    const auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(musxPath, denigmaContext);
    std::string xml(inputData.primaryBuffer.begin(), inputData.primaryBuffer.end());
    const auto assignPos = xml.find("<staffStyleAssign cmper=\"1\" inci=\"0\">");
    ASSERT_NE(assignPos, std::string::npos);
    const std::string startNeedle = "<startMeas>4</startMeas>";
    const auto startPos = xml.find(startNeedle, assignPos);
    ASSERT_NE(startPos, std::string::npos);
    xml.insert(startPos + startNeedle.size(), "<startEdu>2048</startEdu>");

    denigma::ConverterRegistry registry;
    denigma::formats::mnx::registerConverters(registry);
    const auto* converter = registry.find(denigma::FormatId::EnigmaXml, denigma::FormatId::MnxJson);
    ASSERT_NE(converter, nullptr);
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = "techniques.musx";
    converter->convert(std::as_bytes(std::span<const char>(xml.data(), xml.size())), output, denigma::ConversionRequest{&options});
    const auto mnx = nlohmann::json::parse(output.str());

    ASSERT_GE(mnx["parts"].size(), 2u);
    EXPECT_EQ(mnx["parts"][0]["name"], "Violin");
    EXPECT_EQ(mnx["parts"][1]["name"], "Viola");
    EXPECT_TRUE(mnx["parts"][0]["measures"][3].value("sequences", nlohmann::json::array()).empty()) << mnx["parts"][0]["measures"][3].dump(4);
    const auto& viola = mnx["parts"][1]["measures"][3]["sequences"];
    ASSERT_EQ(viola.size(), 1u) << viola.dump(4);
    const auto& violaContent = viola[0]["content"];
    ASSERT_EQ(violaContent.size(), 3u) << violaContent.dump(4);
    EXPECT_EQ(violaContent[0]["id"], "ev157");
    EXPECT_EQ(violaContent[1]["id"], "ev158");
    EXPECT_EQ(violaContent[2]["id"], "ev159");

    // The score's second system starts at measure 4, so it draws from the viola's part from its start.
    const nlohmann::json* layoutStaff = nullptr;
    std::function<void(const nlohmann::json&)> findStaff = [&](const nlohmann::json& node) {
        if (node.is_object() && node.value("type", "") == "staff" && node.value("id", "") == "S0-Sys2.slot1") {
            layoutStaff = &node;
        } else if (node.is_object() || node.is_array()) {
            for (const auto& child : node) {
                findStaff(child);
            }
        }
    };
    findStaff(mnx["layouts"]);
    ASSERT_NE(layoutStaff, nullptr) << mnx["layouts"].dump(4);
    EXPECT_EQ((*layoutStaff)["sources"][0]["part"], "P2") << layoutStaff->dump(4);
}
