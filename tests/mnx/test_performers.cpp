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
#include <filesystem>
#include <string>
#include <utility>

#include "denigma/formats/mnx.h"
#include "mnxdom.h"
#include "test_utils.h"

using namespace denigma;

namespace {

/// Exports @p fileName to MNX, checking that it validates, and returns the exported document's JSON and its mnxdom document.
std::pair<nlohmann::json, mnx::Document> exportPerformerTest(const std::string& fileName)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput(fileName, inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename()), "!validation error", "!crosses an instrument change"},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });
    auto mnxPath = inputPath;
    mnxPath.replace_extension(".mnx");
    nlohmann::json json;
    openJson(mnxPath, json);
    return {json, mnx::Document::create(mnxPath)};
}

} // namespace

// techniques.musx changes staff 1 from violin to viola at measure 4 and to a third instrument at measure 9.
TEST(MnxPerformers, StaffThatChangesInstruments)
{
    const auto [json, doc] = exportPerformerTest("techniques.musx");
    ASSERT_TRUE(json.contains("performers")) << json.dump(4);
    EXPECT_EQ(json["performers"], nlohmann::json::parse(R"([{
        "id": "performer.s1",
        "parts": ["P1", "P2", "P3"],
        "instrumentChanges": [
            {"part": "P1", "location": {"measure": "m1", "position": {"fraction": [0, 1]}}},
            {"part": "P2", "location": {"measure": "m4", "position": {"fraction": [0, 1]}}},
            {"part": "P3", "location": {"measure": "m9", "position": {"fraction": [0, 1]}}}
        ]
    }])"));

    // With the performer, the scroll view's shared staff makes it the full score layout.
    const auto fullScore = doc.findFullScoreLayout();
    ASSERT_TRUE(fullScore);
    EXPECT_EQ(fullScore->id(), "S0-ScrVw");
    const auto performerParts = doc.calcPerformerParts();
    ASSERT_FALSE(performerParts.empty());
    EXPECT_EQ(performerParts[0].parts.size(), 3u);
    EXPECT_TRUE(performerParts[0].performer);
}

// meas1_midmeasureclef.musx changes its two-staff piano to another instrument at measure 5 and back at measure 9.
TEST(MnxPerformers, MultiStaffInstrumentReturnsToItsPart)
{
    const auto [json, doc] = exportPerformerTest("meas1_midmeasureclef.musx");
    ASSERT_TRUE(json.contains("performers")) << json.dump(4);
    EXPECT_EQ(json["performers"], nlohmann::json::parse(R"([{
        "id": "performer.s1",
        "parts": ["P1", "P2"],
        "instrumentChanges": [
            {"part": "P1", "location": {"measure": "m1", "position": {"fraction": [0, 1]}}},
            {"part": "P2", "location": {"measure": "m5", "position": {"fraction": [0, 1]}}},
            {"part": "P1", "location": {"measure": "m9", "position": {"fraction": [0, 1]}}}
        ]
    }])"));
    const auto fullScore = doc.findFullScoreLayout();
    ASSERT_TRUE(fullScore);
    EXPECT_EQ(fullScore->id(), "S0-ScrVw");
}

// drumset.musx has a linked part whose staves are exactly the staff that changes instruments, but the linked part has
// no name of its own, so the performer has none.
TEST(MnxPerformers, UnnamedLinkedPartLeavesPerformerUnnamed)
{
    const auto [json, doc] = exportPerformerTest("drumset.musx");
    ASSERT_TRUE(json.contains("performers")) << json.dump(4);
    ASSERT_EQ(json["performers"].size(), 1u);
    EXPECT_FALSE(json["performers"][0].contains("name")) << json["performers"].dump(4);
    EXPECT_EQ(json["performers"][0]["instrumentChanges"].size(), 2u);
}

TEST(MnxPerformers, NoPerformersWithoutInstrumentChanges)
{
    const auto [json, doc] = exportPerformerTest("piano3staff.musx");
    EXPECT_FALSE(json.contains("performers")) << json.dump(4);
}
