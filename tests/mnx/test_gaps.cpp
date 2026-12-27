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
#include <algorithm>
#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "pugixml.hpp"
#include "gtest/gtest.h"

#include "core/denigma.h"
#include "core/musx_reader.h"
#include "denigma/classify/gaps.h"
#include "denigma/classify/noteheads.h"
#include "denigma/formats/mnx.h"
#include "denigma/gap_report.h"
#include "denigma/io/random_access_reader.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "test_utils.h"

TEST(MnxGapReport, MusxToMnxJsonReportsChordSymbolGaps)
{
    setupTestDataPaths();

    denigma::FileRandomAccessReader input(getInputPath() / "chords.musx");
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = "chords.musx";
    options.common.validate = false;
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;

    const auto result = denigma::formats::mnx::MusxToMnxJsonConverter{}.convert(input, output, options);

    EXPECT_TRUE(result);
    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    EXPECT_EQ(report["schemaVersion"], denigma::GAP_REPORT_SCHEMA_VERSION);
    ASSERT_FALSE(report["gaps"].empty());
    const auto& gap = report["gaps"].front();
    EXPECT_EQ(gap["type"], "chord-symbol");
    EXPECT_EQ(gap["anchor"], "P1.m1");
    EXPECT_EQ(gap["position"]["numerator"], 0);
    EXPECT_EQ(gap["position"]["denominator"], 1);
    EXPECT_EQ(gap["chord"]["root"]["step"], "C");
    EXPECT_EQ(gap["chord"]["suffix"]["quality"], "major");
    const auto diagram = std::find_if(report["gaps"].begin(), report["gaps"].end(),
        [](const auto& candidate) { return candidate.value("type", "") == "chord-symbol" && candidate["chord"].contains("fretboard"); });
    ASSERT_NE(diagram, report["gaps"].end());
    EXPECT_EQ((*diagram)["anchor"], "P1.m15");
    const auto& fretboard = report["fretboards"][(*diagram)["chord"]["fretboard"].template get<std::string>()];
    EXPECT_EQ(fretboard["kind"], "diagram");
    EXPECT_EQ(fretboard["cells"].size(), 6);
    EXPECT_FALSE(gap.contains("source"));
    EXPECT_FALSE(gap.contains("cause"));
}

TEST(MnxGapReport, MusxToMnxJsonExportsClassifiedNoteheadsWithoutGaps)
{
    setupTestDataPaths();

    denigma::FileRandomAccessReader input(getInputPath() / "note_shapes.musx");
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = "note_shapes.musx";
    options.common.validate = false;
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;

    const auto result = denigma::formats::mnx::MusxToMnxJsonConverter{}.convert(input, output, options);

    // Every notehead in note_shapes.musx is classified, so MNX carries each one on its note and none is a gap.
    EXPECT_TRUE(result);
    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    EXPECT_TRUE(std::none_of(report["gaps"].begin(), report["gaps"].end(), [](const auto& gap) { return gap.value("type", "") == "notehead"; }));
    const auto mnx = nlohmann::json::parse(output.str());
    size_t noteheadCount = 0;
    for (const auto& part : mnx["parts"]) {
        for (const auto& measure : part["measures"]) {
            for (const auto& sequence : measure["sequences"]) {
                for (const auto& event : sequence["content"]) {
                    for (const auto& note : event.value("notes", nlohmann::json::array())) {
                        if (note.contains("notehead")) {
                            ++noteheadCount;
                            EXPECT_TRUE(note["notehead"].contains("shape"));
                        }
                    }
                }
            }
        }
    }
    EXPECT_GT(noteheadCount, 0u);
}

TEST(MnxGapReport, UnclassifiedNoteheadGapNamesItsFontAndCharacter)
{
    const std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
    <fontName cmper="1">
      <charsetBank>Mac</charsetBank>
      <charsetVal>4095</charsetVal>
      <pitch>0</pitch>
      <family>0</family>
      <name>Finale AlphaNotes</name>
    </fontName>
  </others>
</finale>)xml";
    std::vector<char> buffer(xml.begin(), xml.end());
    const auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    auto fontInfo = std::make_shared<musx::dom::FontInfo>(document);
    fontInfo->fontId = 1;
    fontInfo->fontSize = 24;
    fontInfo->bold = true;

    // Character 130 of Finale AlphaNotes has no SMuFL name, so only the font and character identify it.
    constexpr char32_t unnamedCharacter = 130;
    auto classification = denigma::classify::classifyNoteheadSymbol(fontInfo, unnamedCharacter);
    ASSERT_FALSE(classification);
    denigma::classify::GapCollector collector;
    collector.retainDocument(document);
    collector.add({"ev1n1", std::nullopt, std::nullopt}, std::move(classification));

    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    ASSERT_EQ(report["gaps"].size(), 1u);
    const auto& notehead = report["gaps"][0]["notehead"];
    EXPECT_EQ(notehead["shape"], "unclassified");
    EXPECT_FALSE(notehead.contains("glyph"));
    EXPECT_EQ(notehead["codePoint"], 130);
    const auto& font = report["fonts"][notehead["font"].get<std::string>()];
    EXPECT_EQ(font["name"], "Finale AlphaNotes");
    EXPECT_EQ(font["size"], 24);
    EXPECT_EQ(font["bold"], true);
    EXPECT_EQ(font["italic"], false);
}

TEST(MnxGapReport, CliWritesReferenceGapReports)
{
    setupTestDataPaths();

    // Every page and system has a format gap, so the longer fixtures would hold thousands of lines of them. One
    // fixture compares them, and the others leave them out.
    const auto withoutFormats = [](nlohmann::json report) {
        auto kept = nlohmann::json::array();
        for (const auto& gap : report["gaps"]) {
            if (gap["type"] != "page-format" && gap["type"] != "system-format") {
                kept.push_back(gap);
            }
        }
        report["gaps"] = std::move(kept);
        return report;
    };
    const auto checkFixture = [&](const std::string& fileName, bool compareFormats = false) {
        const auto inputPath = getInputPath() / fileName;
        auto outputPath = getOutputPath() / std::filesystem::path(fileName).replace_extension(".mnx");
        ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx", pathString(outputPath), "--gap-report", "--force"};
        EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0);

        outputPath += ".gaps.json";
        nlohmann::json actual;
        openJson(outputPath, actual);
        actual["producer"]["commit"] = "<commit>";

        auto referencePath = getInputPath() / "reference" / std::filesystem::path(fileName).replace_extension(".mnx.gaps.json");
        nlohmann::json expected;
        openJson(referencePath, expected);
        EXPECT_EQ(compareFormats ? actual : withoutFormats(actual), expected);
    };

    checkFixture("chords.musx");
    checkFixture("note_shapes.musx");
    checkFixture("tempo_varied_staves.musx");
    checkFixture("techniques.musx");
    checkFixture("rehearsal_marks.musx");
    checkFixture("pedal_custom_lines.musx");
    checkFixture("glissando.musx");
    checkFixture("smartshape_lines.musx");
    checkFixture("measure_text.musx");
    checkFixture("page_text.musx", /*compareFormats*/ true);
    checkFixture("tablature.musx");
}

TEST(MnxGapReport, MusxToMnxJsonReportsStaffListTempoMarksOncePerGroup)
{
    setupTestDataPaths();

    denigma::FileRandomAccessReader input(getInputPath() / "tempo_varied_staves.musx");
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = "tempo_varied_staves.musx";
    options.common.validate = false;
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;

    const auto result = denigma::formats::mnx::MusxToMnxJsonConverter{}.convert(input, output, options);
    EXPECT_TRUE(result);

    const auto mnx = nlohmann::json::parse(output.str());
    const auto& tempos = mnx["global"]["measures"][0]["tempos"];
    ASSERT_EQ(tempos.size(), 3);
    EXPECT_EQ(tempos[0]["id"], "m1.textExp24.inci0");
    EXPECT_EQ(tempos[1]["id"], "m1.textExp54.inci3");
    EXPECT_EQ(tempos[2]["id"], "m1.shapeExp3.inci5");

    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    const auto& gaps = report["gaps"];
    // Measure 1 draws the tempo mark on the top staff and two other staves through a staff list: one gap, three placements.
    const auto tempoGap = std::find_if(gaps.begin(), gaps.end(), [](const auto& gap) { return gap.value("anchor", "") == "m1.textExp24.inci0"; });
    ASSERT_NE(tempoGap, gaps.end());
    EXPECT_EQ((*tempoGap)["extent"], "partial");
    EXPECT_EQ((*tempoGap)["type"], "expression");
    EXPECT_EQ((*tempoGap)["expression"]["type"], "tempo-mark");
    EXPECT_EQ((*tempoGap)["expression"]["scope"], "top-staff");
    EXPECT_EQ((*tempoGap)["expression"]["text"]["plain"], "Tempo (\u221E=120)");
    const auto& runs = (*tempoGap)["expression"]["text"]["runs"];
    ASSERT_EQ(runs.size(), 5);
    EXPECT_EQ(runs[1]["glyphs"][0], "metNoteQuarterUp");
    EXPECT_EQ(runs[3]["text"], "120");
    EXPECT_EQ(runs[3]["insert"]["kind"], "playback-value");
    EXPECT_EQ(runs[3]["insert"]["command"], "value");
    ASSERT_EQ((*tempoGap)["expression"]["placements"].size(), 3);
    EXPECT_EQ((*tempoGap)["expression"]["placements"][0]["kind"], "system-top");
    EXPECT_EQ((*tempoGap)["expression"]["placements"][0]["anchor"], "m1");
    EXPECT_EQ((*tempoGap)["expression"]["placements"][1]["kind"], "staff");
    EXPECT_TRUE((*tempoGap)["expression"]["placements"][1]["anchor"].get<std::string>().ends_with(".m1"));
    EXPECT_EQ(std::count_if(gaps.begin(), gaps.end(), [](const nlohmann::json& gap) { return gap.value("anchor", "").starts_with("m1."); }), 2);

    // The "rit." in measure 4 has no MNX object at all.
    const auto ritGap = std::find_if(gaps.begin(), gaps.end(), [](const auto& gap) { return gap["expression"]["type"] == "tempo-alteration"; });
    ASSERT_NE(ritGap, gaps.end());
    EXPECT_EQ((*ritGap)["anchor"], "m4");
    EXPECT_EQ((*ritGap)["extent"], "complete");
    EXPECT_EQ((*ritGap)["position"]["numerator"], 0);
}

TEST(MnxGapReport, MusxToMnxJsonExportsStaffTextWithFormattingAndSemanticGaps)
{
    setupTestDataPaths();

    denigma::FileRandomAccessReader input(getInputPath() / "techniques.musx");
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = "techniques.musx";
    options.common.validate = false;
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;

    const auto result = denigma::formats::mnx::MusxToMnxJsonConverter{}.convert(input, output, options);
    EXPECT_TRUE(result);

    auto mnx = nlohmann::json::parse(output.str());
    const auto& text = mnx["parts"][0]["measures"][0]["text"][0];
    ASSERT_TRUE(text.contains("id"));
    EXPECT_EQ(text["text"][0]["text"], "pizz.");
    EXPECT_FALSE(text.contains("type"));
    EXPECT_FALSE(text.contains("position"));
    // Text limited to a voice names its staff, as a dynamic does.
    EXPECT_EQ(text["staff"], 1);
    EXPECT_FALSE(text["text"][0].contains("style"));

    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    const auto& gaps = report["gaps"];
    const auto semantic = std::find_if(gaps.begin(), gaps.end(), [](const auto& gap) { return gap["type"] == "expression"; });
    ASSERT_NE(semantic, gaps.end());
    const auto& gap = *semantic;
    EXPECT_EQ(gap["anchor"], text["id"]);
    EXPECT_EQ(gap["extent"], "partial");
    EXPECT_FALSE(gap["expression"].contains("placements"));
    EXPECT_EQ(gap["expression"]["type"], "technique-text");
    EXPECT_EQ(gap["expression"]["scope"], "staff");
    EXPECT_EQ(gap["expression"]["technique"]["type"], "pizzicato");
    EXPECT_EQ(gap["expression"]["text"]["plain"], "pizz.");
    const auto formatting = std::find_if(gaps.begin(), gaps.end(), [](const auto& item) { return item["type"] == "text-formatting"; });
    ASSERT_NE(formatting, gaps.end());
    EXPECT_EQ((*formatting)["formatting"]["ranges"][0]["anchor"], text["text"][0]["id"]);
    EXPECT_EQ((*formatting)["formatting"]["ranges"][0]["length"], 5);

    denigma::FileRandomAccessReader secondInput(getInputPath() / "techniques.musx");
    std::ostringstream withoutGaps;
    options.common.gapCollector = nullptr;
    options.common.allFontsAvailable = true;
    ASSERT_TRUE(denigma::formats::mnx::MusxToMnxJsonConverter{}.convert(secondInput, withoutGaps, options));
    auto without = nlohmann::json::parse(withoutGaps.str());
    without["mnx"]["_x"]["mnxdom"].erase("createdAt");
    mnx["mnx"]["_x"]["mnxdom"].erase("createdAt");
    EXPECT_EQ(without, mnx);
}

TEST(MnxGapReport, MusxToMnxJsonReportsTempoToolChangesAsPlaybackOnly)
{
    setupTestDataPaths();

    denigma::FileRandomAccessReader input(getInputPath() / "tempo_changes.musx");
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = "tempo_changes.musx";
    options.common.validate = false;
    options.includeTempoTool = true;
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;

    const auto result = denigma::formats::mnx::MusxToMnxJsonConverter{}.convert(input, output, options);
    EXPECT_TRUE(result);

    const auto mnx = nlohmann::json::parse(output.str());
    EXPECT_EQ(mnx["global"]["measures"][0]["tempos"][0]["id"], "m1.tempoDef.inci0");
    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    ASSERT_FALSE(report["gaps"].empty());
    EXPECT_EQ(report["gaps"][0]["anchor"], "m1.tempoDef.inci0");
    EXPECT_EQ(report["gaps"][0]["type"], "playback-only");
    EXPECT_EQ(report["gaps"][0]["extent"], "partial");
}

namespace {

/// @brief Converts a musx fixture to MNX with a gap collector and returns the serialized report.
nlohmann::json collectMnxGapReport(const std::string& fileName)
{
    denigma::FileRandomAccessReader input(getInputPath() / fileName);
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = fileName;
    options.common.validate = false;
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;

    const auto result = denigma::formats::mnx::MusxToMnxJsonConverter{}.convert(input, output, options);
    EXPECT_TRUE(result);
    return nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
}

std::vector<nlohmann::json> smartShapeGaps(const nlohmann::json& report)
{
    std::vector<nlohmann::json> result;
    for (const auto& gap : report["gaps"]) {
        if (gap["type"] == "smart-shape") {
            result.push_back(gap);
        }
    }
    return result;
}

} // namespace

TEST(MnxGapReport, MusxToMnxJsonReportsBeatAttachedSmartShapesAsSpans)
{
    setupTestDataPaths();

    const auto report = collectMnxGapReport("pedal_custom_lines.musx");
    const auto gaps = smartShapeGaps(report);
    ASSERT_EQ(gaps.size(), 8);

    // Measure 2 holds a pedal line drawn with the SMuFL pedal glyphs as its start and end text.
    const auto pedal = std::find_if(gaps.begin(), gaps.end(), [](const auto& gap) { return gap["smartShape"]["kind"] == "keyboard-pedal"; });
    ASSERT_NE(pedal, gaps.end());
    EXPECT_EQ((*pedal)["anchor"], "P1.m2");
    EXPECT_EQ((*pedal)["extent"], "complete");
    EXPECT_FALSE((*pedal)["anchor"].contains("staff")) << "a single-staff part names no staff";
    EXPECT_EQ((*pedal)["position"]["numerator"], 0);
    EXPECT_EQ((*pedal)["smartShape"]["end"]["anchor"], "P1.m2");
    EXPECT_EQ((*pedal)["smartShape"]["end"]["position"]["numerator"], 1);
    EXPECT_EQ((*pedal)["smartShape"]["end"]["position"]["denominator"], 1);
    EXPECT_EQ((*pedal)["smartShape"]["shapeType"], "custom-line");
    const auto& keyboardPedal = (*pedal)["smartShape"]["keyboardPedal"];
    EXPECT_EQ(keyboardPedal["startText"]["type"], "pedal-one");
    EXPECT_EQ(keyboardPedal["endText"]["type"], "pedal-up");
    EXPECT_EQ(keyboardPedal["line"]["lineStyle"], "char");
    EXPECT_FALSE(keyboardPedal["line"]["lineVisible"]);
    EXPECT_TRUE(keyboardPedal["line"]["horizontal"]);
    EXPECT_EQ(keyboardPedal["line"]["startText"]["runs"][0]["glyphs"][0], "keyboardPedalPed");

    // Measure 1 holds a custom line whose center text says "Glissando" but which is beat-attached, so it is a general line.
    const auto& general = gaps.front();
    EXPECT_EQ(general["anchor"], "P1.m1");
    EXPECT_EQ(general["smartShape"]["kind"], "general-line");
    EXPECT_EQ(general["smartShape"]["generalLine"]["lineChar"]["glyph"], "wiggleGlissando");
    EXPECT_EQ(general["smartShape"]["generalLine"]["centerFullText"]["plain"], "Glissando");
    EXPECT_EQ(general["smartShape"]["generalLine"]["centerAbbrText"]["plain"], "Gliss.");
    EXPECT_FALSE(report.contains("arrowheads"));
}

TEST(MnxGapReport, MusxToMnxJsonReportsEntryAttachedSmartShapesBetweenNotes)
{
    setupTestDataPaths();

    const auto report = collectMnxGapReport("glissando.musx");
    const auto gaps = smartShapeGaps(report);
    ASSERT_EQ(gaps.size(), 17);
    for (const auto& gap : gaps) {
        EXPECT_EQ(gap["smartShape"]["kind"], "glissando") << gap.dump(4);
        EXPECT_FALSE(gap.contains("position")) << gap.dump(4);
        EXPECT_TRUE(gap["anchor"].get<std::string>().starts_with("ev")) << gap.dump(4);
        EXPECT_TRUE(gap["smartShape"]["end"]["anchor"].get<std::string>().starts_with("ev")) << gap.dump(4);
    }
    EXPECT_EQ(gaps[0]["anchor"], "ev45n1");
    EXPECT_EQ(gaps[0]["smartShape"]["end"]["anchor"], "ev46n1");
    EXPECT_EQ(gaps[0]["smartShape"]["shapeType"], "glissando");
    EXPECT_EQ(gaps[0]["smartShape"]["glissando"]["line"]["lineChar"]["glyph"], "wiggleGlissando");
    const auto tabSlide = std::find_if(gaps.begin(), gaps.end(), [](const auto& gap) { return gap["smartShape"]["shapeType"] == "tab-slide"; });
    ASSERT_NE(tabSlide, gaps.end());
    EXPECT_EQ((*tabSlide)["smartShape"]["kind"], "glissando");

    // A preset arrowhead is embedded once, drawn in staff spaces with its tip at the origin.
    ASSERT_TRUE(report.contains("arrowheads"));
    ASSERT_EQ(report["arrowheads"].size(), 1);
    const auto& preset = report["arrowheads"]["preset-small-filled"];
    EXPECT_EQ(preset["unit"], "staff-space");
    EXPECT_EQ(preset["origin"], "line-end");
    EXPECT_NE(preset["svg"].get<std::string>().find("<svg "), std::string::npos);
    EXPECT_NE(preset["svg"].get<std::string>().find("M 0 0 L -20 10 L -20 -10 Z"), std::string::npos);
    EXPECT_NE(preset["svg"].get<std::string>().find("matrix(0.0416667"), std::string::npos) << "20 EVPU scale to 5/6 of a space";
    const auto withArrow = std::find_if(
        gaps.begin(), gaps.end(), [](const auto& gap) { return gap["smartShape"]["glissando"]["line"]["endCap"]["type"] == "arrowhead-preset"; });
    ASSERT_NE(withArrow, gaps.end());
    EXPECT_EQ((*withArrow)["smartShape"]["glissando"]["line"]["endCap"]["preset"], "small-filled");
    EXPECT_EQ((*withArrow)["smartShape"]["glissando"]["line"]["endCap"]["arrowhead"], "preset-small-filled");
}

TEST(MnxGapReport, MusxToMnxJsonReportsGlissandoToRestOnItsNote)
{
    setupTestDataPaths();

    // Finale stores a glissando drawn toward a rest with both endpoints on the note it leaves.
    const auto report = collectMnxGapReport("gliss_to_rest.musx");
    const auto gaps = smartShapeGaps(report);
    ASSERT_EQ(gaps.size(), 2);
    EXPECT_EQ(gaps[0]["anchor"], "ev5n1");
    EXPECT_EQ(gaps[0]["smartShape"]["end"]["anchor"], "ev5n1");
    EXPECT_EQ(gaps[1]["anchor"], "ev7n1");
    EXPECT_EQ(gaps[1]["smartShape"]["shapeType"], "tab-slide");
}

TEST(MnxGapReport, MusxToMnxJsonReportsSlursThatDoNotRunBetweenTwoEvents)
{
    setupTestDataPaths();

    // One beat-attached slur in the fixture runs between two exported events and is exported; the rest
    // have a floating endpoint or start on a hidden entry.
    const auto beatAttached = smartShapeGaps(collectMnxGapReport("slurs_beatattached.musx"));
    ASSERT_EQ(beatAttached.size(), 13);
    EXPECT_EQ(beatAttached[0]["anchor"], "P1.m1");
    EXPECT_EQ(beatAttached[0]["position"]["numerator"], 1);
    EXPECT_EQ(beatAttached[0]["position"]["denominator"], 1);
    EXPECT_EQ(beatAttached[0]["smartShape"]["end"]["anchor"], "P1.m2");
    EXPECT_EQ(beatAttached[0]["smartShape"]["end"]["position"]["numerator"], 0);
    EXPECT_EQ(beatAttached[0]["smartShape"]["shapeType"], "slur-down");
    EXPECT_EQ(beatAttached[0]["smartShape"]["kind"], "slur");
    EXPECT_EQ(beatAttached[0]["smartShape"]["slur"]["contour"], "down");

    EXPECT_TRUE(smartShapeGaps(collectMnxGapReport("slurs_2voices.musx")).empty());
}

TEST(MnxGapReport, MusxToMnxJsonReportsTrillAndVibratoLines)
{
    setupTestDataPaths();

    const auto gaps = smartShapeGaps(collectMnxGapReport("wavy_lines.musx"));
    ASSERT_EQ(gaps.size(), 5);
    EXPECT_EQ(gaps[0]["smartShape"]["shapeType"], "trill-extension");
    EXPECT_EQ(gaps[0]["smartShape"]["kind"], "trill-line");
    EXPECT_FALSE(gaps[0]["smartShape"]["trillLine"]["includesTrSymbol"]);
    EXPECT_EQ(gaps[0]["anchor"], "P1.m1");
    EXPECT_EQ(gaps[0]["smartShape"]["end"]["anchor"], "P1.m2");
    EXPECT_EQ(gaps[1]["smartShape"]["kind"], "vibrato-line");
    EXPECT_EQ(gaps[1]["smartShape"]["vibratoLine"]["line"]["lineChar"]["glyph"], "wiggleVibratoLargestSlowest");
    EXPECT_EQ(gaps[2]["smartShape"]["shapeType"], "trill");
    EXPECT_TRUE(gaps[2]["smartShape"]["trillLine"]["includesTrSymbol"]);
}

TEST(MnxGapReport, CliEmbedsCustomArrowheadsOnce)
{
    setupTestDataPaths();

    // smartshape_lines.musx with two of its pedal line styles given Finale's default pedal-change arrowheads
    // (Shape Designer shapes 93 and 94) as custom caps; shape 93 caps three line ends.
    const auto inputPath = getInputPath() / "custom_arrowheads.enigmaxml.zip";
    const auto outputPath = getOutputPath() / "custom_arrowheads.mnx";
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx", pathString(outputPath), "--gap-report", "--force"};
    ASSERT_EQ(denigmaTestMain(args.argc(), args.argv()), 0);
    nlohmann::json report;
    openJson(getOutputPath() / "custom_arrowheads.mnx.gaps.json", report);

    const auto gaps = smartShapeGaps(report);
    std::vector<std::string> references;
    for (const auto& gap : gaps) {
        if (gap["smartShape"]["kind"] != "keyboard-pedal") {
            continue;
        }
        for (const auto* end : {"startCap", "endCap"}) {
            const auto& cap = gap["smartShape"]["keyboardPedal"]["line"][end];
            if (cap["type"] == "arrowhead-custom") {
                references.push_back(cap["arrowhead"]);
                EXPECT_TRUE(cap["knownType"].get<std::string>().starts_with("pedal-arrowhead")) << cap.dump(4);
            }
        }
    }
    EXPECT_EQ(references, (std::vector<std::string>{"custom-93", "custom-93", "custom-93", "custom-94"}));

    ASSERT_TRUE(report.contains("arrowheads"));
    ASSERT_EQ(report["arrowheads"].size(), 2);
    for (const auto* key : {"custom-93", "custom-94"}) {
        const auto& arrowhead = report["arrowheads"][key];
        EXPECT_EQ(arrowhead["unit"], "staff-space");
        EXPECT_EQ(arrowhead["origin"], "line-end");
        const auto svg = arrowhead["svg"].get<std::string>();
        EXPECT_NE(svg.find("<svg "), std::string::npos) << key;
        EXPECT_NE(svg.find("viewBox=\"-0.545898"), std::string::npos) << key << ": coordinates in staff spaces";
    }
}

TEST(MnxGapReport, GeneralTextAndDynamicFallbackPreservePlacementAndVisibility)
{
    setupTestDataPaths();
    std::vector<char> input;
    readFile(getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml"), input);
    pugi::xml_document source;
    ASSERT_TRUE(source.load_buffer(input.data(), input.size()));
    auto root = source.child("finale");
    auto others = root.child("others");
    others.find_child_by_attribute("measSpec", "cmper", "1").append_child("hasExpr");
    const std::vector<std::string> contents{
        "^fontid(1)^size(12)^nfx(0)Example ^page()",
        "^fontid(0)^size(24)^nfx(0)p f",
        "^fontid(1)^size(12)^nfx(0)più ^fontid(0)^size(24)f",
        "^fontid(1)^size(12)^nfx(0)hidden assignment",
        "^fontid(1)^size(12)^nfx(128)hidden font",
        "^fontid(1)^size(12)^nfx(0)cue text",
        "^fontid(1)^size(12)^nfx(0)cresc.",
        "^fontid(1)^size(12)^nfx(0)dim.",
        "^fontid(1)^size(12)^nfx(0)dolce",
        "^fontid(1)^size(12)^nfx(0)Pizz.",
        "^fontid(1)^size(12)^nfx(0)Expressivo",
    };
    int firstTextId = 0;
    for (auto block : others.children("textBlock")) {
        firstTextId = (std::max)(firstTextId, block.attribute("cmper").as_int());
    }
    ++firstTextId;
    for (size_t index = 0; index < contents.size(); ++index) {
        const auto number = firstTextId + static_cast<int>(index);
        auto block = others.append_child("textBlock");
        block.append_attribute("cmper") = number;
        block.append_child("textID").text() = number;
        block.append_child("textTag").text() = "expression";
        auto def = others.append_child("textExprDef");
        def.append_attribute("cmper") = number;
        def.append_child("textIDKey").text() = number;
        if (index == 8 || index == 9) {
            def.append_child("categoryID").text() = static_cast<int>(denigma::classify::ExpressionCategoryType::ExpressiveText);
        }
        def.append_child("vertMeasExprAlign").text() = "manual";
        def.append_child("yAdjustBaseline").text() = index == 0 ? 24 : -144;
        auto assignment = others.append_child("measExprAssign");
        assignment.append_attribute("cmper") = 1;
        assignment.append_attribute("inci") = static_cast<int>(index);
        assignment.append_child("textExprID").text() = number;
        assignment.append_child("staffAssign").text() = 1;
        assignment.append_child("horzEduOff").text() = static_cast<int>(musx::dom::NoteType::Quarter);
        if (index < 2) {
            assignment.append_child("layer").text() = 2;
        }
        if (index == 3) {
            assignment.append_child("hidden");
        }
        if (index == 5) {
            assignment.append_child("layer").text() = 1;
        }
        auto text = root.child("texts").append_child("expression");
        text.append_attribute("number") = number;
        text.text() = contents[index].c_str();
    }
    std::ostringstream xml;
    source.save(xml);
    const auto bytes = xml.str();
    denigma::classify::GapCollector collector;
    denigma::formats::mnx::Options options;
    options.common.gapCollector = &collector;
    options.cueLayer = 1;
    std::ostringstream output;
    const auto result =
        denigma::formats::mnx::EnigmaXmlToMnxJsonConverter{}.convert(std::as_bytes(std::span(bytes.data(), bytes.size())), output, options);
    ASSERT_TRUE(result);
    const auto document = nlohmann::json::parse(output.str());
    const auto& measure = document["parts"][0]["measures"][0];
    const auto& text = measure["text"];
    ASSERT_EQ(text.size(), 7) << text.dump(2);
    EXPECT_EQ(text[0]["placement"], "above");
    EXPECT_EQ(text[0]["position"]["fraction"], nlohmann::json::array({1, 4}));
    EXPECT_EQ(text[0]["text"][0]["text"], "Example #");
    EXPECT_EQ(text[1]["placement"], "below");
    EXPECT_EQ(text[1]["text"].size(), 3);
    EXPECT_FALSE(text[0].contains("type"));
    EXPECT_EQ(text[1]["type"], "expression");
    EXPECT_EQ(text[0]["voice"], "s1layer2");
    EXPECT_EQ(text[1]["voice"], "s1layer2");
    EXPECT_FALSE(text[2].contains("voice"));
    EXPECT_EQ(text[4]["type"], "expression");
    EXPECT_FALSE(text[4].contains("voice"));
    EXPECT_EQ(text[5]["text"][0]["text"], "Pizz.");
    EXPECT_FALSE(text[5].contains("type"));
    EXPECT_EQ(text[6]["type"], "expression");
    EXPECT_EQ(text[6]["text"][0]["text"], "Expressivo");
    ASSERT_EQ(measure["dynamics"].size(), 1);
    EXPECT_EQ(measure["dynamics"][0]["relativeValue"], "louder");
    EXPECT_EQ(measure["dynamics"][0]["prefix"], "più");
    EXPECT_EQ(text[2]["text"][0]["text"], "cresc.");
    EXPECT_EQ(text[3]["text"][0]["text"], "dim.");
    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    const auto& gaps = report["gaps"];
    const auto dynamic =
        std::find_if(gaps.begin(), gaps.end(), [](const auto& gap) { return gap["type"] == "expression" && gap["expression"]["type"] == "dynamic"; });
    ASSERT_NE(dynamic, gaps.end());
    EXPECT_EQ((*dynamic)["extent"], "partial");
    EXPECT_EQ((*dynamic)["anchor"], text[1]["id"]);
    EXPECT_EQ(std::count_if(gaps.begin(), gaps.end(), [](const auto& gap) { return gap["type"] == "expression"; }), 2);
}

TEST(MnxGapReport, TextAndDynamicsPreserveGracePositions)
{
    setupTestDataPaths();
    std::vector<char> input;
    readFile(getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml"), input);
    pugi::xml_document source;
    ASSERT_TRUE(source.load_buffer(input.data(), input.size()));
    auto root = source.child("finale");
    auto others = root.child("others");
    others.find_child_by_attribute("measSpec", "cmper", "1").append_child("hasExpr");
    auto frame = root.child("details").find_child_by_attribute("gfhold", "cmper2", "1");
    frame.child("frame1").text() = 1;
    frame.remove_child("frame2");
    for (const char* entry : {"1", "2"}) {
        root.child("entries").find_child_by_attribute("entry", "entnum", entry).append_child("graceNote");
    }
    struct Case
    {
        musx::dom::Edu position;
        unsigned sourceGraceIndex;
        std::optional<unsigned> graceIndex;
        bool alignToEntry;
    };
    const auto quarter = static_cast<musx::dom::Edu>(musx::dom::NoteType::Quarter);
    const std::vector<Case> cases{
        {0, 1, 2, true},
        {0, 2, 1, true},
        {0, 0, 0, true},
        {quarter, 0, std::nullopt, true},
        {4 * quarter, 0, 0, true},
        {0, 0, std::nullopt, false},
    };
    int expressionId = 3;
    int assignmentIndex = 0;
    for (const char* content : {"Example", "dolce", "forte"}) {
        for (const auto& item : cases) {
            auto block = others.append_child("textBlock");
            block.append_attribute("cmper") = expressionId;
            block.append_child("textID").text() = expressionId;
            block.append_child("textTag").text() = "expression";
            auto def = others.append_child("textExprDef");
            def.append_attribute("cmper") = expressionId;
            def.append_child("textIDKey").text() = expressionId;
            def.append_child("horzMeasExprAlign").text() = item.alignToEntry ? "leftOfPrimaryNotehead" : "leftBarline";
            auto text = root.child("texts").append_child("expression");
            text.append_attribute("number") = expressionId;
            text.text() = (std::string("^fontid(1)^size(12)^nfx(0)") + content).c_str();
            auto assignment = others.append_child("measExprAssign");
            assignment.append_attribute("cmper") = 1;
            assignment.append_attribute("inci") = assignmentIndex++;
            assignment.append_child("textExprID").text() = expressionId++;
            assignment.append_child("staffAssign").text() = 1;
            assignment.append_child("layer").text() = 1;
            assignment.append_child("horzEduOff").text() = item.position;
            assignment.append_child("graceNoteIndex").text() = item.sourceGraceIndex;
        }
    }
    std::ostringstream xml;
    source.save(xml);
    const auto bytes = xml.str();
    std::ostringstream output;
    const denigma::formats::mnx::Options options;
    ASSERT_TRUE(denigma::formats::mnx::EnigmaXmlToMnxJsonConverter{}.convert(std::as_bytes(std::span(bytes.data(), bytes.size())), output, options));
    const auto document = nlohmann::json::parse(output.str());
    const auto& measure = document["parts"][0]["measures"][0];
    ASSERT_EQ(measure["text"].size(), 2 * cases.size());
    ASSERT_EQ(measure["dynamics"].size(), cases.size());
    for (const char* key : {"text", "dynamics"}) {
        const auto& markings = measure[key];
        for (size_t index = 0; index < markings.size(); ++index) {
            SCOPED_TRACE(std::string(key) + " " + std::to_string(index));
            const auto& item = cases[index % cases.size()];
            const auto& marking = markings[index];
            if (item.position || item.graceIndex || std::string_view(key) == "dynamics") {
                ASSERT_TRUE(marking.contains("position"));
                const auto& position = marking["position"];
                const auto expectedFraction =
                    item.position == quarter ? nlohmann::json::array({1, 4}) : nlohmann::json::array({item.position ? 1 : 0, 1});
                EXPECT_EQ(position["fraction"], expectedFraction);
                if (item.graceIndex) {
                    ASSERT_TRUE(position.contains("graceIndex"));
                    EXPECT_EQ(position["graceIndex"], *item.graceIndex);
                } else {
                    EXPECT_FALSE(position.contains("graceIndex"));
                }
            } else {
                EXPECT_FALSE(marking.contains("position"));
            }
        }
    }
}

TEST(MnxGapReport, TextVoiceFollowsLayerAndAssociatedEntryVoice)
{
    setupTestDataPaths();
    std::vector<char> input;
    readFile(getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml"), input);
    pugi::xml_document source;
    ASSERT_TRUE(source.load_buffer(input.data(), input.size()));
    auto root = source.child("finale");
    auto others = root.child("others");
    others.find_child_by_attribute("measSpec", "cmper", "1").append_child("hasExpr");
    auto frame = root.child("details").find_child_by_attribute("gfhold", "cmper2", "1");
    frame.remove_child("frame1");
    auto entries = root.child("entries");
    entries.find_child_by_attribute("entry", "entnum", "13").append_child("controller");
    entries.find_child_by_attribute("entry", "entnum", "14").append_child("v2");
    entries.find_child_by_attribute("entry", "entnum", "15").append_child("v2");
    constexpr int expressionId = 3;
    auto block = others.append_child("textBlock");
    block.append_attribute("cmper") = expressionId;
    block.append_child("textID").text() = expressionId;
    block.append_child("textTag").text() = "expression";
    auto def = others.append_child("textExprDef");
    def.append_attribute("cmper") = expressionId;
    def.append_child("textIDKey").text() = expressionId;
    def.append_child("horzMeasExprAlign").text() = "leftOfPrimaryNotehead";
    auto text = root.child("texts").append_child("expression");
    text.append_attribute("number") = expressionId;
    text.text() = "^fontid(1)^size(12)^nfx(0)Example";
    struct Case
    {
        int layer;
        bool voice2;
        musx::dom::Edu position;
        std::string_view voice;
    };
    const auto quarter = static_cast<musx::dom::Edu>(musx::dom::NoteType::Quarter);
    const std::vector<Case> cases{
        {0, false, 2 * quarter, {}},
        {2, false, 2 * quarter, "s1layer2"},
        {0, true, 0, "s1layer2v2"},
        {0, false, 0, "s1layer2"},
        {2, true, quarter, "s1layer2v2"},
    };
    for (size_t index = 0; index < cases.size(); ++index) {
        const auto& item = cases[index];
        auto assignment = others.append_child("measExprAssign");
        assignment.append_attribute("cmper") = 1;
        assignment.append_attribute("inci") = static_cast<int>(index);
        assignment.append_child("textExprID").text() = expressionId;
        assignment.append_child("staffAssign").text() = 1;
        assignment.append_child("layer").text() = item.layer;
        assignment.append_child("horzEduOff").text() = item.position;
        if (item.voice2) {
            assignment.append_child("v2");
        }
    }
    std::ostringstream xml;
    source.save(xml);
    const auto bytes = xml.str();
    std::ostringstream output;
    const denigma::formats::mnx::Options options;
    ASSERT_TRUE(denigma::formats::mnx::EnigmaXmlToMnxJsonConverter{}.convert(std::as_bytes(std::span(bytes.data(), bytes.size())), output, options));
    const auto document = nlohmann::json::parse(output.str());
    const auto& texts = document["parts"][0]["measures"][0]["text"];
    ASSERT_EQ(texts.size(), cases.size());
    for (size_t index = 0; index < cases.size(); ++index) {
        if (cases[index].voice.empty()) {
            EXPECT_FALSE(texts[index].contains("voice"));
        } else {
            ASSERT_TRUE(texts[index].contains("voice")) << index;
            EXPECT_EQ(texts[index]["voice"].get<std::string>(), cases[index].voice) << index;
        }
    }
}

namespace {

/// @brief The MNX document and gap report of one conversion with a gap collector.
struct MnxWithGaps
{
    nlohmann::json mnx;
    nlohmann::json report;
};

MnxWithGaps convertMusxWithGaps(const std::string& fileName, bool dropUnknownArticulations = false)
{
    denigma::FileRandomAccessReader input(getInputPath() / fileName);
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = fileName;
    options.common.dropUnknownArticulations = dropUnknownArticulations;
    options.common.validate = false;
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;
    const auto result = denigma::formats::mnx::MusxToMnxJsonConverter{}.convert(input, output, options);
    EXPECT_TRUE(result);
    return {nlohmann::json::parse(output.str()), nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}))};
}

const nlohmann::json* findGap(const nlohmann::json& report, const std::string& anchor, const std::string& type)
{
    for (const auto& gap : report["gaps"]) {
        if (gap.value("anchor", "") == anchor && gap["type"] == type) {
            return &gap;
        }
    }
    return nullptr;
}

} // namespace

TEST(MnxGapReport, MeasureTextIsPositionedTextWithItsFrame)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("measure_text.musx");

    const auto& measures = mnx["parts"][0]["measures"];
    ASSERT_GE(measures.size(), 2u);
    const auto& firstTexts = measures[0]["text"];
    ASSERT_EQ(firstTexts.size(), 2u);
    EXPECT_EQ(firstTexts[0]["id"], "m1.s1.textBlock2.inci0");
    EXPECT_EQ(firstTexts[0]["placement"], "below");
    EXPECT_EQ(firstTexts[0]["text"][0]["text"], "Measure One Text");
    EXPECT_TRUE(firstTexts[0].contains("position"));
    EXPECT_FALSE(firstTexts[0].contains("type"));
    EXPECT_EQ(firstTexts[1]["placement"], "above");

    // A text held at a fixed distance from the barline has no metric position; the distance is in the gap.
    const auto& leftShifted = measures[1]["text"][0];
    EXPECT_EQ(leftShifted["id"], "m2.s1.textBlock5.inci0");
    EXPECT_FALSE(leftShifted.contains("position"));
    const auto* frameGap = findGap(report, "m2.s1.textBlock5.inci0", "text-block");
    ASSERT_NE(frameGap, nullptr);
    EXPECT_EQ((*frameGap)["extent"], "partial");
    const auto& textBlock = (*frameGap)["textBlock"];
    EXPECT_EQ(textBlock["unit"], "evpu");
    EXPECT_EQ(textBlock["horizontalOffset"], -240);
    EXPECT_EQ(textBlock["verticalOffset"], 119);
    EXPECT_EQ(textBlock["verticalOrigin"], "staff-top-line");
    EXPECT_EQ(textBlock["frame"]["justify"], "left");
    EXPECT_EQ(textBlock["frame"]["hasCustomShape"], false);

    // The font is lost from the positioned text, so it is a formatting gap on the same object.
    EXPECT_NE(findGap(report, "m2.s1.textBlock5.inci0", "text-formatting"), nullptr);
}

TEST(MnxGapReport, StaffPositionsAreInMeasureTime)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("indtime_clefchange.musx");
    // The chord symbol is at Edu 1536 of a 6/8 staff, half way through the 2/4 measure it is fitted to.
    const auto* gap = findGap(report, "P2.m2", "chord-symbol");
    ASSERT_NE(gap, nullptr);
    EXPECT_EQ((*gap)["position"]["numerator"], 1);
    EXPECT_EQ((*gap)["position"]["denominator"], 4);
}

TEST(MnxGapReport, PageTextIsOneGapPerAssignmentAcrossScores)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("page_text.musx");

    ASSERT_EQ(mnx["scores"].size(), 2u);
    EXPECT_EQ(mnx["scores"][0]["id"], "score0");
    EXPECT_EQ(mnx["scores"][0]["pages"][0]["id"], "score0.page1");
    EXPECT_EQ(mnx["scores"][1]["id"], "score1");

    std::vector<nlohmann::json> pageTexts;
    for (const auto& gap : report["gaps"]) {
        if (gap["type"] == "page-text") {
            pageTexts.push_back(gap);
        }
    }
    // The score and its one linked part share each page text, so each is one gap placed in both scores.
    ASSERT_EQ(pageTexts.size(), 6u);
    // The page number is a template: its insert is kept so that a consumer resolves it for each page.
    const auto& pageNumber = pageTexts[0];
    // Page text belongs to no score: its placements alone say where it is drawn.
    EXPECT_FALSE(pageNumber.contains("anchor"));
    EXPECT_EQ(pageNumber["extent"], "complete");
    const auto& pageText = pageNumber["pageText"];
    // The page rule is Finale's own: page assignment ids, the end 0 for through the last page.
    EXPECT_EQ(pageText["assignment"], nlohmann::json({{"start", 1}, {"end", 0}, {"pages", "all"}}));
    EXPECT_FALSE(report.contains("leadingBlankPageSlots")) << "no score has leading blank pages";
    ASSERT_EQ(pageText["text"]["runs"].size(), 1u);
    EXPECT_EQ(pageText["text"]["runs"][0]["insert"]["command"], "page");
    // The alignment is shared by every score; the position is what a linked part can change.
    EXPECT_EQ(pageText["alignment"]["rightPageHorizontal"], "right");
    EXPECT_EQ(pageText["position"]["independentRightPages"], true);
    EXPECT_TRUE(pageText["position"].contains("rightPageOffsetX"));
    const auto& placements = pageNumber["pageText"]["placements"];
    ASSERT_EQ(placements.size(), 2u);
    EXPECT_EQ(placements[0]["kind"], "page");
    EXPECT_EQ(placements[0]["anchor"], "score0.page1");
    EXPECT_EQ(placements[1]["anchor"], "score1.page1");
    // The part keeps the score's position, so no placement restates it.
    EXPECT_FALSE(placements[1].contains("position"));
}

TEST(MnxGapReport, PageTextRangesListEveryExportedPage)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("tempo_varied_staves.musx");

    // The score's running page number starts on page 2 and continues through the last page.
    const auto& pages = mnx["scores"][0]["pages"];
    ASSERT_EQ(pages.size(), 3u);
    const nlohmann::json* runningNumber = nullptr;
    for (const auto& gap : report["gaps"]) {
        if (gap["type"] == "page-text" && gap["pageText"]["assignment"]["start"] == 2) {
            runningNumber = &gap;
            break;
        }
    }
    ASSERT_NE(runningNumber, nullptr);
    EXPECT_EQ((*runningNumber)["pageText"]["assignment"]["end"], 0);
    // The score's own pages come first; the linked parts' pages follow in the same gap.
    const auto& placements = (*runningNumber)["pageText"]["placements"];
    ASSERT_GT(placements.size(), 2u);
    EXPECT_EQ(placements[0]["anchor"], pages[1]["id"]);
    EXPECT_EQ(placements[1]["anchor"], pages[2]["id"]);
    EXPECT_FALSE(placements[2]["anchor"].get<std::string>().starts_with("score0."));
}

TEST(MnxGapReport, FloatingStaffListMembersOfStaffTextAreOneGap)
{
    setupTestDataPaths();

    denigma::Buffer buffer;
    readFile(getInputPath() / "reference" / utils::utf8ToPath("notAscii-其れ.enigmaxml"), buffer);
    std::string xml(buffer.begin(), buffer.end());

    // A technique text placed through a staff list on the one real staff and the floating bottom
    // staff, as Finale stores a staff list: one assignment per row, sharing a staff group. (A group
    // with a floating top-staff member is system text, which the global expression path reports.)
    const std::string measureNeedle = "<measSpec cmper=\"1\">";
    const auto measurePos = xml.find(measureNeedle);
    ASSERT_NE(measurePos, std::string::npos);
    xml.insert(measurePos + measureNeedle.size(), "<hasExpr/>");
    const std::string partNeedle = "<partDef cmper=\"0\">";
    const auto partPos = xml.find(partNeedle);
    ASSERT_NE(partPos, std::string::npos);
    std::string assignments;
    constexpr int staffAssigns[] = {1, -2};
    for (int inci = 0; inci < 2; ++inci) {
        assignments += "<measExprAssign cmper=\"1\" inci=\"" + std::to_string(inci) + "\"><textExprID>900</textExprID><horzEduOff>1024</horzEduOff>"
                       + "<staffAssign>" + std::to_string(staffAssigns[inci]) + "</staffAssign><staffGroup>1</staffGroup></measExprAssign>\n";
    }
    xml.insert(partPos, R"xml(<textBlock cmper="900">
      <textID>900</textID>
      <lineSpacingPercent>100</lineSpacingPercent>
      <newPos36/>
      <showShape/>
      <wordWrap/>
      <textTag>expression</textTag>
    </textBlock>
    <textExprDef cmper="900">
      <textIDKey>900</textIDKey>
      <categoryID>5</categoryID>
      <horzMeasExprAlign>manual</horzMeasExprAlign>
      <vertMeasExprAlign>aboveStaff</vertMeasExprAlign>
    </textExprDef>
    )xml" + assignments);
    const auto textsPos = xml.find("</texts>");
    ASSERT_NE(textsPos, std::string::npos);
    xml.insert(textsPos, "<expression number=\"900\">^fontTxt(Times New Roman,4096)^size(12)^nfx(0)pizz.</expression>\n");

    denigma::ConverterRegistry registry;
    denigma::formats::mnx::registerConverters(registry);
    const auto* converter = registry.find(denigma::FormatId::EnigmaXml, denigma::FormatId::MnxJson);
    ASSERT_NE(converter, nullptr);
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = "floating_staff_list.enigmaxml";
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;
    const auto result =
        converter->convert(std::as_bytes(std::span<const char>(xml.data(), xml.size())), output, denigma::ConversionRequest{&options});
    for (const auto& diagnostic : result.diagnostics()) {
        ADD_FAILURE() << diagnostic.message;
    }

    // The member on the real staff is native text, as before.
    const auto mnx = nlohmann::json::parse(output.str());
    const auto& texts = mnx["parts"][0]["measures"][0]["text"];
    ASSERT_EQ(texts.size(), 1u);
    EXPECT_EQ(texts[0]["id"], "m1.textExp900.inci0");

    // The floating member names no staff, so it is a gap at the global measure listing only the floating members.
    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    const auto* gap = findGap(report, "m1", "expression");
    ASSERT_NE(gap, nullptr);
    EXPECT_EQ((*gap)["extent"], "complete");
    EXPECT_EQ((*gap)["position"]["numerator"], 1);
    EXPECT_EQ((*gap)["position"]["denominator"], 4);
    EXPECT_EQ((*gap)["expression"]["type"], "technique-text");
    EXPECT_EQ((*gap)["expression"]["text"]["plain"], "pizz.");
    const auto& placements = (*gap)["expression"]["placements"];
    ASSERT_EQ(placements.size(), 1u);
    EXPECT_EQ(placements[0]["kind"], "system-bottom");
    EXPECT_EQ(placements[0]["anchor"], "m1");
    EXPECT_EQ(placements[0]["placement"], "above");
}

TEST(MnxGapReport, ArticulationsMnxCannotCarryAreCompleteGaps)
{
    setupTestDataPaths();
    const auto countGaps = [](const nlohmann::json& report, const std::string& anchor, const std::string& kind) {
        return std::count_if(report["gaps"].begin(), report["gaps"].end(), [&](const nlohmann::json& gap) {
            return gap.value("anchor", "") == anchor && gap["type"] == "articulation" && gap["articulation"]["kind"] == kind;
        });
    };
    const auto [mnx, report] = convertMusxWithGaps("arrow_glyphs.musx");
    // No articulation is written as text.
    for (const auto& measure : mnx.at("parts").at(0).at("measures")) {
        EXPECT_FALSE(measure.contains("text"));
    }

    // An arrow far above its chord is an unrecognized mark, a complete gap on its event.
    const auto* unrecognizedGap = findGap(report, "ev10", "articulation");
    ASSERT_NE(unrecognizedGap, nullptr);
    EXPECT_EQ((*unrecognizedGap)["extent"], "complete");
    EXPECT_EQ((*unrecognizedGap)["articulation"]["kind"], "unrecognized");
    EXPECT_FALSE((*unrecognizedGap)["articulation"].contains("glyph"));
    EXPECT_EQ((*unrecognizedGap)["articulation"]["codePoint"], 72);
    EXPECT_EQ(report["fonts"][(*unrecognizedGap)["articulation"]["font"].get<std::string>()]["name"], "Engraver Text T");
    EXPECT_EQ(findGap(report, "ev10", "text-formatting"), nullptr);

    // A strum arrow is recognized, but MNX has no marking for it, so it is a complete gap as well.
    const auto* strumGap = findGap(report, "ev13", "articulation");
    ASSERT_NE(strumGap, nullptr);
    EXPECT_EQ((*strumGap)["extent"], "complete");
    EXPECT_EQ((*strumGap)["articulation"]["kind"], "strum-arrow");
    EXPECT_EQ((*strumGap)["articulation"]["direction"], "up");

    // The wavy arrow beside its chord is an arpeggio, which MNX carries.
    EXPECT_EQ(findGap(report, "ev9", "articulation"), nullptr);

    // Dropping unknown articulations leaves the unrecognized mark out of the report too, but not the strum arrow.
    const auto [droppedMnx, droppedReport] = convertMusxWithGaps("arrow_glyphs.musx", true);
    EXPECT_EQ(countGaps(droppedReport, "ev10", "unrecognized"), 0);
    EXPECT_EQ(countGaps(droppedReport, "ev13", "strum-arrow"), 1);
}

TEST(MnxGapReport, ParenthesizedAccidentalArticulationsBecomeTheNotesAccidental)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("artic_accis.musx");
    std::map<std::string, nlohmann::json> notes;
    for (const auto& measure : mnx.at("parts").at(0).at("measures")) {
        for (const auto& sequence : measure.at("sequences")) {
            for (const auto& item : sequence.at("content")) {
                for (const auto& note : item.value("notes", nlohmann::json::array())) {
                    notes.emplace(note.value("id", ""), note);
                }
            }
        }
    }
    for (const auto* id : {"ev5n1", "ev13n1"}) {
        ASSERT_TRUE(notes.contains(id)) << id;
        const auto& display = notes.at(id).at("accidentalDisplay");
        EXPECT_TRUE(display.at("show").get<bool>()) << id;
        EXPECT_TRUE(display.at("force").get<bool>()) << id;
        EXPECT_EQ(display.at("enclosure").at("symbol"), "parentheses") << id;
    }
    ASSERT_TRUE(notes.contains("ev12n1"));
    EXPECT_FALSE(notes.at("ev12n1").contains("accidentalDisplay"));
    for (const auto& gap : report["gaps"]) {
        EXPECT_NE(gap["type"], "articulation") << gap.dump();
    }
}

TEST(MnxGapReport, SpanningEnclosuresAreCompleteGaps)
{
    setupTestDataPaths();
    const auto expectGap = [](const nlohmann::json& report, const std::string& anchor, const std::string& kind) {
        const auto* gap = findGap(report, anchor, "articulation");
        ASSERT_NE(gap, nullptr) << anchor;
        EXPECT_EQ((*gap)["extent"], "complete") << anchor;
        EXPECT_EQ((*gap)["articulation"]["kind"], kind) << anchor;
    };
    const auto [mnx, report] = convertMusxWithGaps("artic_enclosures.musx");
    expectGap(report, "ev5", "spanning-enclosure");
    EXPECT_EQ((*findGap(report, "ev5", "articulation"))["articulation"]["side"], "opening");
    expectGap(report, "ev7", "spanning-enclosure");
    EXPECT_EQ((*findGap(report, "ev7", "articulation"))["articulation"]["side"], "closing");
    // Delimiters on the wrong side of their entries are unrecognized.
    expectGap(report, "ev13", "unrecognized");
    expectGap(report, "ev15", "unrecognized");

    // Dropping unknown articulations keeps the enclosure ends and drops only the unrecognized delimiters.
    const auto [droppedMnx, droppedReport] = convertMusxWithGaps("artic_enclosures.musx", true);
    expectGap(droppedReport, "ev5", "spanning-enclosure");
    expectGap(droppedReport, "ev7", "spanning-enclosure");
    EXPECT_EQ(findGap(droppedReport, "ev13", "articulation"), nullptr);
    EXPECT_EQ(findGap(droppedReport, "ev15", "articulation"), nullptr);
}

namespace {

/// @brief Converts a fixture to MNX with a gap collector after @p edit changes its EnigmaXML.
MnxWithGaps convertEditedMusxWithGaps(const std::string& fileName, const std::function<void(std::string&)>& edit)
{
    std::filesystem::path musxPath;
    copyInputToOutput(fileName, musxPath);
    denigma::DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = musxPath;
    const auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(musxPath, denigmaContext);
    std::string xml(inputData.primaryBuffer.begin(), inputData.primaryBuffer.end());
    edit(xml);

    denigma::ConverterRegistry registry;
    denigma::formats::mnx::registerConverters(registry);
    const auto* converter = registry.find(denigma::FormatId::EnigmaXml, denigma::FormatId::MnxJson);
    EXPECT_NE(converter, nullptr);
    std::ostringstream output;
    denigma::formats::mnx::Options options;
    options.common.sourceName = fileName;
    options.common.validate = false;
    denigma::classify::GapCollector collector;
    options.common.gapCollector = &collector;
    converter->convert(std::as_bytes(std::span<const char>(xml.data(), xml.size())), output, denigma::ConversionRequest{&options});
    return {nlohmann::json::parse(output.str()), nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}))};
}

std::vector<nlohmann::json> staffStateGaps(const nlohmann::json& report)
{
    std::vector<nlohmann::json> result;
    for (const auto& gap : report["gaps"]) {
        if (gap["type"] == "staff-state") {
            result.push_back(gap);
        }
    }
    return result;
}

/// @brief The ids of the staves in a layout's content, groups included, in order.
void collectLayoutStaffIds(const nlohmann::json& content, std::vector<std::string>& ids)
{
    for (const auto& item : content) {
        if (item.value("type", "") == "group") {
            collectLayoutStaffIds(item["content"], ids);
        } else {
            ids.push_back(item.value("id", ""));
        }
    }
}

nlohmann::json fractionJson(int numerator, int denominator)
{
    return {{"numerator", numerator}, {"denominator", denominator}};
}

} // namespace

TEST(MnxGapReport, StaffScalingIsAGapOnEveryScaledLayoutStaff)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("piano3staff.musx");

    // The score's one system reduces its first two staves to 80%. The linked parts keep their staves at 100%, so
    // their layouts report nothing, and neither does the scroll view, which has no staff-list scaling.
    std::vector<std::string> layoutStaffIds;
    for (const auto& layout : mnx["layouts"]) {
        std::vector<std::string> staffIds;
        collectLayoutStaffIds(layout["content"], staffIds);
        for (const auto& staffId : staffIds) {
            EXPECT_EQ(staffId.rfind(layout["id"].get<std::string>() + ".s", 0), 0u) << staffId;
        }
        layoutStaffIds.insert(layoutStaffIds.end(), staffIds.begin(), staffIds.end());
    }
    std::vector<std::string> scaledAnchors;
    for (const auto& gap : staffStateGaps(report)) {
        if (!gap["staffState"].contains("staffScaling")) {
            continue;
        }
        EXPECT_EQ(gap["extent"], "complete");
        EXPECT_FALSE(gap.contains("staff"));
        EXPECT_FALSE(gap.contains("position"));
        EXPECT_FALSE(gap["staffState"].contains("from"));
        EXPECT_EQ(gap["staffState"]["staffScaling"], fractionJson(4, 5));
        scaledAnchors.push_back(gap["anchor"].get<std::string>());
        EXPECT_NE(std::find(layoutStaffIds.begin(), layoutStaffIds.end(), gap["anchor"].get<std::string>()), layoutStaffIds.end()) << gap["anchor"];
    }
    EXPECT_EQ(scaledAnchors, (std::vector<std::string>{"S0-Sys1.slot1", "S0-Sys1.slot2"}));
}

TEST(MnxGapReport, ForceHideVisibilityIsAGapOnLayoutStaves)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("staff_styles.musx");

    // Staff 1 is hidden by a cutaway and staff 3 collapses; each style starts and ends partway through a measure of
    // the one system, so the state at the system's start is followed by the changes within it.
    struct ExpectedVisibility
    {
        std::string anchor;
        std::string visibility;
        std::optional<std::string> fromMeasure;
        std::optional<nlohmann::json> fromPosition;
    };
    const std::vector<ExpectedVisibility> expected = {
        {"S0-Sys1.slot1", "cutaway", std::nullopt, std::nullopt},
        {"S0-Sys1.slot1", "show", "m1", fractionJson(1, 2)},
        {"S0-Sys1.slot1", "cutaway", "m2", fractionJson(1, 4)},
        {"S0-Sys1.slot1", "show", "m2", fractionJson(1, 2)},
        {"S0-Sys1.slot1", "cutaway", "m3", std::nullopt},
        {"S0-Sys1.slot3", "hide", std::nullopt, std::nullopt},
        {"S0-Sys1.slot3", "show", "m2", fractionJson(5, 8)},
    };
    std::vector<nlohmann::json> visibilityGaps;
    for (const auto& gap : staffStateGaps(report)) {
        if (gap["staffState"].contains("visibility")) {
            visibilityGaps.push_back(gap);
        }
    }
    ASSERT_EQ(visibilityGaps.size(), expected.size());
    for (size_t index = 0; index < expected.size(); ++index) {
        const auto& gap = visibilityGaps[index];
        const auto& state = gap["staffState"];
        EXPECT_EQ(gap["anchor"], expected[index].anchor) << "gap " << index;
        EXPECT_EQ(state["visibility"], expected[index].visibility) << "gap " << index;
        ASSERT_EQ(state.contains("from"), expected[index].fromMeasure.has_value()) << "gap " << index;
        if (expected[index].fromMeasure) {
            EXPECT_EQ(state["from"]["anchor"], *expected[index].fromMeasure) << "gap " << index;
            EXPECT_EQ(state["from"].contains("position"), expected[index].fromPosition.has_value()) << "gap " << index;
            if (expected[index].fromPosition) {
                EXPECT_EQ(state["from"]["position"], *expected[index].fromPosition) << "gap " << index;
            }
        }
    }
}

TEST(MnxGapReport, LinkedPartLayoutsReportTheirOwnStaffSettings)
{
    setupTestDataPaths();
    // Staff 1 hides itself with a cutaway, in the score and in the linked part that shows only that staff.
    const auto [mnx, report] = convertEditedMusxWithGaps("tablature.musx", [](std::string& xml) {
        const std::string staffNeedle = "<staffSpec cmper=\"1\">";
        const auto staffPos = xml.find(staffNeedle);
        ASSERT_NE(staffPos, std::string::npos);
        xml.insert(staffPos + staffNeedle.size(), "<hideMode>cutaway</hideMode>");
    });

    std::vector<std::string> expectedAnchors;
    for (const auto& layout : mnx["layouts"]) {
        const std::string layoutId = layout["id"];
        if (layoutId.find("-Sys") != std::string::npos) {
            expectedAnchors.push_back(layoutId + ".slot1");
        }
    }
    std::vector<std::string> anchors;
    for (const auto& gap : staffStateGaps(report)) {
        if (gap["staffState"].contains("visibility")) {
            EXPECT_EQ(gap["staffState"]["visibility"], "cutaway") << gap["anchor"];
            EXPECT_FALSE(gap["staffState"].contains("from")) << gap["anchor"];
            anchors.push_back(gap["anchor"].get<std::string>());
        }
    }
    EXPECT_NE(std::find(expectedAnchors.begin(), expectedAnchors.end(), "S1-Sys1.slot1"), expectedAnchors.end());
    EXPECT_EQ(anchors, expectedAnchors);
}

TEST(MnxGapReport, StaffLineSettingsAreGapsWhereTheyChange)
{
    setupTestDataPaths();
    {
        const auto [mnx, report] = convertMusxWithGaps("hidden_staff_lines.musx");
        const auto gaps = staffStateGaps(report);
        ASSERT_EQ(gaps.size(), 1u);
        EXPECT_EQ(gaps[0]["anchor"], "P1.m1");
        EXPECT_EQ(gaps[0]["staffState"], nlohmann::json({{"hideStaffLines", true}}));
    }

    // As in the MusicXML staff-lines test, measure 10 leaves out the middle of three lines, measure 11 returns to
    // four contiguous lines, and measure 12 leaves out the inner two of four.
    const auto [mnx, report] = convertEditedMusxWithGaps("custom_staves_2.musx", [](std::string& xml) {
        const auto replaceStyleLines = [&](const std::string& styleName, const std::vector<int>& lineNumbers) {
            const auto namePosition = xml.find("<styleName>" + styleName + "</styleName>");
            ASSERT_NE(namePosition, std::string::npos) << styleName;
            const auto start = xml.rfind("<customStaff>", namePosition);
            ASSERT_NE(start, std::string::npos) << styleName;
            const std::string endTag = "</customStaff>";
            const auto end = xml.find(endTag, start);
            ASSERT_NE(end, std::string::npos) << styleName;
            std::string lines = "<customStaff>";
            for (const int number : lineNumbers) {
                lines += "<staffLine>" + std::to_string(number) + "</staffLine>";
            }
            xml.replace(start, end + endTag.size() - start, lines + endTag);
        };
        replaceStyleLines("3-lines middle", {12, 14});
        replaceStyleLines("4-lines bottom", {12, 15});
    });
    std::map<std::string, nlohmann::json> omittedByMeasure;
    for (const auto& gap : staffStateGaps(report)) {
        if (gap["staffState"].contains("omittedLinePositions")) {
            omittedByMeasure[gap["anchor"].get<std::string>()] = gap["staffState"]["omittedLinePositions"];
        }
    }
    ASSERT_EQ(omittedByMeasure.size(), 3u);
    EXPECT_EQ(omittedByMeasure["P1.m10"].size(), 1u);
    EXPECT_TRUE(omittedByMeasure["P1.m11"].empty());
    EXPECT_EQ(omittedByMeasure["P1.m12"].size(), 2u);
}

namespace {

/// Exports slurs_2voices.musx, whose first staff has notes in two layers, with one staff style on that staff. The style
/// has the alternate notation elements @p notation and covers @p range, the assignment's range elements.
MnxWithGaps convertAlternateNotationWithGaps(const std::string& notation, const std::string& range)
{
    return convertEditedMusxWithGaps("slurs_2voices.musx", [&](std::string& xml) {
        pugi::xml_document source;
        ASSERT_TRUE(source.load_string(xml.c_str()));
        auto staff = source.select_node("//others/staffSpec[@cmper='1']").node();
        ASSERT_TRUE(staff);
        staff.append_child("hasStyles");
        const std::string styles = "<staffStyle cmper=\"900\"><staffLines>5</staffLines><lineSpace>24</lineSpace>" + notation
                                   + "<styleName>Test</styleName><mask><altNotation/></mask></staffStyle>"
                                     "<staffStyleAssign cmper=\"1\" inci=\"0\"><style>900</style>"
                                   + range + "</staffStyleAssign>";
        ASSERT_TRUE(staff.parent().append_buffer(styles.data(), styles.size()));
        std::ostringstream edited;
        source.save(edited);
        xml = edited.str();
    });
}

std::vector<nlohmann::json> alternateNotationGaps(const nlohmann::json& report)
{
    std::vector<nlohmann::json> result;
    for (const auto& gap : report["gaps"]) {
        if (gap["type"] == "alternate-notation") {
            result.push_back(gap);
        }
    }
    return result;
}

/// The number of notes that each measure of the first part has on its first staff.
std::vector<size_t> firstStaffNoteCounts(const nlohmann::json& mnx)
{
    std::vector<size_t> result;
    for (const auto& measure : mnx["parts"][0]["measures"]) {
        size_t count = 0;
        for (const auto& sequence : measure["sequences"]) {
            if (sequence.value("staff", 1) == 1) {
                for (const auto& event : sequence["content"]) {
                    count += event.value("notes", nlohmann::json::array()).size();
                }
            }
        }
        result.push_back(count);
    }
    return result;
}

} // namespace

TEST(MnxGapReport, SlashesAreGapsOverTheirNotes)
{
    setupTestDataPaths();
    const auto [plainMnx, plainReport] = convertMusxWithGaps("slurs_2voices.musx");
    const auto plainCounts = firstStaffNoteCounts(plainMnx);
    ASSERT_EQ(plainCounts.size(), 4u);
    EXPECT_TRUE(alternateNotationGaps(plainReport).empty());

    {
        // Slashes over whole measures end where the next measure starts.
        const auto [mnx, report] = convertAlternateNotationWithGaps("<altNotation>slashBeats</altNotation><altHideOtherNotes/><altSlashDots/>",
            "<startMeas>2</startMeas><startEdu>0</startEdu><endMeas>3</endMeas><endEdu>2147483647</endEdu>");
        EXPECT_EQ(firstStaffNoteCounts(mnx), plainCounts);
        const auto gaps = alternateNotationGaps(report);
        ASSERT_EQ(gaps.size(), 1u);
        EXPECT_EQ(gaps[0]["anchor"], "P1.m2");
        EXPECT_EQ(gaps[0]["staff"], 1);
        EXPECT_FALSE(gaps[0].contains("position"));
        const nlohmann::json expected = {
            {"style", "slash-beats"}, {"layer", 1}, {"hideOtherNotes", true}, {"slashDots", true}, {"end", {{"anchor", "P1.m4"}, {"staff", 1}}}};
        EXPECT_EQ(gaps[0]["alternateNotation"], expected);
    }
    {
        // Slashes over the first half of a measure leave the rest of it in ordinary notation.
        const auto [mnx, report] = convertAlternateNotationWithGaps(
            "<altNotation>slashBeats</altNotation>", "<startMeas>2</startMeas><startEdu>0</startEdu><endMeas>2</endMeas><endEdu>2047</endEdu>");
        EXPECT_EQ(firstStaffNoteCounts(mnx), plainCounts);
        const auto gaps = alternateNotationGaps(report);
        ASSERT_EQ(gaps.size(), 1u);
        const nlohmann::json expectedEnd = {{"anchor", "P1.m2"}, {"staff", 1}, {"position", fractionJson(1, 2)}};
        EXPECT_EQ(gaps[0]["alternateNotation"]["end"], expectedEnd);
    }
    {
        // Notation that lasts to the end of the document has no end.
        const auto [mnx, report] = convertAlternateNotationWithGaps(
            "<altNotation>rhythmic</altNotation>", "<startMeas>4</startMeas><startEdu>0</startEdu><endMeas>4</endMeas><endEdu>2147483647</endEdu>");
        EXPECT_EQ(firstStaffNoteCounts(mnx), plainCounts);
        const auto gaps = alternateNotationGaps(report);
        ASSERT_EQ(gaps.size(), 1u);
        EXPECT_EQ(gaps[0]["anchor"], "P1.m4");
        EXPECT_EQ(gaps[0]["alternateNotation"]["style"], "rhythmic");
        EXPECT_FALSE(gaps[0]["alternateNotation"].contains("end"));
    }
}

TEST(MnxGapReport, InstrumentChangeSlashesAreReportedOnce)
{
    setupTestDataPaths();
    // Staff 1 is written into the part of each instrument it plays, and its slashes last throughout.
    const auto [mnx, report] = convertEditedMusxWithGaps("instchange.musx", [](std::string& xml) {
        const std::string staffNeedle = "<staffSpec cmper=\"1\">";
        const auto staffPos = xml.find(staffNeedle);
        ASSERT_NE(staffPos, std::string::npos);
        xml.insert(staffPos + staffNeedle.size(), "<altNotation>slashBeats</altNotation>");
    });
    ASSERT_GT(mnx["parts"].size(), 1u);
    const auto gaps = alternateNotationGaps(report);
    ASSERT_EQ(gaps.size(), 1u);
    EXPECT_EQ(gaps[0]["anchor"], "P1.m1");
}

TEST(MnxGapReport, BlankNotationLeavesOutItsNotesWithoutAGap)
{
    setupTestDataPaths();
    const auto [plainMnx, plainReport] = convertMusxWithGaps("slurs_2voices.musx");
    auto expected = firstStaffNoteCounts(plainMnx);
    ASSERT_EQ(expected.size(), 4u);
    ASSERT_GT(expected[1], 0u);
    expected[1] = 0;
    const auto [mnx, report] = convertAlternateNotationWithGaps("<altNotation>blank</altNotation><altHideOtherNotes/>",
        "<startMeas>2</startMeas><startEdu>0</startEdu><endMeas>2</endMeas><endEdu>2147483647</endEdu>");
    EXPECT_EQ(firstStaffNoteCounts(mnx), expected);
    EXPECT_TRUE(alternateNotationGaps(report).empty());
}

TEST(MnxGapReport, InstrumentChangeStaffSettingsAreReportedOnce)
{
    setupTestDataPaths();
    // Staff 1 changes instruments, so it is written into several parts. Its hidden lines belong to the staff, not
    // to any one of those parts, so they are one gap. Tablature gaps take the same path in the same walk.
    const auto hideLines = [](std::string& xml) {
        const std::string staffNeedle = "<staffSpec cmper=\"1\">";
        const auto staffPos = xml.find(staffNeedle);
        ASSERT_NE(staffPos, std::string::npos);
        xml.insert(staffPos + staffNeedle.size(), "<hideStaffLines/>");
    };
    const auto [mnx, report] = convertEditedMusxWithGaps("instchange.musx", hideLines);
    ASSERT_GT(mnx["parts"].size(), 1u);
    const auto gaps = staffStateGaps(report);
    ASSERT_EQ(gaps.size(), 1u);
    EXPECT_EQ(gaps[0]["anchor"], "P1.m1");
    EXPECT_EQ(gaps[0]["staffState"], nlohmann::json({{"hideStaffLines", true}}));
}

TEST(MnxNoteheads, ParenthesizedNoteheadGlyphEnclosesTheNote)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertEditedMusxWithGaps("beamovers.musx", [](std::string& xml) {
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
    });
    const nlohmann::json* found = nullptr;
    const std::function<void(const nlohmann::json&)> findNote = [&](const nlohmann::json& value) {
        if (value.is_object() && value.value("id", "") == "ev128n1") {
            found = &value;
            return;
        }
        if (value.is_structured()) {
            for (const auto& child : value) {
                findNote(child);
            }
        }
    };
    findNote(mnx["parts"]);
    ASSERT_NE(found, nullptr);
    EXPECT_EQ((*found)["notehead"], nlohmann::json::parse(R"({"shape": "oval"})")) << found->dump(4);
    EXPECT_EQ((*found)["markings"]["enclosure"], nlohmann::json::parse(R"({"symbol": "parentheses"})")) << found->dump(4);
    EXPECT_EQ(findGap(report, "ev128n1", "notehead"), nullptr);
}

TEST(MnxOttavas, HiddenOttavaOverNoWrittenNotesIsDropped)
{
    setupTestDataPaths();
    // Staff 2 of measure 2 holds only cue notes, which MNX discards; staff 1 has notes of its own. Give each a hidden
    // ottava over the whole measure, and staff 2 a visible one as well. Measure 1 of staff 1 gets hidden notes under a
    // hidden ottava.
    const auto [mnx, report] = convertEditedMusxWithGaps("multimeas_cue.musx", [](std::string& xml) {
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
            shapes +=
                "<smartShapeMeasMark cmper=\"2\" inci=\"" + std::to_string(staff - 1) + "\"><shapeNum>" + id + "</shapeNum></smartShapeMeasMark>";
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
    });
    ASSERT_EQ(mnx["parts"].size(), 2u);
    const auto& staff1Measure = mnx["parts"][0]["measures"][1];
    ASSERT_TRUE(staff1Measure.contains("ottavas")) << staff1Measure.dump(4);
    EXPECT_EQ(staff1Measure["ottavas"].size(), 1u);
    const auto& staff2Measure = mnx["parts"][1]["measures"][1];
    ASSERT_TRUE(staff2Measure.contains("ottavas")) << staff2Measure.dump(4);
    EXPECT_EQ(staff2Measure["ottavas"].size(), 1u) << "only the visible ottava over the cues";
    EXPECT_FALSE(mnx["parts"][0]["measures"][0].contains("ottavas")) << "MNX writes hidden notes as spaces";
}

namespace {

constexpr double kFormatTolerance = 1e-6;

/// @brief The payload of the one format gap anchored to @p anchor, or an empty object with a test failure.
nlohmann::json formatPayload(const nlohmann::json& report, const std::string& anchor, const std::string& type, const std::string& key)
{
    const auto* gap = findGap(report, anchor, type);
    EXPECT_NE(gap, nullptr) << anchor;
    if (!gap) {
        return nlohmann::json::object();
    }
    EXPECT_EQ((*gap)["extent"], "complete");
    EXPECT_FALSE(gap->contains("staff"));
    EXPECT_FALSE(gap->contains("position"));
    EXPECT_EQ((*gap)[key]["unit"], "evpu");
    return (*gap)[key];
}

struct ExpectedPageMargins
{
    double top;
    double left;
    double bottom;
    double right;
};

void expectPageFormat(
    const nlohmann::json& report, const std::string& pageId, double width, double height, const ExpectedPageMargins& margins, double scaling)
{
    SCOPED_TRACE(pageId);
    const auto format = formatPayload(report, pageId, "page-format", "pageFormat");
    ASSERT_FALSE(format.empty());
    EXPECT_NEAR(format["width"].get<double>(), width, kFormatTolerance);
    EXPECT_NEAR(format["height"].get<double>(), height, kFormatTolerance);
    EXPECT_NEAR(format["margins"]["top"].get<double>(), margins.top, kFormatTolerance);
    EXPECT_NEAR(format["margins"]["left"].get<double>(), margins.left, kFormatTolerance);
    EXPECT_NEAR(format["margins"]["bottom"].get<double>(), margins.bottom, kFormatTolerance);
    EXPECT_NEAR(format["margins"]["right"].get<double>(), margins.right, kFormatTolerance);
    EXPECT_NEAR(format["scaling"].get<double>(), scaling, kFormatTolerance);
}

void expectSystemFormat(const nlohmann::json& report, const std::string& systemId, double left, double right, double staffSpace)
{
    SCOPED_TRACE(systemId);
    const auto format = formatPayload(report, systemId, "system-format", "systemFormat");
    ASSERT_FALSE(format.empty());
    EXPECT_NEAR(format["margins"]["left"].get<double>(), left, kFormatTolerance);
    EXPECT_NEAR(format["margins"]["right"].get<double>(), right, kFormatTolerance);
    EXPECT_NEAR(format["staffSpace"].get<double>(), staffSpace, kFormatTolerance);
    EXPECT_NEAR(format["scaling"].get<double>(), staffSpace / musx::dom::EVPU_PER_SPACE, kFormatTolerance);
}

} // namespace

TEST(MnxGapReport, PageFormatWithHoldMargins)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("musicxml/page70-staff82ev.musx");

    // Facing pages: the wider margin changes sides.
    expectPageFormat(report, "score0.page1", 2448, 3168, {180, 180, 180, 144}, 0.7);
    expectPageFormat(report, "score0.page2", 2448, 3168, {180, 144, 180, 180}, 0.7);
    expectSystemFormat(report, "score0.system1", 100.8, 12.6, 14.35);
    expectSystemFormat(report, "score0.system2", 16.8, 12.6, 14.35);
}

TEST(MnxGapReport, PageFormatWithoutHoldMargins)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("musicxml/page70nohold-staff82ev.musx");

    expectPageFormat(report, "score0.page1", 1713.6, 2217.6, {126, 100.8, 126, 100.8}, 0.7);
    expectSystemFormat(report, "score0.system1", 100.8, 0, 14.35);

    // The second page is at 100%.
    const auto page2 = formatPayload(report, "score0.page2", "page-format", "pageFormat");
    EXPECT_NEAR(page2["width"].get<double>(), 2448, kFormatTolerance);
    EXPECT_NEAR(page2["scaling"].get<double>(), 1, kFormatTolerance);
    const auto systemId = mnx["scores"][0]["pages"][1]["systems"][0]["id"].get<std::string>();
    const auto system = formatPayload(report, systemId, "system-format", "systemFormat");
    EXPECT_NEAR(system["staffSpace"].get<double>(), 20.5, kFormatTolerance);
}

TEST(MnxGapReport, SystemFormatStatesMarginsAndStaffSpace)
{
    setupTestDataPaths();
    const auto held = convertMusxWithGaps("pageDiffThanOpts.musx").report;
    expectSystemFormat(held, "score0.system1", 576, 0, 20.25);
    expectSystemFormat(held, "score0.system2", 24, 0, 20.25);

    const auto notHeld = convertEditedMusxWithGaps("pageDiffThanOpts.musx", [](std::string& xml) {
        const auto start = xml.find("<staffSystemSpec cmper=\"2\"");
        ASSERT_NE(start, std::string::npos);
        const std::string flag = "<scaleContentOnly/>";
        const auto position = xml.find(flag, start);
        ASSERT_LT(position, xml.find("</staffSystemSpec>", start));
        xml.erase(position, flag.size());
    }).report;
    expectSystemFormat(notHeld, "score0.system1", 576, 0, 20.25);
    // 2448 - 216 = 2232, and 2232 - 2232 * 27/32 = 348.75.
    expectSystemFormat(notHeld, "score0.system2", 24, 348.75, 20.25);
}

TEST(MnxGapReport, SystemStaffSpaceExcludesStaffScaling)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertMusxWithGaps("piano3staff.musx");

    expectSystemFormat(report, "score0.system1", 360, 0, 20.4);
    const auto* staffGap = findGap(report, "S0-Sys1.slot1", "staff-state");
    ASSERT_NE(staffGap, nullptr);
    EXPECT_EQ((*staffGap)["staffState"]["staffScaling"], fractionJson(4, 5));
}

TEST(MnxGapReport, EveryPageAndSystemHasOneFormatGap)
{
    setupTestDataPaths();
    // The first fixture has blank pages, and the second has linked parts.
    for (const std::string fileName : {"totpages.musx", "piano3staff.musx"}) {
        SCOPED_TRACE(fileName);
        const auto [mnx, report] = convertMusxWithGaps(fileName);
        std::vector<std::string> expected;
        for (const auto& score : mnx["scores"]) {
            for (const auto& page : score.value("pages", nlohmann::json::array())) {
                expected.push_back(page["id"].get<std::string>());
                for (const auto& system : page["systems"]) {
                    expected.push_back(system["id"].get<std::string>());
                }
            }
        }
        std::vector<std::string> actual;
        for (const auto& gap : report["gaps"]) {
            if (gap["type"] == "page-format" || gap["type"] == "system-format") {
                actual.push_back(gap["anchor"].get<std::string>());
            }
        }
        EXPECT_FALSE(expected.empty());
        EXPECT_EQ(actual, expected);
    }
}

TEST(MnxGapReport, UncalculatedLayoutHasNoFormatGaps)
{
    setupTestDataPaths();
    const auto [mnx, report] = convertEditedMusxWithGaps("piano3staff.musx", [](std::string& xml) {
        const auto start = xml.find("<partDef cmper=\"1\"");
        ASSERT_NE(start, std::string::npos);
        const auto end = xml.find("</partDef>", start);
        ASSERT_NE(end, std::string::npos);
        xml.insert(end, "<needsRecalc/>");
        // An uncalculated layout has no measures assigned to its systems.
        for (auto system = xml.find("<staffSystemSpec "); system != std::string::npos; system = xml.find("<staffSystemSpec ", system + 1)) {
            const auto tagEnd = xml.find('>', system);
            if (xml.substr(system, tagEnd - system).find("part=\"1\"") == std::string::npos) {
                continue;
            }
            for (const std::string element : {"startMeas", "endMeas"}) {
                const auto valueStart = xml.find("<" + element + ">", tagEnd) + element.size() + 2;
                xml.replace(valueStart, xml.find('<', valueStart) - valueStart, "0");
            }
        }
    });
    EXPECT_NE(findGap(report, "score0.page1", "page-format"), nullptr);
    for (const auto& gap : report["gaps"]) {
        EXPECT_NE(gap.value("anchor", "").rfind("score1.", 0), 0u) << gap.dump();
    }
}
