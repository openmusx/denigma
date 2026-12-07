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
#include <string>
#include <string_view>
#include <vector>

#include "gtest/gtest.h"

#include "core/musx_reader.h"
#include "denigma/classify/clefs.h"
#include "musx/musx.h"
#include "test_utils.h"

using namespace denigma::classify;
using namespace musx::dom;

namespace {

struct ClefDefContext
{
    DocumentPtr document;
    MusxInstance<options::ClefOptions::ClefDef> def;
    MusxInstance<others::Staff> staff;
};

static ClefDefContext makeClefDefContext(
    int middleCPos, char32_t clefChar, int staffPosition, bool percussionStaff = false, std::string_view fontName = "Maestro")
{
    std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <options>
    <fontOptions>
      <font type="clef">
        <fontSize>24</fontSize>
      </font>
    </fontOptions>
    <clefOptions>
      <clefDef index="0">
        <adjust>)xml";
    xml += std::to_string(middleCPos);
    xml += R"xml(</adjust>
        <clefChar>)xml";
    xml += std::to_string(static_cast<uint32_t>(clefChar));
    xml += R"xml(</clefChar>
        <clefYDisp>)xml";
    xml += std::to_string(staffPosition);
    xml += R"xml(</clefYDisp>
      </clefDef>
    </clefOptions>
  </options>
  <others>
)xml";
    if (percussionStaff) {
        xml += R"xml(    <staffSpec cmper="1">
      <notationStyle>percussion</notationStyle>
      <staffLines>5</staffLines>
    </staffSpec>
    <drumStaff cmper="1">
      <whichDrumLib>1</whichDrumLib>
    </drumStaff>
)xml";
    }
    xml += R"xml(    <fontName cmper="0">
      <charsetBank>Mac</charsetBank>
      <charsetVal>4095</charsetVal>
      <pitch>0</pitch>
      <family>0</family>
      <name>)xml";
    xml += fontName;
    xml += R"xml(</name>
    </fontName>
  </others>
</finale>)xml";

    std::vector<char> buffer(xml.begin(), xml.end());
    auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    return {
        document,
        document->getOptions()->get<options::ClefOptions>()->getClefDef(0),
        percussionStaff ? document->getOthers()->get<others::Staff>(SCORE_PARTID, 1) : nullptr,
    };
}

/// Exports @p inputFile to MNX and returns every clef object in its parts.
static std::vector<nlohmann::json> exportMnxClefs(const std::string& inputFile)
{
    setupTestDataPaths();
    std::filesystem::path inputPath;
    copyInputToOutput(inputFile, inputPath);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx"};
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export to mnx: " << pathString(inputPath); });
    nlohmann::json mnx;
    openJson(getOutputPath() / std::filesystem::path(inputPath).replace_extension(".mnx").filename(), mnx);
    std::vector<nlohmann::json> result;
    for (const auto& part : mnx.at("parts")) {
        for (const auto& measure : part.at("measures")) {
            if (const auto clefs = measure.find("clefs"); clefs != measure.end()) {
                for (const auto& positioned : *clefs) {
                    result.push_back(positioned.at("clef"));
                }
            }
        }
    }
    return result;
}

} // namespace

TEST(ClefClassification, ClassifiesStandardClefInfo)
{
    const auto context = makeClefDefContext(-10, 38, -6);
    const auto classification = classifyClef(context.def);

    EXPECT_TRUE(classification);
    EXPECT_EQ(classification.type, music_theory::ClefType::G);
    EXPECT_EQ(classification.octave, 0);
    EXPECT_FALSE(classification.isBlank);
    EXPECT_FALSE(classification.showOctave);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), "gClef");
    EXPECT_TRUE(classification.glyphIsOrdinary);
}

TEST(ClefClassification, ClassifiesBlankClefInfo)
{
    const auto context = makeClefDefContext(-10, 0, -6);
    const auto classification = classifyClef(context.def);

    EXPECT_TRUE(classification);
    EXPECT_EQ(classification.type, music_theory::ClefType::G);
    EXPECT_EQ(classification.octave, 0);
    EXPECT_TRUE(classification.isBlank);
    EXPECT_FALSE(classification.showOctave);
    EXPECT_FALSE(classification.glyphName);
}

TEST(ClefClassification, ClassifiesBlankPercussionClefInfo)
{
    const auto context = makeClefDefContext(-10, 0, -6, true);
    const auto classification = classifyClef(context.def, context.staff);

    EXPECT_TRUE(classification);
    EXPECT_EQ(classification.type, music_theory::ClefType::Percussion1);
    EXPECT_EQ(classification.octave, 0);
    EXPECT_TRUE(classification.isBlank);
    EXPECT_FALSE(classification.showOctave);
    EXPECT_FALSE(classification.glyphName);
}

TEST(ClefClassification, HidesOctaveForTransposingPlainClefGlyph)
{
    const auto context = makeClefDefContext(-3, 38, -6);
    const auto classification = classifyClef(context.def);

    EXPECT_EQ(classification.type, music_theory::ClefType::G);
    EXPECT_EQ(classification.octave, -1);
    EXPECT_FALSE(classification.showOctave);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), "gClef");
    EXPECT_TRUE(classification.glyphIsOrdinary);
}

TEST(ClefClassification, ShowsOctaveForTransposingOctaveClefGlyph)
{
    const auto context = makeClefDefContext(-3, 86, -6);
    const auto classification = classifyClef(context.def);

    EXPECT_EQ(classification.type, music_theory::ClefType::G);
    EXPECT_EQ(classification.octave, -1);
    EXPECT_TRUE(classification.showOctave);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), "gClef8vb");
    EXPECT_TRUE(classification.glyphIsOrdinary);
}

TEST(ClefClassification, HidesOctaveGlyphShowsButClefDoesNotTranspose)
{
    // Maestro character 86 draws gClef8vb, but the clef places notes as a treble clef does.
    const auto context = makeClefDefContext(-10, 86, -6);
    const auto classification = classifyClef(context.def);

    EXPECT_EQ(classification.type, music_theory::ClefType::G);
    EXPECT_EQ(classification.octave, 0);
    EXPECT_FALSE(classification.showOctave);
    EXPECT_EQ(classification.glyphName, "gClef8vb");
    EXPECT_FALSE(classification.glyphIsOrdinary);
}

TEST(ClefClassification, ReportsNoOptionalGlyphButJudgesItsOctave)
{
    // cClefFrench is one of Finale's optional glyphs. It still reads as a plain C clef, so the octave is not shown.
    const auto context = makeClefDefContext(3, 0xF408, -4, false, "Finale Maestro");
    const auto classification = classifyClef(context.def);

    EXPECT_EQ(classification.type, music_theory::ClefType::C);
    EXPECT_EQ(classification.octave, -1);
    EXPECT_FALSE(classification.showOctave);
    EXPECT_FALSE(classification.glyphName);
}

TEST(ClefClassification, ReportsStandardPercussionGlyph)
{
    const auto context = makeClefDefContext(-10, 0xE06A, -4, true, "Finale Maestro");
    const auto classification = classifyClef(context.def, context.staff);

    EXPECT_EQ(classification.type, music_theory::ClefType::Percussion2);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), "unpitchedPercussionClef2");
}

TEST(ClefClassification, ShowsOctaveForFinaleOctaveGlyph)
{
    // gClef8Below is one of Finale's optional glyphs. It is not reported, but it does show the octave.
    const auto context = makeClefDefContext(-3, 0xF549, -6, false, "Finale Maestro");
    const auto classification = classifyClef(context.def);

    EXPECT_EQ(classification.type, music_theory::ClefType::G);
    EXPECT_EQ(classification.octave, -1);
    EXPECT_TRUE(classification.showOctave);
    EXPECT_FALSE(classification.glyphName);
}

TEST(ClefClassification, HidesOctaveForGlyphNotKnownToShowOne)
{
    const auto context = makeClefDefContext(-3, 47, -6, true);
    const auto classification = classifyClef(context.def, context.staff);

    EXPECT_EQ(classification.type, music_theory::ClefType::Percussion1);
    EXPECT_EQ(classification.octave, -1);
    EXPECT_FALSE(classification.showOctave);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), "unpitchedPercussionClef1");
    EXPECT_FALSE(classification.glyphIsOrdinary);
}

TEST(ClefClassification, TreatsGlyphOfAnotherClefAsCustom)
{
    // A C clef glyph placed where a treble clef puts middle C: notes read as treble, but a C clef is drawn.
    const auto context = makeClefDefContext(-10, 66, -6);
    const auto classification = classifyClef(context.def);

    EXPECT_EQ(classification.type, music_theory::ClefType::G);
    EXPECT_FALSE(classification.showOctave);
    EXPECT_EQ(classification.glyphName, "cClef");
    EXPECT_FALSE(classification.glyphIsOrdinary);
}

TEST(ClefClassification, HidesOctaveForGlyphOfAnotherClef)
{
    // fClef8vb on a G clef that transposes down an octave: the glyph shows an octave, but it is not a G clef glyph.
    const auto context = makeClefDefContext(-3, 0xE064, -6, false, "Finale Maestro");
    const auto classification = classifyClef(context.def);

    EXPECT_EQ(classification.type, music_theory::ClefType::G);
    EXPECT_EQ(classification.octave, -1);
    EXPECT_FALSE(classification.showOctave);
    EXPECT_EQ(classification.glyphName, "fClef8vb");
    EXPECT_FALSE(classification.glyphIsOrdinary);
}

TEST(ClefClassification, ReportsStylisticVariantOfGlyph)
{
    const auto context = makeClefDefContext(-3, 0xE057, -6, false, "Finale Maestro");
    const auto classification = classifyClef(context.def);

    EXPECT_EQ(classification.octave, -1);
    EXPECT_TRUE(classification.showOctave);
    EXPECT_EQ(classification.glyphName, "gClef8vbParens");
    EXPECT_FALSE(classification.glyphIsOrdinary);
}

TEST(MnxClefExport, PercussionClefNamesItsGlyph)
{
    const auto clefs = exportMnxClefs("drumset.musx");
    const auto percussion = std::find_if(clefs.begin(), clefs.end(), [](const auto& clef) { return clef.at("sign") == "P"; });
    ASSERT_NE(percussion, clefs.end());
    ASSERT_TRUE(percussion->contains("glyph"));
    EXPECT_EQ(percussion->at("glyph"), "unpitchedPercussionClef1");
}

TEST(MnxClefExport, LetterClefsOmitTheGlyphTheirOctaveImplies)
{
    const auto clefs = exportMnxClefs("voices_keyboard.musx");
    ASSERT_FALSE(clefs.empty());
    bool foundOctaveClef = false;
    for (const auto& clef : clefs) {
        EXPECT_FALSE(clef.contains("glyph")) << clef.dump();
        foundOctaveClef = foundOctaveClef || clef.value("octave", 0) != 0;
    }
    EXPECT_TRUE(foundOctaveClef);
}
