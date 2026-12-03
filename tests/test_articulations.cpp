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
#include <filesystem>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "core/musx_reader.h"
#include "denigma/classify/articulations.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "input/input.h"
#include "musx/musx.h"
#include "test_utils.h"

using namespace denigma::classify;
using namespace musx::dom;

namespace {

struct FontContext
{
    DocumentPtr document;
    MusxInstance<FontInfo> fontInfo;
};

static FontContext makeFontContext(const std::string& fontName = "Maestro", int charsetVal = 4095)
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
    auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    auto fontInfo = std::make_shared<FontInfo>(document);
    fontInfo->fontId = 1;
    fontInfo->fontSize = 24;
    return {document, fontInfo};
}

static void expectNoteSlide(const musx::dom::MusxInstance<FontInfo>& fontInfo, char32_t symbol, articulation::NoteSlide::Type expectedType,
    bool expectedIntoNote, const std::optional<std::string>& expectedGlyphName)
{
    const auto classification = classifyArticulationSymbol(fontInfo, symbol);
    const auto* slide = classification.as<articulation::NoteSlide>();
    ASSERT_NE(slide, nullptr);
    EXPECT_EQ(slide->type, expectedType);
    EXPECT_EQ(slide->isIntoNote(), expectedIntoNote);
    // A glyph alone names no entry, so it names no note either.
    EXPECT_FALSE(slide->note);
    EXPECT_EQ(classification.glyphName, expectedGlyphName);
}

static void expectSingleTechniqueMark(const musx::dom::MusxInstance<FontInfo>& fontInfo, char32_t symbol,
    articulation::TechniqueMark::Type expectedType, const std::optional<std::string>& expectedGlyphName)
{
    const auto classification = classifyArticulationSymbol(fontInfo, symbol);
    const auto* technique = classification.as<articulation::TechniqueMark>();
    ASSERT_NE(technique, nullptr);
    EXPECT_EQ(technique->type, expectedType);
    EXPECT_EQ(classification.glyphName, expectedGlyphName);
}

static void expectHarmonMute(const musx::dom::MusxInstance<FontInfo>& fontInfo, char32_t symbol,
    articulation::HarmonMute::Qualifier expectedQualifier, const std::string& expectedGlyphName)
{
    const auto classification = classifyArticulationSymbol(fontInfo, symbol);
    const auto* harmonMute = classification.as<articulation::HarmonMute>();
    ASSERT_NE(harmonMute, nullptr);
    EXPECT_EQ(harmonMute->qualifier, expectedQualifier);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), expectedGlyphName);
}

static void expectPluckedDamp(const musx::dom::MusxInstance<FontInfo>& fontInfo, char32_t symbol, articulation::PluckedDamp::Type expectedType,
    const std::string& expectedGlyphName)
{
    const auto classification = classifyArticulationSymbol(fontInfo, symbol);
    const auto* pluckedDamp = classification.as<articulation::PluckedDamp>();
    ASSERT_NE(pluckedDamp, nullptr);
    EXPECT_EQ(pluckedDamp->type, expectedType);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), expectedGlyphName);
}

static void expectStringMute(const musx::dom::MusxInstance<FontInfo>& fontInfo, char32_t symbol, articulation::StringMute::Type expectedType,
    const std::string& expectedGlyphName)
{
    const auto classification = classifyArticulationSymbol(fontInfo, symbol);
    const auto* stringMute = classification.as<articulation::StringMute>();
    ASSERT_NE(stringMute, nullptr);
    EXPECT_EQ(stringMute->type, expectedType);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), expectedGlyphName);
}

} // namespace

TEST(ArticulationClassification, ClassifiesUnicodeArticulationMarks)
{
    const auto fontContext = makeFontContext("Times New Roman", 0);
    const auto classification = classifyArticulationSymbol(fontContext.fontInfo, 0x1D17B);

    const auto* articulation = classification.as<articulation::ArticulationMarks>();
    ASSERT_NE(articulation, nullptr);
    ASSERT_EQ(articulation->marks.size(), 1u);
    EXPECT_EQ(articulation->marks.front().type, articulation::ArticulationMark::Type::Accent);
    EXPECT_FALSE(classification.glyphName);
    EXPECT_EQ(articulation->marks.front().glyphStyle.placement, GlyphStyle::Placement::Automatic);
}

TEST(ArticulationClassification, ClassifiesAccordionRegistrationGlyph)
{
    const auto context = makeFontContext("Bravura", 4095);
    const auto result = classifyArticulationSymbol(context.fontInfo, U'\uE8A1');

    const auto* accordion = result.as<articulation::AccordionRegistration>();
    ASSERT_NE(accordion, nullptr);
    ASSERT_EQ(accordion->glyphNames.size(), 1u);
    EXPECT_EQ(accordion->glyphNames.front(), "accdnRH3RanksClarinet");
    EXPECT_EQ(accordion->hand, articulation::AccordionRegistration::Hand::Right);
    EXPECT_EQ(accordion->rankCount, articulation::AccordionRegistration::RankCount::Three);
    EXPECT_EQ(accordion->instrumentType, articulation::AccordionRegistration::InstrumentType::Clarinet);
    ASSERT_EQ(accordion->dots.size(), 1u);
    EXPECT_EQ(accordion->dots.front().position, articulation::AccordionRegistration::DotPosition::Middle);
    ASSERT_TRUE(result.glyphName.has_value());
    EXPECT_EQ(*result.glyphName, "accdnRH3RanksClarinet");
}

TEST(ArticulationClassification, ClassifiesLegacyGlyphArticulationMarks)
{
    const auto fontContext = makeFontContext();
    const auto classification = classifyArticulationSymbol(fontContext.fontInfo, 62);

    const auto* articulation = classification.as<articulation::ArticulationMarks>();
    ASSERT_NE(articulation, nullptr);
    ASSERT_EQ(articulation->marks.size(), 1u);
    EXPECT_EQ(articulation->marks.front().type, articulation::ArticulationMark::Type::Accent);
    ASSERT_TRUE(classification.glyphName);
    EXPECT_EQ(classification.glyphName.value(), "articAccentAbove");
    EXPECT_EQ(articulation->marks.front().glyphStyle.placement, GlyphStyle::Placement::Above);
}

TEST(ArticulationClassification, AssignsGlyphStyleToEachComboArticulationMark)
{
    const auto fontContext = makeFontContext();
    const auto classification = classifyArticulationSymbol(fontContext.fontInfo, 223);

    const auto* articulation = classification.as<articulation::ArticulationMarks>();
    ASSERT_NE(articulation, nullptr);
    ASSERT_EQ(articulation->marks.size(), 2u);
    EXPECT_EQ(articulation->marks[0].type, articulation::ArticulationMark::Type::Accent);
    EXPECT_EQ(articulation->marks[0].glyphStyle.placement, GlyphStyle::Placement::Below);
    EXPECT_EQ(articulation->marks[1].type, articulation::ArticulationMark::Type::Staccato);
    EXPECT_EQ(articulation->marks[1].glyphStyle.placement, GlyphStyle::Placement::Below);
}

TEST(ArticulationClassification, ClassifiesTechniqueGlyphs)
{
    const auto fontContext = makeFontContext("Finale Maestro");
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE632, articulation::TechniqueMark::Type::BuzzPizzicato, "pluckedBuzzPizzicato");
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE631, articulation::TechniqueMark::Type::SnapPizzicato, "pluckedSnapPizzicatoAbove");
    // A Finale optional glyph is recognized but reports no glyph name.
    expectSingleTechniqueMark(fontContext.fontInfo, 0xF432, articulation::TechniqueMark::Type::SnapPizzicato, std::nullopt);
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE636, articulation::TechniqueMark::Type::Fingernails, "pluckedWithFingernails");
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE5E1, articulation::TechniqueMark::Type::BrassFlip, "brassFlip");
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE5E6, articulation::TechniqueMark::Type::BrassHalfMuted, "brassMuteHalfClosed");
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE5E2, articulation::TechniqueMark::Type::BrassSmear, "brassSmear");
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE5E3, articulation::TechniqueMark::Type::BrassBend, "brassBend");
    expectSingleTechniqueMark(fontContext.fontInfo, 0xF767, articulation::TechniqueMark::Type::BrassLift, std::nullopt); // brassLiftSlight
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE624, articulation::TechniqueMark::Type::ThumbPosition, "stringsThumbPosition");
    expectSingleTechniqueMark(fontContext.fontInfo, 0xE625, articulation::TechniqueMark::Type::ThumbPosition, "stringsThumbPositionTurned");
}

TEST(ArticulationClassification, ClassifiesParenthesizedAccidentalGlyphs)
{
    using Accidental = articulation::ParenthesizedAccidental::Accidental;
    const auto expectAccidental = [](const MusxInstance<FontInfo>& fontInfo, char32_t symbol, Accidental expected) {
        const auto classification = classifyArticulationSymbol(fontInfo, symbol);
        const auto* accidental = classification.as<articulation::ParenthesizedAccidental>();
        ASSERT_NE(accidental, nullptr) << static_cast<std::uint32_t>(symbol);
        EXPECT_EQ(accidental->accidental, expected) << static_cast<std::uint32_t>(symbol);
        // A glyph alone names no entry, so it names no note either.
        EXPECT_FALSE(accidental->note) << static_cast<std::uint32_t>(symbol);
        // Each is a Finale optional glyph, recognized but with no standard SMuFL name.
        EXPECT_FALSE(classification.glyphName) << static_cast<std::uint32_t>(symbol);
    };
    // Legacy Maestro draws them at ASCII and Latin-1 code points.
    const auto legacy = makeFontContext("Maestro");
    expectAccidental(legacy.fontInfo, U'[', Accidental::Sharp);   // accidentalSharpParenthesesSmall
    expectAccidental(legacy.fontInfo, U'{', Accidental::Flat);    // accidentalFlatParenthesesSmall
    expectAccidental(legacy.fontInfo, U'\u00D2', Accidental::Natural); // accidentalNaturalParenthesesSmall
    expectAccidental(legacy.fontInfo, U'A', Accidental::Flat);    // accidentalFlatParens
    expectAccidental(legacy.fontInfo, U'N', Accidental::Natural); // accidentalNaturalParens
    // Finale Maestro draws all ten at its optional code points.
    const auto smufl = makeFontContext("Finale Maestro");
    expectAccidental(smufl.fontInfo, 0xF5D9, Accidental::DoubleFlat);  // accidentalDoubleFlatParens
    expectAccidental(smufl.fontInfo, 0xF5D5, Accidental::Flat);        // accidentalFlatParens
    expectAccidental(smufl.fontInfo, 0xF5D6, Accidental::Natural);     // accidentalNaturalParens
    expectAccidental(smufl.fontInfo, 0xF5D7, Accidental::Sharp);       // accidentalSharpParens
    expectAccidental(smufl.fontInfo, 0xF5D8, Accidental::DoubleSharp); // accidentalDoubleSharpParens
    expectAccidental(smufl.fontInfo, 0xF719, Accidental::DoubleFlat);  // accidentalDoubleFlatParenthesesSmall
    expectAccidental(smufl.fontInfo, 0xF718, Accidental::Flat);        // accidentalFlatParenthesesSmall
    expectAccidental(smufl.fontInfo, 0xF717, Accidental::Natural);     // accidentalNaturalParenthesesSmall
    expectAccidental(smufl.fontInfo, 0xF716, Accidental::Sharp);       // accidentalSharpParenthesesSmall
    expectAccidental(smufl.fontInfo, 0xF715, Accidental::DoubleSharp); // accidentalDoubleSharpParenthesesSmall
}

TEST(ArticulationClassification, ClassifiesHarmonMuteGlyphs)
{
    const auto fontContext = makeFontContext("Finale Maestro");
    expectHarmonMute(fontContext.fontInfo, 0xE5E8, articulation::HarmonMute::Qualifier::Closed, "brassHarmonMuteClosed");
    expectHarmonMute(fontContext.fontInfo, 0xE5E9, articulation::HarmonMute::Qualifier::HalfLeft, "brassHarmonMuteStemHalfLeft");
    expectHarmonMute(fontContext.fontInfo, 0xE5EA, articulation::HarmonMute::Qualifier::HalfRight, "brassHarmonMuteStemHalfRight");
    expectHarmonMute(fontContext.fontInfo, 0xE5EB, articulation::HarmonMute::Qualifier::Open, "brassHarmonMuteStemOpen");
}

TEST(ArticulationClassification, ClassifiesPluckedDampGlyphs)
{
    const auto fontContext = makeFontContext("Finale Maestro");
    expectPluckedDamp(fontContext.fontInfo, 0xE638, articulation::PluckedDamp::Type::Damp, "pluckedDamp");
    expectPluckedDamp(fontContext.fontInfo, 0xE639, articulation::PluckedDamp::Type::DampAll, "pluckedDampAll");
}

TEST(ArticulationClassification, ClassifiesStringMuteGlyphs)
{
    const auto fontContext = makeFontContext("Finale Maestro");
    expectStringMute(fontContext.fontInfo, 0xE616, articulation::StringMute::Type::On, "stringsMuteOn");
    expectStringMute(fontContext.fontInfo, 0xE617, articulation::StringMute::Type::Off, "stringsMuteOff");
}

TEST(ArticulationClassification, ClassifiesBrassArticulationGlyphs)
{
    const auto fontContext = makeFontContext("Finale Maestro");
    expectNoteSlide(fontContext.fontInfo, 0xE5D0, articulation::NoteSlide::Type::Scoop, true, "brassScoop");
    expectNoteSlide(fontContext.fontInfo, 0xE5D4, articulation::NoteSlide::Type::Doit, false, "brassDoitShort");
    expectNoteSlide(fontContext.fontInfo, 0xE5D7, articulation::NoteSlide::Type::Falloff, false, "brassFallLipShort");
    expectNoteSlide(fontContext.fontInfo, 0xE5E0, articulation::NoteSlide::Type::Plop, true, "brassPlop");
    expectNoteSlide(fontContext.fontInfo, 0xF768, articulation::NoteSlide::Type::Falloff, false, std::nullopt); // brassFallSlight
}

TEST(ArticulationClassification, ClassifiesFermatasBreathMarksAndArpeggios)
{
    const auto fontContext = makeFontContext();
    const auto fermataClassification = classifyArticulationSymbol(fontContext.fontInfo, 85);
    const auto* fermata = fermataClassification.as<articulation::Fermata>();
    ASSERT_NE(fermata, nullptr);
    EXPECT_EQ(fermata->shape, articulation::Fermata::Shape::Normal);
    EXPECT_EQ(fermata->duration, articulation::Fermata::Duration::Auto);

    const auto breathClassification = classifyArticulationSymbol(fontContext.fontInfo, 44);
    const auto* breath = breathClassification.as<articulation::BreathMark>();
    ASSERT_NE(breath, nullptr);
    EXPECT_EQ(breath->type, articulation::BreathMark::Type::Comma);

    const auto arpeggioClassification = classifyArticulationSymbol(fontContext.fontInfo, 103);
    const auto* arpeggio = arpeggioClassification.as<articulation::Arpeggio>();
    ASSERT_NE(arpeggio, nullptr);
    EXPECT_EQ(arpeggio->type, articulation::Arpeggio::Type::VerticalSegment);
}

TEST(ArticulationClassification, LeavesArrowGlyphsUnclassifiedWithoutPlacement)
{
    const auto fontContext = makeFontContext("Finale Maestro");
    for (const char32_t symbol : {0xF770, 0xF773, 0xF776, 0xF779, 0xEB60, 0xEB74}) {
        EXPECT_FALSE(classifyArticulationSymbol(fontContext.fontInfo, symbol)) << std::hex << static_cast<uint32_t>(symbol);
    }
}

TEST(ArticulationClassification, ClassifiesStrumDirectionGlyphs)
{
    const auto fontContext = makeFontContext("Finale Maestro");
    using Direction = articulation::StrumArrow::Direction;
    for (const auto& [symbol, direction, glyphName] :
        {std::tuple{char32_t{0xE846}, Direction::Up, "guitarStrumUp"}, std::tuple{char32_t{0xE847}, Direction::Down, "guitarStrumDown"}}) {
        SCOPED_TRACE(glyphName);
        const auto classification = classifyArticulationSymbol(fontContext.fontInfo, symbol);
        const auto* arrow = classification.as<articulation::StrumArrow>();
        ASSERT_NE(arrow, nullptr);
        EXPECT_EQ(arrow->direction, direction);
        EXPECT_EQ(classification.glyphName, std::optional<std::string>(glyphName));
    }
}

TEST(ArticulationClassification, ClassifiesCaesuras)
{
    const auto fontContext = makeFontContext();
    const auto normalClassification = classifyArticulationSymbol(fontContext.fontInfo, 34);
    const auto* normal = normalClassification.as<articulation::Caesura>();
    ASSERT_NE(normal, nullptr);
    EXPECT_EQ(normal->type, articulation::Caesura::Type::Normal);

    const auto chantContext = makeFontContext("Finale Maestro");
    const auto chantClassification = classifyArticulationSymbol(chantContext.fontInfo, 0xE8F8);
    const auto* chant = chantClassification.as<articulation::Caesura>();
    ASSERT_NE(chant, nullptr);
    EXPECT_EQ(chant->type, articulation::Caesura::Type::Chant);
}

TEST(ArticulationClassification, ClassifiesOrnaments)
{
    const auto fontContext = makeFontContext();
    const auto trillClassification = classifyArticulationSymbol(fontContext.fontInfo, 217);
    const auto* trill = trillClassification.as<articulation::Ornament>();
    ASSERT_NE(trill, nullptr);
    EXPECT_EQ(trill->type, articulation::Ornament::Type::Trill);
    EXPECT_TRUE(trill->accidentals.empty());

    const auto mordentClassification = classifyArticulationSymbol(fontContext.fontInfo, 77);
    const auto* mordent = mordentClassification.as<articulation::Ornament>();
    ASSERT_NE(mordent, nullptr);
    EXPECT_EQ(mordent->type, articulation::Ornament::Type::Mordent);

    const auto invertedTurnContext = makeFontContext("Kousaku");
    const auto invertedTurnClassification = classifyArticulationSymbol(invertedTurnContext.fontInfo, 255);
    const auto* invertedTurn = invertedTurnClassification.as<articulation::Ornament>();
    ASSERT_NE(invertedTurn, nullptr);
    EXPECT_EQ(invertedTurn->type, articulation::Ornament::Type::InvertedTurn);

    const auto trillFlatContext = makeFontContext("Finale Maestro");
    const auto trillFlatClassification = classifyArticulationSymbol(trillFlatContext.fontInfo, 0xF5B2);
    const auto* trillFlat = trillFlatClassification.as<articulation::Ornament>();
    ASSERT_NE(trillFlat, nullptr);
    EXPECT_EQ(trillFlat->type, articulation::Ornament::Type::Trill);
    ASSERT_EQ(trillFlat->accidentals.size(), 1u);
    EXPECT_EQ(trillFlat->accidentals.front().accidental, articulation::Ornament::Accidental::Flat);
    EXPECT_EQ(trillFlat->accidentals.front().placement, musx::dom::VerticalPlacement::Above);

    const auto turnFlatSharpContext = makeFontContext("Finale Maestro");
    const auto turnFlatSharpClassification = classifyArticulationSymbol(turnFlatSharpContext.fontInfo, 0xF5B6);
    const auto* turnFlatSharp = turnFlatSharpClassification.as<articulation::Ornament>();
    ASSERT_NE(turnFlatSharp, nullptr);
    EXPECT_EQ(turnFlatSharp->type, articulation::Ornament::Type::Turn);
    ASSERT_EQ(turnFlatSharp->accidentals.size(), 2u);
    EXPECT_EQ(turnFlatSharp->accidentals[0].accidental, articulation::Ornament::Accidental::Flat);
    EXPECT_EQ(turnFlatSharp->accidentals[0].placement, musx::dom::VerticalPlacement::Above);
    EXPECT_EQ(turnFlatSharp->accidentals[1].accidental, articulation::Ornament::Accidental::Sharp);
    EXPECT_EQ(turnFlatSharp->accidentals[1].placement, musx::dom::VerticalPlacement::Below);
}

TEST(ArticulationClassification, ClassifiesTremoloMarks)
{
    const auto fontContext = makeFontContext();
    const auto classification = classifyArticulationSymbol(fontContext.fontInfo, 190);

    const auto* tremolo = classification.as<articulation::Tremolo>();
    ASSERT_NE(tremolo, nullptr);
    EXPECT_EQ(tremolo->style, articulation::Tremolo::Style::Measured);
    EXPECT_EQ(tremolo->marks, 3);
}

TEST(ArticulationClassification, ClassifiesUnmeasuredTremoloGlyphs)
{
    const auto fontContext = makeFontContext("Finale Maestro");
    const auto expectUnmeasuredTremolo = [&](char32_t symbol, const std::string& expectedGlyphName) {
        const auto classification = classifyArticulationSymbol(fontContext.fontInfo, symbol);
        const auto* tremolo = classification.as<articulation::Tremolo>();
        ASSERT_NE(tremolo, nullptr);
        EXPECT_EQ(tremolo->style, articulation::Tremolo::Style::Unmeasured);
        EXPECT_EQ(tremolo->marks, 0);
        ASSERT_TRUE(classification.glyphName);
        EXPECT_EQ(classification.glyphName.value(), expectedGlyphName);
    };

    expectUnmeasuredTremolo(0xE213, "stemPendereckiTremolo");
    expectUnmeasuredTremolo(0xE22A, "buzzRoll");
    expectUnmeasuredTremolo(0xE22B, "pendereckiTremolo");
    expectUnmeasuredTremolo(0xE22C, "unmeasuredTremolo");
    expectUnmeasuredTremolo(0xE22D, "unmeasuredTremoloSimple");
    expectUnmeasuredTremolo(0xE232, "stockhausenTremolo");
}

TEST(ArticulationClassification, LeavesAsciiParenthesesUnclassified)
{
    const auto fontContext = makeFontContext("Times New Roman", 0);
    EXPECT_FALSE(classifyArticulationSymbol(fontContext.fontInfo, U'('));
    EXPECT_FALSE(classifyArticulationSymbol(fontContext.fontInfo, U')'));
}

TEST(ArticulationClassification, LeavesLegacyParenthesisGlyphsUnclassified)
{
    const auto fontContext = makeFontContext();
    EXPECT_FALSE(classifyArticulationSymbol(fontContext.fontInfo, U'('));
    EXPECT_FALSE(classifyArticulationSymbol(fontContext.fontInfo, U')'));
}

TEST(ArticulationClassification, LeavesSmuflParenthesisGlyphsUnclassified)
{
    constexpr char32_t leftParenthesis = U'\uE0F5';
    constexpr char32_t rightParenthesis = U'\uE0F6';
    for (const auto* fontName : {"Finale Maestro", "Times New Roman"}) {
        const auto fontContext = makeFontContext(fontName, 0);
        EXPECT_FALSE(classifyArticulationSymbol(fontContext.fontInfo, leftParenthesis)) << fontName;
        EXPECT_FALSE(classifyArticulationSymbol(fontContext.fontInfo, rightParenthesis)) << fontName;
    }
}

TEST(ArticulationClassification, ClassifiesVerticalEntryBracketShapes)
{
    std::vector<char> xml;
    readFile(std::filesystem::path(MUSX_TEST_DATA_PATH) / "nonArpeggios.enigmaxml", xml);
    auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(xml);
    ASSERT_TRUE(document);

    auto sourceEntry = musx::dom::EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, 131);
    ASSERT_TRUE(sourceEntry);
    auto assign = document->getDetails()->get<details::ArticulationAssign>(SCORE_PARTID, 131, Inci{0});
    ASSERT_TRUE(assign);
    const auto classifications = classifyArticulations(sourceEntry);
    ASSERT_FALSE(classifications.empty());
    const auto& classification = classifications.front();
    EXPECT_EQ(classification.assignment->getInci(), assign->getInci());
    EXPECT_TRUE(classification.is<articulation::VerticalEntryBracket>());
    EXPECT_NE(classification.placement, musx::dom::VerticalPlacement::NotApplicable);
}

TEST(ArticulationClassification, ClassifiesPseudoLaissezVibrerShapeArticulations)
{
    std::vector<char> xml;
    readFile(std::filesystem::path(MUSX_TEST_DATA_PATH) / "lvshapes.enigmaxml", xml);
    auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(xml);
    ASSERT_TRUE(document);

    const auto entryInfo = EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, 23);
    ASSERT_TRUE(entryInfo);
    const auto assignments = document->getDetails()->getArray<details::ArticulationAssign>(SCORE_PARTID, 23);
    ASSERT_EQ(assignments.size(), 2u);
    const auto classifications = classifyArticulations(entryInfo);
    ASSERT_EQ(classifications.size(), assignments.size());
    for (const auto& classification : classifications) {
        const auto* pseudoTie = classification.as<PseudoTie>();
        ASSERT_NE(pseudoTie, nullptr);
        EXPECT_EQ(pseudoTie->type, PseudoTie::Type::LaissezVibrer);
    }
}

namespace {

/// Loads notehead_enclosures.enigmaxml, derived from timesigs_independent.musx. Each case is one entry with delimiter
/// articulations offset relative to what they may enclose, mostly quarter notes with manually positioned delimiters.
/// Other cases cover chords with a second, grace notes, delimiters centered by Finale, whole and double whole notes,
/// hidden delimiters, and rests. Entry 190, alone in the last measure, is an enclosed full-measure rest.
DocumentPtr loadEnclosureFixture()
{
    setupTestDataPaths();
    std::vector<char> xml;
    readFile(getInputPath() / "notehead_enclosures.enigmaxml", xml);
    return musx::factory::DocumentFactory::create<denigma::MusxReader>(xml);
}

/// Classifies the entry of the fixture's 1-based case number.
std::vector<ArticulationClassification> classifyFixtureCase(const DocumentPtr& document, EntryNumber caseNumber)
{
    constexpr EntryNumber FIRST_CASE_ENTRY = 60;
    const auto entryInfo = EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, FIRST_CASE_ENTRY + caseNumber - 1);
    EXPECT_TRUE(entryInfo) << "case " << caseNumber;
    return entryInfo ? classifyArticulations(entryInfo) : std::vector<ArticulationClassification>{};
}

size_t countEnclosures(const std::vector<ArticulationClassification>& classifications)
{
    return static_cast<size_t>(std::count_if(classifications.begin(), classifications.end(),
        [](const ArticulationClassification& classification) { return classification.is<articulation::BracketEnclosure>(); }));
}

} // namespace

TEST(ArticulationClassification, ClassifiesEnclosures)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    using Type = articulation::BracketEnclosure::Type;
    struct Expected
    {
        EntryNumber caseNumber;
        Type type;
        const char* glyphName;
        const char* description;
    };
    // clang-format off
    const std::vector<Expected> expectedEnclosures = {
        { 1,  Type::Parentheses, "noteheadParenthesisLeft", "legacy Maestro parentheses" },
        { 2,  Type::Parentheses, "noteheadParenthesisLeft", "closing delimiter at the vertical tolerance from the opening" },
        { 4,  Type::Parentheses, "noteheadParenthesisLeft", "at the bottom of the note's window" },
        { 6,  Type::Parentheses, "noteheadParenthesisLeft", "just under the top of the note's window" },
        { 11, Type::Brackets,    nullptr,                   "ASCII brackets in a text font" },
        { 16, Type::Parentheses, "noteheadParenthesisLeft", "SMuFL notehead parentheses" },
        { 17, Type::Parentheses, "accidentalParensLeft",    "SMuFL accidental parentheses" },
        { 20, Type::Parentheses, "noteheadParenthesisLeft", "grace note" },
        { 21, Type::Parentheses, "noteheadParenthesisLeft", "closing delimiter right of a grace-size notehead's center" },
        { 24, Type::Parentheses, "noteheadParenthesisLeft", "delimiters centered on the notehead and offset" },
        { 28, Type::Parentheses, "noteheadParenthesisLeft", "closing delimiter right of a whole notehead's center" },
        { 30, Type::Parentheses, "noteheadParenthesisLeft", "closing delimiter right of a double whole notehead's center" },
    };
    // clang-format on
    for (const auto& expected : expectedEnclosures) {
        const auto classifications = classifyFixtureCase(document, expected.caseNumber);
        ASSERT_EQ(classifications.size(), 1u) << expected.description;
        const auto& classification = classifications.front();
        const auto* enclosure = classification.as<articulation::BracketEnclosure>();
        ASSERT_NE(enclosure, nullptr) << expected.description;
        EXPECT_EQ(enclosure->type, expected.type) << expected.description;
        ASSERT_TRUE(enclosure->note) << expected.description;
        EXPECT_EQ(enclosure->note.getNoteIndex(), 0u) << expected.description;
        EXPECT_EQ(classification.assignment->getInci(), Inci{0}) << expected.description;
        ASSERT_TRUE(enclosure->closingAssignment) << expected.description;
        EXPECT_EQ(enclosure->closingAssignment->getInci(), Inci{1}) << expected.description;
        if (expected.glyphName) {
            EXPECT_EQ(classification.glyphName, std::optional<std::string>(expected.glyphName)) << expected.description;
        } else {
            EXPECT_FALSE(classification.glyphName) << expected.description;
        }
    }
}

TEST(ArticulationClassification, ClassifiesRestEnclosures)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    using Type = articulation::BracketEnclosure::Type;
    struct Expected
    {
        EntryNumber caseNumber;
        Type type;
        const char* description;
    };
    // clang-format off
    const std::vector<Expected> expectedEnclosures = {
        { 35, Type::Parentheses, "parentheses around a floating rest" },
        { 36, Type::Parentheses, "parentheses around a positioned rest" },
        { 37, Type::Brackets,    "brackets around a rest" },
        { 38, Type::Parentheses, "at the bottom of the rest's window" },
        { 40, Type::Parentheses, "just under the top of the rest's window" },
        { 43, Type::Parentheses, "delimiters centered on the rest and offset" },
        { 131, Type::Parentheses, "parentheses around a full-measure rest" },
    };
    // clang-format on
    for (const auto& expected : expectedEnclosures) {
        const auto classifications = classifyFixtureCase(document, expected.caseNumber);
        ASSERT_EQ(classifications.size(), 1u) << expected.description;
        const auto* enclosure = classifications.front().as<articulation::BracketEnclosure>();
        ASSERT_NE(enclosure, nullptr) << expected.description;
        EXPECT_EQ(enclosure->type, expected.type) << expected.description;
        // A rest is enclosed as a whole entry.
        EXPECT_FALSE(enclosure->note) << expected.description;
        ASSERT_TRUE(enclosure->closingAssignment) << expected.description;
    }
}

TEST(ArticulationClassification, LeavesUnpairedNoteheadDelimitersUnrecognized)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    struct Expected
    {
        EntryNumber caseNumber;
        size_t assignments;
        const char* description;
    };
    // clang-format off
    const std::vector<Expected> expectedNegatives = {
        { 3,  2, "closing delimiter just beyond the vertical tolerance from the opening" },
        { 5,  2, "below the note's range" },
        { 7,  2, "at the top of the note's window" },
        { 8,  2, "opening delimiter not left of the entry" },
        { 9,  2, "closing delimiter not right of the notehead's center" },
        { 12, 2, "delimiters in different fonts" },
        { 14, 2, "automatically positioned opening delimiter" },
        { 18, 2, "a bracket closed by a parenthesis" },
        { 22, 2, "closing delimiter not right of a grace-size notehead's center" },
        { 25, 2, "centered opening delimiter not left of the entry" },
        { 29, 2, "closing delimiter not right of a whole notehead's center" },
        { 31, 2, "closing delimiter not right of a double whole notehead's center" },
        { 39, 2, "below the rest's window" },
        { 41, 2, "at the top of the rest's window" },
        { 42, 2, "closing delimiter not right of the rest's center" },
    };
    // clang-format on
    for (const auto& expected : expectedNegatives) {
        const auto classifications = classifyFixtureCase(document, expected.caseNumber);
        ASSERT_EQ(classifications.size(), expected.assignments) << expected.description;
        for (const auto& classification : classifications) {
            EXPECT_TRUE(classification.is<articulation::UnrecognizedMark>()) << expected.description;
            ASSERT_TRUE(classification.symbol) << expected.description;
            EXPECT_FALSE(classification.symbol->isShape) << expected.description;
            EXPECT_NE(classification.symbol->character, char32_t{}) << expected.description;
        }
    }
}

TEST(ArticulationClassification, ClassifiesSpanningEnclosureEnds)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    using Side = articulation::SpanningEnclosure::Side;
    // A lone opening delimiter left of the entry opens an enclosure around several entries.
    const auto lone = classifyFixtureCase(document, 10);
    ASSERT_EQ(lone.size(), 1u);
    const auto* opening = lone.front().as<articulation::SpanningEnclosure>();
    ASSERT_NE(opening, nullptr);
    EXPECT_EQ(opening->side, Side::Opening);
    EXPECT_EQ(opening->type, articulation::BracketEnclosure::Type::Parentheses);
    // A visible opening and a hidden closing delimiter do not pair, and neither has an unpaired partner of its own
    // hidden state, so each ends an enclosure around several entries.
    const auto halfHidden = classifyFixtureCase(document, 13);
    ASSERT_EQ(halfHidden.size(), 2u);
    const auto* visibleEnd = halfHidden[0].as<articulation::SpanningEnclosure>();
    ASSERT_NE(visibleEnd, nullptr);
    EXPECT_EQ(visibleEnd->side, Side::Opening);
    const auto* hiddenEnd = halfHidden[1].as<articulation::SpanningEnclosure>();
    ASSERT_NE(hiddenEnd, nullptr);
    EXPECT_EQ(hiddenEnd->side, Side::Closing);
}

TEST(ArticulationClassification, ReturnsHiddenAssignments)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    // Only the closing delimiter is hidden, so the pair does not enclose the note and both are returned unpaired.
    const auto classifications = classifyFixtureCase(document, 13);
    ASSERT_EQ(classifications.size(), 2u);
    EXPECT_FALSE(classifications[0].assignment->hide);
    ASSERT_TRUE(classifications[1].assignment);
    EXPECT_TRUE(classifications[1].assignment->hide);
    EXPECT_EQ(classifications[1].assignment->getInci(), Inci{1});
}

TEST(ArticulationClassification, OmitsHiddenAssignmentsOnRequest)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    const auto classifyVisible = [&](EntryNumber caseNumber) {
        const auto entryInfo = EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, 60 + caseNumber - 1);
        EXPECT_TRUE(entryInfo) << "case " << caseNumber;
        return classifyArticulations(entryInfo, {.includeHidden = false});
    };
    // Only the closing delimiter is hidden, so the visible opening delimiter remains, classified as it is when hidden
    // assignments are included.
    const auto halfHidden = classifyVisible(13);
    ASSERT_EQ(halfHidden.size(), 1u);
    EXPECT_FALSE(halfHidden.front().assignment->hide);
    EXPECT_TRUE(halfHidden.front().is<articulation::SpanningEnclosure>());
    // Both delimiters are hidden.
    EXPECT_TRUE(classifyVisible(34).empty());
    // A visible enclosure is unaffected.
    const auto visible = classifyVisible(1);
    ASSERT_EQ(visible.size(), 1u);
    EXPECT_TRUE(visible.front().is<articulation::BracketEnclosure>());
}

TEST(ArticulationClassification, PairsHiddenNoteheadDelimiters)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    // Both delimiters are hidden, so they pair, and the caller decides what to do with a hidden enclosure.
    const auto classifications = classifyFixtureCase(document, 34);
    ASSERT_EQ(classifications.size(), 1u);
    ASSERT_TRUE(classifications.front().is<articulation::BracketEnclosure>());
    EXPECT_TRUE(classifications.front().assignment->hide);
    EXPECT_TRUE(classifications.front().as<articulation::BracketEnclosure>()->closingAssignment->hide);
}

TEST(ArticulationClassification, PairsNoteheadDelimitersPerChordNote)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    // A chord with a second: one pair at each note.
    const auto classifications = classifyFixtureCase(document, 15);
    ASSERT_EQ(classifications.size(), 2u);
    ASSERT_EQ(countEnclosures(classifications), 2u);
    const auto* upper = classifications[0].as<articulation::BracketEnclosure>();
    const auto* lower = classifications[1].as<articulation::BracketEnclosure>();
    EXPECT_EQ(upper->note.getNoteIndex(), 1u);
    EXPECT_EQ(lower->note.getNoteIndex(), 0u);
    EXPECT_EQ(upper->closingAssignment->getInci(), Inci{1});
    EXPECT_EQ(lower->closingAssignment->getInci(), Inci{3});
}

TEST(ArticulationClassification, EnclosesClosestChordNote)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    // A chord with a second, with the handle just below the lower note and so within the upper note's window too.
    const auto classifications = classifyFixtureCase(document, 23);
    ASSERT_EQ(classifications.size(), 1u);
    const auto* enclosure = classifications.front().as<articulation::BracketEnclosure>();
    ASSERT_NE(enclosure, nullptr);
    EXPECT_EQ(enclosure->note.getNoteIndex(), 0u);
}

TEST(ArticulationClassification, EnclosesDisplacedSecondFromPrimaryColumn)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    // Both cases are down-stem chords with a second, whose lower note is drawn one notehead width left of the
    // primary column.
    for (const EntryNumber caseNumber : {26, 27}) {
        const auto entryInfo = EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, 60 + caseNumber - 1);
        ASSERT_TRUE(entryInfo);
        ASSERT_FALSE(entryInfo.calcUpStem()) << "case " << caseNumber;
    }
    // Centered delimiters offset to enclose the displaced lower note.
    const auto displaced = classifyFixtureCase(document, 26);
    ASSERT_EQ(displaced.size(), 1u);
    const auto* enclosure = displaced.front().as<articulation::BracketEnclosure>();
    ASSERT_NE(enclosure, nullptr);
    EXPECT_EQ(enclosure->note.getNoteIndex(), 0u);
    // Centered delimiters offset as for a note in the primary column do not enclose the displaced note.
    EXPECT_EQ(countEnclosures(classifyFixtureCase(document, 27)), 0u);
}

TEST(ArticulationClassification, EnclosesDisplacedSecondFromManualPlacement)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    // Both cases are down-stem chords with a second, whose lower note is drawn one notehead width left of the
    // primary column.
    for (const EntryNumber caseNumber : {32, 33}) {
        const auto entryInfo = EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, 60 + caseNumber - 1);
        ASSERT_TRUE(entryInfo);
        ASSERT_FALSE(entryInfo.calcUpStem()) << "case " << caseNumber;
    }
    // Manually positioned delimiters placed around the displaced lower note.
    const auto displaced = classifyFixtureCase(document, 32);
    ASSERT_EQ(displaced.size(), 1u);
    const auto* enclosure = displaced.front().as<articulation::BracketEnclosure>();
    ASSERT_NE(enclosure, nullptr);
    EXPECT_EQ(enclosure->note.getNoteIndex(), 0u);
    // Manually positioned delimiters placed as for a note in the primary column do not enclose the displaced note.
    EXPECT_EQ(countEnclosures(classifyFixtureCase(document, 33)), 0u);
}

TEST(ArticulationClassification, ReportsEnclosureAtOpeningDelimiter)
{
    const auto document = loadEnclosureFixture();
    ASSERT_TRUE(document);
    // The closing delimiter is assigned before the opening one.
    const auto classifications = classifyFixtureCase(document, 19);
    ASSERT_EQ(classifications.size(), 1u);
    const auto* enclosure = classifications.front().as<articulation::BracketEnclosure>();
    ASSERT_NE(enclosure, nullptr);
    EXPECT_EQ(classifications.front().assignment->getInci(), Inci{1});
    EXPECT_EQ(enclosure->closingAssignment->getInci(), Inci{0});
}

TEST(ArticulationClassification, ClassifiesFinaleAuthoredEnclosures)
{
    setupTestDataPaths();
    const auto inputPath = getInputPath() / "note_enclosures.musx";
    denigma::DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = inputPath;
    const auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(inputPath, denigmaContext);
    const auto document = denigma::createMusxDocument<denigma::MusxReader>(inputData, denigmaContext);
    ASSERT_TRUE(document);
    using Type = articulation::BracketEnclosure::Type;
    constexpr int REST = -1;
    struct Expected
    {
        EntryNumber entryNumber;
        std::vector<int> enclosedNoteIndices; ///< REST for a rest; empty for no enclosure.
        Type type;
        const char* description;
    };
    // Full-size notes in m5 and m9 may or may not count as enclosed, so they are not listed.
    // clang-format off
    const std::vector<Expected> expectedEntries = {
        { 125, {0},    Type::Parentheses, "m1: stock parentheses" },
        { 152, {0},    Type::Parentheses, "m1: stock parentheses, adjusted" },
        { 133, {0},    Type::Parentheses, "m2: lower chord note" },
        { 141, {1},    Type::Parentheses, "m2: upper chord note" },
        { 134, {1},    Type::Parentheses, "m2: upper chord note, down stem" },
        { 145, {0},    Type::Parentheses, "m2: lower chord note, down stem" },
        { 153, {0},    Type::Parentheses, "m3: stock parentheses on a grace note" },
        { 156, {0},    Type::Parentheses, "m3: manual parentheses on a grace note" },
        { 159, {1},    Type::Parentheses, "m4: stock parentheses on the upper note of a down-stem second" },
        { 160, {1},    Type::Parentheses, "m4: manual parentheses on the upper note of a down-stem second" },
        { 161, {0},    Type::Parentheses, "m4: manual parentheses on the lower note of an up-stem second" },
        { 162, {0, 1}, Type::Parentheses, "m4: both notes of an up-stem second" },
        { 163, {0},    Type::Parentheses, "m5: stock parentheses on a resized entry" },
        { 168, {0},    Type::Parentheses, "m5: manual parentheses on a resized entry" },
        { 170, {},     Type::Parentheses, "m6: centered on the stem" },
        { 174, {REST}, Type::Parentheses, "m7: floating rest" },
        { 175, {REST}, Type::Parentheses, "m7: positioned rest" },
        { 176, {REST}, Type::Brackets,    "m7: bracketed half rest" },
        { 179, {REST}, Type::Parentheses, "m8: half rest" },
        { 180, {REST}, Type::Parentheses, "m8: eighth rest" },
        { 182, {REST}, Type::Parentheses, "m8: stock parentheses on a rest" },
        { 183, {0},    Type::Parentheses, "m9: stock parentheses on a reduced notehead" },
        { 185, {0},    Type::Parentheses, "m9: manual parentheses on a reduced notehead" },
    };
    // clang-format on
    for (const auto& expected : expectedEntries) {
        const auto entryInfo = EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, expected.entryNumber);
        ASSERT_TRUE(entryInfo) << expected.description;
        std::vector<int> enclosedNoteIndices;
        for (const auto& classification : classifyArticulations(entryInfo)) {
            if (const auto* enclosure = classification.as<articulation::BracketEnclosure>()) {
                EXPECT_EQ(enclosure->type, expected.type) << expected.description;
                enclosedNoteIndices.push_back(enclosure->note ? static_cast<int>(enclosure->note.getNoteIndex()) : REST);
            }
        }
        std::sort(enclosedNoteIndices.begin(), enclosedNoteIndices.end());
        EXPECT_EQ(enclosedNoteIndices, expected.enclosedNoteIndices) << expected.description;
    }
}

namespace {

/// What an arrow on one entry classifies as.
enum class ArrowResult {
    Unrecognized,
    ArpeggioUp,
    ArpeggioDown,
    StrumUp,
    StrumDown
};

/// Checks that the single classification of @p entryInfo is what @p expected says. An arrow classified by its place
/// beside the chord has no placement; a strum-direction glyph (@p isStrumGlyph) keeps its assignment's.
void expectArrowResult(const EntryInfoPtr& entryInfo, ArrowResult expected, bool isStrumGlyph = false)
{
    ASSERT_TRUE(entryInfo);
    const auto classifications = classifyArticulations(entryInfo);
    ASSERT_EQ(classifications.size(), 1u);
    const auto& classification = classifications.front();
    if (expected != ArrowResult::Unrecognized) {
        const auto symbolContext = classification.assignment->calcSelectedSymbolContext(entryInfo);
        ASSERT_TRUE(symbolContext);
        EXPECT_EQ(classification.placement, isStrumGlyph ? symbolContext->placement : musx::dom::VerticalPlacement::NotApplicable);
    }
    switch (expected) {
    case ArrowResult::Unrecognized: EXPECT_TRUE(classification.is<articulation::UnrecognizedMark>()); return;
    case ArrowResult::StrumUp:
    case ArrowResult::StrumDown: {
        const auto* arrow = classification.as<articulation::StrumArrow>();
        ASSERT_NE(arrow, nullptr);
        EXPECT_EQ(
            arrow->direction, expected == ArrowResult::StrumUp ? articulation::StrumArrow::Direction::Up : articulation::StrumArrow::Direction::Down);
        return;
    }
    case ArrowResult::ArpeggioUp:
    case ArrowResult::ArpeggioDown: {
        const auto* arpeggio = classification.as<articulation::Arpeggio>();
        ASSERT_NE(arpeggio, nullptr);
        EXPECT_EQ(arpeggio->type, expected == ArrowResult::ArpeggioUp ? articulation::Arpeggio::Type::Up : articulation::Arpeggio::Type::Down);
        ASSERT_TRUE(arpeggio->candidate);
        EXPECT_TRUE(arpeggio->candidate->topEntry.isSameEntry(entryInfo));
        EXPECT_TRUE(arpeggio->candidate->bottomEntry.isSameEntry(entryInfo));
        return;
    }
    }
}

} // namespace

TEST(ArticulationClassification, ClassifiesArrowsByPlacement)
{
    // arpeggio_arrows.enigmaxml is notehead_enclosures.enigmaxml with its delimiters replaced by one arrow
    // articulation on each case entry.
    setupTestDataPaths();
    std::vector<char> xml;
    readFile(getInputPath() / "arpeggio_arrows.enigmaxml", xml);
    const auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(xml);
    ASSERT_TRUE(document);
    struct Expected
    {
        EntryNumber entryNumber;
        ArrowResult result;
        const char* description;
    };
    // clang-format off
    const std::vector<Expected> expectedEntries = {
        { 74, ArrowResult::ArpeggioUp,   "Finale Maestro wavy up on a chord" },
        { 82, ArrowResult::ArpeggioDown, "Finale Maestro wavy down on a chord" },
        { 85, ArrowResult::StrumUp,      "Finale Maestro straight up on a chord" },
        { 86, ArrowResult::StrumDown,    "Finale Maestro straight down on a chord" },
        { 91, ArrowResult::StrumUp,      "SMuFL black arrow up on a chord" },
        { 92, ArrowResult::StrumDown,    "SMuFL open arrow down on a chord" },
        { 64, ArrowResult::ArpeggioUp,   "Engraver Text T wavy up" },
        { 65, ArrowResult::StrumUp,      "Engraver Text T straight up" },
        { 63, ArrowResult::StrumUp,      "two staff positions above the top note" },
        { 66, ArrowResult::StrumUp,      "eight staff positions below the top note" },
        { 60, ArrowResult::Unrecognized, "right of the entry" },
        { 61, ArrowResult::Unrecognized, "at the entry origin" },
        { 62, ArrowResult::Unrecognized, "three staff positions above the top note" },
        { 67, ArrowResult::Unrecognized, "nine staff positions below the top note" },
        { 94, ArrowResult::Unrecognized, "on a rest" },
    };
    // clang-format on
    for (const auto& expected : expectedEntries) {
        SCOPED_TRACE(expected.description);
        expectArrowResult(EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, expected.entryNumber), expected.result);
    }
    // A strum-direction glyph is a strum arrow wherever it is placed.
    {
        SCOPED_TRACE("SMuFL strum up above the note");
        expectArrowResult(EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, 68), ArrowResult::StrumUp, true);
    }
    {
        SCOPED_TRACE("SMuFL strum down right of the note");
        expectArrowResult(EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, 69), ArrowResult::StrumDown, true);
    }
}

TEST(ArticulationClassification, ClassifiesFinaleAuthoredArrows)
{
    setupTestDataPaths();
    const auto inputPath = getInputPath() / "arrow_glyphs.musx";
    denigma::DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = inputPath;
    const auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(inputPath, denigmaContext);
    const auto document = denigma::createMusxDocument<denigma::MusxReader>(inputData, denigmaContext);
    ASSERT_TRUE(document);
    struct Expected
    {
        EntryNumber entryNumber;
        ArrowResult result;
        const char* description;
    };
    // Each measure places one arrow glyph on each of four identical chords.
    // clang-format off
    const std::vector<Expected> expectedEntries = {
        {  9, ArrowResult::ArpeggioUp,   "m1: wavy, left of the chord near its top" },
        { 10, ArrowResult::Unrecognized, "m1: wavy, far above the chord" },
        { 11, ArrowResult::Unrecognized, "m1: wavy, right of the chord" },
        { 12, ArrowResult::Unrecognized, "m1: wavy, below the chord" },
        { 13, ArrowResult::StrumUp,      "m2: straight, left of the chord near its top" },
        { 14, ArrowResult::Unrecognized, "m2: straight, far above the chord" },
        { 15, ArrowResult::Unrecognized, "m2: straight, right of the chord" },
        { 16, ArrowResult::Unrecognized, "m2: straight, below the chord" },
    };
    // clang-format on
    for (const auto& expected : expectedEntries) {
        SCOPED_TRACE(expected.description);
        expectArrowResult(EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, expected.entryNumber), expected.result);
    }
}

namespace {

DocumentPtr loadMusxFixture(const std::string& fileName)
{
    setupTestDataPaths();
    const auto inputPath = getInputPath() / fileName;
    denigma::DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = inputPath;
    const auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(inputPath, denigmaContext);
    return denigma::createMusxDocument<denigma::MusxReader>(inputData, denigmaContext);
}

std::vector<ArticulationClassification> classifyEntry(const DocumentPtr& document, EntryNumber entryNumber)
{
    const auto entryInfo = EntryInfoPtr::fromEntryNumber(document, SCORE_PARTID, entryNumber);
    EXPECT_TRUE(entryInfo) << "entry " << entryNumber;
    return entryInfo ? classifyArticulations(entryInfo) : std::vector<ArticulationClassification>{};
}

} // namespace

TEST(ArticulationClassification, ClassifiesParenthesizedAccidentalsOnTheirNotes)
{
    // artic_accis.musx is in F major. Each measure has one Maestro parenthesized flat beside a B-flat.
    const auto document = loadMusxFixture("artic_accis.musx");
    ASSERT_TRUE(document);
    const auto expectFlat = [&](EntryNumber entryNumber, bool expectedCourtesy) {
        const auto classifications = classifyEntry(document, entryNumber);
        ASSERT_EQ(classifications.size(), 1u) << "entry " << entryNumber;
        const auto* accidental = classifications[0].as<articulation::ParenthesizedAccidental>();
        ASSERT_NE(accidental, nullptr) << "entry " << entryNumber;
        EXPECT_EQ(accidental->accidental, articulation::ParenthesizedAccidental::Accidental::Flat);
        ASSERT_TRUE(accidental->note) << "entry " << entryNumber;
        EXPECT_EQ(accidental->note.getEntryInfo()->getEntry()->getEntryNumber(), entryNumber);
        EXPECT_EQ(accidental->note.getNoteIndex(), 0u);
        EXPECT_EQ(accidental->isCourtesy, expectedCourtesy) << "entry " << entryNumber;
    };
    // The key signature's flat is in force, so the glyph is a courtesy.
    expectFlat(5, true);
    // A B-natural earlier in the measure cancels the key's flat, so the B-flat needs its accidental, which is frozen off
    // and replaced by the glyph.
    expectFlat(13, false);
}

TEST(ArticulationClassification, ClassifiesSpanningEnclosuresAcrossEntries)
{
    const auto document = loadMusxFixture("artic_enclosures.musx");
    ASSERT_TRUE(document);
    using Side = articulation::SpanningEnclosure::Side;
    const auto expectEnd = [&](EntryNumber entryNumber, Side expectedSide) {
        const auto classifications = classifyEntry(document, entryNumber);
        ASSERT_EQ(classifications.size(), 1u) << "entry " << entryNumber;
        const auto* end = classifications[0].as<articulation::SpanningEnclosure>();
        ASSERT_NE(end, nullptr) << "entry " << entryNumber;
        EXPECT_EQ(end->type, articulation::BracketEnclosure::Type::Parentheses);
        EXPECT_EQ(end->side, expectedSide);
    };
    const auto expectUnrecognized = [&](EntryNumber entryNumber) {
        const auto classifications = classifyEntry(document, entryNumber);
        ASSERT_EQ(classifications.size(), 1u) << "entry " << entryNumber;
        EXPECT_TRUE(classifications[0].is<articulation::UnrecognizedMark>()) << "entry " << entryNumber;
    };
    // Measure 1: an opening left of its entry and a closing right of a later one.
    expectEnd(5, Side::Opening);
    expectEnd(7, Side::Closing);
    // Measure 2: the same delimiters on the wrong sides of their entries.
    expectUnrecognized(13);
    expectUnrecognized(15);
}
