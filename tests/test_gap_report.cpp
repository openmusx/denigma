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
#include <optional>
#include <string>
#include <utility>

#include "nlohmann/json.hpp"
#include "gtest/gtest.h"

#include "denigma/classify/gaps.h"
#include "denigma/gap_report.h"

TEST(GapReport, SerializesEmptyAndStructuredReports)
{
    denigma::classify::GapCollector collector;
    const denigma::GapReportOptions producer{{"denigma", "TEST", "abc123"}, {}};
    const auto empty = denigma::serializeGapReport(collector, producer);
    EXPECT_NE(empty.find("\"gaps\": []"), std::string::npos);

    denigma::classify::ChordSymbolClassification chord;
    chord.suffix.strings.push_back({"6", denigma::classify::chord::SuffixString::Position::Above});
    chord.suffix.strings.push_back({"9", denigma::classify::chord::SuffixString::Position::Below});
    collector.add({"P1.m1", std::nullopt, musx::util::Fraction{0, 1}}, std::move(chord));

    const auto report = denigma::serializeGapReport(collector, producer);
    EXPECT_NE(report.find("\"position\": \"above\""), std::string::npos);
    EXPECT_NE(report.find("\"position\": \"below\""), std::string::npos);
    EXPECT_EQ(report.find("\"quality\": null"), std::string::npos);
}

TEST(GapReport, WritesFretboardsOnceInAReportLevelTable)
{
    using namespace denigma::classify;
    musx::util::FretboardDisplayData diagram;
    diagram.stringCount = 6;
    diagram.fretCount = 4;
    diagram.fretboardNumber = 8;
    diagram.showFretboardNumber = true;
    diagram.fretNumberText = "fr.";
    diagram.cells = {
        {6, 8, musx::dom::details::FretboardDiagram::Shape::Closed, 1},
        {1, 10, musx::dom::details::FretboardDiagram::Shape::Closed, 0},
        {5, 0, musx::dom::details::FretboardDiagram::Shape::Muted, 0},
    };
    diagram.barres = {{8, 1, 6}};
    auto other = diagram;
    other.barres[0].fret = 9;

    GapCollector collector;
    const auto addChord = [&](std::optional<FretboardClassification> fretboard) {
        ChordSymbolClassification chord;
        chord.fretboard = std::move(fretboard);
        collector.add({"P1.m1", std::nullopt, musx::util::Fraction{0, 1}}, std::move(chord));
    };
    addChord(diagram);
    addChord(std::nullopt);
    addChord(diagram);
    addChord(other);
    addChord(FontFretboard{});

    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    const auto& gaps = report["gaps"];
    ASSERT_EQ(gaps.size(), size_t(5));
    EXPECT_EQ(gaps[0]["chord"]["fretboard"], "1");
    EXPECT_FALSE(gaps[1]["chord"].contains("fretboard"));
    EXPECT_EQ(gaps[2]["chord"]["fretboard"], "1");
    EXPECT_EQ(gaps[3]["chord"]["fretboard"], "2");
    EXPECT_EQ(gaps[4]["chord"]["fretboard"], "3");

    const auto& table = report["fretboards"];
    ASSERT_EQ(table.size(), size_t(3));
    const auto& first = table["1"];
    EXPECT_EQ(first["kind"], "diagram");
    EXPECT_EQ(first["strings"], 6);
    EXPECT_EQ(first["frets"], 4);
    EXPECT_EQ(first["fretboardNumber"], 8);
    EXPECT_EQ(first["showFretboardNumber"], true);
    EXPECT_EQ(first["fretNumberText"], "fr.");
    ASSERT_EQ(first["cells"].size(), size_t(3));
    EXPECT_EQ(first["cells"][0]["finger"], 1);
    EXPECT_FALSE(first["cells"][1].contains("finger"));
    EXPECT_EQ(first["cells"][2]["shape"], "muted");
    EXPECT_FALSE(first.contains("unplayed"));
    ASSERT_EQ(first["barres"].size(), size_t(1));
    EXPECT_EQ(first["barres"][0]["fret"], 8);
    EXPECT_EQ(first["barres"][0]["startString"], 1);
    EXPECT_EQ(first["barres"][0]["endString"], 6);
    EXPECT_EQ(table["2"]["barres"][0]["fret"], 9);
    EXPECT_EQ(table["3"], nlohmann::json({{"kind", "font"}}));
}

TEST(GapReport, OmitsTheFretboardTableWhenNoChordHasOne)
{
    denigma::classify::GapCollector collector;
    collector.add({"P1.m1", std::nullopt, musx::util::Fraction{0, 1}}, denigma::classify::ChordSymbolClassification{});
    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    EXPECT_FALSE(report.contains("fretboards"));
}

TEST(GapReport, SerializesExtentPlacementsAndExpressionPayloads)
{
    denigma::classify::GapCollector collector;
    const denigma::GapReportOptions producer{{"denigma", "TEST", "abc123"}, {}};

    denigma::classify::ExpressionClassification tempo;
    tempo.type = denigma::classify::ExpressionType::TempoMark;
    tempo.basis = denigma::classify::ClassificationBasis::FinaleCategory;
    tempo.scope = denigma::classify::ExpressionScope::TopStaff;
    tempo.value = denigma::classify::expression::TempoText{{"Allegro", musx::dom::Tempo{120, 1024}}};
    // A staff-list group of three; the gap lists the first and the last, each at its target place.
    tempo.members = {
        {denigma::classify::ExpressionScope::TopStaff, 0, musx::dom::VerticalPlacement::Above},
        {denigma::classify::ExpressionScope::Staff, 3, musx::dom::VerticalPlacement::Above},
        {denigma::classify::ExpressionScope::Staff, 4, musx::dom::VerticalPlacement::NotApplicable},
    };
    collector.add({"m1.textExp24.inci0", std::nullopt, std::nullopt},
        denigma::classify::ExpressionGap{tempo, {{0, {"m1", std::nullopt, std::nullopt}}, {2, {"P2.m1", 2, std::nullopt}}}},
        denigma::classify::GapExtent::Partial);
    collector.add({"m1.tempoDef.inci0", std::nullopt, std::nullopt}, denigma::classify::PlaybackOnly{}, denigma::classify::GapExtent::Partial);
    denigma::classify::FormattedText text;
    text.runs.push_back({"x", {}, {"metNoteQuarterUp"}, std::nullopt});
    text.runs.push_back({"7", {}, {}, denigma::classify::text::Insert{denigma::classify::text::Insert::Kind::Other, "page", {"1"}}});
    text.runs.push_back({"Anw", {}, {}, std::nullopt});
    text.runs.back().symbolText = denigma::classify::text::SymbolText::Unmapped;
    text.runs.push_back({"\xCE\xB1", {}, {}, std::nullopt});
    text.runs.back().symbolText = denigma::classify::text::SymbolText::Converted;
    text.plainText = "x7Anw\xCE\xB1";
    collector.add({"m2", std::nullopt, musx::util::Fraction{1, 4}}, text);

    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, producer));
    ASSERT_EQ(report["gaps"].size(), 3);
    const auto& tempoGap = report["gaps"][0];
    EXPECT_EQ(tempoGap["extent"], "partial");
    EXPECT_EQ(tempoGap["type"], "expression");
    EXPECT_EQ(tempoGap["expression"]["type"], "tempo-mark");
    EXPECT_EQ(tempoGap["expression"]["basis"], "finale-category");
    EXPECT_EQ(tempoGap["expression"]["scope"], "top-staff");
    EXPECT_EQ(tempoGap["expression"]["tempo"]["beatsPerMinute"], 120);
    EXPECT_FALSE(tempoGap["expression"].contains("text")); // no source text context
    EXPECT_FALSE(tempoGap.contains("placements")) << "placements belong to the payload";
    const auto& placements = tempoGap["expression"]["placements"];
    ASSERT_EQ(placements.size(), 2);
    EXPECT_EQ(placements[0]["kind"], "system-top");
    EXPECT_EQ(placements[0]["anchor"], "m1");
    EXPECT_EQ(placements[0]["placement"], "above");
    EXPECT_EQ(placements[1]["kind"], "staff");
    EXPECT_EQ(placements[1]["anchor"], "P2.m1");
    EXPECT_EQ(placements[1]["staff"], 2);
    EXPECT_FALSE(placements[1].contains("placement")) << "the third member's side is not stated";

    EXPECT_EQ(report["gaps"][1]["type"], "playback-only");
    EXPECT_EQ(report["gaps"][1]["extent"], "partial");
    EXPECT_FALSE(report["gaps"][1].contains("placements"));

    const auto& textGap = report["gaps"][2];
    EXPECT_EQ(textGap["type"], "formatted-text");
    EXPECT_EQ(textGap["extent"], "complete");
    EXPECT_EQ(textGap["text"]["plain"], "x7Anw\xCE\xB1");
    EXPECT_EQ(textGap["text"]["runs"][0]["glyphs"][0], "metNoteQuarterUp");
    EXPECT_FALSE(textGap["text"]["runs"][0].contains("insert"));
    EXPECT_EQ(textGap["text"]["runs"][1]["insert"]["kind"], "other");
    EXPECT_EQ(textGap["text"]["runs"][1]["insert"]["command"], "page");
    EXPECT_EQ(textGap["text"]["runs"][1]["insert"]["parameters"][0], "1");
    EXPECT_FALSE(textGap["text"]["runs"][1].contains("symbolText"));
    EXPECT_EQ(textGap["text"]["runs"][2]["symbolText"], "unmapped");
    EXPECT_EQ(textGap["text"]["runs"][3]["symbolText"], "converted");
}

TEST(GapReport, SerializesSmartShapeSpansAndPresetArrowheads)
{
    using namespace denigma::classify;
    GapCollector collector;

    smartshape::GeneralLine line;
    line.lineStyle = smartshape::GeneralLine::LineStyle::Dashed;
    line.lineVisible = true;
    line.lineWidth = 118;
    line.dashOn = 1152;
    line.dashOff = 576;
    line.startCap.type = smartshape::LineCap::Type::Hook;
    line.startCap.hookLength = -768;
    line.endCap.type = smartshape::LineCap::Type::ArrowheadPreset;
    line.endCap.preset = musx::dom::ArrowheadPreset::MediumCurved;
    SmartShapeClassification classification;
    classification.shapeType = musx::dom::others::SmartShape::ShapeType::CustomLine;
    classification.value = line;
    collector.add({"P1.m3", 2, musx::util::Fraction{1, 4}}, SmartShapeGap{classification, GapAnchor{"P1.m5", 2, musx::util::Fraction{0, 1}}});

    SmartShapeClassification bend;
    bend.shapeType = musx::dom::others::SmartShape::ShapeType::BendHat;
    collector.add({"ev12n1", std::nullopt, std::nullopt}, SmartShapeGap{bend, GapAnchor{"ev13n1", std::nullopt, std::nullopt}});

    // The same preset on a second line adds nothing to the table.
    SmartShapeClassification another = classification;
    collector.add({"P2.m1", std::nullopt, musx::util::Fraction{0, 1}}, SmartShapeGap{another, std::nullopt});

    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    ASSERT_EQ(report["gaps"].size(), 3);
    const auto& lineGap = report["gaps"][0];
    EXPECT_EQ(lineGap["anchor"], "P1.m3");
    EXPECT_EQ(lineGap["staff"], 2);
    EXPECT_EQ(lineGap["position"]["denominator"], 4);
    EXPECT_FALSE(lineGap.contains("end")) << "the end belongs to the payload";
    EXPECT_EQ(lineGap["smartShape"]["end"]["anchor"], "P1.m5");
    EXPECT_EQ(lineGap["smartShape"]["end"]["staff"], 2);
    EXPECT_EQ(lineGap["smartShape"]["end"]["position"]["numerator"], 0);
    EXPECT_EQ(lineGap["extent"], "complete");
    EXPECT_EQ(lineGap["type"], "smart-shape");
    EXPECT_EQ(lineGap["smartShape"]["shapeType"], "custom-line");
    EXPECT_EQ(lineGap["smartShape"]["kind"], "general-line");
    const auto& generalLine = lineGap["smartShape"]["generalLine"];
    EXPECT_EQ(generalLine["lineStyle"], "dashed");
    EXPECT_EQ(generalLine["dashOff"], 576);
    EXPECT_FALSE(generalLine.contains("lineChar"));
    EXPECT_FALSE(generalLine.contains("startText"));
    EXPECT_EQ(generalLine["startCap"]["type"], "hook");
    EXPECT_EQ(generalLine["startCap"]["hookLength"], -768);
    EXPECT_EQ(generalLine["endCap"]["type"], "arrowhead-preset");
    EXPECT_EQ(generalLine["endCap"]["preset"], "medium-curved");
    EXPECT_EQ(generalLine["endCap"]["arrowhead"], "preset-medium-curved");

    const auto& bendGap = report["gaps"][1];
    EXPECT_EQ(bendGap["anchor"], "ev12n1");
    EXPECT_FALSE(bendGap.contains("position"));
    EXPECT_EQ(bendGap["smartShape"]["end"]["anchor"], "ev13n1");
    EXPECT_EQ(bendGap["smartShape"]["shapeType"], "bend-hat");
    EXPECT_EQ(bendGap["smartShape"]["kind"], "unclassified");

    EXPECT_FALSE(report["gaps"][2]["smartShape"].contains("end"));

    ASSERT_EQ(report["arrowheads"].size(), 1);
    const auto& arrowhead = report["arrowheads"]["preset-medium-curved"];
    EXPECT_EQ(arrowhead["unit"], "staff-space");
    EXPECT_EQ(arrowhead["origin"], "line-end");
    EXPECT_NE(arrowhead["svg"].get<std::string>().find("<svg "), std::string::npos);
}

TEST(GapReport, SerializesTextFormattingAndInsertRanges)
{
    using namespace denigma::classify;
    GapCollector collector;
    TextFormatting formatting;
    formatting.font.name = "Maestro";
    formatting.font.size = 24;
    formatting.baseline = 6;
    formatting.superscript = 3;
    formatting.tracking = 20;
    formatting.sourceText = "p";
    formatting.ranges = {{"expr.text0", 2, 1}};
    collector.add({"expr", std::nullopt, std::nullopt}, formatting, GapExtent::Partial);
    collector.add({"expr", std::nullopt, std::nullopt},
        TextInsert{{text::Insert::Kind::PlaybackValue, "value", {}}, "p f", {{"expr.text0", 2, 1}, {"expr.text1", 0, 1}, {"expr.text2", 0, 1}}},
        GapExtent::Partial);
    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    EXPECT_EQ(report["schemaVersion"], denigma::GAP_REPORT_SCHEMA_VERSION);
    EXPECT_EQ(report["textReference"]["unit"], "evpu");
    EXPECT_EQ(report["textReference"]["staffSpace"], 24);
    const auto& style = report["gaps"][0];
    EXPECT_EQ(style["type"], "text-formatting");
    EXPECT_EQ(style["formatting"]["sourceText"], "p");
    // Fonts are written once, in the report's table, and named by key where they are used.
    const auto& fontKey = style["formatting"]["font"].get_ref<const std::string&>();
    EXPECT_EQ(report["fonts"][fontKey]["name"], "Maestro");
    EXPECT_EQ(style["formatting"]["baseline"], 6);
    EXPECT_EQ(style["formatting"]["superscript"], 3);
    EXPECT_EQ(style["formatting"]["tracking"], 20);
    EXPECT_FALSE(style.contains("textRanges"));
    EXPECT_EQ(style["formatting"]["ranges"][0], nlohmann::json({{"anchor", "expr.text0"}, {"offset", 2}, {"length", 1}}));
    const auto& insert = report["gaps"][1];
    EXPECT_EQ(insert["type"], "text-insert");
    EXPECT_EQ(insert["insert"]["kind"], "playback-value");
    EXPECT_EQ(insert["insert"]["command"], "value");
    EXPECT_EQ(insert["insert"]["sourceText"], "p f");
    EXPECT_TRUE(insert["insert"]["parameters"].empty());
    EXPECT_EQ(insert["insert"]["ranges"].size(), 3);
}

TEST(GapReport, SerializesExpressiveTextClassification)
{
    using namespace denigma::classify;
    GapCollector collector;
    ExpressionClassification classification;
    classification.type = ExpressionType::ExpressiveText;
    classification.value = expression::ExpressiveText{"dolce"};
    collector.add({"P1.m1", std::nullopt, std::nullopt}, ExpressionGap{classification, {}});
    const auto report = nlohmann::json::parse(denigma::serializeGapReport(collector, {{"denigma", "TEST", "abc123"}, {}}));
    EXPECT_EQ(report["gaps"][0]["expression"]["type"], "expressive-text");
    EXPECT_EQ(report["gaps"][0]["expression"]["expressiveText"]["text"], "dolce");
    EXPECT_FALSE(report["gaps"][0]["expression"].contains("genericText"));
}
