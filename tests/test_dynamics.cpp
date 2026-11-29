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
#include <optional>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "core/musx_reader.h"
#include "denigma/classify/dynamics.h"
#include "musx/musx.h"

using namespace denigma::classify;
using namespace musx::dom;

namespace {

struct TextExpressionContext
{
    DocumentPtr document;
    MusxInstance<others::TextExpressionDef> def;
};

static TextExpressionContext makeTextExpressionContext(const std::string& text)
{
    std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
    <fontName cmper="0">
      <charsetBank>Mac</charsetBank>
      <charsetVal>4095</charsetVal>
      <pitch>0</pitch>
      <family>0</family>
      <name>Finale Maestro</name>
    </fontName>
    <fontName cmper="1">
      <charsetBank>Mac</charsetBank>
      <charsetVal>0</charsetVal>
      <pitch>0</pitch>
      <family>0</family>
      <name>Times New Roman</name>
    </fontName>
    <fontName cmper="2">
      <charsetBank>Mac</charsetBank>
      <charsetVal>4095</charsetVal>
      <pitch>0</pitch>
      <family>0</family>
      <name>Maestro</name>
    </fontName>
    <fontName cmper="3">
      <charsetBank>Mac</charsetBank>
      <charsetVal>4095</charsetVal>
      <pitch>0</pitch>
      <family>0</family>
      <name>ED Fthora</name>
    </fontName>
    <textBlock cmper="1">
      <textID>1</textID>
      <textTag>expression</textTag>
    </textBlock>
    <textExprDef cmper="1">
      <textIDKey>1</textIDKey>
    </textExprDef>
  </others>
  <texts>
    <expression number="1">)xml";
    xml += text;
    xml += R"xml(</expression>
  </texts>
</finale>)xml";

    std::vector<char> buffer(xml.begin(), xml.end());
    auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    return {document, document->getOthers()->get<others::TextExpressionDef>(SCORE_PARTID, 1)};
}

static std::vector<musx::util::EnigmaTextChunk> collectChunks(const TextExpressionContext& context)
{
    auto chunks = context.def->getRawTextCtx(SCORE_PARTID)
                      .collectEnigmaTextChunks(musx::util::EnigmaString::EnigmaParsingOptions(musx::util::EnigmaString::AccidentalStyle::Unicode));
    std::erase_if(
        chunks, [](const musx::util::EnigmaTextChunk& chunk) { return chunk.text.empty() || !chunk.styles.font || chunk.styles.font->hidden; });
    return chunks;
}

static std::optional<dynamics::Mark> classifyTestDynamic(const std::string& text, const dynamics::RunContext& runContext = {})
{
    const auto context = makeTextExpressionContext(text);
    const auto chunks = collectChunks(context);
    if (chunks.size() != 1) {
        ADD_FAILURE() << "Expected one chunk but got " << chunks.size();
        return std::nullopt;
    }
    return classifyDynamicRun(chunks.front(), runContext);
}

static std::string smuflGlyphText(const std::vector<std::string>& glyphs)
{
    std::string text = "^fontid(0)^size(24)^nfx(0)";
    for (const auto& glyph : glyphs) {
        if (glyph == "dynamicPiano") {
            text += "&#xE520;";
        } else if (glyph == "dynamicMezzo") {
            text += "&#xE521;";
        } else if (glyph == "dynamicForte") {
            text += "&#xE522;";
        } else if (glyph == "dynamicRinforzando") {
            text += "&#xE523;";
        } else if (glyph == "dynamicSforzando") {
            text += "&#xE524;";
        } else if (glyph == "dynamicZ") {
            text += "&#xE525;";
        } else if (glyph == "dynamicNiente") {
            text += "&#xE526;";
        } else if (glyph == "dynamicPPPPPP") {
            text += "&#xE527;";
        } else if (glyph == "dynamicPPPPP") {
            text += "&#xE528;";
        } else if (glyph == "dynamicPPPP") {
            text += "&#xE529;";
        } else if (glyph == "dynamicPPP") {
            text += "&#xE52A;";
        } else if (glyph == "dynamicPP") {
            text += "&#xE52B;";
        } else if (glyph == "dynamicMP") {
            text += "&#xE52C;";
        } else if (glyph == "dynamicMF") {
            text += "&#xE52D;";
        } else if (glyph == "dynamicPF") {
            text += "&#xE52E;";
        } else if (glyph == "dynamicFF") {
            text += "&#xE52F;";
        } else if (glyph == "dynamicFFF") {
            text += "&#xE530;";
        } else if (glyph == "dynamicFFFF") {
            text += "&#xE531;";
        } else if (glyph == "dynamicFFFFF") {
            text += "&#xE532;";
        } else if (glyph == "dynamicFFFFFF") {
            text += "&#xE533;";
        } else if (glyph == "dynamicFortePiano") {
            text += "&#xE534;";
        } else if (glyph == "dynamicForzando") {
            text += "&#xE535;";
        } else if (glyph == "dynamicSforzando1") {
            text += "&#xE536;";
        } else if (glyph == "dynamicSforzandoPiano") {
            text += "&#xE537;";
        } else if (glyph == "dynamicSforzandoPianissimo") {
            text += "&#xE538;";
        } else if (glyph == "dynamicSforzato") {
            text += "&#xE539;";
        } else if (glyph == "dynamicSforzatoPiano") {
            text += "&#xE53A;";
        } else if (glyph == "dynamicSforzatoFF") {
            text += "&#xE53B;";
        } else if (glyph == "dynamicRinforzando1") {
            text += "&#xE53C;";
        } else if (glyph == "dynamicRinforzando2") {
            text += "&#xE53D;";
        } else {
            ADD_FAILURE() << "Unhandled SMuFL glyph in test: " << glyph;
        }
    }
    return text;
}

/// Typed letter spellings need the Dynamics category, so the tests of that vocabulary supply it.
static const dynamics::RunContext dynamicsCategory{.filedUnderDynamics = true};

static std::optional<dynamics::Mark> classifyUnderDynamics(const std::string& text)
{
    return classifyTestDynamic(text, dynamicsCategory);
}

} // namespace

TEST(DynamicRunClassification, ClassifiesCoreDynamics)
{
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)pppppp")->dynamic, dynamics::Dynamic::pppppp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)ppppp")->dynamic, dynamics::Dynamic::ppppp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)pppp")->dynamic, dynamics::Dynamic::pppp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)ppp")->dynamic, dynamics::Dynamic::ppp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)pp")->dynamic, dynamics::Dynamic::pp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)p")->dynamic, dynamics::Dynamic::p);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)mp")->dynamic, dynamics::Dynamic::mp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)mf")->dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)f")->dynamic, dynamics::Dynamic::f);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)ff")->dynamic, dynamics::Dynamic::ff);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)fff")->dynamic, dynamics::Dynamic::fff);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)ffff")->dynamic, dynamics::Dynamic::ffff);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)fffff")->dynamic, dynamics::Dynamic::fffff);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)ffffff")->dynamic, dynamics::Dynamic::ffffff);
}

TEST(DynamicRunClassification, ClassifiesAccentDynamics)
{
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)fp")->dynamic, dynamics::Dynamic::fp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)ffp")->dynamic, dynamics::Dynamic::ffp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)fz")->dynamic, dynamics::Dynamic::fz);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)ffz")->dynamic, dynamics::Dynamic::ffz);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)pf")->dynamic, dynamics::Dynamic::pf);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)sf")->dynamic, dynamics::Dynamic::sf);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)sfp")->dynamic, dynamics::Dynamic::sfp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)sfpp")->dynamic, dynamics::Dynamic::sfpp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)sfz")->dynamic, dynamics::Dynamic::sfz);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)sffz")->dynamic, dynamics::Dynamic::sffz);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)sfzp")->dynamic, dynamics::Dynamic::sfzp);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)rf")->dynamic, dynamics::Dynamic::rf);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)rfz")->dynamic, dynamics::Dynamic::rfz);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)n")->dynamic, dynamics::Dynamic::n);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)niente")->dynamic, dynamics::Dynamic::n);
}

TEST(DynamicRunClassification, ClassifiesAliases)
{
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)forzando")->dynamic, dynamics::Dynamic::fz);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)sforzando")->dynamic, dynamics::Dynamic::sf);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)sforzato")->dynamic, dynamics::Dynamic::sfz);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)sforzado")->dynamic, dynamics::Dynamic::sfz);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)rinforzando")->dynamic, dynamics::Dynamic::rf);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)rinf.")->dynamic, dynamics::Dynamic::rf);
}

TEST(DynamicRunClassification, ClassifiesLevelsSpelledAsWords)
{
    // Written-out terms need no category. "piano", which also names an instrument, is the exception.
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)piano")->dynamic, dynamics::Dynamic::p);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)pianissimo")->dynamic, dynamics::Dynamic::pp);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)forte")->dynamic, dynamics::Dynamic::f);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)fortissimo")->dynamic, dynamics::Dynamic::ff);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)mezzo forte")->dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)mezzo piano")->dynamic, dynamics::Dynamic::mp);
    EXPECT_EQ(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)fortepiano")->dynamic, dynamics::Dynamic::fp);

    // A word alias decomposes to the structure of the dynamic it names, not to its own letters.
    const auto forte = classifyTestDynamic("^fontid(1)^size(12)^nfx(0)forte");
    ASSERT_TRUE(forte);
    EXPECT_EQ(forte->composition.level, dynamics::Level::f);
    EXPECT_TRUE(forte->glyphs.empty());
}

TEST(DynamicRunClassification, ClassifiesLegacyGlyphs)
{
    EXPECT_EQ(classifyTestDynamic("^fontid(2)^size(24)^nfx(0)p")->dynamic, dynamics::Dynamic::p);
    EXPECT_EQ(classifyTestDynamic("^fontid(2)^size(24)^nfx(0)ppp")->dynamic, dynamics::Dynamic::ppp);
    EXPECT_EQ(classifyTestDynamic("^fontid(2)^size(24)^nfx(0)F")->dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(classifyTestDynamic("^fontid(2)^size(24)^nfx(0)Z")->dynamic, dynamics::Dynamic::fz);
}

TEST(DynamicRunClassification, ClassifiesSmuflGlyphs)
{
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE52B;")->dynamic, dynamics::Dynamic::pp);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE52E;")->dynamic, dynamics::Dynamic::pf);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE53A;")->dynamic, dynamics::Dynamic::sfzp);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE526;")->dynamic, dynamics::Dynamic::n);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE541;")->dynamic, dynamics::Dynamic::n);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE52F;&#xE520;")->dynamic, dynamics::Dynamic::ffp);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE52F;&#xE525;")->dynamic, dynamics::Dynamic::ffz);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE524;&#xE522;")->dynamic, dynamics::Dynamic::sf);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE524;&#xE522;&#xE520;")->dynamic, dynamics::Dynamic::sfp);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE536;")->dynamic, dynamics::Dynamic::sf);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE539;")->dynamic, dynamics::Dynamic::sfz);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE53C;")->dynamic, dynamics::Dynamic::rf);
    EXPECT_EQ(classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE53D;")->dynamic, dynamics::Dynamic::rfz);
}

TEST(DynamicRunClassification, ReturnsMatchedGlyphNamesWhenAllMatchedCharactersResolveToGlyphs)
{
    const auto smuflSingle = classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE52D;");
    ASSERT_TRUE(smuflSingle);
    EXPECT_EQ(smuflSingle->dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(smuflSingle->glyphs, (std::vector<std::string>{"dynamicMF"}));

    const auto smuflCompound = classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE52F;&#xE520;");
    ASSERT_TRUE(smuflCompound);
    EXPECT_EQ(smuflCompound->dynamic, dynamics::Dynamic::ffp);
    EXPECT_EQ(smuflCompound->glyphs, (std::vector<std::string>{"dynamicFF", "dynamicPiano"}));

    const auto smuflAlias = classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE524;&#xE522;");
    ASSERT_TRUE(smuflAlias);
    EXPECT_EQ(smuflAlias->dynamic, dynamics::Dynamic::sf);
    EXPECT_EQ(smuflAlias->glyphs, (std::vector<std::string>{"dynamicSforzando", "dynamicForte"}));

    const auto ascii = classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)mf");
    ASSERT_TRUE(ascii);
    EXPECT_EQ(ascii->dynamic, dynamics::Dynamic::mf);
    EXPECT_TRUE(ascii->glyphs.empty());

    const auto legacy = classifyTestDynamic("^fontid(2)^size(24)^nfx(0)F");
    ASSERT_TRUE(legacy);
    EXPECT_EQ(legacy->dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(legacy->glyphs, (std::vector<std::string>{"dynamicMF"}));
}

TEST(DynamicRunClassification, DistinguishesOtherAndNone)
{
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)fffffff")->dynamic, dynamics::Dynamic::Other);
    EXPECT_FALSE(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)nn"));
    // Expressive text is not a dynamic, whatever category Finale files it under.
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)dolce"));
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)espr."));
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)cantabile"));
}

TEST(DynamicRunClassification, PreservesGlyphsForOtherDynamics)
{
    const auto glyphOther = classifyTestDynamic("^fontid(0)^size(24)^nfx(0)&#xE52F;&#xE52F;&#xE52F;&#xE522;");
    ASSERT_TRUE(glyphOther);
    EXPECT_EQ(glyphOther->dynamic, dynamics::Dynamic::Other);
    EXPECT_EQ(glyphOther->glyphs, (std::vector<std::string>{"dynamicFF", "dynamicFF", "dynamicFF", "dynamicForte"}));

    const auto letterOther = classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)fffffff");
    ASSERT_TRUE(letterOther);
    EXPECT_EQ(letterOther->dynamic, dynamics::Dynamic::Other);
    EXPECT_TRUE(letterOther->glyphs.empty());
}

TEST(DynamicRunClassification, RequiresSpaceDelimitersForNonGlyphTokens)
{
    EXPECT_FALSE(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)G.P."));
    EXPECT_FALSE(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)cresc.mf"));
}

TEST(DynamicRunClassification, ProvidesCanonicalText)
{
    EXPECT_EQ(dynamicCanonicalText(dynamics::Dynamic::mf), "mf");
    EXPECT_EQ(dynamicCanonicalText(dynamics::Dynamic::sfz), "sfz");
    EXPECT_EQ(dynamicCanonicalText(dynamics::Dynamic::sfzp), "sfzp");
    EXPECT_EQ(dynamicCanonicalText(dynamics::Dynamic::n), "n");
    EXPECT_TRUE(dynamicCanonicalText(dynamics::Dynamic::Other).empty());
    EXPECT_TRUE(dynamicCanonicalText(dynamics::Dynamic::None).empty());
}

TEST(DynamicRunClassification, ProvidesCanonicalGlyphs)
{
    const std::vector<dynamics::Dynamic> dynamics = {dynamics::Dynamic::pppppp, dynamics::Dynamic::ppppp, dynamics::Dynamic::pppp,
        dynamics::Dynamic::ppp, dynamics::Dynamic::pp, dynamics::Dynamic::p, dynamics::Dynamic::mp, dynamics::Dynamic::mf, dynamics::Dynamic::f,
        dynamics::Dynamic::ff, dynamics::Dynamic::fff, dynamics::Dynamic::ffff, dynamics::Dynamic::fffff, dynamics::Dynamic::ffffff,
        dynamics::Dynamic::fp, dynamics::Dynamic::ffp, dynamics::Dynamic::fz, dynamics::Dynamic::ffz, dynamics::Dynamic::pf, dynamics::Dynamic::sf,
        dynamics::Dynamic::sfp, dynamics::Dynamic::sfpp, dynamics::Dynamic::sfz, dynamics::Dynamic::sffz, dynamics::Dynamic::sfzp,
        dynamics::Dynamic::rf, dynamics::Dynamic::rfz, dynamics::Dynamic::n};

    for (const auto dynamic : dynamics) {
        const auto glyphs = dynamicCanonicalGlyphs(dynamic);
        EXPECT_FALSE(glyphs.empty()) << dynamicCanonicalText(dynamic);
        EXPECT_EQ(classifyTestDynamic(smuflGlyphText(glyphs))->dynamic, dynamic) << dynamicCanonicalText(dynamic);
    }

    EXPECT_TRUE(dynamicCanonicalGlyphs(dynamics::Dynamic::Other).empty());
    EXPECT_TRUE(dynamicCanonicalGlyphs(dynamics::Dynamic::None).empty());
}

TEST(DynamicRunClassification, ProvidesCanonicalLetterGlyphs)
{
    EXPECT_EQ(dynamicCanonicalLetterGlyphs(dynamics::Dynamic::mf), (std::vector<std::string>{"dynamicMezzo", "dynamicForte"}));
    EXPECT_EQ(dynamicCanonicalLetterGlyphs(dynamics::Dynamic::fffff),
        (std::vector<std::string>{"dynamicForte", "dynamicForte", "dynamicForte", "dynamicForte", "dynamicForte"}));
    EXPECT_EQ(dynamicCanonicalLetterGlyphs(dynamics::Dynamic::sfpp),
        (std::vector<std::string>{"dynamicSforzando", "dynamicForte", "dynamicPiano", "dynamicPiano"}));
    EXPECT_EQ(dynamicCanonicalLetterGlyphs(dynamics::Dynamic::rfz), (std::vector<std::string>{"dynamicRinforzando", "dynamicForte", "dynamicZ"}));
    EXPECT_TRUE(dynamicCanonicalLetterGlyphs(dynamics::Dynamic::Other).empty());
    EXPECT_TRUE(dynamicCanonicalLetterGlyphs(dynamics::Dynamic::None).empty());
}

TEST(DynamicRunClassification, ConvertsDynamicGlyphsToLetters)
{
    EXPECT_EQ(dynamicGlyphsToLetters({"dynamicFF"}), "ff");
    EXPECT_EQ(dynamicGlyphsToLetters({"dynamicMF"}), "mf");
    EXPECT_EQ(dynamicGlyphsToLetters({"dynamicSforzatoPiano"}), "sfzp");
    EXPECT_EQ(dynamicGlyphsToLetters({"dynamicPPPP", "dynamicFortePiano"}), "ppppfp");
    EXPECT_EQ(dynamicGlyphsToLetters({"dynamicForteSmall"}), "f");
    EXPECT_TRUE(dynamicGlyphsToLetters({"unknownGlyph", "dynamicForte"}).empty());
}

TEST(DynamicRunClassification, ConvertsDynamicLettersToLetterGlyphs)
{
    EXPECT_EQ(dynamicLettersToLetterGlyphs("mfsrzn"),
        (std::vector<std::string>{"dynamicMezzo", "dynamicForte", "dynamicSforzando", "dynamicRinforzando", "dynamicZ", "dynamicNiente"}));
    EXPECT_EQ(dynamicLettersToLetterGlyphs("PPx F!"), (std::vector<std::string>{"dynamicPiano", "dynamicPiano", "dynamicForte"}));
    EXPECT_TRUE(dynamicLettersToLetterGlyphs("abc").empty());
}

namespace {

using dynamics::Level;
using dynamics::Reinforcement;

/// @brief Reassembles the letters a composition describes, so that a decomposition can be checked
/// against the spelling it came from.
static std::string spellComposition(const dynamics::Composition& composition)
{
    std::string result;
    if (composition.reinforcement == Reinforcement::Sforzando) {
        result += "s";
    } else if (composition.reinforcement == Reinforcement::Rinforzando) {
        result += "r";
    }
    result += dynamicCanonicalText(dynamicFromLevel(composition.level));
    if (composition.forzato) {
        result += "z";
    }
    result += dynamicCanonicalText(dynamicFromLevel(composition.subsequent));
    return result;
}

static void expectComposition(std::string_view letters, Reinforcement reinforcement, Level level, bool forzato, Level subsequent)
{
    const auto composition = dynamicCompositionFromLetters(letters);
    EXPECT_EQ(composition.reinforcement, reinforcement) << letters << ": reinforcement";
    EXPECT_EQ(composition.level, level) << letters << ": level";
    EXPECT_EQ(composition.forzato, forzato) << letters << ": forzato";
    EXPECT_EQ(composition.subsequent, subsequent) << letters << ": subsequent";
}

static void expectNoComposition(std::string_view letters)
{
    const auto composition = dynamicCompositionFromLetters(letters);
    EXPECT_EQ(composition.reinforcement, Reinforcement::None) << letters << ": reinforcement";
    EXPECT_EQ(composition.level, Level::None) << letters << ": level";
    EXPECT_FALSE(composition.forzato) << letters << ": forzato";
    EXPECT_EQ(composition.subsequent, Level::None) << letters << ": subsequent";
}

} // namespace

TEST(DynamicComposition, DecomposesPlainLevels)
{
    expectComposition("pppppp", Reinforcement::None, Level::pppppp, false, Level::None);
    expectComposition("ppp", Reinforcement::None, Level::ppp, false, Level::None);
    expectComposition("mp", Reinforcement::None, Level::mp, false, Level::None);
    expectComposition("mf", Reinforcement::None, Level::mf, false, Level::None);
    expectComposition("ffffff", Reinforcement::None, Level::ffffff, false, Level::None);
    expectComposition("n", Reinforcement::None, Level::n, false, Level::None);
}

TEST(DynamicComposition, DecomposesCompoundDynamics)
{
    expectComposition("fz", Reinforcement::None, Level::f, true, Level::None);
    expectComposition("ffz", Reinforcement::None, Level::ff, true, Level::None);
    expectComposition("sf", Reinforcement::Sforzando, Level::f, false, Level::None);
    expectComposition("sfz", Reinforcement::Sforzando, Level::f, true, Level::None);
    expectComposition("sffz", Reinforcement::Sforzando, Level::ff, true, Level::None);
    expectComposition("rf", Reinforcement::Rinforzando, Level::f, false, Level::None);
    expectComposition("rfz", Reinforcement::Rinforzando, Level::f, true, Level::None);
    expectComposition("fp", Reinforcement::None, Level::f, false, Level::p);
    expectComposition("ffp", Reinforcement::None, Level::ff, false, Level::p);
    expectComposition("pf", Reinforcement::None, Level::p, false, Level::f);
    expectComposition("sfp", Reinforcement::Sforzando, Level::f, false, Level::p);
    expectComposition("sfzp", Reinforcement::Sforzando, Level::f, true, Level::p);
    expectComposition("sfpp", Reinforcement::Sforzando, Level::f, false, Level::pp);
}

TEST(DynamicComposition, ReassemblesEveryDynamicFromItsDecomposition)
{
    // Guards the decomposition against drifting from the canonical spellings it describes.
    for (int value = 0; value <= static_cast<int>(dynamics::Dynamic::n); ++value) {
        const auto dynamic = static_cast<dynamics::Dynamic>(value);
        const auto canonicalText = dynamicCanonicalText(dynamic);
        EXPECT_EQ(spellComposition(dynamicComposition(dynamic)), canonicalText) << "for " << canonicalText;
    }
}

TEST(DynamicComposition, DecomposesMarkingsOutsideTheDynamicVocabulary)
{
    // MNX and other formats can spell these even though Dynamic has no enumerator for them.
    expectComposition("sffffffz", Reinforcement::Sforzando, Level::ffffff, true, Level::None);
    expectComposition("rfffz", Reinforcement::Rinforzando, Level::fff, true, Level::None);
    expectComposition("ffffp", Reinforcement::None, Level::ffff, false, Level::p);
    expectComposition("pppf", Reinforcement::None, Level::ppp, false, Level::f);
    expectComposition("mfp", Reinforcement::None, Level::mf, false, Level::p);
}

TEST(DynamicComposition, ReportsAffixesAroundALevelItCannotName)
{
    // The level is louder than Level can name, but the affixes are still usable, and a consumer
    // can take the level itself from the mark's glyphs.
    expectComposition("sffffffffz", Reinforcement::Sforzando, Level::Other, true, Level::None);
    expectComposition("rfffffffz", Reinforcement::Rinforzando, Level::Other, true, Level::None);
    expectComposition("sffffffffp", Reinforcement::Sforzando, Level::Other, false, Level::p);
    expectComposition("fffffff", Reinforcement::None, Level::Other, false, Level::None);
}

TEST(DynamicComposition, RejectsLettersThatDoNotSpellADynamic)
{
    expectNoComposition("");
    expectNoComposition("s");      // an affix with no level
    expectNoComposition("z");
    expectNoComposition("sz");
    expectNoComposition("m");      // "m" only names a level as part of "mp" or "mf"
    expectNoComposition("ss");
    expectNoComposition("pfz");    // the forzato may not follow the level the passage settles to
    expectNoComposition("sforzando");
    expectNoComposition("abc");
}

TEST(DynamicComposition, ConvertsLevelsToDynamics)
{
    EXPECT_EQ(dynamicFromLevel(Level::None), dynamics::Dynamic::None);
    EXPECT_EQ(dynamicFromLevel(Level::Other), dynamics::Dynamic::Other);
    EXPECT_EQ(dynamicFromLevel(Level::pppppp), dynamics::Dynamic::pppppp);
    EXPECT_EQ(dynamicFromLevel(Level::mf), dynamics::Dynamic::mf);
    EXPECT_EQ(dynamicFromLevel(Level::ffffff), dynamics::Dynamic::ffffff);
    EXPECT_EQ(dynamicFromLevel(Level::n), dynamics::Dynamic::n);
}

TEST(DynamicRunClassification, PopulatesCompositionOnClassifiedMarks)
{
    const auto sfzp = classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)sfzp");
    ASSERT_TRUE(sfzp);
    EXPECT_EQ(sfzp->composition.reinforcement, Reinforcement::Sforzando);
    EXPECT_EQ(sfzp->composition.level, Level::f);
    EXPECT_TRUE(sfzp->composition.forzato);
    EXPECT_EQ(sfzp->composition.subsequent, Level::p);

    // A word alias decomposes to the structure of the dynamic it names, not to its own letters.
    const auto sforzando = classifyTestDynamic("^fontid(1)^size(12)^nfx(0)sforzando");
    ASSERT_TRUE(sforzando);
    EXPECT_EQ(sforzando->dynamic, dynamics::Dynamic::sf);
    EXPECT_EQ(sforzando->composition.reinforcement, Reinforcement::Sforzando);
    EXPECT_EQ(sforzando->composition.level, Level::f);
    EXPECT_FALSE(sforzando->composition.forzato);

    // A marking outside the Dynamic vocabulary still reports its structure.
    const auto unnamed = classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)sffffffz");
    ASSERT_TRUE(unnamed);
    EXPECT_EQ(unnamed->dynamic, dynamics::Dynamic::Other);
    EXPECT_EQ(unnamed->composition.reinforcement, Reinforcement::Sforzando);
    EXPECT_EQ(unnamed->composition.level, Level::ffffff);
    EXPECT_TRUE(unnamed->composition.forzato);
}

TEST(DynamicRunClassification, RequiresTheDynamicsCategoryForTypedLetters)
{
    // Every letter spelling is held to the same rule, whatever its length.
    for (const std::string letters : {"f", "ff", "p", "pppppp", "mf", "sfz", "n", "fffffff"}) {
        const std::string text = "^fontid(1)^size(12)^nfx(0)" + letters;
        EXPECT_FALSE(classifyTestDynamic(text)) << letters;
        EXPECT_TRUE(classifyUnderDynamics(text)) << letters;
    }
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)piano"));
}

TEST(DynamicRunClassification, AcceptsWrittenOutTermsWithoutTheDynamicsCategory)
{
    for (const std::string term : {"forte", "Forte", "fortissimo", "sforzando", "niente", "rinf."}) {
        EXPECT_TRUE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)" + term)) << term;
    }
}

TEST(DynamicRunClassification, AcceptsTypedCapitalsOnlyUnderDynamics)
{
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)F")->dynamic, dynamics::Dynamic::f);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)MF")->dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)Sfz")->dynamic, dynamics::Dynamic::sfz);
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)F"));
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)MF"));
}

TEST(DynamicRunClassification, RejectsTypedLettersThatSpellNoDynamic)
{
    EXPECT_FALSE(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)s"));
    EXPECT_FALSE(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)z"));
    EXPECT_FALSE(classifyUnderDynamics("^fontid(1)^size(12)^nfx(0)m"));
}

TEST(DynamicRunClassification, RejectsTypedTextInEnclosedOrGroupAssignedMarkings)
{
    const dynamics::RunContext enclosed{.filedUnderDynamics = true, .enclosed = true};
    const dynamics::RunContext groupAssigned{.filedUnderDynamics = true, .groupAssigned = true};
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)f", enclosed));
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)forte", enclosed));
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)mf", groupAssigned));
    EXPECT_FALSE(classifyTestDynamic("^fontid(1)^size(12)^nfx(0)forte", groupAssigned));

    // Glyphs are a dynamic on their own, whatever the marking around them.
    EXPECT_EQ(classifyTestDynamic("^fontid(2)^size(24)^nfx(0)F", enclosed)->dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(classifyTestDynamic("^fontid(2)^size(24)^nfx(0)f", groupAssigned)->dynamic, dynamics::Dynamic::f);
}

TEST(DynamicRunClassification, RejectsUnmappedCharactersOfASymbolFont)
{
    // A character of a symbol font is a glyph index, not the letter that shares its code point.
    EXPECT_FALSE(classifyUnderDynamics("^fontid(3)^size(24)^nfx(0)F"));
    EXPECT_FALSE(classifyUnderDynamics("^fontid(3)^size(24)^nfx(0)f"));
    EXPECT_FALSE(classifyUnderDynamics("^fontid(3)^size(24)^nfx(0)forte"));
}
