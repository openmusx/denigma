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
#include <filesystem>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/denigma.h"
#include "core/musx_reader.h"
#include "denigma/classify/multimeasure_rests.h"
#include "pugixml.hpp"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace denigma;

namespace {

using MultimeasureRestSpans = std::vector<std::pair<int, int>>; // start measure and duration

/// Leaves only measure 1 of tuplet_completion.enigmaxml with music and adds a linked part whose stored multimeasure rests
/// are 2-4 and, starting inside it, 4-5. The part, but not the score, shows the number 1 centered over measures 1, 3, 5.
void addOverlappingAndOneBarRests(pugi::xml_document& source)
{
    auto finale = source.child("finale");
    auto others = finale.child("others");
    for (const auto& gfhold : source.select_nodes("//details/gfhold[@cmper1='1' and @cmper2!='1' and not(@keep)]")) {
        gfhold.node().parent().remove_child(gfhold.node());
    }
    std::string xml = R"xml(<partDef cmper="1"><nameID>1</nameID><partOrder>1</partOrder><copies>1</copies></partDef>
        <partGlobals cmper="65534" part="1" shared="false"><showTransposed/></partGlobals>
        <instUsed cmper="0" inci="0" part="1" shared="false"><inst>1</inst><trackType>staff</trackType>
        <range><startMeas>1</startMeas><endMeas>32767</endMeas><endEdu>2147483647</endEdu></range></instUsed>
        <instUsed cmper="1" inci="0" part="1" shared="false"><inst>1</inst><trackType>staff</trackType>
        <range><startMeas>1</startMeas><endMeas>32767</endMeas><endEdu>2147483647</endEdu></range></instUsed>
        <pageSpec cmper="1" part="1" shared="false"><height>3168</height><width>2448</width><percent>100</percent>
        <firstSystem>1</firstSystem></pageSpec>
        <staffSystemSpec cmper="1" part="1" shared="false"><startMeas>1</startMeas><endMeas>7</endMeas>
        <ssysPercent>100</ssysPercent><staffHeight>6144</staffHeight></staffSystemSpec>
        <mmRest cmper="2" part="1" shared="false"><nextMeas>5</nextMeas><numStart>1</numStart></mmRest>
        <mmRest cmper="4" part="1" shared="false"><nextMeas>6</nextMeas><numStart>1</numStart></mmRest>
        <textBlock cmper="900"><textID>900</textID><textTag>expression</textTag></textBlock>
        <textExprDef cmper="900"><textIDKey>900</textIDKey><horzMeasExprAlign>centerOverMusic</horzMeasExprAlign>
        <horzExprAlign>center</horzExprAlign></textExprDef>)xml";
    for (const std::string measure : {"1", "3", "5"}) {
        others.select_node(("measSpec[@cmper='" + measure + "']").c_str()).node().append_child("hasExpr");
        xml += "<measExprAssign cmper=\"" + measure
               + "\" inci=\"0\"><textExprID>900</textExprID><staffAssign>1</staffAssign>"
                 "<showStaffList>partOnly</showStaffList><hidden/></measExprAssign>"
                 "<measExprAssign cmper=\""
               + measure + "\" inci=\"0\" part=\"1\" shared=\"true\"><hidden><offInPart/></hidden></measExprAssign>";
    }
    // Text on the first and second measures of the rest at 2-4: an expression and a measure text on each.
    xml += R"xml(<textBlock cmper="901"><textID>901</textID><textTag>expression</textTag></textBlock>
        <textBlock cmper="902"><textID>902</textID><textTag>block</textTag></textBlock>
        <textExprDef cmper="901"><textIDKey>901</textIDKey></textExprDef>)xml";
    std::string detailsXml;
    for (const std::string measure : {"2", "3"}) {
        auto measSpec = others.select_node(("measSpec[@cmper='" + measure + "']").c_str()).node();
        if (!measSpec.child("hasExpr")) {
            measSpec.append_child("hasExpr");
        }
        measSpec.append_child("hasTextBlock");
        xml += "<measExprAssign cmper=\"" + measure
               + "\" inci=\"1\"><textExprID>901</textExprID><staffAssign>1</staffAssign><showStaffList>partOnly</showStaffList></measExprAssign>";
        detailsXml += "<measTextAssign cmper1=\"1\" cmper2=\"" + measure + "\" inci=\"0\"><block>902</block></measTextAssign>";
    }
    EXPECT_TRUE(others.append_buffer(xml.data(), xml.size()));
    EXPECT_TRUE(finale.child("details").append_buffer(detailsXml.data(), detailsXml.size()));
    auto texts = finale.child("texts");
    const auto addText = [&](const char* nodeName, int number, const char* text) {
        auto node = texts.append_child(nodeName);
        node.append_attribute("number").set_value(number);
        node.text().set(text);
    };
    addText("expression", 900, "^fontid(1)^size(14)^nfx(0)1");
    addText("expression", 901, "^fontid(2)^size(12)^nfx(0)expression text");
    addText("blockText", 902, "^fontid(2)^size(12)^nfx(0)measure text");
}

/// Sets the stored rest at 2-4 to be drawn with symbols when it has fewer than @p threshold measures.
void useSymbolsBelow(pugi::xml_document& source, int threshold)
{
    auto rest = source.select_node("//others/mmRest[@cmper='2' and @part='1']").node();
    ASSERT_TRUE(rest);
    rest.append_child("threshold").text().set(threshold);
    rest.append_child("useCharRestStyle");
}

/// Saves the edited fixture as @p outputName and exports it with @p exportArgs. Returns the path of the saved source.
std::filesystem::path exportMultimeasureRestFixture(
    const std::string& outputName, const std::vector<std::string>& exportArgs, const std::function<void(pugi::xml_document&)>& edit = {})
{
    setupTestDataPaths();
    pugi::xml_document source;
    EXPECT_TRUE(source.load_file((getInputPath() / "tuplet_completion.enigmaxml").c_str()));
    addOverlappingAndOneBarRests(source);
    if (edit) {
        edit(source);
    }
    const auto path = getOutputPath() / (outputName + ".enigmaxml");
    std::filesystem::create_directories(path.parent_path());
    EXPECT_TRUE(source.save_file(path.c_str()));

    ArgList args = {DENIGMA_NAME, "export", pathString(path)};
    for (const auto& arg : exportArgs) {
        args.add(arg);
    }
    checkStderr(std::vector<std::string>{"!validation error"}, [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0); });
    return path;
}

/// Reads the edited fixture as a document and returns the rests of its linked part.
/// @p edit runs before #addOverlappingAndOneBarRests and @p editPart after it, when the linked part exists.
std::vector<classify::MultimeasureRestSpan> classifyFixtureRests(
    const std::function<void(pugi::xml_document&)>& edit = {}, const std::function<void(pugi::xml_document&)>& editPart = {})
{
    setupTestDataPaths();
    pugi::xml_document source;
    EXPECT_TRUE(source.load_file((getInputPath() / "tuplet_completion.enigmaxml").c_str()));
    if (edit) {
        edit(source);
    }
    addOverlappingAndOneBarRests(source);
    if (editPart) {
        editPart(source);
    }
    std::ostringstream stream;
    source.save(stream);
    const auto xml = stream.str();
    const auto document = musx::factory::DocumentFactory::create<MusxReader>(std::vector<char>(xml.begin(), xml.end()));
    constexpr musx::dom::Cmper linkedPartId = 1;
    classify::MultimeasureRestCollector collector(document, linkedPartId);
    for (const auto& measure : document->getOthers()->getArray<musx::dom::others::Measure>(linkedPartId)) {
        classify::iterateExpressions(measure, {}, [&](const classify::ScannedExpression& expression) {
            collector.addExpression(expression.assignment(), expression.classification());
            return true;
        });
    }
    std::vector<classify::MultimeasureRestSpan> result;
    for (const auto& [startMeasure, rest] : collector.rests()) {
        EXPECT_EQ(startMeasure, rest.startMeasure);
        result.push_back(rest);
    }
    return result;
}

} // namespace

TEST(MultimeasureRests, ClassifierReportsStoredAndExpressionRests)
{
    const auto rests = classifyFixtureRests();
    ASSERT_EQ(rests.size(), 2u);
    EXPECT_EQ(rests[0].startMeasure, 2);
    EXPECT_EQ(rests[0].length, 3);
    EXPECT_FALSE(rests[0].usesSymbols);
    EXPECT_TRUE(rests[0].hasVisibleNumber);
    EXPECT_EQ(rests[1].startMeasure, 5);
    EXPECT_EQ(rests[1].length, 1);
    EXPECT_TRUE(rests[1].usesSymbols);
    EXPECT_TRUE(rests[1].hasVisibleNumber);
}

namespace {

enum class SecondStaffPlacement {
    ScrollViewOnly,
    ScrollViewAndSystem
};

/// Adds staff 2, without music, to the linked part.
void addSecondStaff(pugi::xml_document& source, SecondStaffPlacement placement)
{
    auto others = source.child("finale").child("others");
    const auto staff = others.select_node("staffSpec[@cmper='1']").node();
    others.insert_copy_after(staff, staff).attribute("cmper").set_value(2);
    std::vector<std::string> staffLists{"0"};
    if (placement == SecondStaffPlacement::ScrollViewAndSystem) {
        staffLists.emplace_back("1");
    }
    for (const auto& staffList : staffLists) {
        const std::string xml = "<instUsed cmper=\"" + staffList + "\" inci=\"1\" part=\"1\" shared=\"false\">" + R"xml(<inst>2</inst>
            <trackType>staff</trackType><distFromTop>-300</distFromTop>
            <range><startMeas>1</startMeas><endMeas>32767</endMeas><endEdu>2147483647</endEdu></range></instUsed>)xml";
        ASSERT_TRUE(others.append_buffer(xml.data(), xml.size()));
    }
}

/// Adds staff 2, with music in measure 5, to the linked part.
void addSecondStaffWithMusic(pugi::xml_document& source, SecondStaffPlacement placement)
{
    auto gfhold = source.select_node("//details/gfhold[@cmper1='1' and @cmper2='6']").node();
    ASSERT_TRUE(gfhold);
    gfhold.attribute("cmper1").set_value(2);
    gfhold.attribute("cmper2").set_value(5);
    addSecondStaff(source, placement);
}

/// Assigns a staff style with the settings @p styleXml and the mask @p maskXml to staff 1, from @p startEdu to the end of measure 5.
void addMeasure5StaffStyle(pugi::xml_document& source, const std::string& styleXml, const std::string& maskXml, int startEdu = 0)
{
    auto others = source.child("finale").child("others");
    others.select_node("staffSpec[@cmper='1']").node().append_child("hasStyles");
    const std::string xml = "<staffStyle cmper=\"900\"><staffLines>5</staffLines><lineSpace>24</lineSpace>" + styleXml
                            + "<styleName>Test</styleName><mask>" + maskXml
                            + "</mask></staffStyle><staffStyleAssign cmper=\"1\" inci=\"0\" part=\"1\" "
                              "shared=\"false\"><style>900</style><startMeas>5</startMeas><startEdu>"
                            + std::to_string(startEdu) + "</startEdu><endMeas>5</endMeas><endEdu>2147483647</endEdu></staffStyleAssign>";
    ASSERT_TRUE(others.append_buffer(xml.data(), xml.size()));
}

/// Keeps the music of measure 5, which #addOverlappingAndOneBarRests otherwise removes.
void keepMeasure5Music(pugi::xml_document& source)
{
    source.select_node("//details/gfhold[@cmper1='1' and @cmper2='5']").node().append_attribute("keep").set_value(true);
}

/// Turns the music of measure 5 into an entered full-measure rest.
void enterMeasure5Rest(pugi::xml_document& source)
{
    keepMeasure5Music(source);
    const auto frame = source.select_node("//others/frameSpec[@cmper='6']").node();
    ASSERT_TRUE(frame);
    const std::string first = frame.child_value("startEntry");
    frame.child("endEntry").text().set(first.c_str());
    auto entry = source.select_node(("//entries/entry[@entnum='" + first + "']").c_str()).node();
    ASSERT_TRUE(entry);
    entry.remove_child("isNote");
    while (entry.remove_child("note")) {}
    entry.child("dura").text().set(4096);
    entry.child("numNotes").text().set(0);
}

/// Gives staff 1 a voicing in the linked part that shows only the layer with the 0-based index @p layerIndex.
void addVoicing(pugi::xml_document& source, int layerIndex, bool enabled = true)
{
    const std::string xml = std::string("<voicingDef cmper=\"1\" part=\"1\" shared=\"false\">") + (enabled ? "<enabled/>" : "") + "<singleLayer>"
                            + std::to_string(layerIndex) + "</singleLayer></voicingDef>";
    ASSERT_TRUE(source.child("finale").child("others").append_buffer(xml.data(), xml.size()));
}

/// Returns true if the edited fixture has its one-bar rest at measure 5. See #classifyFixtureRests for the edits.
bool hasOneBarRest(const std::function<void(pugi::xml_document&)>& edit, const std::function<void(pugi::xml_document&)>& editPart = {})
{
    const auto rests = classifyFixtureRests(edit, editPart);
    EXPECT_FALSE(rests.empty());
    return std::ranges::any_of(rests, [](const auto& rest) { return rest.startMeasure == 5 && rest.length == 1; });
}

} // namespace

// Only the staves that page view shows in the measure's system count.
TEST(MultimeasureRests, OneBarRestConsidersEveryStaffOfTheSystem)
{
    EXPECT_FALSE(hasOneBarRest([](auto& source) { addSecondStaffWithMusic(source, SecondStaffPlacement::ScrollViewAndSystem); }));
    EXPECT_TRUE(hasOneBarRest([](auto& source) { addSecondStaffWithMusic(source, SecondStaffPlacement::ScrollViewOnly); }));
}

// Without a calculated page layout, no system says which staves show, so every staff in Scroll View counts.
TEST(MultimeasureRests, OneBarRestConsidersScrollViewWithoutAPageLayout)
{
    const auto removeLayout = [](auto& source) {
        auto firstSystem = source.select_node("//others/pageSpec[@part='1']/firstSystem").node();
        ASSERT_TRUE(firstSystem.text().set(0));
    };
    EXPECT_TRUE(hasOneBarRest({}, removeLayout));
    EXPECT_FALSE(hasOneBarRest([](auto& source) { addSecondStaffWithMusic(source, SecondStaffPlacement::ScrollViewOnly); }, removeLayout));
}

// The music of measure 5 is in layer 1.
TEST(MultimeasureRests, OneBarRestConsidersOnlyTheNotesAVoicedPartShows)
{
    constexpr int layer1 = 0;
    constexpr int layer2 = 1;
    EXPECT_FALSE(hasOneBarRest(keepMeasure5Music, [](auto& source) { addVoicing(source, layer1); }));
    EXPECT_TRUE(hasOneBarRest(keepMeasure5Music, [](auto& source) { addVoicing(source, layer2); }));
    EXPECT_FALSE(hasOneBarRest(keepMeasure5Music, [](auto& source) { addVoicing(source, layer2, /*enabled*/ false); }));
    // A layer of rests counts whichever layer the part shows.
    EXPECT_FALSE(hasOneBarRest(enterMeasure5Rest, [](auto& source) { addVoicing(source, layer2); }));
}

TEST(MultimeasureRests, OneBarRestNeedsAMeasureWithoutEntries)
{
    EXPECT_FALSE(hasOneBarRest(keepMeasure5Music));
    // An entered full-measure rest is an entry like any other.
    EXPECT_FALSE(hasOneBarRest(enterMeasure5Rest));
}

TEST(MultimeasureRests, AlternateNotationDecidesWhetherEntriesMatter)
{
    const std::string mask = "<altNotation/>";
    for (const std::string notation : {"slashBeats", "oneBarRepeat", "twoBarRepeat"}) {
        EXPECT_FALSE(hasOneBarRest([&](auto& source) { addMeasure5StaffStyle(source, "<altNotation>" + notation + "</altNotation>", mask); }))
            << notation;
    }
    const std::string blankWithRests = "<altNotation>blankWithRests</altNotation>";
    EXPECT_TRUE(hasOneBarRest([&](auto& source) {
        keepMeasure5Music(source);
        addMeasure5StaffStyle(source, blankWithRests, mask);
    }));
    constexpr int secondQuarterEdu = 1024;
    EXPECT_FALSE(hasOneBarRest([&](auto& source) {
        keepMeasure5Music(source);
        addMeasure5StaffStyle(source, blankWithRests, mask, secondQuarterEdu);
    })) << "the style must cover the whole measure";
}

TEST(MultimeasureRests, EntriesOnAHiddenStaffDoNotMatter)
{
    EXPECT_TRUE(hasOneBarRest([](auto& source) {
        keepMeasure5Music(source);
        addMeasure5StaffStyle(source, "<hideMode>cutaway</hideMode>", "<hideStaff/>");
    }));
}

// The rest at 4 starts inside the rest at 2-4, so Finale never draws it. The number over measure 5 makes a one-bar
// rest. The numbers over measure 1, which has music, and measure 3, inside the longer rest, do not.
TEST(MultimeasureRests, MnxOmitsOverlapsAndWritesOneBarRests)
{
    auto path = exportMultimeasureRestFixture("mmrests_mnx", {"--mnx"});
    nlohmann::json mnx;
    openJson(path.replace_extension(".mnx"), mnx);
    ASSERT_EQ(mnx["scores"].size(), 2u);
    EXPECT_FALSE(mnx["scores"][0].contains("multimeasureRests")) << mnx["scores"][0].dump(4);
    EXPECT_EQ(mnx["scores"][1]["multimeasureRests"], nlohmann::json::parse(R"([{"start": "m2", "duration": 3}, {"start": "m5", "duration": 1}])"));
}

// Finale's own number is off for the 3-bar rest, so only an expression can show it.
TEST(MultimeasureRests, MnxLabelIsEmptyOnlyWhenNothingShowsTheNumber)
{
    const auto exportLabel = [](const std::string& outputName, const std::string& number) {
        auto path = exportMultimeasureRestFixture(outputName, {"--mnx"}, [&](auto& source) {
            source.select_node("//others/mmRest[@cmper='2' and @part='1']/numStart").node().text().set(100);
            // Measure 1 has music, so its number is free to move to the start of the rest.
            source.select_node("//others/measExprAssign[@cmper='1' and not(@part)]").node().attribute("cmper").set_value(2);
            source.select_node("//others/measExprAssign[@cmper='1' and @part='1']").node().attribute("cmper").set_value(2);
            source.select_node("//texts/expression[@number='900']").node().text().set(("^fontid(1)^size(14)^nfx(0)" + number).c_str());
        });
        nlohmann::json mnx;
        openJson(path.replace_extension(".mnx"), mnx);
        return mnx["scores"][1]["multimeasureRests"][0].value("label", "none");
    };
    EXPECT_EQ(exportLabel("mmrests_label_shown", "3"), "none");
    EXPECT_EQ(exportLabel("mmrests_label_hidden", "7"), "");
}

// The expression is over measures 2 and 3. Measure 3 is inside the stored rest at 2-4.
TEST(MultimeasureRests, LabelBelongsToTheRestItStarts)
{
    const auto setText = [](pugi::xml_document& source, const char* text) {
        source.select_node("//texts/expression[@number='901']").node().text().set((std::string("^fontid(2)^size(12)^nfx(0)") + text).c_str());
    };
    using Labels = std::vector<std::pair<int, std::optional<std::string>>>; // start measure and label
    const auto labels = [&](const std::function<void(pugi::xml_document&)>& edit) {
        Labels result;
        for (const auto& rest : classifyFixtureRests({}, edit)) {
            result.emplace_back(rest.startMeasure, rest.label);
        }
        return result;
    };
    EXPECT_EQ(labels([&](auto& source) { setText(source, "Tacet al fine"); }), (Labels{{2, "Tacet al fine"}, {5, std::nullopt}}));
    for (const char* text :
        {"TACET", "Tacet", "tacet", "(tacet)", "[TACET]", "TACET.", "T A C E T", "II. TACET", "Tacent", "Tacit", "Tac.", "tace", "Tacciono"}) {
        EXPECT_EQ(labels([&](auto& source) { setText(source, text); }), (Labels{{2, text}, {5, std::nullopt}}));
    }
    for (const char* text : {"other", "tacetly", "contact", "tac tac", "tace il mare", "G.P.", "silence", "a c e"}) {
        EXPECT_EQ(labels([&](auto& source) { setText(source, text); }), (Labels{{2, std::nullopt}, {5, std::nullopt}})) << text;
    }
    // The stored rest at measure 4 is not drawn, because it starts inside the one at 2-4.
    EXPECT_EQ(labels([&](auto& source) {
        setText(source, "TACET");
        source.select_node("//others/measExprAssign[@cmper='2' and textExprID='901']").node().attribute("cmper").set_value(4);
        source.select_node("//others/measSpec[@cmper='4']").node().append_child("hasExpr");
    }),
        (Labels{{2, std::nullopt}, {5, std::nullopt}}));
    // A stored rest of one measure
    EXPECT_EQ(labels([&](auto& source) {
        setText(source, "TACET");
        source.select_node("//others/mmRest[@cmper='2']/nextMeas").node().text().set(3);
        source.select_node("//others/mmRest[@cmper='4']").node().parent().remove_child(source.select_node("//others/mmRest[@cmper='4']").node());
    }),
        (Labels{{2, "TACET"}, {3, std::nullopt}, {5, std::nullopt}})); // only the number 1 makes the rest at measure 3
    // No stored rest: only the measures with the number 1 have one.
    EXPECT_EQ(labels([&](auto& source) {
        setText(source, "TACET");
        for (const auto& rest : source.select_nodes("//others/mmRest")) {
            rest.node().parent().remove_child(rest.node());
        }
    }),
        (Labels{{3, std::nullopt}, {5, std::nullopt}}));
}

TEST(MultimeasureRests, MnxWritesTheLabelOfARest)
{
    const auto path = exportMultimeasureRestFixture("mmrests_tacet", {"--mnx"}, [](auto& source) {
        source.select_node("//texts/expression[@number='901']").node().text().set("^fontid(2)^size(12)^nfx(0)TACET");
        // Show it in the score as well, which has no rest there.
        for (const auto& assignment : source.select_nodes("//others/measExprAssign[textExprID='901']")) {
            assignment.node().remove_child("showStaffList");
        }
    });
    nlohmann::json mnx;
    openJson(getOutputPath() / (pathString(path.stem()) + ".mnx"), mnx);
    EXPECT_EQ(mnx["scores"][1]["multimeasureRests"],
        nlohmann::json::parse(R"([{"start": "m2", "duration": 3, "label": "TACET"}, {"start": "m5", "duration": 1}])"));
    EXPECT_TRUE(mnx["parts"][0]["measures"][1].contains("text")) << mnx["parts"][0]["measures"][1].dump(4);
}

// A label of a rest in the full score is not also text, or a gap when it floats at the top of the system.
TEST(MultimeasureRests, MnxLabelInTheScoreIsNotText)
{
    for (const char* staffAssign : {"1", "-1"}) {
        const auto outputName = std::string("mmrests_tacet_score") + staffAssign;
        auto path = exportMultimeasureRestFixture(outputName, {"--mnx", "--gap-report"}, [&](auto& source) {
            source.select_node("//texts/expression[@number='901']").node().text().set("^fontid(2)^size(12)^nfx(0)TACET");
            for (const auto& assignment : source.select_nodes("//others/measExprAssign[textExprID='901']")) {
                assignment.node().remove_child("showStaffList");
                assignment.node().child("staffAssign").text().set(staffAssign);
            }
            auto others = source.child("finale").child("others");
            const std::string xml = "<mmRest cmper=\"2\"><nextMeas>5</nextMeas><numStart>1</numStart></mmRest>";
            ASSERT_TRUE(others.append_buffer(xml.data(), xml.size()));
        });
        nlohmann::json mnx;
        openJson(path.replace_extension(".mnx"), mnx);
        EXPECT_EQ(mnx["scores"][0]["multimeasureRests"][0].value("label", "none"), "TACET") << staffAssign;
        EXPECT_FALSE(mnx["parts"][0]["measures"][1].contains("text")) << staffAssign;
#if DENIGMA_HAS_GAP_REPORT
        nlohmann::json report;
        openJson(path.replace_extension(".mnx.gaps.json"), report);
        EXPECT_TRUE(std::ranges::none_of(report["gaps"], [](const auto& gap) {
            return gap["type"] == "expression" && gap["expression"]["type"] == "multimeasure-rest-label";
        })) << staffAssign;
#endif
    }
}

// The score of this file shows the number 1 over the one-bar rest at measure 31.
TEST(MultimeasureRests, MnxDoesNotWriteTheNumberOfARestAsText)
{
    setupTestDataPaths();
    const auto inputPath = getInputPath() / "multimeas_rests_musfont.musx";
    const auto outputPath = getOutputPath() / "multimeas_rests_musfont.mnx";
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx", pathString(outputPath), "--force"};
    EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0);
    nlohmann::json mnx;
    openJson(outputPath, mnx);
    constexpr size_t restMeasureIndex = 30;
    EXPECT_FALSE(mnx["parts"][0]["measures"][restMeasureIndex].contains("text"));
    const auto& rests = mnx["scores"][0]["multimeasureRests"];
    EXPECT_TRUE(std::ranges::any_of(rests, [](const auto& rest) { return rest["start"] == "m31" && rest["duration"] == 1; }));
}

#if DENIGMA_HAS_GAP_REPORT
TEST(MultimeasureRests, MnxReportsRestsDrawnWithSymbols)
{
    const auto symbolRests = [](const std::string& outputName, int threshold) {
        auto path = exportMultimeasureRestFixture(outputName, {"--mnx", "--gap-report"}, [&](auto& source) { useSymbolsBelow(source, threshold); });
        nlohmann::json report;
        openJson(path.replace_extension(".mnx.gaps.json"), report);
        std::vector<std::string> anchors;
        for (const auto& gap : report["gaps"]) {
            if (gap["type"] == "multimeasure-rest-symbols") {
                EXPECT_EQ(gap["extent"], "partial");
                anchors.push_back(gap["anchor"].get<std::string>());
            }
        }
        // Only the rests that a gap names have an id.
        nlohmann::json mnx;
        openJson(path.replace_extension().replace_extension(), mnx);
        std::vector<std::string> ids;
        for (const auto& rest : mnx["scores"][1]["multimeasureRests"]) {
            if (rest.contains("id")) {
                ids.push_back(rest["id"].get<std::string>());
            }
        }
        EXPECT_EQ(ids, anchors);
        return anchors;
    };
    EXPECT_EQ(symbolRests("mmrests_symbols", 4), (std::vector<std::string>{"score1.mmrest2", "score1.mmrest5"}));
    // Finale draws an H-bar from the threshold up. The one-bar rest has no threshold.
    EXPECT_EQ(symbolRests("mmrests_hbar", 3), std::vector<std::string>{"score1.mmrest5"});
}
#endif

#if DENIGMA_HAS_GAP_REPORT
// The full score shows a number that floats to the top staff, which MNX otherwise reports as a lost expression.
TEST(MultimeasureRests, MnxTakesAFloatingNumberAsTheNumberOfARest)
{
    const auto exportFloatingNumber = [](const std::string& outputName, const std::string& number) {
        auto path = exportMultimeasureRestFixture(outputName, {"--mnx", "--gap-report"}, [&](auto& source) {
            auto assignment = source.select_node("//others/measExprAssign[@cmper='5' and not(@part)]").node();
            assignment.child("staffAssign").text().set(static_cast<int>(musx::dom::others::StaffList::FloatingValues::TopStaff));
            assignment.remove_child("showStaffList");
            assignment.remove_child("hidden");
            auto others = source.child("finale").child("others");
            others.remove_child(source.select_node("//others/measExprAssign[@cmper='5' and @part='1']").node());
            source.select_node("//texts/expression[@number='900']").node().text().set(("^fontid(1)^size(14)^nfx(0)" + number).c_str());
        });
        nlohmann::json report;
        openJson(path.replace_extension(".mnx.gaps.json"), report);
        nlohmann::json mnx;
        openJson(path.replace_extension().replace_extension(), mnx);
        const bool hasNumberGap = std::ranges::any_of(report["gaps"], [](const auto& gap) {
            return gap["type"] == "expression" && gap["anchor"] == "m5" && gap["expression"]["type"] == "multimeasure-rest-number";
        });
        const auto& score = mnx["scores"][0];
        const bool hasRest = score.contains("multimeasureRests") && score["multimeasureRests"].size() == 1
                             && score["multimeasureRests"][0]["start"] == "m5" && score["multimeasureRests"][0]["duration"] == 1;
        return std::make_pair(hasRest, hasNumberGap);
    };
    EXPECT_EQ(exportFloatingNumber("mmrests_floating", "1"), std::make_pair(true, false));
    // A number that numbers no rest is still reported.
    EXPECT_EQ(exportFloatingNumber("mmrests_floating_other", "2"), std::make_pair(false, true));
}
#endif

namespace {

/// Loads the MusicXML of the linked part of an export that #exportMultimeasureRestFixture saved at @p path.
void loadPartMusicXml(const std::filesystem::path& path, pugi::xml_document& musicXml)
{
    const auto prefix = pathString(path.stem()) + ".";
    std::filesystem::path partPath;
    for (const auto& file : std::filesystem::directory_iterator(path.parent_path())) {
        const auto name = pathString(file.path().filename());
        if (name.starts_with(prefix) && name.ends_with(".musicxml")) {
            partPath = file.path();
        }
    }
    ASSERT_TRUE(musicXml.load_file(partPath.c_str())) << pathString(partPath);
}

/// Adds a tempo expression that plays 55 quarter notes per minute to measure 4, the last of the stored rest at 2-4.
void addTempoInsideRest(pugi::xml_document& source)
{
    auto finale = source.child("finale");
    auto others = finale.child("others");
    others.select_node("measSpec[@cmper='4']").node().append_child("hasExpr");
    const std::string xml = R"xml(<textBlock cmper="903"><textID>903</textID><textTag>expression</textTag></textBlock>
        <textExprDef cmper="903"><textIDKey>903</textIDKey><value>55</value><auxdata1>1024</auxdata1><playType>time</playType></textExprDef>
        <measExprAssign cmper="4" inci="0"><textExprID>903</textExprID><staffAssign>1</staffAssign></measExprAssign>)xml";
    ASSERT_TRUE(others.append_buffer(xml.data(), xml.size()));
    auto text = finale.child("texts").append_child("expression");
    text.append_attribute("number").set_value(903);
    text.text().set("^fontid(2)^size(12)^nfx(0)Meno mosso");
}

} // namespace

TEST(MultimeasureRests, MusicXmlOmitsOverlapsAndKeepsText)
{
    const auto path = exportMultimeasureRestFixture("mmrests_musicxml", {"--musicxml", "--part"}, addTempoInsideRest);
    pugi::xml_document musicXml;
    loadPartMusicXml(path, musicXml);
    MultimeasureRestSpans rests;
    std::vector<std::pair<int, std::string>> words;
    std::vector<std::pair<int, int>> tempos; // measure and quarter notes per minute
    int measureNumber = 0;
    for (const auto& measure : musicXml.child("score-partwise").child("part").children("measure")) {
        ++measureNumber;
        for (const auto& rest : measure.select_nodes("attributes/measure-style/multiple-rest")) {
            rests.emplace_back(measureNumber, rest.node().text().as_int());
            // Only the one-bar rest is drawn with symbols.
            EXPECT_EQ(std::string(rest.node().attribute("use-symbols").value()) == "yes", measureNumber == 5);
        }
        for (const auto& text : measure.select_nodes("direction/direction-type/words")) {
            words.emplace_back(measureNumber, text.node().text().as_string());
        }
        for (const auto& sound : measure.select_nodes("direction/sound[@tempo]")) {
            tempos.emplace_back(measureNumber, sound.node().attribute("tempo").as_int());
        }
    }
    EXPECT_EQ(rests, (MultimeasureRestSpans{{2, 3}, {5, 1}}));
    // Measures 3 and 4 are inside the rest at 2-4. The number over measure 1 describes no rest, so it is text, but the
    // one over measure 3 is left out.
    std::ranges::sort(words);
    EXPECT_EQ(words, (std::vector<std::pair<int, std::string>>{
                         {1, "1"},
                         {2, "expression text"},
                         {2, "measure text"},
                         {3, "expression text"},
                         {3, "measure text"},
                         {4, "Meno mosso"},
                     }));
    EXPECT_EQ(tempos, (std::vector<std::pair<int, int>>{{4, 55}}));
}

// Only staff 1 has the number over measure 5, but the rest belongs to every part.
TEST(MultimeasureRests, MusicXmlWritesTheRestsInEveryPart)
{
    const auto path = exportMultimeasureRestFixture("mmrests_two_parts", {"--musicxml", "--part"}, [](auto& source) {
        addSecondStaff(source, SecondStaffPlacement::ScrollViewAndSystem);
        // The instruments come from the full score, so staff 2 has to be in it as well.
        auto scoreStaff = source.select_node("//others/instUsed[@cmper='0' and not(@part)]").node();
        auto secondStaff = scoreStaff.parent().insert_copy_after(scoreStaff, scoreStaff);
        secondStaff.attribute("inci").set_value(1);
        secondStaff.child("inst").text().set(2);
    });
    pugi::xml_document musicXml;
    loadPartMusicXml(path, musicXml);
    size_t partCount = 0;
    for (const auto& part : musicXml.child("score-partwise").children("part")) {
        ++partCount;
        MultimeasureRestSpans rests;
        int measureNumber = 0;
        for (const auto& measure : part.children("measure")) {
            ++measureNumber;
            for (const auto& rest : measure.select_nodes("attributes/measure-style/multiple-rest")) {
                rests.emplace_back(measureNumber, rest.node().text().as_int());
            }
        }
        EXPECT_EQ(rests, (MultimeasureRestSpans{{2, 3}, {5, 1}})) << "part " << partCount;
    }
    EXPECT_EQ(partCount, 2u);
}
