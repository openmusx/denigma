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
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "core/denigma.h"
#include "denigma/formats/mnx.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "formats/mnx/mnx.h"
#include "mnxdom.h"
#include "pugixml.hpp"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace denigma;

TEST(MnxLayouts, MultiInstrumentTest)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("multistaff_inst.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    nlohmann::json mnx;
    openJson(inputPath.parent_path() / "multistaff_inst.mnx", mnx);

    auto layouts = mnx["layouts"];
    ASSERT_TRUE(layouts.is_array());
    EXPECT_EQ(layouts.size(), 41);

    // Validate first layout (S0-ScrVw)
    EXPECT_EQ(layouts[0]["id"], "S0-ScrVw");
    ASSERT_EQ(layouts[0]["content"].size(), 5);

    /// Organ
    EXPECT_EQ(layouts[0]["content"][0]["type"], "group");
    ASSERT_EQ(layouts[0]["content"][0]["content"].size(), 2);
    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["type"], "group");
    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["labelRef"], nlohmann::json({{"target", "P1"}}));
    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["symbol"], "brace");
    ASSERT_EQ(layouts[0]["content"][0]["content"][0]["content"].size(), 2);

    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["content"][0]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][0]["content"][0]["content"][0]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["content"][0]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["content"][0]["sources"][0]["staff"], 1);

    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["content"][1]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][0]["content"][0]["content"][1]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["content"][1]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[0]["content"][0]["content"][0]["content"][1]["sources"][0]["staff"], 2);

    EXPECT_EQ(layouts[0]["content"][0]["content"][1]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][0]["content"][1]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][0]["content"][1]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[0]["content"][0]["content"][1]["sources"][0]["staff"], 3);

    // Harpsichord 1
    EXPECT_EQ(layouts[0]["content"][1]["type"], "group");
    ASSERT_EQ(layouts[0]["content"][1]["content"].size(), 2);
    EXPECT_EQ(layouts[0]["content"][1]["type"], "group");
    EXPECT_EQ(layouts[0]["content"][1]["labelRef"], nlohmann::json({{"target", "P2"}}));
    EXPECT_EQ(layouts[0]["content"][1]["symbol"], "brace");
    ASSERT_EQ(layouts[0]["content"][1]["content"].size(), 2);

    EXPECT_EQ(layouts[0]["content"][1]["content"][0]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][1]["content"][0]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][1]["content"][0]["sources"][0]["part"], "P2");
    EXPECT_EQ(layouts[0]["content"][1]["content"][0]["sources"][0]["staff"], 1);
    EXPECT_EQ(layouts[0]["content"][1]["content"][0]["label"], "RH");

    EXPECT_EQ(layouts[0]["content"][1]["content"][1]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][1]["content"][1]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][1]["content"][1]["sources"][0]["part"], "P2");
    EXPECT_EQ(layouts[0]["content"][1]["content"][1]["sources"][0]["staff"], 2);
    EXPECT_EQ(layouts[0]["content"][1]["content"][1]["label"], "LH");

    // Harpsichord 2
    EXPECT_EQ(layouts[0]["content"][2]["type"], "group");
    ASSERT_EQ(layouts[0]["content"][2]["content"].size(), 2);
    EXPECT_EQ(layouts[0]["content"][2]["type"], "group");
    EXPECT_EQ(layouts[0]["content"][2]["labelRef"], nlohmann::json({{"target", "P3"}}));
    EXPECT_EQ(layouts[0]["content"][2]["symbol"], "brace");
    ASSERT_EQ(layouts[0]["content"][2]["content"].size(), 2);

    EXPECT_EQ(layouts[0]["content"][2]["content"][0]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][2]["content"][0]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][2]["content"][0]["sources"][0]["part"], "P3");
    EXPECT_EQ(layouts[0]["content"][2]["content"][0]["sources"][0]["staff"], 1);
    EXPECT_EQ(layouts[0]["content"][2]["content"][0]["label"], "RH");

    EXPECT_EQ(layouts[0]["content"][2]["content"][1]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][2]["content"][1]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][2]["content"][1]["sources"][0]["part"], "P3");
    EXPECT_EQ(layouts[0]["content"][2]["content"][1]["sources"][0]["staff"], 2);
    EXPECT_EQ(layouts[0]["content"][2]["content"][1]["label"], "LH");

    // other staves

    EXPECT_EQ(layouts[0]["content"][3]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][3]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][3]["sources"][0]["part"], "P4");
    EXPECT_EQ(layouts[0]["content"][3]["labelRef"], nlohmann::json::object());

    EXPECT_EQ(layouts[0]["content"][4]["type"], "staff");
    ASSERT_EQ(layouts[0]["content"][4]["sources"].size(), 1);
    EXPECT_EQ(layouts[0]["content"][4]["sources"][0]["part"], "P5");
    EXPECT_EQ(layouts[0]["content"][4]["labelRef"], nlohmann::json::object());

    // Validate second layout (S0-Sys1)
    EXPECT_EQ(layouts[1]["id"], "S0-Sys1");
    ASSERT_EQ(layouts[1]["content"].size(), 5);

    /// Organ
    EXPECT_EQ(layouts[1]["content"][0]["type"], "group");
    ASSERT_EQ(layouts[1]["content"][0]["content"].size(), 2);
    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["type"], "group");
    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["labelRef"], nlohmann::json({{"ref", "name"}, {"target", "P1"}}));
    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["symbol"], "brace");
    ASSERT_EQ(layouts[1]["content"][0]["content"][0]["content"].size(), 2);

    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["content"][0]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["content"][0]["sources"][0]["staff"], 1);

    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["content"][1]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[1]["content"][0]["content"][0]["content"][1]["sources"][0]["staff"], 2);

    EXPECT_EQ(layouts[1]["content"][0]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[1]["content"][0]["content"][1]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[1]["content"][0]["content"][1]["sources"][0]["staff"], 3);

    /// Harpsichord 1
    EXPECT_EQ(layouts[1]["content"][1]["type"], "group");
    EXPECT_EQ(layouts[1]["content"][1]["labelRef"], nlohmann::json({{"ref", "name"}, {"target", "P2"}}));
    EXPECT_EQ(layouts[1]["content"][1]["symbol"], "brace");
    ASSERT_EQ(layouts[1]["content"][1]["content"].size(), 2);

    EXPECT_EQ(layouts[1]["content"][1]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[1]["content"][1]["content"][0]["sources"][0]["part"], "P2");
    EXPECT_EQ(layouts[1]["content"][1]["content"][0]["sources"][0]["staff"], 1);
    EXPECT_EQ(layouts[1]["content"][1]["content"][0]["label"], "RH");

    EXPECT_EQ(layouts[1]["content"][1]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[1]["content"][1]["content"][1]["sources"][0]["part"], "P2");
    EXPECT_EQ(layouts[1]["content"][1]["content"][1]["sources"][0]["staff"], 2);
    EXPECT_EQ(layouts[1]["content"][1]["content"][1]["label"], "LH");

    /// Harpsichord 2
    EXPECT_EQ(layouts[1]["content"][2]["type"], "group");
    EXPECT_EQ(layouts[1]["content"][2]["labelRef"], nlohmann::json({{"ref", "name"}, {"target", "P3"}}));
    EXPECT_EQ(layouts[1]["content"][2]["symbol"], "brace");
    ASSERT_EQ(layouts[1]["content"][2]["content"].size(), 2);

    EXPECT_EQ(layouts[1]["content"][2]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[1]["content"][2]["content"][0]["sources"][0]["part"], "P3");
    EXPECT_EQ(layouts[1]["content"][2]["content"][0]["sources"][0]["staff"], 1);
    EXPECT_EQ(layouts[1]["content"][2]["content"][0]["label"], "RH");

    EXPECT_EQ(layouts[1]["content"][2]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[1]["content"][2]["content"][1]["sources"][0]["part"], "P3");
    EXPECT_EQ(layouts[1]["content"][2]["content"][1]["sources"][0]["staff"], 2);
    EXPECT_EQ(layouts[1]["content"][2]["content"][1]["label"], "LH");

    // other staves

    EXPECT_EQ(layouts[1]["content"][3]["type"], "staff");
    ASSERT_EQ(layouts[1]["content"][3]["sources"].size(), 1);
    EXPECT_EQ(layouts[1]["content"][3]["sources"][0]["part"], "P4");
    EXPECT_EQ(layouts[1]["content"][3]["labelRef"]["ref"], "name");

    EXPECT_EQ(layouts[1]["content"][4]["type"], "staff");
    ASSERT_EQ(layouts[1]["content"][4]["sources"].size(), 1);
    EXPECT_EQ(layouts[1]["content"][4]["sources"][0]["part"], "P5");
    EXPECT_EQ(layouts[1]["content"][4]["labelRef"]["ref"], "name");

        // Validate third layout (S0-Sys2)
    EXPECT_EQ(layouts[2]["id"], "S0-Sys2");
    ASSERT_EQ(layouts[2]["content"].size(), 5);

    /// Organ
    EXPECT_EQ(layouts[2]["content"][0]["type"], "group");
    ASSERT_EQ(layouts[2]["content"][0]["content"].size(), 2);
    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["type"], "group");
    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["labelRef"], nlohmann::json({{"ref", "shortName"}, {"target", "P1"}}));
    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["symbol"], "brace");
    ASSERT_EQ(layouts[2]["content"][0]["content"][0]["content"].size(), 2);

    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["content"][0]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["content"][0]["sources"][0]["staff"], 1);

    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["content"][1]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[2]["content"][0]["content"][0]["content"][1]["sources"][0]["staff"], 2);

    EXPECT_EQ(layouts[2]["content"][0]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][0]["content"][1]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[2]["content"][0]["content"][1]["sources"][0]["staff"], 3);

    /// Harpsichord 1
    EXPECT_EQ(layouts[2]["content"][1]["type"], "group");
    EXPECT_EQ(layouts[2]["content"][1]["labelRef"], nlohmann::json({{"ref", "shortName"}, {"target", "P2"}}));
    EXPECT_EQ(layouts[2]["content"][1]["symbol"], "brace");
    ASSERT_EQ(layouts[2]["content"][1]["content"].size(), 2);

    EXPECT_EQ(layouts[2]["content"][1]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][1]["content"][0]["sources"][0]["part"], "P2");
    EXPECT_EQ(layouts[2]["content"][1]["content"][0]["sources"][0]["staff"], 1);

    EXPECT_EQ(layouts[2]["content"][1]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][1]["content"][1]["sources"][0]["part"], "P2");
    EXPECT_EQ(layouts[2]["content"][1]["content"][1]["sources"][0]["staff"], 2);

    /// Harpsichord 2
    EXPECT_EQ(layouts[2]["content"][2]["type"], "group");
    EXPECT_EQ(layouts[2]["content"][2]["labelRef"], nlohmann::json({{"ref", "shortName"}, {"target", "P3"}}));
    EXPECT_EQ(layouts[2]["content"][2]["symbol"], "brace");
    ASSERT_EQ(layouts[2]["content"][2]["content"].size(), 2);

    EXPECT_EQ(layouts[2]["content"][2]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][2]["content"][0]["sources"][0]["part"], "P3");
    EXPECT_EQ(layouts[2]["content"][2]["content"][0]["sources"][0]["staff"], 1);
    EXPECT_EQ(layouts[2]["content"][2]["content"][0]["label"], "fs");
    EXPECT_EQ(layouts[2]["content"][2]["content"][0]["sources"][0]["stem"], "up");

    EXPECT_EQ(layouts[2]["content"][2]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][2]["content"][1]["sources"][0]["part"], "P3");
    EXPECT_EQ(layouts[2]["content"][2]["content"][1]["sources"][0]["staff"], 2);

    /// Other Staves
    EXPECT_EQ(layouts[2]["content"][3]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][3]["sources"][0]["part"], "P4");
    // A staff style renames this staff, so its text is not the part's shortName. The scroll view still uses auto.
    EXPECT_EQ(layouts[2]["content"][3]["label"], "fs 1");
    EXPECT_FALSE(layouts[2]["content"][3].contains("labelRef"));
    EXPECT_EQ(layouts[2]["content"][3]["sources"][0]["stem"], "up");

    EXPECT_EQ(layouts[2]["content"][4]["type"], "staff");
    EXPECT_EQ(layouts[2]["content"][4]["sources"][0]["part"], "P5");
    EXPECT_EQ(layouts[2]["content"][4]["labelRef"]["ref"], "shortName");

    // Validate fourth layout (S0-Sys3)
    EXPECT_EQ(layouts[3]["id"], "S0-Sys3");
    ASSERT_EQ(layouts[3]["content"].size(), 5);

    /// Organ
    EXPECT_EQ(layouts[3]["content"][0]["type"], "group");
    ASSERT_EQ(layouts[3]["content"][0]["content"].size(), 2);
    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["type"], "group");
    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["labelRef"], nlohmann::json({{"ref", "shortName"}, {"target", "P1"}}));
    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["symbol"], "brace");
    ASSERT_EQ(layouts[3]["content"][0]["content"][0]["content"].size(), 2);

    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["content"][0]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["content"][0]["sources"][0]["staff"], 1);

    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["content"][1]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[3]["content"][0]["content"][0]["content"][1]["sources"][0]["staff"], 2);

    EXPECT_EQ(layouts[3]["content"][0]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][0]["content"][1]["sources"][0]["part"], "P1");
    EXPECT_EQ(layouts[3]["content"][0]["content"][1]["sources"][0]["staff"], 3);

    /// Harpsichord 1
    EXPECT_EQ(layouts[3]["content"][1]["type"], "group");
    EXPECT_EQ(layouts[3]["content"][1]["labelRef"], nlohmann::json({{"ref", "shortName"}, {"target", "P2"}}));
    EXPECT_EQ(layouts[3]["content"][1]["symbol"], "brace");
    ASSERT_EQ(layouts[3]["content"][1]["content"].size(), 2);

    EXPECT_EQ(layouts[3]["content"][1]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][1]["content"][0]["sources"][0]["part"], "P2");
    EXPECT_EQ(layouts[3]["content"][1]["content"][0]["sources"][0]["staff"], 1);

    EXPECT_EQ(layouts[3]["content"][1]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][1]["content"][1]["sources"][0]["part"], "P2");
    EXPECT_EQ(layouts[3]["content"][1]["content"][1]["sources"][0]["staff"], 2);

    /// Harpsichord 2
    EXPECT_EQ(layouts[3]["content"][2]["type"], "group");
    EXPECT_EQ(layouts[3]["content"][2]["labelRef"], nlohmann::json({{"ref", "shortName"}, {"target", "P3"}}));
    EXPECT_EQ(layouts[3]["content"][2]["symbol"], "brace");
    ASSERT_EQ(layouts[3]["content"][2]["content"].size(), 2);

    EXPECT_EQ(layouts[3]["content"][2]["content"][0]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][2]["content"][0]["sources"][0]["part"], "P3");
    EXPECT_EQ(layouts[3]["content"][2]["content"][0]["sources"][0]["staff"], 1);

    EXPECT_EQ(layouts[3]["content"][2]["content"][1]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][2]["content"][1]["sources"][0]["part"], "P3");
    EXPECT_EQ(layouts[3]["content"][2]["content"][1]["sources"][0]["staff"], 2);

    /// Other Staves
    EXPECT_EQ(layouts[3]["content"][3]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][3]["sources"][0]["part"], "P4");
    EXPECT_EQ(layouts[3]["content"][3]["labelRef"]["ref"], "shortName");

    EXPECT_EQ(layouts[3]["content"][4]["type"], "staff");
    EXPECT_EQ(layouts[3]["content"][4]["sources"][0]["part"], "P5");
    EXPECT_EQ(layouts[3]["content"][4]["labelRef"]["ref"], "shortName");
}

TEST(MnxLayouts, Piano3StaffTest)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("piano3staff.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    auto doc = mnx::Document::create(inputPath.parent_path() / "piano3staff.mnx");
    ASSERT_TRUE(doc.layouts());
    auto layouts = doc.layouts().value();
    ASSERT_GE(layouts.size(), 6);

    EXPECT_EQ(layouts.size(), 6);
    ASSERT_EQ(layouts[0].content().size(), 3);
    ASSERT_EQ(layouts[0].content()[2].type(), "group");
    auto pianoGroup = layouts[0].content()[2].get<mnx::layout::Group>();
    ASSERT_EQ(pianoGroup.content().size(), 3);
    for (size_t i = 0; i < pianoGroup.content().size(); i++) {
        ASSERT_EQ(pianoGroup.content()[i].type(), "staff");
        auto staffInfo = pianoGroup.content()[i].get<mnx::layout::Staff>();
        ASSERT_EQ(staffInfo.sources().size(), 1);
        EXPECT_EQ(staffInfo.sources()[0].part(), "P3");
        EXPECT_EQ(staffInfo.sources()[0].staff(), i + 1) << "expected staff " << i + 1;
    }
}

TEST(MnxLayouts, StaffStyleLabelsKeepUnicodeAccidentals)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("instchange.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    nlohmann::json mnx;
    openJson(inputPath.parent_path() / "instchange.mnx", mnx);
    ASSERT_TRUE(mnx["layouts"].is_array());

    // The clarinet's abbreviated name comes from an instrument-change staff style. The clarinet is a part of its own, and
    // the system that starts on it shows its abbreviated name by reference.
    std::optional<std::string> clarinetPart;
    for (const auto& part : mnx["parts"]) {
        if (part.value("shortName", std::string{}) == "B♭ Cl.") {
            clarinetPart = part["id"];
        }
    }
    ASSERT_TRUE(clarinetPart.has_value()) << mnx["parts"].dump(4);
    bool foundClarinetLabel = false;
    for (const auto& layout : mnx["layouts"]) {
        for (const auto& content : layout["content"]) {
            const bool drawsClarinet = content["sources"].size() == 1 && content["sources"][0]["part"] == *clarinetPart;
            foundClarinetLabel = foundClarinetLabel || (drawsClarinet && content.value("labelRef", nlohmann::json{}).value("ref", "") == "shortName");
        }
    }
    EXPECT_TRUE(foundClarinetLabel);

    // The scroll view has no systems to change sources in, so its staff draws from every instrument's part, and its
    // name is the first instrument's.
    for (const auto& layout : mnx["layouts"]) {
        if (layout["id"] == "S0-ScrVw") {
            const auto& staff = layout["content"][0];
            ASSERT_EQ(staff["sources"].size(), mnx["parts"].size()) << staff.dump(4);
            for (size_t index = 0; index < mnx["parts"].size(); ++index) {
                EXPECT_EQ(staff["sources"][index]["part"], mnx["parts"][index]["id"]);
            }
            EXPECT_EQ(staff["labelRef"]["target"], mnx["parts"][0]["id"]) << staff.dump(4);
        }
    }
}

TEST(MnxLayouts, DistinguishesSquareBracketsBracesAndOrdinaryBrackets)
{
    using namespace denigma::formats::mnx::detail;
    using Style = musx::dom::details::Bracket::BracketStyle;
    mnx::Document doc;
    auto layout = doc.ensure_layouts().append();
    auto group = layout.create_content().appendGroup();
    group.set_symbol(enumConvert<mnx::LayoutSymbol>(Style::DeskBracket));
    EXPECT_EQ(nlohmann::json::parse(group.dump())["symbol"], "square");
    EXPECT_EQ(enumConvert<mnx::LayoutSymbol>(Style::PianoBrace), mnx::LayoutSymbol::Brace);
    EXPECT_EQ(enumConvert<mnx::LayoutSymbol>(Style::BracketStraightHooks), mnx::LayoutSymbol::Bracket);
}

TEST(MnxLayouts, GroupKeepsRemainingStavesWhenSystemHidesItsFirstStaff)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput("tempo_varied_staves.musx", inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    // This fixture reports an unrelated semantic validation error for a tempo, so only the export result is checked.
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });

    nlohmann::json mnx;
    openJson(inputPath.parent_path() / "tempo_varied_staves.mnx", mnx);
    ASSERT_TRUE(mnx["layouts"].is_array());
    const auto layoutIt = std::find_if(mnx["layouts"].begin(), mnx["layouts"].end(), [](const auto& layout) { return layout["id"] == "S0-Sys2"; });
    ASSERT_NE(layoutIt, mnx["layouts"].end());

    // The second system hides the first four staves of the woodwind bracket (P1-P14). The bracket
    // still encloses the staves that remain.
    const auto& firstItem = (*layoutIt)["content"][0];
    ASSERT_EQ(firstItem["type"], "group");
    EXPECT_EQ(firstItem["symbol"], "bracket");
    const auto& members = firstItem["content"];
    ASSERT_FALSE(members.empty());
    ASSERT_EQ(members.front()["type"], "group");
    EXPECT_EQ(members.front()["content"][0]["sources"][0]["part"], "P5");
    ASSERT_EQ(members.back()["type"], "staff");
    EXPECT_EQ(members.back()["sources"][0]["part"], "P14");
}

namespace {

/// Repeats the first staff of a Finale staff list at the end of the list.
/// @param staffListId The cmper of the staff list. Scroll View is zero.
/// @param partId The linked part whose own staff list is changed, or zero for the score.
void repeatFirstLayoutStaff(pugi::xml_document& source, int staffListId, int partId = 0)
{
    pugi::xml_node first;
    pugi::xml_node last;
    int count = 0;
    for (auto staffUsed : source.child("finale").child("others").children("instUsed")) {
        if (staffUsed.attribute("cmper").as_int() == staffListId && staffUsed.attribute("part").as_int() == partId) {
            if (!first) {
                first = staffUsed;
            }
            last = staffUsed;
            ++count;
        }
    }
    ASSERT_TRUE(first);
    auto repeated = source.child("finale").child("others").insert_copy_after(first, last);
    repeated.attribute("inci").set_value(count);
}

/// Converts a fixture to MNX, with validation, after changing its Enigma XML.
nlohmann::json convertEditedLayoutFixture(const std::string& fileName, const std::function<void(pugi::xml_document&)>& edit)
{
    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = getInputPath() / fileName;
    const auto input = formats::enigmaxml::detail::extractMusxInputData(context.inputFilePath, context);
    pugi::xml_document source;
    EXPECT_TRUE(source.load_buffer(input.primaryBuffer.data(), input.primaryBuffer.size()));
    edit(source);
    std::ostringstream stream;
    source.save(stream);
    const auto xml = stream.str();

    ConverterRegistry registry;
    formats::mnx::registerConverters(registry);
    const auto* converter = registry.find(FormatId::EnigmaXml, FormatId::MnxJson);
    EXPECT_NE(converter, nullptr);
    std::ostringstream output;
    formats::mnx::Options options;
    options.common.sourceName = fileName;
    const auto result = converter->convert(std::as_bytes(std::span<const char>(xml.data(), xml.size())), output, ConversionRequest{&options});
    EXPECT_FALSE(result.hasError());
    for (const auto& diagnostic : result.diagnostics()) {
        ADD_FAILURE() << diagnostic.message;
    }
    return nlohmann::json::parse(output.str());
}

nlohmann::json findLayoutById(const nlohmann::json& mnx, const std::string& layoutId)
{
    for (const auto& layout : mnx["layouts"]) {
        if (layout["id"] == layoutId) {
            return layout;
        }
    }
    ADD_FAILURE() << "no layout " << layoutId;
    return {};
}

} // namespace

TEST(MnxLayouts, RepeatedStaffIsOnePartDrawnTwice)
{
    setupTestDataPaths();
    const auto unedited = convertEditedLayoutFixture("voiced_parts.musx", [](pugi::xml_document&) {});
    const auto mnx = convertEditedLayoutFixture("voiced_parts.musx", [](pugi::xml_document& source) {
        repeatFirstLayoutStaff(source, 0);
        repeatFirstLayoutStaff(source, 1);
        repeatFirstLayoutStaff(source, 0, 1);
    });
    ASSERT_EQ(mnx["parts"].size(), 1u);
    EXPECT_EQ(mnx["parts"], unedited["parts"]);

    for (const std::string layoutId : {"S0-ScrVw", "S0-Sys1", "S1-ScrVw"}) {
        const auto content = findLayoutById(mnx, layoutId)["content"];
        ASSERT_EQ(content.size(), 2u) << layoutId;
        EXPECT_EQ(content[0]["id"], layoutId + ".slot1");
        EXPECT_EQ(content[1]["id"], layoutId + ".slot2");
        EXPECT_EQ(content[0]["sources"][0]["part"], "P1");
        EXPECT_EQ(content[1]["sources"], content[0]["sources"]);
    }
}

TEST(MnxLayouts, RepeatedStaffChangesInstrumentAtEachAppearance)
{
    setupTestDataPaths();
    // The piano's upper staff is repeated below its lower staff. The piano changes instrument at measure 5, inside the system.
    const auto mnx = convertEditedLayoutFixture("meas1_midmeasureclef.musx", [](pugi::xml_document& source) {
        repeatFirstLayoutStaff(source, 0);
        repeatFirstLayoutStaff(source, 2);
    });
    nlohmann::json staffChanges;
    for (const auto& page : mnx["scores"][0]["pages"]) {
        for (const auto& system : page["systems"]) {
            if (system["layout"] == "S0-Sys2") {
                staffChanges = system["staffChanges"];
            }
        }
    }
    EXPECT_EQ(staffChanges, nlohmann::json::parse(R"([
        {"sources": [{"part": "P2", "staff": 1}], "staff": "S0-Sys2.slot1", "start": {"measure": "m5", "position": {"fraction": [0, 1]}}},
        {"sources": [{"part": "P2", "staff": 2}], "staff": "S0-Sys2.slot2", "start": {"measure": "m5", "position": {"fraction": [0, 1]}}},
        {"sources": [{"part": "P2", "staff": 1}], "staff": "S0-Sys2.slot3", "start": {"measure": "m5", "position": {"fraction": [0, 1]}}}
    ])"));
}

TEST(MnxLayouts, RepeatedLowerStaffAboveItsInstrumentHasValidStaffNumbers)
{
    setupTestDataPaths();
    // Staves 4 and 5 are one instrument. Staff 5 is repeated above all the other staves.
    const auto mnx = convertEditedLayoutFixture("multistaff_inst.musx", [](pugi::xml_document& source) {
        auto others = source.child("finale").child("others");
        pugi::xml_node first;
        pugi::xml_node lowerStaff;
        for (auto staffUsed : others.children("instUsed")) {
            if (staffUsed.attribute("cmper").as_int() != 0 || staffUsed.attribute("part")) {
                continue;
            }
            if (!first) {
                first = staffUsed;
            }
            if (staffUsed.child("inst").text().as_int() == 5) {
                lowerStaff = staffUsed;
            }
            staffUsed.attribute("inci").set_value(staffUsed.attribute("inci").as_int() + 1);
        }
        ASSERT_TRUE(lowerStaff);
        others.insert_copy_before(lowerStaff, first).attribute("inci").set_value(0);
    });
    const auto topStaff = findLayoutById(mnx, "S0-ScrVw")["content"][0];
    const auto partId = topStaff["sources"][0]["part"];
    EXPECT_EQ(topStaff["sources"][0]["staff"], 1);
    for (const auto& part : mnx["parts"]) {
        if (part["id"] == partId) {
            EXPECT_EQ(part["staves"], 2);
        }
    }
}
