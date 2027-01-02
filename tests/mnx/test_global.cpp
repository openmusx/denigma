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
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "core/denigma.h"
#include "core/musx_reader.h"
#include "mnxdom.h"
#include "gtest/gtest.h"

namespace mnxdom = ::mnx;
#include "formats/mnx/mnx.h"
#include "musx/musx.h"
#include "pugixml.hpp"
#include "test_utils.h"

using namespace denigma;
using namespace musx::dom;

TEST(MnxGlobal, MetronomeMarkUsesDisplayedTempoWithoutPlayback)
{
    classify::expression::MetronomeMark mark;
    mark.noteType = NoteType::Half;
    mark.noteGlyphName = "metNoteHalfUp";
    mark.augmentationDots = 2;
    mark.displayedBeatsPerMinute = 72;

    const auto tempo = formats::mnx::detail::mnxTempoFromMetronomeMark(mark);
    EXPECT_DOUBLE_EQ(tempo.bpm, 72);
    EXPECT_EQ(tempo.noteValue.base, mnxdom::NoteValueBase::Half);
    EXPECT_EQ(tempo.noteValue.dots, 2u);
}

TEST(MnxGlobal, PlaybackTempoKeepsABeatUnitMnxCanSpell)
{
    const auto dottedQuarter = formats::mnx::detail::mnxTempoFromPlayback(72, Edu(NoteType::Quarter) + Edu(NoteType::Eighth));
    EXPECT_DOUBLE_EQ(dottedQuarter.bpm, 72);
    EXPECT_EQ(dottedQuarter.noteValue.base, mnxdom::NoteValueBase::Quarter);
    EXPECT_EQ(dottedQuarter.noteValue.dots, 1u);

    const auto sixteenth = formats::mnx::detail::mnxTempoFromPlayback(160, Edu(NoteType::Note16th));
    EXPECT_DOUBLE_EQ(sixteenth.bpm, 160);
    EXPECT_EQ(sixteenth.noteValue.base, mnxdom::NoteValueBase::Note16th);
    EXPECT_EQ(sixteenth.noteValue.dots, 0u);
}

TEST(MnxGlobal, PlaybackTempoRestatesABeatUnitMnxCannotSpellInQuarterNotes)
{
    // A quarter-note triplet beat: three of them span a half note, so it is no note value at all.
    const Edu tripletQuarter = Edu(NoteType::Half) / 3;
    const auto tempo = formats::mnx::detail::mnxTempoFromPlayback(90, tripletQuarter);

    EXPECT_EQ(tempo.noteValue.base, mnxdom::NoteValueBase::Quarter);
    EXPECT_EQ(tempo.noteValue.dots, 0u);
    EXPECT_DOUBLE_EQ(tempo.bpm, 90.0 * double(tripletQuarter) / double(Edu(NoteType::Quarter)));
    EXPECT_NE(tempo.bpm, std::round(tempo.bpm)) << "the restated tempo should keep its fractional part";
}

TEST(MnxGlobal, PlaybackTempoRestatesAnOutOfRangeBeatUnitInQuarterNotes)
{
    const auto tempo = formats::mnx::detail::mnxTempoFromPlayback(60, Edu(NoteType::Maxima) * 2);
    EXPECT_EQ(tempo.noteValue.base, mnxdom::NoteValueBase::Quarter);
    EXPECT_DOUBLE_EQ(tempo.bpm, 60.0 * double(Edu(NoteType::Maxima) * 2) / double(Edu(NoteType::Quarter)));
}

TEST(MnxGlobal, MetronomeMarkFixtureExportsTheTempoFinalePlays)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("metronome_marks.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    const auto doc = mnxdom::Document::create(inputPath.parent_path() / "metronome_marks.mnx");
    const auto measures = doc.global().measures();
    ASSERT_EQ(measures.size(), 4u);

    struct ExpectedTempo
    {
        double bpm;
        mnxdom::NoteValueBase base;
        unsigned dots;
    };
    // Measures 1 and 2 export the quarter and the plain half their playback settings hold, not the
    // eighth and double-dotted half they display. Measures 3 and 4 have no playback settings at all
    // and fall back to the equation they display; measure 4 draws its note and equals sign as one
    // glyph.
    const std::array<ExpectedTempo, 4> expected{{{72, mnxdom::NoteValueBase::Quarter, 0}, {104, mnxdom::NoteValueBase::Half, 0},
        {120, mnxdom::NoteValueBase::Whole, 0}, {126, mnxdom::NoteValueBase::Quarter, 0}}};

    for (size_t i = 0; i < expected.size(); ++i) {
        const auto tempos = measures[i].tempos();
        ASSERT_TRUE(tempos) << "measure " << (i + 1);
        ASSERT_EQ(tempos->size(), 1u) << "measure " << (i + 1);
        const auto tempo = tempos->front();
        EXPECT_DOUBLE_EQ(tempo.bpm(), expected[i].bpm) << "measure " << (i + 1);
        EXPECT_EQ(tempo.value().base(), expected[i].base) << "measure " << (i + 1);
        EXPECT_EQ(tempo.value().dots(), expected[i].dots) << "measure " << (i + 1);
    }
}

TEST(MnxGlobal, Tempos)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("tempo_text_shape.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnxdom::Document::create(inputPath.parent_path() / "tempo_text_shape.mnx");
    auto measures = doc.global().measures();
    ASSERT_GE(measures.size(), 1) << "should be at least one measure";
    auto tempos = measures[0].tempos();
    ASSERT_TRUE(tempos.has_value()) << "should have tempos in the first measure";
    ASSERT_EQ(tempos.value().size(), 2) << "should have 2 tempos in the first measure";

    auto testTempo = [&](auto tempo, double bpm, int numerator, int denominator) {
        EXPECT_DOUBLE_EQ(tempo.bpm(), bpm);
        if (tempo.location().has_value()) {
            EXPECT_EQ(tempo.location().value().fraction().numerator(), numerator);
            EXPECT_EQ(tempo.location().value().fraction().denominator(), denominator);
        } else {
            EXPECT_EQ(numerator, 0);
            EXPECT_EQ(denominator, 1);
        }
    };
    {
        auto tempo = tempos.value()[0];
        EXPECT_FALSE(tempo.location().has_value());
        testTempo(tempo, 73, 0, 1);
    }
    {
        auto tempo = tempos.value()[1];
        EXPECT_TRUE(tempo.location().has_value());
        testTempo(tempo, 71, 1, 2);
    }
}

TEST(MnxGlobal, TempoToolChanges)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("tempo_changes.musx", inputPath);
    {
        ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--enigmaxml"};
        checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to enigmaxml: " << pathString(inputPath); });
    }
    {
        ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx", "--include-tempo-tool"};
        checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });
    }

    std::vector<char> xmlBuf;
    readFile(inputPath.parent_path() / "tempo_changes.enigmaxml", xmlBuf);
    auto musxDoc = musx::factory::DocumentFactory::create<MusxReader>(xmlBuf);
    ASSERT_TRUE(musxDoc);

    auto mnxDoc = mnxdom::Document::create(inputPath.parent_path() / "tempo_changes.mnx");
    auto measures = mnxDoc.global().measures();
    ASSERT_GE(measures.size(), 4) << "should be at least 4 measures";

    for (size_t x = 0; x < 4; x++) {
        auto musxTempoChanges = musxDoc->getOthers()->getArray<others::TempoChange>(SCORE_PARTID, static_cast<Cmper>(x + 1));
        auto mnxTempoChanges = measures[x].tempos();
        ASSERT_GT(musxTempoChanges.size(), 0);
        ASSERT_TRUE(mnxTempoChanges);
        ASSERT_EQ(musxTempoChanges.size(), mnxTempoChanges->size());
        for (size_t y = 0; y < musxTempoChanges.size(); y++) {
            auto musxDura = musx::util::Fraction::fromEdu(musxTempoChanges[y]->eduPosition);
            musx::util::Fraction mnxDura;
            if (const auto location = mnxTempoChanges->at(y).location()) {
                mnxDura = formats::mnx::detail::fractionFromMnxFraction(location->fraction());
            }
            EXPECT_EQ(musxDura, mnxDura) << "measure positions are not the same";
        }
    }
}

TEST(MnxGlobal, CompositeTime)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("timesigs_composite.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnxdom::Document::create(inputPath.parent_path() / "timesigs_composite.mnx");
    auto measures = doc.global().measures();
    ASSERT_GE(measures.size(), 1) << "should be at least one measure";

    auto time = measures[0].time();
    ASSERT_TRUE(time);
    EXPECT_EQ(time.value().count(), 133);
    EXPECT_EQ(time.value().unit(), mnxdom::TimeSignatureUnit::Value32nd);
}

namespace {

struct ExpectedTime
{
    int count;
    mnxdom::TimeSignatureUnit unit;
    std::optional<mnxdom::TimeSignatureDisplay> display;
};

/// @brief Verifies the `time` object of each global measure. A `std::nullopt` entry means the measure
/// carries the previous measure's time signature forward and must not emit a `time` object of its own.
/// @param expectCleanValidation Pass false for a document with a known, unrelated semantic validation error.
void checkGlobalTimes(const std::string& fileName, const std::vector<std::optional<ExpectedTime>>& expected)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput(fileName + ".musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto displayName = [](const std::optional<mnxdom::TimeSignatureDisplay>& display) -> std::string {
        if (!display) {
            return "(none)";
        }
        return mnxdom::EnumStringMapping<mnxdom::TimeSignatureDisplay>::enumToString().at(display.value());
    };

    auto doc = mnxdom::Document::create(inputPath.parent_path() / (fileName + ".mnx"));
    auto measures = doc.global().measures();
    ASSERT_EQ(measures.size(), expected.size()) << fileName << ": unexpected number of global measures";

    for (size_t x = 0; x < expected.size(); x++) {
        const std::string label = fileName + " measure " + std::to_string(x + 1);
        const auto time = measures[x].time();
        if (!expected[x]) {
            EXPECT_FALSE(time.has_value()) << label << ": should not repeat the previous time signature";
            continue;
        }
        ASSERT_TRUE(time.has_value()) << label << ": should have a time signature";
        EXPECT_EQ(time->count(), expected[x]->count) << label << ": count";
        EXPECT_EQ(time->unit(), expected[x]->unit) << label << ": unit";
        EXPECT_EQ(displayName(time->display()), displayName(expected[x]->display)) << label << ": display";
    }
}

} // namespace

// A staff list draws the fermata at the right barline of measure 1.
TEST(MnxGlobal, BarlineFermataIsExportedOnlyWhereTheScoreShowsIt)
{
    setupTestDataPaths();
    const auto exportsFermata = [](const std::string& outputName, const std::string& assignmentXml) {
        pugi::xml_document source;
        EXPECT_TRUE(source.load_file((getInputPath() / "tuplet_completion.enigmaxml").c_str()));
        auto finale = source.child("finale");
        auto others = finale.child("others");
        others.select_node("measSpec[@cmper='1']").node().append_child("hasExpr");
        const std::string xml = R"xml(<textBlock cmper="901"><textID>901</textID><textTag>expression</textTag></textBlock>
            <textExprDef cmper="901"><textIDKey>901</textIDKey><horzMeasExprAlign>rightEdge</horzMeasExprAlign></textExprDef>
            <measExprAssign cmper="1" inci="0"><textExprID>901</textExprID><staffAssign>1</staffAssign><staffGroup>1</staffGroup>
            <staffList>1</staffList>)xml"
                                + assignmentXml + "</measExprAssign>";
        EXPECT_TRUE(others.append_buffer(xml.data(), xml.size()));
        auto text = finale.child("texts").append_child("expression");
        text.append_attribute("number").set_value(901);
        text.text().set("^fontid(0)^size(24)^nfx(0)U"); // the fermata of a Maestro-layout font
        auto path = getOutputPath() / (outputName + ".enigmaxml");
        std::filesystem::create_directories(path.parent_path());
        EXPECT_TRUE(source.save_file(path.c_str()));
        ArgList args = {DENIGMA_NAME, "export", pathString(path), "--mnx", "--force"};
        EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0);
        nlohmann::json mnx;
        openJson(path.replace_extension(".mnx"), mnx);
        return mnx["global"]["measures"][0].contains("fermata");
    };
    EXPECT_TRUE(exportsFermata("barline_fermata", ""));
    EXPECT_FALSE(exportsFermata("barline_fermata_hidden", "<hidden/>"));
    EXPECT_FALSE(exportsFermata("barline_fermata_parts", "<showStaffList>partOnly</showStaffList>"));
}

TEST(MnxGlobal, FirstMeasureHasAStartingTempo)
{
    setupTestDataPaths();
    using Tempos = std::vector<std::string>; // the id, tempo and note value of each tempo in the first measure
    const auto exportTempos = [](const std::string& outputName, const std::string& othersXml, bool includeTempoTool = false,
                                  bool playsTempoTool = true) {
        pugi::xml_document source;
        EXPECT_TRUE(source.load_file((getInputPath() / "tuplet_completion.enigmaxml").c_str()));
        auto finale = source.child("finale");
        auto options = finale.child("options").child("playbackOptions");
        options.child("beatsPerMinute").text().set(80);
        options.child("edusPerBeat").text().set(1536);
        auto others = finale.child("others");
        others.select_node("measSpec[@cmper='1']").node().append_child("hasExpr");
        while (others.remove_child("playDefs")) {}
        auto playDefs = others.append_child("playDefs");
        playDefs.append_attribute("cmper").set_value(0);
        if (playsTempoTool) {
            playDefs.append_child("tempoChanges");
        }
        if (!othersXml.empty()) {
            EXPECT_TRUE(others.append_buffer(othersXml.data(), othersXml.size()));
        }
        auto text = finale.child("texts").append_child("expression");
        text.append_attribute("number").set_value(901);
        text.text().set("^fontTxt(Times New Roman,0)^size(12)^nfx(0)Allegro");
        auto path = getOutputPath() / (outputName + ".enigmaxml");
        std::filesystem::create_directories(path.parent_path());
        EXPECT_TRUE(source.save_file(path.c_str()));
        ArgList args = {
            DENIGMA_NAME, "export", pathString(path), "--mnx", "--force", includeTempoTool ? "--include-tempo-tool" : "--no-include-tempo-tool"};
        EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0);
        nlohmann::json mnx;
        openJson(path.replace_extension(".mnx"), mnx);
        const auto& measures = mnx["global"]["measures"];
        for (size_t x = 1; x < measures.size(); ++x) {
            EXPECT_FALSE(measures[x].contains("tempos")) << "measure " << (x + 1);
        }
        Tempos result;
        for (const auto& tempo : measures[0].value("tempos", nlohmann::json::array())) {
            std::ostringstream tempoText;
            tempoText << tempo["id"].get<std::string>() << ' ' << tempo["bpm"].get<double>() << ' ' << tempo["value"]["base"].get<std::string>()
                      << std::string(tempo["value"].value("dots", size_t(0)), '.');
            result.push_back(tempoText.str());
        }
        return result;
    };
    const auto tempoTool = [](int eduPosition) { // a quarter-note tempo of 50
        return R"xml(<tempoDef cmper="1" inci="0"><absoluteRatio>55924</absoluteRatio><eldur>)xml" + std::to_string(eduPosition)
               + "</eldur><unit>1000</unit></tempoDef>";
    };
    const std::string expression = R"xml(<textBlock cmper="901"><textID>901</textID><textTag>expression</textTag></textBlock>
        <textExprDef cmper="901"><textIDKey>901</textIDKey><value>132</value><auxdata1>1024</auxdata1><playType>time</playType></textExprDef>
        <measExprAssign cmper="1" inci="0"><textExprID>901</textExprID><staffAssign>1</staffAssign></measExprAssign>)xml";

    EXPECT_EQ(exportTempos("start_options", ""), (Tempos{"startingTempo 80 quarter."}));
    // A change at the start sets the starting tempo with or without the option. A later one is exported only with it.
    EXPECT_EQ(exportTempos("start_tool", tempoTool(0)), (Tempos{"startingTempo 50 quarter"}));
    EXPECT_EQ(exportTempos("start_tool_included", tempoTool(0), true), (Tempos{"m1.tempoDef.inci0 50 quarter"}));
    EXPECT_EQ(exportTempos("later_tool", tempoTool(1024)), (Tempos{"startingTempo 80 quarter."}));
    EXPECT_EQ(exportTempos("later_tool_included", tempoTool(1024), true), (Tempos{"m1.tempoDef.inci0 50 quarter", "startingTempo 80 quarter."}));
    // The document can turn off the playback of Tempo Tool changes.
    EXPECT_EQ(exportTempos("start_tool_off", tempoTool(0), false, false), (Tempos{"startingTempo 80 quarter."}));
    // An expression at the start takes precedence over both.
    EXPECT_EQ(exportTempos("start_expression", tempoTool(0) + expression), (Tempos{"m1.textExp901.inci0 132 quarter"}));
    // One that takes its tempo from an executable shape leaves the starting tempo unknown, but only at the start.
    const auto edited = [](std::string xml, const std::string& before, const std::string& added) {
        const auto position = xml.find(before);
        EXPECT_NE(position, std::string::npos) << before;
        return position == std::string::npos ? xml : xml.insert(position, added);
    };
    const auto shapeExpression = edited(expression, "<auxdata1>", "<execShape>5</execShape>");
    EXPECT_EQ(exportTempos("start_shape", tempoTool(0) + shapeExpression), Tempos{});
    EXPECT_EQ(exportTempos("later_shape", edited(shapeExpression, "<staffAssign>", "<horzEduOff>1024</horzEduOff>")),
        (Tempos{"startingTempo 80 quarter."}));
}

TEST(MnxGlobal, TimeSignatureDisplaySymbols)
{
    using Unit = mnxdom::TimeSignatureUnit;
    using Display = mnxdom::TimeSignatureDisplay;

    // In this document "Abbreviate Cut Time" is on and "Abbreviate Common Time" is off, so only a measure
    // that abbreviates its own display time signature can produce a common-time symbol.
    //
    // MNX gives a measure exactly one time signature, shared by every part, so it cannot represent the
    // independent (per-staff) time signatures this document uses. The expectations below are therefore all
    // score-level meters. A staff with its own meter is fitted into them with an invisible tuplet.
    checkGlobalTimes("timesigs_independent",
        {ExpectedTime{4, Unit::Quarter, std::nullopt},  // 4/4, but common time is not abbreviated document-wide
            std::nullopt, ExpectedTime{3, Unit::Quarter, std::nullopt}, std::nullopt, std::nullopt,
            ExpectedTime{4, Unit::Quarter, Display::Common}, // abbreviated 4/4 display time signature
            ExpectedTime{2, Unit::Half, Display::Cut},       // 2/2 abbreviated by the document-wide cut time option
            ExpectedTime{6, Unit::Eighth, std::nullopt},     // 2/4 display time signature: not representable in MNX
            ExpectedTime{5, Unit::Eighth, std::nullopt}, std::nullopt, ExpectedTime{3, Unit::Quarter, std::nullopt}, std::nullopt, std::nullopt});
}

TEST(MnxGlobal, TimeSignatureDisplayNotAbbreviated)
{
    using Unit = mnxdom::TimeSignatureUnit;

    // Measure 1 is a 1/4 pickup whose display time signature is 4/4, and measure 2 is an actual 4/4.
    // Neither may emit a common-time symbol, because "Abbreviate Common Time" is off in this document.
    checkGlobalTimes("timesigs_changing",
        {ExpectedTime{1, Unit::Quarter, std::nullopt}, ExpectedTime{4, Unit::Quarter, std::nullopt}, ExpectedTime{5, Unit::Eighth, std::nullopt},
            ExpectedTime{7, Unit::Eighth, std::nullopt}, ExpectedTime{3, Unit::Quarter, std::nullopt}});
}

TEST(MnxGlobal, TimeSignatureDisplayChange)
{
    using Unit = mnxdom::TimeSignatureUnit;
    using Display = mnxdom::TimeSignatureDisplay;

    // Every measure is 4/4, but measure 4 turns on an abbreviated display time signature. A new `time`
    // object must be emitted there even though the count and unit are unchanged.
    constexpr size_t numMeasures = 29;
    constexpr size_t measureThatAbbreviates = 3; // zero-based index of measure 4
    std::vector<std::optional<ExpectedTime>> expected(numMeasures, std::nullopt);
    expected.front() = ExpectedTime{4, Unit::Quarter, std::nullopt};
    expected[measureThatAbbreviates] = ExpectedTime{4, Unit::Quarter, Display::Common};
    checkGlobalTimes("repeats", expected);
}

TEST(MnxGlobal, BarlineTypes)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("barline_types.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnxdom::Document::create(inputPath.parent_path() / "barline_types.mnx");
    auto measures = doc.global().measures();
    ASSERT_GE(measures.size(), 10) << "should be at least ten measures";

    constexpr std::array<mnxdom::BarlineType, 10> expected = {
        mnxdom::BarlineType::Double,
        mnxdom::BarlineType::Regular,
        mnxdom::BarlineType::Final,
        mnxdom::BarlineType::Heavy,
        mnxdom::BarlineType::Dashed,
        mnxdom::BarlineType::Dashed,
        mnxdom::BarlineType::NoBarline,
        mnxdom::BarlineType::Short,
        mnxdom::BarlineType::Tick,
        mnxdom::BarlineType::Double,
    };

    for (size_t i = 0; i < expected.size(); ++i) {
        const auto barline = measures[i].barline();
        if (i == 1 && !barline) {
            continue;
        }
        ASSERT_TRUE(barline) << "measure " << (i + 1) << " should have a barline";
        EXPECT_EQ(barline->type(), expected[i]) << "measure " << (i + 1);
    }
}

TEST(MnxGlobal, FinalMeasureWithNormalBarlineUsesImplicitFinal)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("barline_short_normal.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnxdom::Document::create(inputPath.parent_path() / "barline_short_normal.mnx");
    auto measures = doc.global().measures();
    ASSERT_GE(measures.size(), 3) << "should be at least three measures";

    // Only the top staff has short barlines, so the stack's barline is regular, which is the default.
    for (size_t i = 0; i + 1 < measures.size(); ++i) {
        EXPECT_FALSE(measures[i].barline()) << "measure " << (i + 1) << " should rely on the implicit regular barline";
    }

    // The final measure has a normal barline in the musx document, but Finale's
    // drawFinalBarlineOnLastMeas option promotes it to a final barline, which is
    // the MNX default for the last measure and therefore must not be emitted explicitly.
    EXPECT_FALSE(measures[measures.size() - 1].barline()) << "final measure should rely on the implicit final barline";
}
