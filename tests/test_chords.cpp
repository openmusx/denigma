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
#include "gtest/gtest.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/musx_reader.h"
#include "denigma/classify/chords.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "input/input.h"

using namespace musx::dom;

namespace {

struct FontContext
{
    DocumentPtr document;
    std::shared_ptr<FontInfo> font;
};

// Chord suffixes are classified relative to their font size: a vertical offset of at least half the
// em is a stacked line, and anything smaller is a glyph nudge within one line.
constexpr int SUFFIX_FONT_SIZE = 12;
constexpr Evpu STACKED_OFFSET = Evpu(SUFFIX_FONT_SIZE * musx::dom::EVPU_PER_POINT);
constexpr Evpu NUDGE_OFFSET = Evpu(SUFFIX_FONT_SIZE * musx::dom::EVPU_PER_POINT / 4.0);

FontContext makeFontContext(const std::string& fontName, uint32_t charsetVal = 0)
{
    std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
    <fontName cmper="1">
      <charsetBank>Mac</charsetBank>
      <charsetVal>)xml";
    xml += std::to_string(charsetVal);
    xml += R"xml(</charsetVal>
      <pitch>0</pitch>
      <family>0</family>
      <name>)xml";
    xml += fontName;
    xml += R"xml(</name>
    </fontName>
  </others>
</finale>)xml";

    std::vector<char> buffer(xml.begin(), xml.end());
    const auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    auto font = std::make_shared<FontInfo>(document);
    font->fontId = 1;
    font->fontSize = SUFFIX_FONT_SIZE;
    return {document, font};
}

MusxInstanceList<others::ChordSuffixElement> makeSuffix(const FontContext& context, char32_t symbol)
{
    MusxInstanceList<others::ChordSuffixElement> suffix(context.document, SCORE_PARTID);
    auto element = std::make_shared<others::ChordSuffixElement>(context.document, SCORE_PARTID, CommonClassBase::ShareMode::All, Cmper(1), Inci(0));
    element->font = context.font;
    element->symbol = symbol;
    suffix.push_back(element);
    return suffix;
}

void appendSuffixElement(
    MusxInstanceList<others::ChordSuffixElement>& suffix, const FontContext& context, char32_t symbol, Inci index, Evpu verticalOffset = 0)
{
    auto element = std::make_shared<others::ChordSuffixElement>(context.document, SCORE_PARTID, CommonClassBase::ShareMode::All, Cmper(1), index);
    element->font = context.font;
    element->symbol = symbol;
    element->ydisp = verticalOffset;
    suffix.push_back(element);
}

DocumentPtr loadChordsFixture()
{
    const auto inputPath = std::filesystem::path("inputs") / "chords.musx";
    denigma::DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = inputPath;
    const auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(inputPath, denigmaContext);
    return denigma::createMusxDocument<denigma::MusxReader>(inputData, denigmaContext);
}

std::vector<denigma::classify::ChordSuffixClassification> classifyFixtureSuffixes(const DocumentPtr& document)
{
    std::vector<denigma::classify::ChordSuffixClassification> classifications;
    const auto assignments = document->getDetails()->getArray<details::ChordAssign>(SCORE_PARTID);
    for (const auto& assignment : assignments) {
        if (assignment->showSuffix && assignment->suffixId != 0) {
            classifications.emplace_back(denigma::classify::classifyChordSuffix(assignment->getChordSuffix()));
        }
    }
    return classifications;
}

} // namespace

TEST(ChordSuffixClassifier, ConvertsSmuflSymbolsToUnicodeText)
{
    const auto context = makeFontContext("Finale Maestro");
    const auto classification = denigma::classify::classifyChordSuffix(makeSuffix(context, 0xE871));

    EXPECT_EQ(classification.calcText(), musx::util::EnigmaString::fromU8(u8"ø"));
    EXPECT_FALSE(classification.hasUnrecognizedGlyphs);
}

TEST(ChordSuffixClassifier, ClassifiesAnAbsentSuffixAsMajor)
{
    const auto classification = denigma::classify::classifyChordSuffix();

    EXPECT_TRUE(classification.strings.empty());
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::Major);
}

TEST(ChordSuffixClassifier, TreatsCompoundPlusSuffixesAsMajorAddChords)
{
    const auto context = makeFontContext("Times New Roman");
    const auto classify = [&context](std::u32string_view text) {
        auto suffix = makeSuffix(context, text.front());
        for (size_t index = 1; index < text.size(); ++index) {
            appendSuffixElement(suffix, context, text[index], static_cast<Inci>(index));
        }
        return denigma::classify::classifyChordSuffix(suffix);
    };

    const auto majorSixth = classify(U"+6");
    ASSERT_TRUE(majorSixth.quality);
    EXPECT_EQ(*majorSixth.quality, denigma::classify::chord::Quality::MajorSixth);
    EXPECT_TRUE(majorSixth.degrees.empty());

    const auto majorAddTwo = classify(U"+2");
    ASSERT_TRUE(majorAddTwo.quality);
    EXPECT_EQ(*majorAddTwo.quality, denigma::classify::chord::Quality::Major);
    ASSERT_EQ(majorAddTwo.degrees.size(), 1);
    EXPECT_EQ(majorAddTwo.degrees.front().value, 2);
    EXPECT_EQ(majorAddTwo.degrees.front().type, denigma::classify::chord::Degree::Type::Add);
}

TEST(ChordSuffixClassifier, ConvertsStandardSymbolFontCharacters)
{
    const auto context = makeFontContext("Symbol", others::FontDefinition::SYMBOL_CHARSET_MAC);
    const auto classification = denigma::classify::classifyChordSuffix(makeSuffix(context, 0xAF));

    EXPECT_EQ(classification.calcText(), musx::util::EnigmaString::fromU8(u8"\u2193"));
    EXPECT_FALSE(classification.hasUnrecognizedGlyphs);
}

TEST(ChordSuffixClassifier, FlagsUnmappedSymbolFontCharacters)
{
    const auto context = makeFontContext("Wingdings", others::FontDefinition::SYMBOL_CHARSET_MAC);
    const auto classification = denigma::classify::classifyChordSuffix(makeSuffix(context, 0xE2));

    // The glyph code is kept, since nothing says which character it draws.
    EXPECT_EQ(classification.calcText(), musx::util::EnigmaString::fromU8(u8"\u00E2"));
    EXPECT_TRUE(classification.hasUnrecognizedGlyphs);
}

TEST(ChordSuffixClassifier, SplitsTheSuffixWhereItsFontChanges)
{
    // An ison letter in a text font followed by an arrow in a symbol font, as hymn collections write it.
    const std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
    <fontName cmper="1"><charsetBank>Mac</charsetBank><charsetVal>0</charsetVal><name>Arial</name></fontName>
    <fontName cmper="2"><charsetBank>Mac</charsetBank><charsetVal>4095</charsetVal><name>Wingdings</name></fontName>
    <fontName cmper="3"><charsetBank>Mac</charsetBank><charsetVal>4095</charsetVal><name>Symbol</name></fontName>
  </others>
</finale>)xml";
    std::vector<char> buffer(xml.begin(), xml.end());
    const auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    const auto makeFont = [&document](Cmper fontId) {
        auto font = std::make_shared<FontInfo>(document);
        font->fontId = fontId;
        font->fontSize = SUFFIX_FONT_SIZE;
        return font;
    };
    const FontContext arial{document, makeFont(1)};
    const FontContext secondArial{document, makeFont(1)};
    const FontContext wingdings{document, makeFont(2)};
    const FontContext symbol{document, makeFont(3)};

    auto suffix = makeSuffix(arial, U'D');
    appendSuffixElement(suffix, secondArial, U'x', 1);
    appendSuffixElement(suffix, symbol, 0xAF, 2);
    appendSuffixElement(suffix, wingdings, 0xE2, 3);
    const auto classification = denigma::classify::classifyChordSuffix(suffix);

    // Separate font records with the same font share a run, and the Symbol arrow, which is Unicode
    // text once mapped, joins the run before it.
    ASSERT_EQ(classification.fontRuns.size(), 2);
    EXPECT_EQ(classification.fontRuns[0].text, "Dx\xE2\x86\x93");
    ASSERT_TRUE(classification.fontRuns[0].font);
    EXPECT_EQ(classification.fontRuns[0].font->getName(), "Arial");
    EXPECT_EQ(classification.fontRuns[1].text, musx::util::EnigmaString::fromU8(u8"\u00E2"));
    ASSERT_TRUE(classification.fontRuns[1].font);
    EXPECT_EQ(classification.fontRuns[1].font->getName(), "Wingdings");
    EXPECT_EQ(classification.fontRuns[0].text + classification.fontRuns[1].text, classification.calcText());
}

TEST(ChordSuffixClassifier, LeavesAFontNamedSymbolWithATextCharsetAlone)
{
    const auto context = makeFontContext("Symbol");
    const auto classification = denigma::classify::classifyChordSuffix(makeSuffix(context, 0xAF));

    EXPECT_EQ(classification.calcText(), musx::util::EnigmaString::fromU8(u8"\u00AF"));
    EXPECT_FALSE(classification.hasUnrecognizedGlyphs);
}

TEST(ChordSuffixClassifier, KeepsBarePlusAsAugmented)
{
    const auto context = makeFontContext("Times New Roman");
    const auto classification = denigma::classify::classifyChordSuffix(makeSuffix(context, U'+'));

    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::Augmented);
    EXPECT_TRUE(classification.degrees.empty());
}

TEST(ChordSuffixClassifier, ConvertsLegacyFinaleChordSymbols)
{
    const auto context = makeFontContext("Maestro");
    const auto classification = denigma::classify::classifyChordSuffix(makeSuffix(context, 111));

    EXPECT_EQ(classification.calcText(), musx::util::EnigmaString::fromU8(u8"°"));
    EXPECT_FALSE(classification.hasUnrecognizedGlyphs);
}

TEST(ChordSuffixClassifier, SeparatesStackedSuffixStrings)
{
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'm');
    auto stacked = std::make_shared<others::ChordSuffixElement>(context.document, SCORE_PARTID, CommonClassBase::ShareMode::All, Cmper(1), Inci(1));
    stacked->font = context.font;
    stacked->symbol = 9;
    stacked->isNumber = true;
    stacked->ydisp = STACKED_OFFSET;
    suffix.push_back(stacked);
    auto trailing = std::make_shared<others::ChordSuffixElement>(context.document, SCORE_PARTID, CommonClassBase::ShareMode::All, Cmper(1), Inci(2));
    trailing->font = context.font;
    trailing->symbol = U'7';
    suffix.push_back(trailing);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_EQ(classification.strings.size(), 3);
    EXPECT_EQ(classification.strings[0].text, "m");
    EXPECT_EQ(classification.strings[0].position, denigma::classify::chord::SuffixString::Position::Inline);
    EXPECT_EQ(classification.strings[1].text, "9");
    EXPECT_EQ(classification.strings[1].position, denigma::classify::chord::SuffixString::Position::Above);
    EXPECT_EQ(classification.strings[2].text, "7");
    EXPECT_EQ(classification.strings[2].position, denigma::classify::chord::SuffixString::Position::Inline);
    EXPECT_EQ(classification.calcText(), "m97");
}

TEST(ChordSuffixClassifier, IdentifiesOuterParentheses)
{
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'(');
    appendSuffixElement(suffix, context, U'm', 1);
    appendSuffixElement(suffix, context, U'7', 2);
    appendSuffixElement(suffix, context, U')', 3);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    EXPECT_EQ(classification.calcText(), "(m7)");
    EXPECT_TRUE(classification.hasOuterParentheses);
}

TEST(ChordSuffixClassifier, DoesNotTreatInternalParenthesesAsOuter)
{
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'm');
    appendSuffixElement(suffix, context, U'(', 1);
    appendSuffixElement(suffix, context, U'7', 2);
    appendSuffixElement(suffix, context, U')', 3);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    EXPECT_EQ(classification.calcText(), "m(7)");
    EXPECT_FALSE(classification.hasOuterParentheses);
}

TEST(ChordSuffixClassifier, ParenthesizesDegreesOnlyWhenTheSuffixHasDegrees)
{
    const auto context = makeFontContext("Times New Roman");
    auto majorMinor = makeSuffix(context, U'm');
    appendSuffixElement(majorMinor, context, U'(', 1);
    appendSuffixElement(majorMinor, context, U'M', 2);
    appendSuffixElement(majorMinor, context, U'7', 3);
    appendSuffixElement(majorMinor, context, U')', 4);

    const auto withoutDegrees = denigma::classify::classifyChordSuffix(majorMinor);
    ASSERT_TRUE(withoutDegrees.quality);
    EXPECT_EQ(*withoutDegrees.quality, denigma::classify::chord::Quality::MajorMinor);
    EXPECT_TRUE(withoutDegrees.degrees.empty());
    EXPECT_FALSE(withoutDegrees.parenthesizeDegrees);

    auto halfDiminished = makeSuffix(context, U'm');
    appendSuffixElement(halfDiminished, context, U'7', 1);
    appendSuffixElement(halfDiminished, context, U'(', 2);
    appendSuffixElement(halfDiminished, context, U'b', 3);
    appendSuffixElement(halfDiminished, context, U'5', 4);
    appendSuffixElement(halfDiminished, context, U')', 5);

    const auto withDegrees = denigma::classify::classifyChordSuffix(halfDiminished);
    ASSERT_EQ(withDegrees.degrees.size(), 1);
    EXPECT_TRUE(withDegrees.parenthesizeDegrees);
}

TEST(ChordSuffixClassifier, ParenthesizesDegreesWhenTheParenthesesEncloseTheWholeSuffix)
{
    const auto context = makeFontContext("Times New Roman");
    const auto classifyDegreeGroup = [&context](Evpu addedDegreeOffset) {
        auto suffix = makeSuffix(context, U'(');
        Inci index = 1;
        for (const auto character : std::u32string_view(U"add9")) {
            appendSuffixElement(suffix, context, character, index++, addedDegreeOffset);
        }
        for (const auto character : std::u32string_view(U"omit3")) {
            appendSuffixElement(suffix, context, character, index++);
        }
        appendSuffixElement(suffix, context, U')', index);
        return denigma::classify::classifyChordSuffix(suffix);
    };

    const auto stacked = classifyDegreeGroup(STACKED_OFFSET);
    EXPECT_TRUE(stacked.hasOuterParentheses);
    ASSERT_EQ(stacked.degrees.size(), 2);
    EXPECT_TRUE(stacked.parenthesizeDegrees);
    EXPECT_TRUE(stacked.stackDegrees);

    // Finale nudges glyphs off the baseline within one line of a suffix, which is not stacking.
    const auto nudged = classifyDegreeGroup(NUDGE_OFFSET);
    ASSERT_EQ(nudged.degrees.size(), 2);
    EXPECT_TRUE(nudged.parenthesizeDegrees);
    EXPECT_FALSE(nudged.stackDegrees);
}

TEST(ChordSuffixClassifier, RetainsTheSeventhInSeventhSuspensions)
{
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'7');
    appendSuffixElement(suffix, context, U's', 1);
    appendSuffixElement(suffix, context, U'u', 2);
    appendSuffixElement(suffix, context, U's', 3);
    appendSuffixElement(suffix, context, U'4', 4);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::SuspendedFourth);
    ASSERT_EQ(classification.degrees.size(), 1);
    EXPECT_EQ(classification.degrees.front().value, 7);
    EXPECT_EQ(classification.degrees.front().type, denigma::classify::chord::Degree::Type::Add);
    EXPECT_TRUE(classification.degrees.front().impliedByText);
}

TEST(ChordSuffixClassifier, TreatsPlainSuspensionResolutionsAsDisplayOnly)
{
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U's');
    appendSuffixElement(suffix, context, U'u', 1);
    appendSuffixElement(suffix, context, U's', 2);
    appendSuffixElement(suffix, context, U'2', 3);
    appendSuffixElement(suffix, context, U'-', 4);
    appendSuffixElement(suffix, context, U'3', 5);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::SuspendedSecond);
    EXPECT_TRUE(classification.degrees.empty());
}

TEST(ChordSuffixClassifier, SplitsAdjacentDegreesThatNormalizationRunsTogether)
{
    // Normalization strips the parentheses, so "7♭9(13)" arrives as "b913". Consuming the digits greedily
    // would yield a single degree numbered 913, which drops both degrees on export.
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'7');
    appendSuffixElement(suffix, context, U'♭', 1);
    appendSuffixElement(suffix, context, U'9', 2);
    appendSuffixElement(suffix, context, U'(', 3);
    appendSuffixElement(suffix, context, U'1', 4);
    appendSuffixElement(suffix, context, U'3', 5);
    appendSuffixElement(suffix, context, U')', 6);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::Dominant);
    ASSERT_EQ(classification.degrees.size(), 2);
    EXPECT_EQ(classification.degrees[0].value, 9);
    EXPECT_EQ(classification.degrees[0].alteration, -1);
    // A dominant seventh has no ninth of its own, so its flat ninth is added rather than altered.
    EXPECT_EQ(classification.degrees[0].type, denigma::classify::chord::Degree::Type::Add);
    EXPECT_EQ(classification.degrees[1].value, 13);
    EXPECT_EQ(classification.degrees[1].alteration, 0);
    EXPECT_EQ(classification.degrees[1].type, denigma::classify::chord::Degree::Type::Add);
}

TEST(ChordSuffixClassifier, AltersOnlyDegreesTheQualityAlreadySounds)
{
    // A minor seventh sounds its own fifth, so "m7(♭5)" alters that fifth instead of adding a new one.
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'm');
    appendSuffixElement(suffix, context, U'7', 1);
    appendSuffixElement(suffix, context, U'(', 2);
    appendSuffixElement(suffix, context, U'♭', 3);
    appendSuffixElement(suffix, context, U'5', 4);
    appendSuffixElement(suffix, context, U')', 5);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::MinorSeventh);
    ASSERT_EQ(classification.degrees.size(), 1);
    EXPECT_EQ(classification.degrees.front().value, 5);
    EXPECT_EQ(classification.degrees.front().type, denigma::classify::chord::Degree::Type::Alter);
}

TEST(ChordSuffixClassifier, TreatsPlusSevenAsAnAugmentedSeventh)
{
    // The plus of "+7" raises the fifth of a seventh chord; it does not add a seventh to a major triad.
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'+');
    appendSuffixElement(suffix, context, U'7', 1);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::AugmentedSeventh);
    EXPECT_TRUE(classification.degrees.empty());
}

TEST(ChordSuffixClassifier, TreatsSixNineAsASixthChordWithAnAddedNinth)
{
    // Both degrees are spelled out in "69", so the ninth must not print a second time.
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'6');
    appendSuffixElement(suffix, context, U'9', 1);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::MajorSixth);
    ASSERT_EQ(classification.degrees.size(), 1);
    EXPECT_EQ(classification.degrees.front().value, 9);
    EXPECT_EQ(classification.degrees.front().type, denigma::classify::chord::Degree::Type::Add);
    EXPECT_TRUE(classification.degrees.front().impliedByText);
}

TEST(ChordSuffixClassifier, ConsumesADiminishedSeventhBeforeItsDegrees)
{
    // "°7(addmaj7)" is a diminished seventh with an added major seventh. Matching only the "°" would
    // leave the "7" to be read as a separate added degree.
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'°');
    appendSuffixElement(suffix, context, U'7', 1);
    appendSuffixElement(suffix, context, U'(', 2);
    appendSuffixElement(suffix, context, U'a', 3);
    appendSuffixElement(suffix, context, U'd', 4);
    appendSuffixElement(suffix, context, U'd', 5);
    appendSuffixElement(suffix, context, U'm', 6);
    appendSuffixElement(suffix, context, U'a', 7);
    appendSuffixElement(suffix, context, U'j', 8);
    appendSuffixElement(suffix, context, U'7', 9);
    appendSuffixElement(suffix, context, U')', 10);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::DiminishedSeventh);
    ASSERT_EQ(classification.degrees.size(), 1);
    EXPECT_EQ(classification.degrees.front().value, 7);
    EXPECT_EQ(classification.degrees.front().alteration, 1);
    EXPECT_EQ(classification.degrees.front().type, denigma::classify::chord::Degree::Type::Add);
}

TEST(ChordSuffixClassifier, KeepsAMajorSixthOutOfTheDegreeList)
{
    // "maj6" normalizes to "M6", which must stay a major sixth chord rather than a raised sixth degree.
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'm');
    appendSuffixElement(suffix, context, U'a', 1);
    appendSuffixElement(suffix, context, U'j', 2);
    appendSuffixElement(suffix, context, U'6', 3);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::MajorSixth);
    EXPECT_TRUE(classification.degrees.empty());
}

TEST(ChordSuffixClassifier, QualifiesAnExtendedChordWithAnAddedDegree)
{
    // "maj9(13)" is a major ninth with an added thirteenth, not a major triad.
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'm');
    appendSuffixElement(suffix, context, U'a', 1);
    appendSuffixElement(suffix, context, U'j', 2);
    appendSuffixElement(suffix, context, U'9', 3);
    appendSuffixElement(suffix, context, U'(', 4);
    appendSuffixElement(suffix, context, U'1', 5);
    appendSuffixElement(suffix, context, U'3', 6);
    appendSuffixElement(suffix, context, U')', 7);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::MajorNinth);
    ASSERT_EQ(classification.degrees.size(), 1);
    EXPECT_EQ(classification.degrees.front().value, 13);
    EXPECT_EQ(classification.degrees.front().alteration, 0);
    EXPECT_EQ(classification.degrees.front().type, denigma::classify::chord::Degree::Type::Add);
}

TEST(ChordSuffixClassifier, ReadsAParenthesizedMajorSeventhAsARaisedDegree)
{
    // "m9(maj7)" is a minor ninth whose implied minor seventh is raised, not an added degree.
    const auto context = makeFontContext("Times New Roman");
    auto suffix = makeSuffix(context, U'm');
    appendSuffixElement(suffix, context, U'9', 1);
    appendSuffixElement(suffix, context, U'(', 2);
    appendSuffixElement(suffix, context, U'm', 3);
    appendSuffixElement(suffix, context, U'a', 4);
    appendSuffixElement(suffix, context, U'j', 5);
    appendSuffixElement(suffix, context, U'7', 6);
    appendSuffixElement(suffix, context, U')', 7);

    const auto classification = denigma::classify::classifyChordSuffix(suffix);
    ASSERT_TRUE(classification.quality);
    EXPECT_EQ(*classification.quality, denigma::classify::chord::Quality::MinorNinth);
    ASSERT_EQ(classification.degrees.size(), 1);
    EXPECT_EQ(classification.degrees.front().value, 7);
    EXPECT_EQ(classification.degrees.front().alteration, 1);
    EXPECT_EQ(classification.degrees.front().type, denigma::classify::chord::Degree::Type::Alter);
}

TEST(ChordSuffixClassifierFixture, ReconstructsEveryDisplayedSuffix)
{
    const auto document = loadChordsFixture();
    ASSERT_TRUE(document);

    size_t textOnlyCount = 0;
    size_t classifiedCount = 0;
    for (const auto& assignment : document->getDetails()->getArray<details::ChordAssign>(SCORE_PARTID)) {
        if (!assignment->showSuffix || assignment->suffixId == 0) {
            continue;
        }
        const auto classification = denigma::classify::classifyChordSuffix(assignment->getChordSuffix());
        classifiedCount++;
        EXPECT_FALSE(classification.calcText().empty());
        EXPECT_FALSE(classification.hasUnrecognizedGlyphs) << classification.calcText();
        // A chord that hides its root uses its suffix as plain text, such as "Un.", which names no quality.
        if (assignment->showRoot) {
            EXPECT_TRUE(classification.quality) << classification.calcText();
        } else {
            textOnlyCount++;
            EXPECT_EQ(classification.calcText(), "Un.");
            EXPECT_FALSE(classification.quality);
        }
    }
    EXPECT_GT(classifiedCount, 0u);
    EXPECT_EQ(textOnlyCount, 1u);
}

TEST(ChordSuffixClassifierFixture, RetainsInternalParenthesesAndStackedStrings)
{
    const auto document = loadChordsFixture();
    ASSERT_TRUE(document);

    const auto classifications = classifyFixtureSuffixes(document);
    const auto majorMinor = std::find_if(classifications.begin(), classifications.end(), [](const auto& classification) {
        const auto text = classification.calcText();
        return text.starts_with("m(") && text.ends_with(')');
    });
    ASSERT_NE(majorMinor, classifications.end());
    EXPECT_FALSE(majorMinor->hasOuterParentheses);

    const auto stacked = std::find_if(classifications.begin(), classifications.end(), [](const auto& classification) {
        return std::any_of(classification.strings.begin(), classification.strings.end(),
            [](const auto& string) { return string.position != denigma::classify::chord::SuffixString::Position::Inline; });
    });
    ASSERT_NE(stacked, classifications.end());
    EXPECT_GT(stacked->strings.size(), 1);
    EXPECT_TRUE(stacked->stackDegrees) << stacked->calcText();
}

TEST(ChordAssignmentClassifierFixture, ClassifiesEveryAssignmentInMeasureOrder)
{
    const auto document = loadChordsFixture();
    ASSERT_TRUE(document);

    // Measure 1 of chords.musx carries two chords: C on the downbeat and Cm at the half note.
    const auto measure = document->getOthers()->get<others::Measure>(SCORE_PARTID, 1);
    ASSERT_TRUE(measure);
    const StaffCmper staffId = 1;
    const auto assignments = document->getDetails()->getArray<details::ChordAssign>(SCORE_PARTID, staffId, measure->getCmper());
    ASSERT_EQ(assignments.size(), 2u);
    const auto keySignature = measure->createKeySignature(staffId);
    ASSERT_TRUE(keySignature);

    const auto classified = denigma::classify::classifyChordAssignments(assignments, keySignature, KeySignature::KeyContext::Written);
    ASSERT_EQ(classified.size(), assignments.size());
    for (size_t x = 0; x < classified.size(); x++) {
        EXPECT_EQ(classified[x].assignment, assignments[x]);
        EXPECT_EQ(classified[x].position, musx::util::Fraction::fromEdu(assignments[x]->horzEdu));
        EXPECT_EQ(classified[x].classification.root.noteName, music_theory::NoteName::C);
    }
    EXPECT_EQ(classified[0].position, musx::util::Fraction(0));
    EXPECT_EQ(classified[0].classification.suffix.quality, denigma::classify::chord::Quality::Major);
    EXPECT_EQ(classified[1].position, musx::util::Fraction(1, 2));
    EXPECT_EQ(classified[1].classification.suffix.quality, denigma::classify::chord::Quality::Minor);

    EXPECT_THROW(denigma::classify::classifyChordAssignments(assignments, nullptr, KeySignature::KeyContext::Written), std::invalid_argument);
}

namespace {

std::vector<denigma::classify::ChordAssignmentClassification> classifyFixtureMeasure(const DocumentPtr& document, MeasCmper measureId)
{
    const auto measure = document->getOthers()->get<others::Measure>(SCORE_PARTID, measureId);
    EXPECT_TRUE(measure);
    if (!measure) {
        return {};
    }
    const StaffCmper staffId = 1;
    const auto assignments = document->getDetails()->getArray<details::ChordAssign>(SCORE_PARTID, staffId, measureId);
    const auto keySignature = measure->createKeySignature(staffId);
    EXPECT_TRUE(keySignature);
    if (!keySignature) {
        return {};
    }
    return denigma::classify::classifyChordAssignments(assignments, keySignature, KeySignature::KeyContext::Written);
}

const musx::util::FretboardDisplayData* findDiagram(const std::vector<denigma::classify::ChordAssignmentClassification>& classified)
{
    for (const auto& item : classified) {
        if (item.classification.fretboard) {
            if (const auto* diagram = std::get_if<musx::util::FretboardDisplayData>(&*item.classification.fretboard)) {
                return diagram;
            }
        }
    }
    return nullptr;
}

} // namespace

TEST(ChordAssignmentClassifierFixture, ClassifiesStructuredFretboardsAsFinaleStoresThem)
{
    const auto document = loadChordsFixture();
    ASSERT_TRUE(document);

    const auto classified = classifyFixtureMeasure(document, 15);
    const auto* diagram = findDiagram(classified);
    ASSERT_TRUE(diagram);
    EXPECT_EQ(diagram->stringCount, 6);
    EXPECT_EQ(diagram->fretCount, 4);
    EXPECT_EQ(diagram->fretboardNumber, 4);
    EXPECT_TRUE(diagram->showFretboardNumber);
    EXPECT_EQ(diagram->fretNumberText, std::optional<std::string>("fr."));
    ASSERT_EQ(diagram->cells.size(), size_t(6));
    // Cells keep Finale's source order rather than string order.
    EXPECT_EQ(diagram->cells[0].string, 3);
    EXPECT_EQ(diagram->cells[0].fret, 5);
    EXPECT_EQ(diagram->cells[0].shape, details::FretboardDiagram::Shape::Closed);
    ASSERT_EQ(diagram->barres.size(), size_t(1));
    EXPECT_EQ(diagram->barres[0].fret, 4);
    EXPECT_EQ(diagram->barres[0].startString, 1);
    EXPECT_EQ(diagram->barres[0].endString, 6);
}

TEST(ChordAssignmentClassifierFixture, KeepsTheBarreFretWhenAnEndpointStringIsStoppedHigher)
{
    const auto document = loadChordsFixture();
    ASSERT_TRUE(document);

    const auto classified = classifyFixtureMeasure(document, 24);
    const auto* diagram = findDiagram(classified);
    ASSERT_TRUE(diagram);
    ASSERT_EQ(diagram->barres.size(), size_t(1));
    EXPECT_EQ(diagram->barres[0].fret, 8);
    EXPECT_EQ(diagram->barres[0].startString, 1);
    EXPECT_EQ(diagram->barres[0].endString, 6);
    const auto stringOne = std::find_if(diagram->cells.begin(), diagram->cells.end(), [](const auto& cell) { return cell.string == 1; });
    ASSERT_NE(stringOne, diagram->cells.end());
    EXPECT_EQ(stringOne->fret, 10);
}

TEST(ChordAssignmentClassifierFixture, LeavesChordsWithoutFretboardsEmpty)
{
    const auto document = loadChordsFixture();
    ASSERT_TRUE(document);

    const auto classified = classifyFixtureMeasure(document, 1);
    ASSERT_FALSE(classified.empty());
    for (const auto& item : classified) {
        EXPECT_FALSE(item.classification.fretboard);
    }
}
