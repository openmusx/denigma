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
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "core/musx_reader.h"
#include "denigma/classify/expressions.h"
#include "denigma/classify/formatted_text.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "input/input.h"
#include "musx/musx.h"
#include "test_utils.h"
#include "utils/stringutils.h"

using namespace denigma::classify;
using namespace musx::dom;

namespace {

struct TextExpressionContext
{
    DocumentPtr document;
    MusxInstance<others::TextExpressionDef> def;
    MusxInstance<others::MeasureExprAssign> assignment;
};

struct ShapeExpressionContext
{
    DocumentPtr document;
    MusxInstance<others::ShapeExpressionDef> def;
    MusxInstance<others::MeasureExprAssign> assignment;
};

// These report a missing run and yield an empty value rather than dereferencing the end iterator,
// so an expression that stops being classified as a dynamic fails the assertion that cares instead
// of crashing the whole binary.
static const dynamics::Mark& firstDynamicMark(const ExpressionClassification& classification)
{
    static const dynamics::Mark noMark{};
    const auto dynamicIt = std::find_if(classification.runs.begin(), classification.runs.end(),
        [](const expression::RunClassification& run) { return run.as<dynamics::Mark>() != nullptr; });
    if (dynamicIt == classification.runs.end()) {
        ADD_FAILURE() << "expression has no dynamic run";
        return noMark;
    }
    return *dynamicIt->as<dynamics::Mark>();
}

static const expression::DynamicQualifier& firstDynamicQualifier(const ExpressionClassification& classification)
{
    static const expression::DynamicQualifier noQualifier{};
    const auto qualifierIt = std::find_if(classification.runs.begin(), classification.runs.end(),
        [](const expression::RunClassification& run) { return run.as<expression::DynamicQualifier>() != nullptr; });
    if (qualifierIt == classification.runs.end()) {
        ADD_FAILURE() << "expression has no dynamic qualifier run";
        return noQualifier;
    }
    return *qualifierIt->as<expression::DynamicQualifier>();
}

static std::string categoryXmlName(ExpressionCategoryType categoryType)
{
    switch (categoryType) {
    case ExpressionCategoryType::Invalid: break;
    case ExpressionCategoryType::Dynamics: return "dynamics";
    case ExpressionCategoryType::TempoMarks: return "tempoMarks";
    case ExpressionCategoryType::TempoAlterations: return "tempoAlts";
    case ExpressionCategoryType::ExpressiveText: return "expressiveText";
    case ExpressionCategoryType::TechniqueText: return "techniqueText";
    case ExpressionCategoryType::RehearsalMarks: return "rehearsalMarks";
    case ExpressionCategoryType::Misc: return "misc";
    }
    return {};
}

static std::string categoryXml(ExpressionCategoryType categoryType, const std::string& extraCategoryXml = {})
{
    const std::string xmlName = categoryXmlName(categoryType);
    if (xmlName.empty()) {
        return {};
    }
    return "    <markingsCategory cmper=\"" + std::to_string(static_cast<int>(categoryType))
           + "\">\n"
             "      <categoryType>"
           + xmlName + "</categoryType>\n" + extraCategoryXml + "    </markingsCategory>\n";
}

/// Options block declaring the document default font for multimeasure rest numbers. The font is
/// always font id 1, so expression text selects it with `^fontid(1)`.
static std::string multimeasureRestFontOptionsXml()
{
    return R"xml(  <options>
    <fontOptions>
      <font type="multiMeasRest">
        <fontID>1</fontID>
        <fontSize>24</fontSize>
      </font>
    </fontOptions>
  </options>
)xml";
}

static std::string fontDefinitionXml(int cmper, const std::string& fontName, int charsetVal)
{
    return "    <fontName cmper=\"" + std::to_string(cmper)
           + "\">\n"
             "      <charsetBank>Mac</charsetBank>\n"
             "      <charsetVal>"
           + std::to_string(charsetVal)
           + "</charsetVal>\n"
             "      <pitch>0</pitch>\n"
             "      <family>0</family>\n"
             "      <name>"
           + fontName
           + "</name>\n"
             "    </fontName>\n";
}

static TextExpressionContext makeTextExpressionContext(const std::string& text, ExpressionCategoryType categoryType = ExpressionCategoryType::Invalid,
    const std::string& playbackXml = {}, bool assignmentTopStaff = false, const std::string& fontName = "Times New Roman", int charsetVal = 0,
    const std::string& expressionXml = {}, const std::string& mmRestFontName = {}, int mmRestCharsetVal = 0, const std::string& extraCategoryXml = {},
    const std::string& extraOthersXml = {})
{
    std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
)xml";
    if (!mmRestFontName.empty()) {
        xml += multimeasureRestFontOptionsXml();
    }
    xml += R"xml(  <others>
)xml";
    xml += extraOthersXml;
    xml += fontDefinitionXml(0, fontName, charsetVal);
    if (!mmRestFontName.empty()) {
        xml += fontDefinitionXml(1, mmRestFontName, mmRestCharsetVal);
    }
    xml += categoryXml(categoryType, extraCategoryXml);
    xml += R"xml(    <textBlock cmper="1">
      <textID>1</textID>
      <textTag>expression</textTag>
    </textBlock>
    <textExprDef cmper="1">
      <textIDKey>1</textIDKey>
)xml";
    if (categoryType != ExpressionCategoryType::Invalid) {
        xml += "      <categoryID>" + std::to_string(static_cast<int>(categoryType)) + "</categoryID>\n";
    }
    xml += playbackXml;
    xml += expressionXml;
    xml += R"xml(    </textExprDef>
)xml";
    xml += R"xml(  </others>
)xml";
    xml += R"xml(  <texts>
    <expression number="1">)xml";
    xml += text;
    xml += R"xml(</expression>
  </texts>
</finale>)xml";

    std::vector<char> buffer(xml.begin(), xml.end());
    auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    MusxInstance<others::MeasureExprAssign> assignment;
    if (assignmentTopStaff) {
        auto mutableAssignment = std::make_shared<others::MeasureExprAssign>(document, SCORE_PARTID, EnigmaBase::ShareMode::All, Cmper{1}, Inci{0});
        mutableAssignment->textExprId = 1;
        mutableAssignment->staffAssign = static_cast<StaffCmper>(others::StaffList::FloatingValues::TopStaff);
        assignment = mutableAssignment;
    }
    return {
        document,
        document->getOthers()->get<others::TextExpressionDef>(SCORE_PARTID, 1),
        assignment,
    };
}

static ShapeExpressionContext makeShapeExpressionContext(
    ExpressionCategoryType categoryType = ExpressionCategoryType::Invalid, const std::string& playbackXml = {}, bool assignmentTopStaff = false)
{
    std::string xml = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<finale>
  <others>
)xml";
    xml += categoryXml(categoryType);
    xml += R"xml(    <shapeExprDef cmper="1">
)xml";
    if (categoryType != ExpressionCategoryType::Invalid) {
        xml += "      <categoryID>" + std::to_string(static_cast<int>(categoryType)) + "</categoryID>\n";
    }
    xml += playbackXml;
    xml += R"xml(    </shapeExprDef>
)xml";
    xml += R"xml(  </others>
</finale>)xml";

    std::vector<char> buffer(xml.begin(), xml.end());
    auto document = musx::factory::DocumentFactory::create<denigma::MusxReader>(buffer);
    MusxInstance<others::MeasureExprAssign> assignment;
    if (assignmentTopStaff) {
        auto mutableAssignment = std::make_shared<others::MeasureExprAssign>(document, SCORE_PARTID, EnigmaBase::ShareMode::All, Cmper{1}, Inci{0});
        mutableAssignment->shapeExprId = 1;
        mutableAssignment->staffAssign = static_cast<StaffCmper>(others::StaffList::FloatingValues::TopStaff);
        assignment = mutableAssignment;
    }
    return {
        document,
        document->getOthers()->get<others::ShapeExpressionDef>(SCORE_PARTID, 1),
        assignment,
    };
}

static ExpressionClassification classifyTextExpression(const std::string& text, ExpressionCategoryType categoryType = ExpressionCategoryType::Invalid)
{
    return classifyExpression(makeTextExpressionContext(text, categoryType).def);
}

static std::string tempoPlaybackXml(int bpm = 120, int beatUnitEdu = 1024)
{
    return "      <playType>time</playType>\n"
           "      <value>"
           + std::to_string(bpm)
           + "</value>\n"
             "      <auxdata1>"
           + std::to_string(beatUnitEdu) + "</auxdata1>\n";
}

static MusxInstance<others::MeasureExprAssign> makeStaffTextAssignment(
    const DocumentPtr& document, Cmper textExpressionId, StaffCmper staff, Inci inci = Inci{1})
{
    auto assignment = std::make_shared<others::MeasureExprAssign>(document, SCORE_PARTID, EnigmaBase::ShareMode::All, Cmper{1}, inci);
    assignment->textExprId = textExpressionId;
    assignment->staffAssign = staff;
    return assignment;
}

static std::string makeGlyphText(std::u8string_view glyphs)
{
    std::string result;
    utils::appendUtf8(result, glyphs);
    return result;
}

} // namespace

TEST(ExpressionClassification, ClassifiesConcreteDynamicsAndCarriesSurroundingText)
{
    const auto result = classifyTextExpression("sub. pp possibile", ExpressionCategoryType::Dynamics);

    EXPECT_EQ(result.type, ExpressionType::Dynamic);
    EXPECT_EQ(result.basis, ClassificationBasis::FinaleCategoryConfirmed);
    const auto dynamicIt = std::find_if(
        result.runs.begin(), result.runs.end(), [](const expression::RunClassification& run) { return run.as<dynamics::Mark>() != nullptr; });
    ASSERT_NE(dynamicIt, result.runs.end());
    EXPECT_EQ(dynamicIt->as<dynamics::Mark>()->dynamic, dynamics::Dynamic::pp);
    ASSERT_EQ(result.runs.size(), 3u);
    ASSERT_NE(result.runs[0].as<expression::GenericText>(), nullptr);
    EXPECT_EQ(result.runs[0].chunk.text, "sub. ");
    ASSERT_NE(result.runs[2].as<expression::GenericText>(), nullptr);
    EXPECT_EQ(result.runs[2].chunk.text, " possibile");
}

TEST(ExpressionClassification, ClassifiesTextExpressionFermataAndBreathMarkSymbols)
{
    const auto fermataContext = makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)U", ExpressionCategoryType::Misc, {}, false, "Maestro", 4095);
    const auto fermata = classifyExpression(fermataContext.def);
    EXPECT_EQ(fermata.type, ExpressionType::Fermata);
    EXPECT_EQ(fermata.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(fermata.fermata().fermata.shape, articulation::Fermata::Shape::Normal);
    EXPECT_EQ(fermata.fermata().fermata.duration, articulation::Fermata::Duration::Auto);
    ASSERT_TRUE(fermata.fermata().glyphName.has_value());
    EXPECT_EQ(*fermata.fermata().glyphName, "fermataAbove");

    const auto breathContext = makeTextExpressionContext("^fontid(0)^size(24)^nfx(0),", ExpressionCategoryType::Misc, {}, false, "Maestro", 4095);
    const auto breath = classifyExpression(breathContext.def);
    EXPECT_EQ(breath.type, ExpressionType::BreathMark);
    EXPECT_EQ(breath.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(breath.breathMark().breathMark.type, articulation::BreathMark::Type::Comma);
    ASSERT_TRUE(breath.breathMark().glyphName.has_value());
    EXPECT_EQ(*breath.breathMark().glyphName, "breathMarkComma");
}

TEST(ExpressionClassification, ClassifiesTextExpressionCaesuraSymbols)
{
    struct ExpectedCaesura
    {
        std::u8string glyph;
        articulation::Caesura::Type type;
        std::string glyphName;
    };
    const std::vector<ExpectedCaesura> cases = {
        {u8"", articulation::Caesura::Type::Normal, "caesura"},
        {u8"", articulation::Caesura::Type::Thick, "caesuraThick"},
        {u8"", articulation::Caesura::Type::Short, "caesuraShort"},
        {u8"", articulation::Caesura::Type::Curved, "caesuraCurved"},
        {u8"", articulation::Caesura::Type::SingleStroke, "caesuraSingleStroke"},
    };
    for (const auto& item : cases) {
        const auto context =
            makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)" + makeGlyphText(item.glyph), ExpressionCategoryType::Misc, {}, false, "Bravura");
        const auto result = classifyExpression(context.def);
        ASSERT_EQ(result.type, ExpressionType::Caesura) << item.glyphName;
        EXPECT_EQ(result.basis, ClassificationBasis::Heuristic) << item.glyphName;
        EXPECT_EQ(result.caesura().caesura.type, item.type) << item.glyphName;
        ASSERT_TRUE(result.caesura().glyphName.has_value()) << item.glyphName;
        EXPECT_EQ(*result.caesura().glyphName, item.glyphName);
    }
}

TEST(ExpressionClassification, ClassifiesStringMuteGlyphExpressions)
{
    struct ExpectedStringMute
    {
        std::u8string_view glyph;
        articulation::StringMute::Type type{};
    };

    const std::vector<ExpectedStringMute> expected = {
        {u8"\uE616", articulation::StringMute::Type::On},
        {u8"\uE617", articulation::StringMute::Type::Off},
    };

    for (const auto& item : expected) {
        const auto context = makeTextExpressionContext(
            "^fontid(0)^size(24)^nfx(0)" + makeGlyphText(item.glyph), ExpressionCategoryType::Misc, {}, false, "Finale Maestro", 4095);
        const auto result = classifyExpression(context.def);
        EXPECT_EQ(result.type, ExpressionType::StringMute);
        EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
        EXPECT_EQ(result.stringMute().type, item.type);
    }
}

TEST(ExpressionClassification, ClassifiesAccordionRegistrationGlyph)
{
    const auto context =
        makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)" + makeGlyphText(u8"\uE8A1"), ExpressionCategoryType::Misc, {}, false, "Bravura");
    const auto result = classifyExpression(context.def);

    ASSERT_EQ(result.type, ExpressionType::AccordionRegistration);
    EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    ASSERT_EQ(result.accordionRegistration().glyphNames.size(), 1u);
    EXPECT_EQ(result.accordionRegistration().glyphNames.front(), "accdnRH3RanksClarinet");
    EXPECT_EQ(result.accordionRegistration().hand, articulation::AccordionRegistration::Hand::Right);
    EXPECT_EQ(result.accordionRegistration().rankCount, articulation::AccordionRegistration::RankCount::Three);
    EXPECT_EQ(result.accordionRegistration().instrumentType, articulation::AccordionRegistration::InstrumentType::Clarinet);
    ASSERT_EQ(result.accordionRegistration().dots.size(), 1u);
    EXPECT_EQ(result.accordionRegistration().dots.front().position, articulation::AccordionRegistration::DotPosition::Middle);
}

TEST(ExpressionClassification, ClassifiesHarpPedalDiagramGlyphSequence)
{
    const auto context = makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)" + makeGlyphText(u8"\uE680\uE681\uE682\uE683\uE682\uE681\uE680\uE682"),
        ExpressionCategoryType::Misc, {}, false, "Bravura");
    const auto result = classifyExpression(context.def);

    ASSERT_EQ(result.type, ExpressionType::HarpDiagram);
    EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(result.harpDiagram().d, expression::HarpDiagram::PedalPosition::Flat);
    EXPECT_EQ(result.harpDiagram().c, expression::HarpDiagram::PedalPosition::Natural);
    EXPECT_EQ(result.harpDiagram().b, expression::HarpDiagram::PedalPosition::Sharp);
    EXPECT_EQ(result.harpDiagram().e, expression::HarpDiagram::PedalPosition::Sharp);
    EXPECT_EQ(result.harpDiagram().f, expression::HarpDiagram::PedalPosition::Natural);
    EXPECT_EQ(result.harpDiagram().g, expression::HarpDiagram::PedalPosition::Flat);
    EXPECT_EQ(result.harpDiagram().a, expression::HarpDiagram::PedalPosition::Sharp);
}

TEST(ExpressionClassification, RejectsIncompleteHarpPedalDiagramGlyphSequence)
{
    const auto context = makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)" + makeGlyphText(u8"\uE680\uE681\uE682\uE683\uE682\uE681\uE680"),
        ExpressionCategoryType::Misc, {}, false, "Bravura");
    const auto result = classifyExpression(context.def);

    EXPECT_EQ(result.type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, ClassifiesKeyboardPedalText)
{
    const std::vector<std::pair<std::string, keyboardpedal::Type>> cases = {
        {"ped.", keyboardpedal::Type::PedalOne},
        {"Ped. I", keyboardpedal::Type::PedalOne},
        {"Ped. 1", keyboardpedal::Type::PedalOne},
        {"sost", keyboardpedal::Type::PedalTwo},
        {"Ped. II", keyboardpedal::Type::PedalTwo},
        {"Ped. 2", keyboardpedal::Type::PedalTwo},
        {"una corda", keyboardpedal::Type::PedalThree},
        {"Ped. III", keyboardpedal::Type::PedalThree},
        {"Ped. 3", keyboardpedal::Type::PedalThree},
        {"*", keyboardpedal::Type::PedalUp},
        {"sempre Ped.", keyboardpedal::Type::PedalOne},
        {"Sost. Ped.", keyboardpedal::Type::PedalTwo},
        {"con Ped.", keyboardpedal::Type::PedalOne},
        {"senza Ped.", keyboardpedal::Type::PedalUp},
        {"Ped. simile", keyboardpedal::Type::PedalOne},
        {"Ped. ad lib.", keyboardpedal::Type::PedalOne},
        {"PED: II", keyboardpedal::Type::PedalTwo},
        {"Sost.-Ped.", keyboardpedal::Type::PedalTwo},
        {"Ped., sempre", keyboardpedal::Type::PedalOne},
    };

    for (const auto& [text, expected] : cases) {
        const auto result = classifyTextExpression(text);
        ASSERT_EQ(result.type, ExpressionType::KeyboardPedal) << text;
        EXPECT_EQ(result.keyboardPedal(), expected) << text;

        const auto sempreResult = classifyTextExpression(text + " sempre");
        ASSERT_EQ(sempreResult.type, ExpressionType::KeyboardPedal) << text << " sempre";
        EXPECT_EQ(sempreResult.keyboardPedal(), expected) << text << " sempre";
    }
}

TEST(ExpressionClassification, ClassifiesKeyboardPedalGlyphs)
{
    const auto classifyGlyphs = [](std::u8string_view glyphs) {
        return classifyExpression(
            makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)" + makeGlyphText(glyphs), ExpressionCategoryType::Misc, {}, false, "Bravura").def);
    };
    const auto expectPedal = [&](std::u8string_view glyphs, keyboardpedal::Type expected) {
        const auto result = classifyGlyphs(glyphs);
        ASSERT_EQ(result.type, ExpressionType::KeyboardPedal);
        EXPECT_EQ(result.keyboardPedal(), expected);
    };

    expectPedal(u8"\uE650", keyboardpedal::Type::PedalOne); // keyboardPedalPed
    expectPedal(u8"\uE651\uE652\uE653\uE654", keyboardpedal::Type::PedalOne);
    expectPedal(u8"\uE650 I", keyboardpedal::Type::PedalOne);
    expectPedal(u8"\uE651\uE652\uE653\uE654 1", keyboardpedal::Type::PedalOne);
    expectPedal(u8"\uE651", keyboardpedal::Type::PedalOne); // keyboardPedalP
    expectPedal(u8"\uE651\uE654", keyboardpedal::Type::PedalOne);
    expectPedal(u8"\uE651 sempre", keyboardpedal::Type::PedalOne);
    expectPedal(u8"\uE650 sempre", keyboardpedal::Type::PedalOne);
    expectPedal(u8"\uE650 II", keyboardpedal::Type::PedalTwo);
    expectPedal(u8"\uE659", keyboardpedal::Type::PedalTwo); // keyboardPedalSost
    expectPedal(u8"\uE65A", keyboardpedal::Type::PedalTwo); // keyboardPedalS
    expectPedal(u8"\uE659 sempre", keyboardpedal::Type::PedalTwo);
    expectPedal(u8"\uE650 3", keyboardpedal::Type::PedalThree);
    expectPedal(u8"\uE655", keyboardpedal::Type::PedalUp); // keyboardPedalUp
    expectPedal(u8"\uE655 sempre", keyboardpedal::Type::PedalUp);
    expectPedal(u8"\uE656", keyboardpedal::Type::HalfPedal);
    expectPedal(u8"\uE65B", keyboardpedal::Type::HalfPedal);
    expectPedal(u8"\uE65C", keyboardpedal::Type::HalfPedal);
    expectPedal(u8"\uE657", keyboardpedal::Type::PedalUpNotch);
    expectPedal(u8"\uE65D", keyboardpedal::Type::PedalUpSpecial);
    expectPedal(u8"\uE672", keyboardpedal::Type::HookStart);
    expectPedal(u8"\uE673", keyboardpedal::Type::HookEnd);
    expectPedal(u8"\uE658", keyboardpedal::Type::Hyphen);
}

TEST(ExpressionClassification, DoesNotClassifyKeyboardPedalPictograms)
{
    const auto result = classifyExpression(
        makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)" + makeGlyphText(u8"\uE660"), ExpressionCategoryType::Misc, {}, false, "Bravura").def);
    EXPECT_EQ(result.type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, RequiresSingleCodepointForTextExpressionSymbolClassification)
{
    const auto fermataContext = makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)UU", ExpressionCategoryType::Misc, {}, false, "Maestro", 4095);
    const auto fermata = classifyExpression(fermataContext.def);
    EXPECT_EQ(fermata.type, ExpressionType::GenericText);
    EXPECT_EQ(fermata.basis, ClassificationBasis::FinaleCategory);
}

TEST(ExpressionClassification, ClassifiesRelativeDynamicQualifiers)
{
    const auto increase = classifyTextExpression("piu mf", ExpressionCategoryType::Dynamics);

    EXPECT_EQ(increase.type, ExpressionType::Dynamic);
    EXPECT_EQ(firstDynamicMark(increase).dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(firstDynamicQualifier(increase).change, dynamics::Change::RelativeIncrease);

    const auto decrease = classifyTextExpression("menos mf", ExpressionCategoryType::Dynamics);

    EXPECT_EQ(decrease.type, ExpressionType::Dynamic);
    EXPECT_EQ(firstDynamicMark(decrease).dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(firstDynamicQualifier(decrease).change, dynamics::Change::RelativeDecrease);

    const auto gradual = classifyTextExpression("cresc. mf", ExpressionCategoryType::Dynamics);

    EXPECT_EQ(gradual.type, ExpressionType::Dynamic);
    EXPECT_EQ(firstDynamicMark(gradual).dynamic, dynamics::Dynamic::mf);
    EXPECT_EQ(std::none_of(gradual.runs.begin(), gradual.runs.end(),
                  [](const expression::RunClassification& run) { return run.as<expression::DynamicQualifier>() != nullptr; }),
        true);
}

TEST(ExpressionClassification, DoesNotClassifyDynamicCategoryTextAsADynamic)
{
    // The Dynamics category does not make expressive text a dynamic; it only corroborates a spelling.
    // "dolce espr." therefore stays text, while a level written out as a word is still recognized.
    for (const std::string_view text : {"dolce", "dolce espr.", "cantabile"}) {
        const auto result = classifyTextExpression(std::string(text), ExpressionCategoryType::Dynamics);
        ASSERT_EQ(result.type, ExpressionType::ExpressiveText) << text;
        EXPECT_EQ(result.expressiveText().text, text) << text;
    }

    const auto spelledOut = classifyTextExpression("forte", ExpressionCategoryType::Dynamics);
    EXPECT_EQ(spelledOut.type, ExpressionType::Dynamic);
    EXPECT_EQ(firstDynamicMark(spelledOut).dynamic, dynamics::Dynamic::f);
}

TEST(ExpressionClassification, DoesNotFindWordDynamicsInsideALongerPhrase)
{
    // "piano" and "forte" are ordinary words as well as dynamics. A level spelled out names the
    // whole marking; a phrase that merely contains one is a performance instruction.
    for (const std::string_view text : {"inside the piano", "muted piano", "forte only", "col forte", "senza piano"}) {
        const auto result = classifyTextExpression(std::string(text), ExpressionCategoryType::TechniqueText);
        EXPECT_EQ(result.type, ExpressionType::GenericText) << text;
        EXPECT_EQ(result.genericText().text, text) << text;
    }

    // The same phrases stay text even when Finale files them under Dynamics.
    const auto inDynamicsCategory = classifyTextExpression("inside the piano", ExpressionCategoryType::Dynamics);
    EXPECT_EQ(inDynamicsCategory.type, ExpressionType::GenericText);
    EXPECT_EQ(inDynamicsCategory.genericText().text, "inside the piano");
}

TEST(ExpressionClassification, UsesCategoryForTempoTechniqueAndRehearsalText)
{
    const auto tempo = classifyTextExpression("Allegro", ExpressionCategoryType::TempoMarks);
    EXPECT_EQ(tempo.type, ExpressionType::TempoMark);
    EXPECT_EQ(tempo.basis, ClassificationBasis::FinaleCategoryConfirmed);
    EXPECT_EQ(tempo.tempoText().tempo.text, "Allegro");

    const auto tempoAlteration = classifyTextExpression("poco rit.", ExpressionCategoryType::TempoAlterations);
    EXPECT_EQ(tempoAlteration.type, ExpressionType::TempoAlteration);
    EXPECT_EQ(tempoAlteration.basis, ClassificationBasis::FinaleCategory);
    EXPECT_EQ(tempoAlteration.tempoAlteration().tempo.text, "poco rit.");

    const auto technique = classifyTextExpression("sul pont.", ExpressionCategoryType::TechniqueText);
    EXPECT_EQ(technique.type, ExpressionType::TechniqueText);
    EXPECT_EQ(technique.basis, ClassificationBasis::FinaleCategoryConfirmed);
    EXPECT_EQ(technique.techniqueText().type, expression::TechniqueText::Type::SulPonticello);
    EXPECT_EQ(technique.techniqueText().text, "sul pont.");

    const auto rehearsal = classifyTextExpression("A", ExpressionCategoryType::RehearsalMarks);
    EXPECT_EQ(rehearsal.type, ExpressionType::RehearsalMark);
    EXPECT_EQ(rehearsal.basis, ClassificationBasis::FinaleCategory);
    EXPECT_EQ(rehearsal.rehearsalMark().text, "A");
}

TEST(ExpressionClassification, ClassifiesVisualOnlyLegacyMetronomeMarks)
{
    const auto context =
        makeTextExpressionContext("^fontid(0)^size(12)^nfx(0)qd=120", ExpressionCategoryType::TempoMarks, {}, false, "Engraver Text T");
    const auto result = classifyExpression(context.def);

    ASSERT_EQ(result.type, ExpressionType::MetronomeMark);
    EXPECT_EQ(result.basis, ClassificationBasis::FinaleCategoryConfirmed);
    const auto& mark = result.metronomeMark();
    EXPECT_EQ(mark.noteType, NoteType::Quarter);
    EXPECT_EQ(mark.noteGlyphName, "metNoteQuarterUp");
    EXPECT_EQ(mark.augmentationDots, 1);
    EXPECT_EQ(mark.displayedBeatsPerMinute, 120);
    EXPECT_FALSE(mark.tempo.playback);
}

TEST(ExpressionClassification, ClassifiesSmuflMetronomeMarksAcrossFontChanges)
{
    const auto context = makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)&#xECA3;&#xECB7;^fontid(1)^size(12)^nfx(0) . = 72",
        ExpressionCategoryType::Misc, {}, false, "Finale Maestro", 4095, {}, {}, 0, {}, fontDefinitionXml(1, "Times New Roman", 0));
    const auto result = classifyExpression(context.def);

    ASSERT_EQ(result.type, ExpressionType::MetronomeMark);
    EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    const auto& mark = result.metronomeMark();
    EXPECT_EQ(mark.noteType, NoteType::Half);
    EXPECT_EQ(mark.noteGlyphName, "metNoteHalfUp");
    EXPECT_EQ(mark.augmentationDots, 2);
    EXPECT_EQ(mark.displayedBeatsPerMinute, 72);
}

TEST(ExpressionClassification, KeepsMetronomePlaybackSeparateFromTheDisplayedNumber)
{
    const auto context = makeTextExpressionContext(
        "^fontid(0)^size(24)^nfx(0)&#xECA5; = 96", ExpressionCategoryType::TempoMarks, tempoPlaybackXml(100, 1024), false, "Finale Maestro", 4095);
    const auto result = classifyExpression(context.def);

    ASSERT_EQ(result.type, ExpressionType::MetronomeMark);
    const auto& mark = result.metronomeMark();
    EXPECT_EQ(mark.displayedBeatsPerMinute, 96);
    ASSERT_TRUE(mark.tempo.playback);
    EXPECT_EQ(mark.tempo.playback->beatsPerMinute, 100);
    EXPECT_EQ(mark.tempo.playback->beatUnit, 1024);
}

TEST(ExpressionClassification, ReadsAFractionalDisplayedMetronomeNumber)
{
    const auto result = classifyExpression(
        makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)&#xECA5; = 132.5", ExpressionCategoryType::TempoMarks, {}, false, "Finale Maestro", 4095)
            .def);

    ASSERT_EQ(result.type, ExpressionType::MetronomeMark);
    const auto& mark = result.metronomeMark();
    EXPECT_EQ(mark.noteType, NoteType::Quarter);
    EXPECT_DOUBLE_EQ(mark.displayedBeatsPerMinute, 132.5);
}

TEST(ExpressionClassification, RejectsAMalformedDecimalMetronomeNumber)
{
    const std::vector<std::string> malformed = {"132..5", "132.5.5", ".5", "132."};
    for (const auto& number : malformed) {
        const auto result = classifyExpression(makeTextExpressionContext(
            "^fontid(0)^size(24)^nfx(0)&#xECA5; = " + number, ExpressionCategoryType::TempoMarks, {}, false, "Finale Maestro", 4095)
                .def);
        EXPECT_NE(result.type, ExpressionType::MetronomeMark) << number;
    }
}

TEST(ExpressionClassification, MapsEverySimpleMetronomeNoteGlyphToANoteType)
{
    using TestCase = std::pair<std::string, NoteType>;
    const std::vector<TestCase> cases = {
        {"&#xECA0;", NoteType::Breve},
        {"&#xECA1;", NoteType::Breve},
        {"&#xECA2;", NoteType::Whole},
        {"&#xECA3;", NoteType::Half},
        {"&#xECA4;", NoteType::Half},
        {"&#xECA5;", NoteType::Quarter},
        {"&#xECA6;", NoteType::Quarter},
        {"&#xECA7;", NoteType::Eighth},
        {"&#xECA8;", NoteType::Eighth},
        {"&#xECA9;", NoteType::Note16th},
        {"&#xECAA;", NoteType::Note16th},
        {"&#xECAB;", NoteType::Note32nd},
        {"&#xECAC;", NoteType::Note32nd},
        {"&#xECAD;", NoteType::Note64th},
        {"&#xECAE;", NoteType::Note64th},
        {"&#xECAF;", NoteType::Note128th},
        {"&#xECB0;", NoteType::Note128th},
        {"&#xECB1;", NoteType::Note256th},
        {"&#xECB2;", NoteType::Note256th},
        {"&#xECB3;", NoteType::Note512th},
        {"&#xECB4;", NoteType::Note512th},
        {"&#xECB5;", NoteType::Note1024th},
        {"&#xECB6;", NoteType::Note1024th},
    };

    for (const auto& [glyph, expected] : cases) {
        const auto result = classifyExpression(makeTextExpressionContext(
            "^fontid(0)^size(24)^nfx(0)" + glyph + "=60", ExpressionCategoryType::TempoMarks, {}, false, "Finale Maestro", 4095)
                .def);
        ASSERT_EQ(result.type, ExpressionType::MetronomeMark) << glyph;
        EXPECT_EQ(result.metronomeMark().noteType, expected) << glyph;
    }
}

TEST(ExpressionClassification, DoesNotExtractMetronomeMarksFromLongerText)
{
    const auto extraText = classifyExpression(makeTextExpressionContext(
        "Allegro ^fontid(0)^size(24)^nfx(0)&#xECA5;=120", ExpressionCategoryType::Invalid, {}, false, "Finale Maestro", 4095)
            .def);
    EXPECT_EQ(extraText.type, ExpressionType::GenericText);

    const auto extraGlyph = classifyExpression(makeTextExpressionContext(
        "^fontid(0)^size(24)^nfx(0)&#xECA5;&#xECA7;=120", ExpressionCategoryType::TempoMarks, {}, false, "Finale Maestro", 4095)
            .def);
    EXPECT_EQ(extraGlyph.type, ExpressionType::TempoMark);

    const auto missingNumber = classifyExpression(
        makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)&#xECA5;=", ExpressionCategoryType::TempoMarks, {}, false, "Finale Maestro", 4095).def);
    EXPECT_EQ(missingNumber.type, ExpressionType::TempoMark);

    const auto splitNumber = classifyExpression(
        makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)&#xECA5;=1 20", ExpressionCategoryType::TempoMarks, {}, false, "Finale Maestro", 4095)
            .def);
    EXPECT_EQ(splitNumber.type, ExpressionType::TempoMark);
}

static ExpressionClassification classifyLegacyMetronomeText(const std::string& glyphs, const std::string& fontName,
    ExpressionCategoryType categoryType = ExpressionCategoryType::TempoMarks, const std::string& playbackXml = {})
{
    return classifyExpression(makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)" + glyphs, categoryType, playbackXml, false, fontName, 4095).def);
}

TEST(ExpressionClassification, ReadsANoteEqualsGlyphFollowedByTupletDigits)
{
    // Maestro 0xF2 draws a quarter note and an equals sign as one glyph; 0xC1 0xA3 0xBC are its
    // small numerals 1, 3 and 0. Finale v27 exports this mark as quarter = 130.
    const auto context = makeTextExpressionContext(
        "^fontid(0)^size(24)^nfx(0)" + makeGlyphText(u8"\u00F2") + "^fontid(0)^size(24)^nfx(0)" + makeGlyphText(u8"\u00C1\u00A3\u00BC"),
        ExpressionCategoryType::TempoMarks, {}, false, "Maestro", 4095);
    const auto result = classifyExpression(context.def);

    ASSERT_EQ(result.type, ExpressionType::MetronomeMark);
    const auto& mark = result.metronomeMark();
    EXPECT_EQ(mark.noteType, NoteType::Quarter);
    EXPECT_EQ(mark.noteGlyphName, "metNoteQuarterUp");
    EXPECT_EQ(mark.augmentationDots, 0u);
    EXPECT_EQ(mark.displayedBeatsPerMinute, 130);
    EXPECT_TRUE(mark.beatsPerMinuteFromGlyphNames);
}

TEST(ExpressionClassification, ReadsANoteEqualsGlyphFollowedByAsciiDigits)
{
    for (const std::string number : {"88", " 88"}) {
        const auto result = classifyLegacyMetronomeText(makeGlyphText(u8"\u00F2") + number, "Maestro");
        ASSERT_EQ(result.type, ExpressionType::MetronomeMark) << number;
        EXPECT_EQ(result.metronomeMark().noteType, NoteType::Quarter) << number;
        EXPECT_EQ(result.metronomeMark().displayedBeatsPerMinute, 88) << number;
        EXPECT_FALSE(result.metronomeMark().beatsPerMinuteFromGlyphNames) << number;
    }

    const auto context = makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)" + makeGlyphText(u8"\u00F2") + "^fontid(1)^size(12)^nfx(0) 88",
        ExpressionCategoryType::TempoMarks, {}, false, "Maestro", 4095, {}, {}, 0, {}, fontDefinitionXml(1, "Times New Roman", 0));
    const auto split = classifyExpression(context.def);
    ASSERT_EQ(split.type, ExpressionType::MetronomeMark);
    const auto& mark = split.metronomeMark();
    EXPECT_EQ(mark.displayedBeatsPerMinute, 88);
    ASSERT_TRUE(mark.noteFont);
    EXPECT_EQ(mark.noteFont->getName(), "Maestro");
    ASSERT_TRUE(mark.beatsPerMinuteFont);
    EXPECT_EQ(mark.beatsPerMinuteFont->getName(), "Times New Roman");
}

TEST(ExpressionClassification, KeepsPlaybackSeparateFromANoteEqualsGlyphNumber)
{
    const auto result =
        classifyLegacyMetronomeText(makeGlyphText(u8"\u00F2") + "66", "Maestro", ExpressionCategoryType::TempoMarks, tempoPlaybackXml(80, 1024));

    ASSERT_EQ(result.type, ExpressionType::MetronomeMark);
    EXPECT_EQ(result.metronomeMark().displayedBeatsPerMinute, 66);
    ASSERT_TRUE(result.metronomeMark().tempo.playback);
    EXPECT_EQ(result.metronomeMark().tempo.playback->beatsPerMinute, 80);
}

TEST(ExpressionClassification, ReadsLegacyNoteAndEqualsGlyphs)
{
    // Maestro maps "q" to a plain quarter note, "k" to an augmentation dot and 0xC8 to an equals sign.
    const auto plain = classifyLegacyMetronomeText("q" + makeGlyphText(u8"\u00C8") + "120", "Maestro");
    ASSERT_EQ(plain.type, ExpressionType::MetronomeMark);
    EXPECT_EQ(plain.metronomeMark().noteType, NoteType::Quarter);
    EXPECT_EQ(plain.metronomeMark().noteGlyphName, "metNoteQuarterUp");
    EXPECT_EQ(plain.metronomeMark().augmentationDots, 0u);
    EXPECT_EQ(plain.metronomeMark().displayedBeatsPerMinute, 120);

    const auto dotted = classifyLegacyMetronomeText("qk" + makeGlyphText(u8"\u00C8") + "80", "Maestro");
    ASSERT_EQ(dotted.type, ExpressionType::MetronomeMark);
    EXPECT_EQ(dotted.metronomeMark().noteType, NoteType::Quarter);
    EXPECT_EQ(dotted.metronomeMark().augmentationDots, 1u);
    EXPECT_EQ(dotted.metronomeMark().displayedBeatsPerMinute, 80);
}

TEST(ExpressionClassification, ReadsNoteEqualsGlyphsInEachFontThatHasOne)
{
    for (const std::string fontName : {"Maestro Wide", "Petrucci"}) {
        const auto result = classifyLegacyMetronomeText(makeGlyphText(u8"\u00F2\u00C1\u00A3\u00BC"), fontName);
        ASSERT_EQ(result.type, ExpressionType::MetronomeMark) << fontName;
        EXPECT_EQ(result.metronomeMark().displayedBeatsPerMinute, 130) << fontName;
    }

    // Fonts without a SMuFL mapping still read the glyph when the numerals are ASCII.
    const auto sonata = classifyLegacyMetronomeText(makeGlyphText(u8"\u00F2") + "120", "Sonata");
    ASSERT_EQ(sonata.type, ExpressionType::MetronomeMark);
    EXPECT_EQ(sonata.metronomeMark().noteType, NoteType::Quarter);
    EXPECT_EQ(sonata.metronomeMark().displayedBeatsPerMinute, 120);
    EXPECT_NE(classifyLegacyMetronomeText(makeGlyphText(u8"\u00F2\u00C1\u00AA\u00BC"), "Sonata").type, ExpressionType::MetronomeMark);

    const auto graceNotes = classifyLegacyMetronomeText("D60", "FJHGraceNotes");
    ASSERT_EQ(graceNotes.type, ExpressionType::MetronomeMark);
    EXPECT_EQ(graceNotes.metronomeMark().noteType, NoteType::Half);
    EXPECT_EQ(graceNotes.metronomeMark().noteGlyphName, "metNoteHalfUp");
    EXPECT_EQ(graceNotes.metronomeMark().displayedBeatsPerMinute, 60);

    // In this music-text font the same glyph may be followed by a typed equals sign or not.
    for (const std::string separator : {"", "="}) {
        const auto result = classifyLegacyMetronomeText(makeGlyphText(u8"\u008B") + separator + "120", "Broadway Copyist Text");
        ASSERT_EQ(result.type, ExpressionType::MetronomeMark) << separator;
        EXPECT_EQ(result.metronomeMark().noteType, NoteType::Quarter) << separator;
        EXPECT_EQ(result.metronomeMark().displayedBeatsPerMinute, 120) << separator;
    }
}

TEST(ExpressionClassification, DoesNotReadANoteEqualsGlyphOutsideACompleteEquation)
{
    const auto noteEquals = makeGlyphText(u8"\u00F2");
    EXPECT_NE(classifyLegacyMetronomeText(noteEquals + "120", "EngraverFontSet").type, ExpressionType::MetronomeMark);
    EXPECT_NE(
        classifyLegacyMetronomeText("Allegro " + noteEquals + "120", "Maestro", ExpressionCategoryType::Invalid).type, ExpressionType::MetronomeMark);
    EXPECT_NE(classifyLegacyMetronomeText(noteEquals, "Maestro").type, ExpressionType::MetronomeMark);
    EXPECT_NE(classifyLegacyMetronomeText(noteEquals + noteEquals + "120", "Maestro").type, ExpressionType::MetronomeMark);
    // The glyph already draws the equals sign, so a dot after it does not dot the note.
    EXPECT_NE(classifyLegacyMetronomeText(noteEquals + "k120", "Maestro").type, ExpressionType::MetronomeMark);
}

TEST(ExpressionClassification, StrongCategoriesOverrideTextHeuristics)
{
    const auto rehearsal = classifyTextExpression("p", ExpressionCategoryType::RehearsalMarks);
    EXPECT_EQ(rehearsal.type, ExpressionType::RehearsalMark);
    EXPECT_EQ(rehearsal.basis, ClassificationBasis::FinaleCategory);

    // The Dynamics category is not one of the strong ones: it cannot make "Allegro" a dynamic.
    const auto dynamic = classifyTextExpression("Allegro", ExpressionCategoryType::Dynamics);
    EXPECT_EQ(dynamic.type, ExpressionType::GenericText);

    const auto tempoMark = classifyTextExpression("rit.", ExpressionCategoryType::TempoMarks);
    EXPECT_EQ(tempoMark.type, ExpressionType::TempoAlteration);
    EXPECT_EQ(tempoMark.basis, ClassificationBasis::FinaleCategoryCorrected);

    const auto tempoAlteration = classifyTextExpression("Allegro", ExpressionCategoryType::TempoAlterations);
    EXPECT_EQ(tempoAlteration.type, ExpressionType::TempoMark);
    EXPECT_EQ(tempoAlteration.basis, ClassificationBasis::FinaleCategoryCorrected);
}

TEST(ExpressionClassification, CorrectsWeakCategoriesWithHeuristics)
{
    const auto technique = classifyTextExpression("Pizz.", ExpressionCategoryType::ExpressiveText);
    EXPECT_EQ(technique.type, ExpressionType::TechniqueText);
    EXPECT_EQ(technique.basis, ClassificationBasis::FinaleCategoryCorrected);
    EXPECT_EQ(technique.techniqueText().type, expression::TechniqueText::Type::Pizzicato);
    EXPECT_EQ(technique.techniqueText().text, "Pizz.");

    const auto tempoAlteration = classifyTextExpression("Rit.", ExpressionCategoryType::Invalid);
    EXPECT_EQ(tempoAlteration.type, ExpressionType::GenericText);
    EXPECT_EQ(tempoAlteration.basis, ClassificationBasis::FallbackToGenericText);
    EXPECT_EQ(tempoAlteration.genericText().text, "Rit.");

    const auto tempoMark = classifyTextExpression("Allegro", ExpressionCategoryType::Invalid);
    EXPECT_EQ(tempoMark.type, ExpressionType::GenericText);
    EXPECT_EQ(tempoMark.basis, ClassificationBasis::FallbackToGenericText);
    EXPECT_EQ(tempoMark.genericText().text, "Allegro");
}

TEST(ExpressionClassification, ClassifiesStringTechniqueTokens)
{
    struct ExpectedTechnique
    {
        const char* text{};
        expression::TechniqueText::Type type{};
    };

    const std::vector<ExpectedTechnique> expected = {
        {"arco", expression::TechniqueText::Type::Arco},
        {"pizz", expression::TechniqueText::Type::Pizzicato},
        {"pizz.", expression::TechniqueText::Type::Pizzicato},
        {"col legno", expression::TechniqueText::Type::ColLegno},
        {"col legno.", expression::TechniqueText::Type::ColLegno},
        {"c. legno.", expression::TechniqueText::Type::ColLegno},
        {"col legno batt.", expression::TechniqueText::Type::ColLegnoBattuto},
        {"c. legno battuto", expression::TechniqueText::Type::ColLegnoBattuto},
        {"col legno tratt.", expression::TechniqueText::Type::ColLegnoTratto},
        {"c. legno tratto", expression::TechniqueText::Type::ColLegnoTratto},
        {"sul pont.", expression::TechniqueText::Type::SulPonticello},
        {"s. pont", expression::TechniqueText::Type::SulPonticello},
        {"sul tasto", expression::TechniqueText::Type::SulTasto},
        {"s. tasto.", expression::TechniqueText::Type::SulTasto},
        {"flaut", expression::TechniqueText::Type::Flautando},
        {"flaut.", expression::TechniqueText::Type::Flautando},
        {"flautando", expression::TechniqueText::Type::Flautando},
        {"ordinario", expression::TechniqueText::Type::Ordinario},
        {"ord", expression::TechniqueText::Type::Ordinario},
        {"ord.", expression::TechniqueText::Type::Ordinario},
        {"straight mute", expression::TechniqueText::Type::StraightMute},
        {"straight", expression::TechniqueText::Type::StraightMute},
        {"metal mute", expression::TechniqueText::Type::StraightMute},
        {"wood mute", expression::TechniqueText::Type::StraightMute},
        {"fiber mute", expression::TechniqueText::Type::StraightMute},
        {"fibre mute", expression::TechniqueText::Type::StraightMute},
        {"cup mute", expression::TechniqueText::Type::CupMute},
        {"cup", expression::TechniqueText::Type::CupMute},
        {"harmon mute", expression::TechniqueText::Type::HarmonMute},
        {"wah-wah", expression::TechniqueText::Type::HarmonMute},
        {"plunger mute", expression::TechniqueText::Type::PlungerMute},
        {"bucket mute", expression::TechniqueText::Type::BucketMute},
        {"solotone mute", expression::TechniqueText::Type::SolotoneMute},
        {"stop mute", expression::TechniqueText::Type::StopMute},
        {"brass mute", expression::TechniqueText::Type::StopMute},
        {"stopped", expression::TechniqueText::Type::Stopped},
        {"stop", expression::TechniqueText::Type::Stopped},
    };

    for (const auto& item : expected) {
        const auto result = classifyTextExpression(item.text, ExpressionCategoryType::ExpressiveText);
        EXPECT_EQ(result.type, ExpressionType::TechniqueText) << item.text;
        EXPECT_EQ(result.basis, ClassificationBasis::FinaleCategoryCorrected) << item.text;
        EXPECT_EQ(result.techniqueText().type, item.type) << item.text;
        EXPECT_EQ(result.techniqueText().text, item.text) << item.text;
    }
}

TEST(ExpressionClassification, LeavesUnspecifiedMuteTextWithoutTechniqueSemantics)
{
    for (const std::string_view text : {"con sord.", "mute", "muted", "remove mute", "senza sord.", "open"}) {
        const auto result = classifyTextExpression(std::string(text), ExpressionCategoryType::ExpressiveText);
        EXPECT_EQ(result.type, ExpressionType::ExpressiveText) << text;
        EXPECT_EQ(result.expressiveText().text, text) << text;
    }
}

TEST(ExpressionClassification, DoesNotClassifyTremoloTextAsTechnique)
{
    const auto result = classifyTextExpression("tremolo", ExpressionCategoryType::ExpressiveText);
    EXPECT_EQ(result.type, ExpressionType::ExpressiveText);
    EXPECT_EQ(result.basis, ClassificationBasis::FinaleCategory);
    EXPECT_EQ(result.expressiveText().text, "tremolo");
}

TEST(ExpressionClassification, ClassifiesTempoPrimoAsTempoAlteration)
{
    for (const auto* text : {"Tempo I", "tempo primo", "Tempo Iº"}) {
        const auto result = classifyTextExpression(text, ExpressionCategoryType::TempoAlterations);
        EXPECT_EQ(result.type, ExpressionType::TempoAlteration) << text;
        EXPECT_EQ(result.basis, ClassificationBasis::FinaleCategoryConfirmed) << text;

        const auto context = makeTextExpressionContext(text, ExpressionCategoryType::Misc, {}, true);
        const auto assignedResult = classifyExpression(context.assignment);
        EXPECT_EQ(assignedResult.type, ExpressionType::TempoAlteration) << text;
        EXPECT_EQ(assignedResult.basis, ClassificationBasis::Heuristic) << text;
    }
}

TEST(ExpressionClassification, TopStaffAssignmentForcesSystemTextClassification)
{
    const auto tempoMarkContext = makeTextExpressionContext("Andante", ExpressionCategoryType::Misc, {}, true);
    const auto tempoMark = classifyExpression(tempoMarkContext.assignment);
    EXPECT_EQ(tempoMark.type, ExpressionType::TempoMark);
    EXPECT_EQ(tempoMark.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(tempoMark.tempoText().tempo.text, "Andante");

    const auto tempoAlterationContext = makeTextExpressionContext("rit.", ExpressionCategoryType::Misc, {}, true);
    const auto tempoAlteration = classifyExpression(tempoAlterationContext.assignment);
    EXPECT_EQ(tempoAlteration.type, ExpressionType::TempoAlteration);
    EXPECT_EQ(tempoAlteration.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(tempoAlteration.tempoAlteration().tempo.text, "rit.");

    // A floating assignment speaks for the system, so typed letters there are not a dynamic, but
    // glyphs still are.
    const auto typedDynamicContext = makeTextExpressionContext("mf", ExpressionCategoryType::Dynamics, {}, true);
    EXPECT_NE(classifyExpression(typedDynamicContext.assignment).type, ExpressionType::Dynamic);

    const auto dynamicContext = makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)F", ExpressionCategoryType::Misc, {}, true, "Maestro", 4095);
    const auto dynamic = classifyExpression(dynamicContext.assignment);
    EXPECT_EQ(dynamic.type, ExpressionType::Dynamic);
    EXPECT_EQ(dynamic.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(firstDynamicMark(dynamic).dynamic, dynamics::Dynamic::mf);

    const auto rehearsalContext = makeTextExpressionContext("AA", ExpressionCategoryType::Misc, {}, true);
    const auto rehearsal = classifyExpression(rehearsalContext.assignment);
    EXPECT_EQ(rehearsal.type, ExpressionType::RehearsalMark);
    EXPECT_EQ(rehearsal.basis, ClassificationBasis::Heuristic);

    const auto numericRehearsalContext = makeTextExpressionContext("27", ExpressionCategoryType::Misc, {}, true);
    const auto numericRehearsal = classifyExpression(numericRehearsalContext.assignment);
    EXPECT_EQ(numericRehearsal.type, ExpressionType::RehearsalMark);
    EXPECT_EQ(numericRehearsal.basis, ClassificationBasis::Heuristic);

    const auto fallbackContext = makeTextExpressionContext("cantabile", ExpressionCategoryType::Misc, {}, true);
    const auto fallback = classifyExpression(fallbackContext.assignment);
    EXPECT_EQ(fallback.type, ExpressionType::TempoMark);
    EXPECT_EQ(fallback.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(fallback.tempoText().tempo.text, "cantabile");
}

TEST(ExpressionClassification, NumericTextWithoutTopStaffRemainsGeneric)
{
    const auto result = classifyTextExpression("27", ExpressionCategoryType::Misc);
    EXPECT_EQ(result.type, ExpressionType::GenericText);
    EXPECT_EQ(result.basis, ClassificationBasis::FinaleCategory);
    EXPECT_EQ(result.genericText().text, "27");
}

TEST(ExpressionClassification, BatchClassificationPropagatesTopStaffSystemTextByDefinition)
{
    const auto tempoAlterationContext = makeTextExpressionContext("rit.", ExpressionCategoryType::Misc, {}, true);
    const auto realStaffTempoAlteration = makeStaffTextAssignment(tempoAlterationContext.document, 1, 1);
    MusxInstanceList<others::MeasureExprAssign> tempoAlterationAssignments(tempoAlterationContext.document, SCORE_PARTID);
    tempoAlterationAssignments.push_back(realStaffTempoAlteration);
    tempoAlterationAssignments.push_back(tempoAlterationContext.assignment);

    const auto singleRealStaffResult = classifyExpression(realStaffTempoAlteration);
    EXPECT_EQ(singleRealStaffResult.type, ExpressionType::GenericText);

    const auto tempoAlterationResults = classifyExpressionAssignments(tempoAlterationAssignments);
    ASSERT_EQ(tempoAlterationResults.size(), 2);
    EXPECT_EQ(tempoAlterationResults[0].classification.type, ExpressionType::TempoAlteration);
    EXPECT_EQ(tempoAlterationResults[0].classification.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(tempoAlterationResults[1].classification.type, ExpressionType::TempoAlteration);
    EXPECT_EQ(tempoAlterationResults[1].classification.basis, ClassificationBasis::Heuristic);

    const auto rehearsalContext = makeTextExpressionContext("27", ExpressionCategoryType::Misc, {}, true);
    const auto realStaffRehearsal = makeStaffTextAssignment(rehearsalContext.document, 1, 1);
    MusxInstanceList<others::MeasureExprAssign> rehearsalAssignments(rehearsalContext.document, SCORE_PARTID);
    rehearsalAssignments.push_back(realStaffRehearsal);
    rehearsalAssignments.push_back(rehearsalContext.assignment);

    const auto rehearsalResults = classifyExpressionAssignments(rehearsalAssignments);
    ASSERT_EQ(rehearsalResults.size(), 2);
    EXPECT_EQ(rehearsalResults[0].classification.type, ExpressionType::RehearsalMark);
    EXPECT_EQ(rehearsalResults[0].classification.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(rehearsalResults[1].classification.type, ExpressionType::RehearsalMark);
    EXPECT_EQ(rehearsalResults[1].classification.basis, ClassificationBasis::Heuristic);
}

TEST(ExpressionClassification, ClassifiesSystemExpressionWithRehearsalMarkStyleAsRehearsalMark)
{
    const auto rehearsalContext = makeTextExpressionContext(
        "Dolce", ExpressionCategoryType::Misc, {}, true, "Times New Roman", 0, "      <rehearsalMarkStyle>letters</rehearsalMarkStyle>\n");
    const auto rehearsal = classifyExpression(rehearsalContext.assignment);

    EXPECT_EQ(rehearsal.type, ExpressionType::RehearsalMark);
    EXPECT_EQ(rehearsal.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(rehearsal.rehearsalMark().text, "Dolce");
}

TEST(ExpressionClassification, ExtractsTextExpressionTempoPlayback)
{
    const auto context = makeTextExpressionContext("Allegro", ExpressionCategoryType::Misc, tempoPlaybackXml(132, 1024));
    const auto result = classifyExpression(context.def);

    EXPECT_EQ(result.type, ExpressionType::TempoMark);
    EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(result.tempoText().tempo.text, "Allegro");
    ASSERT_TRUE(result.tempoText().tempo.playback);
    EXPECT_EQ(result.tempoText().tempo.playback->beatsPerMinute, 132);
    EXPECT_EQ(result.tempoText().tempo.playback->beatUnit, 1024);
}

TEST(ExpressionClassification, TempoPlaybackOverridesTextExpressionCategory)
{
    const auto context = makeTextExpressionContext("dolce", ExpressionCategoryType::Dynamics, tempoPlaybackXml(88, 1024));
    const auto result = classifyExpression(context.def);

    EXPECT_EQ(result.type, ExpressionType::TempoMark);
    EXPECT_EQ(result.basis, ClassificationBasis::FinaleCategoryCorrected);
    EXPECT_EQ(result.tempoText().tempo.text, "dolce");
    ASSERT_TRUE(result.tempoText().tempo.playback);
    EXPECT_EQ(result.tempoText().tempo.playback->beatsPerMinute, 88);
    EXPECT_EQ(result.tempoText().tempo.playback->beatUnit, 1024);
}

TEST(ExpressionClassification, ClassifiesShapeExpressionTempoPlayback)
{
    const auto context = makeShapeExpressionContext(ExpressionCategoryType::TempoMarks, tempoPlaybackXml(96, 512));
    const auto result = classifyExpression(context.def);

    EXPECT_EQ(result.type, ExpressionType::TempoMark);
    EXPECT_EQ(result.basis, ClassificationBasis::FinaleCategoryConfirmed);
    ASSERT_TRUE(result.tempoText().tempo.playback);
    EXPECT_EQ(result.tempoText().tempo.playback->beatsPerMinute, 96);
    EXPECT_EQ(result.tempoText().tempo.playback->beatUnit, 512);
}

TEST(ExpressionClassification, ExecutableShapeLeavesNoPlaybackTempo)
{
    const auto playbackXml = tempoPlaybackXml(132, 1024) + "      <execShape>5</execShape>\n";
    const auto text = classifyExpression(makeTextExpressionContext("Allegro", ExpressionCategoryType::TempoMarks, playbackXml).def);
    EXPECT_EQ(text.tempoText().tempo.text, "Allegro");
    EXPECT_FALSE(text.tempoText().tempo.playback);

    const auto shape = classifyExpression(makeShapeExpressionContext(ExpressionCategoryType::TempoMarks, playbackXml).def);
    EXPECT_EQ(shape.type, ExpressionType::TempoMark);
    EXPECT_FALSE(shape.tempoText().tempo.playback);
}

TEST(ExpressionClassification, SuppressesUnrecognizedShapeExpression)
{
    const auto context = makeShapeExpressionContext();
    const auto result = classifyExpression(context.def);

    EXPECT_EQ(result.type, ExpressionType::Suppress);
}

static std::string centeredExpressionXml()
{
    return "      <horzMeasExprAlign>centerOverMusic</horzMeasExprAlign>\n"
           "      <horzExprAlign>center</horzExprAlign>\n";
}

static ExpressionClassification classifyMultimeasureRestNumberCandidate(const std::string& text,
    const std::string& expressionXml = centeredExpressionXml(), const std::string& mmRestFontName = "Maestro",
    ExpressionCategoryType categoryType = ExpressionCategoryType::ExpressiveText, const std::string& extraCategoryXml = {})
{
    const auto context =
        makeTextExpressionContext(text, categoryType, {}, false, "Times New Roman", 0, expressionXml, mmRestFontName, 0, extraCategoryXml);
    return classifyExpression(context.def);
}

TEST(ExpressionClassification, ClassifiesMultimeasureRestNumberFromAsciiDigits)
{
    const auto result = classifyMultimeasureRestNumberCandidate("^fontid(1)^size(24)^nfx(0)12");

    ASSERT_EQ(result.type, ExpressionType::MultimeasureRestNumber);
    EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(result.multimeasureRestNumber().number, 12);
}

TEST(ExpressionClassification, TacetWithoutARestIsOrdinaryText)
{
    const std::string text = "^fontid(0)^size(12)^nfx(0)TACET";
    EXPECT_EQ(classifyTextExpression(text, ExpressionCategoryType::ExpressiveText).type, ExpressionType::ExpressiveText);
    EXPECT_EQ(classifyTextExpression(text, ExpressionCategoryType::TechniqueText).type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, ClassifiesMultimeasureRestNumberFromTimeSignatureGlyphs)
{
    // Bravura encodes time-signature digits at U+E080-U+E089; U+E081 U+E082 spells "12".
    const auto result =
        classifyMultimeasureRestNumberCandidate("^fontid(1)^size(24)^nfx(0)" + makeGlyphText(u8""), centeredExpressionXml(), "Bravura");

    ASSERT_EQ(result.type, ExpressionType::MultimeasureRestNumber);
    EXPECT_EQ(result.multimeasureRestNumber().number, 12);
}

TEST(ExpressionClassification, ClassifiesMultimeasureRestNumberCenteredOverBarlines)
{
    const auto result =
        classifyMultimeasureRestNumberCandidate("^fontid(1)^size(24)^nfx(0)7", "      <horzMeasExprAlign>centerOverBarlines</horzMeasExprAlign>\n"
                                                                               "      <horzExprAlign>center</horzExprAlign>\n");

    ASSERT_EQ(result.type, ExpressionType::MultimeasureRestNumber);
    EXPECT_EQ(result.multimeasureRestNumber().number, 7);
}

TEST(ExpressionClassification, ClassifiesMultimeasureRestNumberThatTracksItsCategory)
{
    // Marking categories synchronize the positioning stored on each expression definition rather
    // than overriding it, so useCategoryPos accompanies the definition's own centered values. This
    // is the shape Finale writes for a category-managed expression.
    const auto result = classifyMultimeasureRestNumberCandidate("^fontid(1)^size(24)^nfx(0)23", centeredExpressionXml() + "      <useCategoryPos/>\n",
        "Maestro", ExpressionCategoryType::ExpressiveText,
        "      <horzAlign>centerOverMusic</horzAlign>\n"
        "      <justification>center</justification>\n");

    ASSERT_EQ(result.type, ExpressionType::MultimeasureRestNumber);
    EXPECT_EQ(result.multimeasureRestNumber().number, 23);
}

TEST(ExpressionClassification, RejectsMultimeasureRestNumberWhenOnlyItsCategoryIsCentered)
{
    // If a corrupt file disagrees with its category, the definition is what Finale draws.
    const auto result = classifyMultimeasureRestNumberCandidate("^fontid(1)^size(24)^nfx(0)23", "      <useCategoryPos/>\n", "Maestro",
        ExpressionCategoryType::ExpressiveText,
        "      <horzAlign>centerOverMusic</horzAlign>\n"
        "      <justification>center</justification>\n");

    EXPECT_EQ(result.type, ExpressionType::ExpressiveText);
}

TEST(ExpressionClassification, RejectsMultimeasureRestNumberInOtherFont)
{
    // Font id 0 is Times New Roman here, not the document's multimeasure rest font.
    const auto result = classifyMultimeasureRestNumberCandidate("^fontid(0)^size(24)^nfx(0)12");

    EXPECT_EQ(result.type, ExpressionType::ExpressiveText);
}

TEST(ExpressionClassification, RejectsMultimeasureRestNumberThatIsNotCentered)
{
    const auto result =
        classifyMultimeasureRestNumberCandidate("^fontid(1)^size(24)^nfx(0)12", "      <horzMeasExprAlign>leftEdge</horzMeasExprAlign>\n"
                                                                                "      <horzExprAlign>left</horzExprAlign>\n");

    EXPECT_EQ(result.type, ExpressionType::ExpressiveText);
}

TEST(ExpressionClassification, RejectsMultimeasureRestNumberWithNonNumericText)
{
    const auto result = classifyMultimeasureRestNumberCandidate("^fontid(1)^size(24)^nfx(0)12a");

    EXPECT_EQ(result.type, ExpressionType::ExpressiveText);
}

TEST(ExpressionClassification, PrefersRehearsalMarkCategoryOverMultimeasureRestNumber)
{
    const auto result = classifyMultimeasureRestNumberCandidate(
        "^fontid(1)^size(24)^nfx(0)12", centeredExpressionXml(), "Maestro", ExpressionCategoryType::RehearsalMarks);

    EXPECT_EQ(result.type, ExpressionType::RehearsalMark);
}

TEST(ExpressionClassification, ClassifiesMultimeasureRestNumberBeforeSystemTextRehearsalMark)
{
    // A top-staff assignment routes through the system-text path, whose rehearsal-mark heuristic
    // would otherwise claim a bare two-digit number.
    const auto context = makeTextExpressionContext(
        "^fontid(1)^size(24)^nfx(0)12", ExpressionCategoryType::ExpressiveText, {}, true, "Times New Roman", 0, centeredExpressionXml(), "Maestro");
    const auto result = classifyExpression(context.def, context.assignment);

    ASSERT_EQ(result.type, ExpressionType::MultimeasureRestNumber);
    EXPECT_EQ(result.multimeasureRestNumber().number, 12);
}

static std::string staffXml(const std::string& altNotation)
{
    std::string result = "    <staffSpec cmper=\"1\">\n"
                         "      <staffLines>5</staffLines>\n";
    if (!altNotation.empty()) {
        result += "      <altNotation>" + altNotation + "</altNotation>\n";
    }
    result += "    </staffSpec>\n";
    return result;
}

/// Classifies @p text as it would appear on staff 1, which displays measure 1 with @p altNotation.
/// @p configureAssignment adjusts the assignment before it is classified.
static ExpressionClassification classifyMeasureRepeatCountCandidate(const std::string& text, const std::string& altNotation = "oneBarRepeat",
    const std::string& expressionXml = centeredExpressionXml(), ExpressionCategoryType categoryType = ExpressionCategoryType::Misc,
    const std::function<void(others::MeasureExprAssign&)>& configureAssignment = {})
{
    const auto context =
        makeTextExpressionContext(text, categoryType, {}, false, "Times New Roman", 0, expressionXml, {}, 0, {}, staffXml(altNotation));
    auto assignment = std::make_shared<others::MeasureExprAssign>(context.document, SCORE_PARTID, EnigmaBase::ShareMode::All, Cmper{1}, Inci{1});
    assignment->textExprId = 1;
    assignment->staffAssign = StaffCmper{1};
    if (configureAssignment) {
        configureAssignment(*assignment);
    }
    return classifyExpression(assignment);
}

TEST(ExpressionClassification, ClassifiesMeasureRepeatCountOverOneBarRepeat)
{
    const auto result = classifyMeasureRepeatCountCandidate("2");

    ASSERT_EQ(result.type, ExpressionType::MeasureRepeatCount);
    EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    EXPECT_EQ(result.measureRepeatCount().count, 2);
}

TEST(ExpressionClassification, ClassifiesMeasureRepeatCountOverTwoBarRepeat)
{
    const auto result = classifyMeasureRepeatCountCandidate("14", "twoBarRepeat");

    ASSERT_EQ(result.type, ExpressionType::MeasureRepeatCount);
    EXPECT_EQ(result.measureRepeatCount().count, 14);
}

TEST(ExpressionClassification, RejectsMeasureRepeatCountWithoutAlternateNotation)
{
    // The number is what a counter looks like, but the staff draws its own notation here, so there
    // is nothing for the number to be counting.
    const auto result = classifyMeasureRepeatCountCandidate("2", {});

    EXPECT_EQ(result.type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, RejectsMeasureRepeatCountUnderOtherAlternateNotation)
{
    // Slash notation repeats nothing, so a number over it is not counting iterations.
    const auto result = classifyMeasureRepeatCountCandidate("2", "slashBeats");

    EXPECT_EQ(result.type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, RejectsMeasureRepeatCountThatIsNotCentered)
{
    const auto result = classifyMeasureRepeatCountCandidate("2", "oneBarRepeat",
        "      <horzMeasExprAlign>leftEdge</horzMeasExprAlign>\n"
        "      <horzExprAlign>left</horzExprAlign>\n");

    EXPECT_EQ(result.type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, RejectsMeasureRepeatCountWithNonNumericText)
{
    const auto result = classifyMeasureRepeatCountCandidate("2x");

    EXPECT_EQ(result.type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, RejectsMeasureRepeatCountOfZero)
{
    // MNX and convention alike start the count at the first repeated bar, so zero counts nothing.
    const auto result = classifyMeasureRepeatCountCandidate("0");

    EXPECT_EQ(result.type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, PrefersRehearsalMarkCategoryOverMeasureRepeatCount)
{
    const auto result = classifyMeasureRepeatCountCandidate("2", "oneBarRepeat", centeredExpressionXml(), ExpressionCategoryType::RehearsalMarks);

    EXPECT_EQ(result.type, ExpressionType::RehearsalMark);
}

TEST(ExpressionClassification, RejectsMeasureRepeatCountAssignedThroughStaffList)
{
    // One assignment covering a list of staves marks the passage rather than the notation of the
    // staff it happens to resolve to.
    const auto result = classifyMeasureRepeatCountCandidate("2", "oneBarRepeat", centeredExpressionXml(), ExpressionCategoryType::Misc,
        [](others::MeasureExprAssign& assignment) { assignment.staffList = 1; });

    EXPECT_EQ(result.type, ExpressionType::GenericText);
}

TEST(ExpressionClassification, ClassifiesMeasureRepeatCountOnHiddenAssignment)
{
    // Whether a marking is drawn is the consumer's business, so a hidden assignment is still
    // classified as what it is.
    const auto result = classifyMeasureRepeatCountCandidate("2", "oneBarRepeat", centeredExpressionXml(), ExpressionCategoryType::Misc,
        [](others::MeasureExprAssign& assignment) { assignment.hidden = true; });

    ASSERT_EQ(result.type, ExpressionType::MeasureRepeatCount);
    EXPECT_EQ(result.measureRepeatCount().count, 2);
}

TEST(ExpressionClassification, ClassifiesMeasureRepeatCountNotAssignedInRequestedPart)
{
    // A part-only assignment is drawn in no part here, which again is for the consumer to filter.
    const auto result = classifyMeasureRepeatCountCandidate("2", "oneBarRepeat", centeredExpressionXml(), ExpressionCategoryType::Misc,
        [](others::MeasureExprAssign& assignment) { assignment.showStaffList = others::MeasureExprAssign::ShowStaffList::PartOnly; });

    ASSERT_EQ(result.type, ExpressionType::MeasureRepeatCount);
    EXPECT_EQ(result.measureRepeatCount().count, 2);
}

TEST(ExpressionClassification, ClassifiesMeasureRepeatCountBeforeSystemTextRehearsalMark)
{
    // A top-staff assignment routes through the system-text path, whose rehearsal-mark heuristic
    // would otherwise claim a bare number. Scroll view resolves the top staff to staff 1.
    const auto context =
        makeTextExpressionContext("2", ExpressionCategoryType::ExpressiveText, {}, true, "Times New Roman", 0, centeredExpressionXml(), {}, 0, {},
            staffXml("oneBarRepeat")
                + "    <instUsed cmper=\"0\" inci=\"0\">\n"
                  "      <inst>1</inst>\n"
                  "    </instUsed>\n");
    const auto result = classifyExpression(context.def, context.assignment);

    ASSERT_EQ(result.type, ExpressionType::MeasureRepeatCount);
    EXPECT_EQ(result.measureRepeatCount().count, 2);
}

TEST(ExpressionClassification, ScopeFollowsTheAssignment)
{
    const auto context = makeTextExpressionContext("Allegro", ExpressionCategoryType::TempoMarks, tempoPlaybackXml(), true);
    EXPECT_EQ(classifyExpressionScope(context.assignment), ExpressionScope::TopStaff);
    EXPECT_TRUE(isFloatingScope(ExpressionScope::TopStaff));
    EXPECT_TRUE(isFloatingScope(ExpressionScope::BottomStaff));
    EXPECT_FALSE(isFloatingScope(ExpressionScope::Staff));
    EXPECT_EQ(classifyExpression(context.assignment).scope, ExpressionScope::TopStaff);

    const auto staffAssignment = makeStaffTextAssignment(context.document, 1, 1);
    EXPECT_EQ(classifyExpressionScope(staffAssignment), ExpressionScope::Staff);
    EXPECT_EQ(classifyExpression(staffAssignment).scope, ExpressionScope::Staff);

    const auto bottomAssignment =
        makeStaffTextAssignment(context.document, 1, static_cast<StaffCmper>(others::StaffList::FloatingValues::BottomStaff));
    EXPECT_EQ(classifyExpressionScope(bottomAssignment), ExpressionScope::BottomStaff);

    EXPECT_EQ(classifyExpression(context.def).scope, ExpressionScope::Unassigned);
}

TEST(ExpressionClassification, SuppressesAssignmentsOnExcludedPartLayers)
{
    setupTestDataPaths();
    denigma::DenigmaContext context(DENIGMA_NAME);
    const auto inputPath = std::filesystem::path("inputs") / "voiced_parts.musx";
    context.inputFilePath = inputPath;
    auto input = denigma::formats::enigmaxml::detail::extractMusxInputData(inputPath, context);
    std::string xml(input.primaryBuffer.begin(), input.primaryBuffer.end());
    const auto othersEnd = xml.find("</others>");
    ASSERT_NE(othersEnd, std::string::npos);
    xml.insert(othersEnd, R"xml(
      <textBlock cmper="100"><textID>100</textID><textTag>expression</textTag></textBlock>
      <textExprDef cmper="100"><textIDKey>100</textIDKey></textExprDef>
    )xml");
    const auto textsEnd = xml.find("</texts>");
    ASSERT_NE(textsEnd, std::string::npos);
    xml.insert(textsEnd, R"xml(<expression number="100">pizz.</expression>)xml");
    input.primaryBuffer.assign(xml.begin(), xml.end());
    constexpr Cmper layerOnePart = 1;
    constexpr Cmper layerTwoPart = 2;
    constexpr Cmper expressionId = 100;
    constexpr int layerTwo = 2;
    constexpr Cmper firstMeasure = 1;
    constexpr StaffCmper staffId = 1;
    constexpr int staffGroup = 1;
    constexpr Cmper singleLayerPart = 4;
    constexpr Cmper emptyMeasure = 25;
    constexpr int layerOne = 1;
    for (const auto policy : {PartVoicingPolicy::Apply, PartVoicingPolicy::Ignore}) {
        const auto document = denigma::createMusxDocument<denigma::MusxReader>(input, context, policy);
        for (const auto partId : {SCORE_PARTID, layerOnePart, layerTwoPart}) {
            const auto makeAssignment = [&](int layer, Inci inci) {
                auto assignment = std::make_shared<others::MeasureExprAssign>(document, partId, EnigmaBase::ShareMode::All, firstMeasure, inci);
                assignment->textExprId = expressionId;
                assignment->staffAssign = staffId;
                assignment->layer = layer;
                assignment->staffGroup = staffGroup;
                return MusxInstance<others::MeasureExprAssign>(assignment);
            };
            const auto layerAssignment = makeAssignment(layerTwo, Inci{0});
            const auto allLayersAssignment = makeAssignment(0, Inci{1});
            const bool excluded = policy == PartVoicingPolicy::Apply && partId == layerOnePart;
            const auto expected = excluded ? ExpressionType::Suppress : ExpressionType::TechniqueText;
            EXPECT_EQ(classifyExpression(layerAssignment).type, expected);
            EXPECT_EQ(
                classifyExpression(document->getOthers()->get<others::TextExpressionDef>(partId, expressionId), layerAssignment).type, expected);
            EXPECT_EQ(classifyExpression(allLayersAssignment).type, ExpressionType::TechniqueText);
            MusxInstanceList<others::MeasureExprAssign> assignments(document, partId);
            assignments.push_back(layerAssignment);
            assignments.push_back(allLayersAssignment);
            const auto flat = classifyExpressionAssignments(assignments);
            ASSERT_EQ(flat.size(), 2u);
            EXPECT_EQ(flat.front().classification.type, expected);
            EXPECT_EQ(flat.back().classification.type, ExpressionType::TechniqueText);
            const auto groups = groupExpressionAssignments(assignments);
            ASSERT_EQ(groups.size(), 1u);
            EXPECT_EQ(groups.front().members.size(), excluded ? 1u : 2u);
            EXPECT_EQ(groups.front().classification.type, ExpressionType::TechniqueText);
        }
        auto emptyAssignment =
            std::make_shared<others::MeasureExprAssign>(document, singleLayerPart, EnigmaBase::ShareMode::All, emptyMeasure, Inci{0});
        emptyAssignment->textExprId = expressionId;
        emptyAssignment->staffAssign = staffId;
        emptyAssignment->layer = layerOne;
        EXPECT_EQ(
            classifyExpression(emptyAssignment).type, policy == PartVoicingPolicy::Apply ? ExpressionType::Suppress : ExpressionType::TechniqueText);
    }
}

TEST(ExpressionClassification, GroupsAssignmentsByStaffGroupAndNamesThemByLowestInci)
{
    const auto context = makeTextExpressionContext("Allegro", ExpressionCategoryType::TempoMarks, tempoPlaybackXml(), true);
    const auto makeGroupMember = [&](StaffCmper staff, Inci inci, int staffGroup, bool partOnly = false) {
        auto member = std::make_shared<others::MeasureExprAssign>(context.document, SCORE_PARTID, EnigmaBase::ShareMode::All, Cmper{1}, inci);
        member->textExprId = 1;
        member->staffAssign = staff;
        member->staffGroup = staffGroup;
        if (partOnly) {
            member->showStaffList = others::MeasureExprAssign::ShowStaffList::PartOnly;
        }
        return MusxInstance<others::MeasureExprAssign>(member);
    };
    const auto top = makeGroupMember(static_cast<StaffCmper>(others::StaffList::FloatingValues::TopStaff), Inci{0}, 1);
    const auto first = makeGroupMember(1, Inci{1}, 1);
    const auto second = makeGroupMember(2, Inci{2}, 1, true);
    const auto lone = makeGroupMember(3, Inci{3}, 0);
    MusxInstanceList<others::MeasureExprAssign> assignments(context.document, SCORE_PARTID);
    assignments.push_back(top);
    assignments.push_back(first);
    assignments.push_back(second);
    assignments.push_back(lone);

    const auto groups = groupExpressionAssignments(assignments);
    ASSERT_EQ(groups.size(), 2);
    EXPECT_TRUE(groups[0].isStaffListGroup());
    EXPECT_EQ(groups[0].staffGroup, 1);
    EXPECT_EQ(groups[0].primary, top);
    // The part-only member is not shown in the score, so the score's group does not draw it.
    ASSERT_EQ(groups[0].members.size(), 2);
    EXPECT_EQ(groups[0].members[1], first);
    EXPECT_EQ(groups[0].classification.type, ExpressionType::TempoMark);
    EXPECT_EQ(groups[0].classification.scope, ExpressionScope::TopStaff);
    EXPECT_FALSE(groups[1].isStaffListGroup());
    EXPECT_EQ(groups[1].primary, lone);
    EXPECT_EQ(groups[1].classification.scope, ExpressionScope::Staff);

    // The flat form keeps every assignment, in input order, with the group's classification and each member's own scope.
    const auto flat = classifyExpressionAssignments(assignments);
    ASSERT_EQ(flat.size(), 4);
    EXPECT_EQ(flat[2].assignment, second);
    EXPECT_EQ(flat[2].classification.type, ExpressionType::TempoMark);
    EXPECT_EQ(flat[2].classification.scope, ExpressionScope::Staff);
}

TEST(ExpressionScan, VisitsOnlyWhatTheFilterAdmits)
{
    // Staves 1 and 2 in Scroll View, and in measure 1, by inci: a floating top-staff assignment, one on each staff, a
    // hidden one on staff 1, and one that only the parts show.
    std::string xml;
    for (const std::string staff : {"1", "2"}) {
        xml += "<staffSpec cmper=\"" + staff + "\"><staffLines>5</staffLines><lineSpace>24</lineSpace></staffSpec>";
    }
    for (const std::string staff : {"1", "2"}) {
        xml += "<instUsed cmper=\"0\" inci=\"" + std::to_string(std::stoi(staff) - 1) + "\"><inst>" + staff
               + "</inst><trackType>staff</trackType><range><startMeas>1</startMeas><endMeas>32767</endMeas><endEdu>2147483647</endEdu></range>"
                 "</instUsed>";
    }
    xml += "<measSpec cmper=\"1\"><width>600</width><beats>4</beats><divbeat>1024</divbeat><hasExpr/></measSpec>";
    int inci = 0;
    for (const std::string placement : {"<staffAssign>-1</staffAssign>", "<staffAssign>1</staffAssign>", "<staffAssign>2</staffAssign>",
             "<staffAssign>1</staffAssign><hidden/>", "<staffAssign>1</staffAssign><showStaffList>partOnly</showStaffList>"}) {
        xml += "<measExprAssign cmper=\"1\" inci=\"" + std::to_string(inci++) + "\"><textExprID>1</textExprID>" + placement + "</measExprAssign>";
    }
    const auto context =
        makeTextExpressionContext("pizz.", ExpressionCategoryType::TechniqueText, {}, false, "Times New Roman", 0, {}, {}, 0, {}, xml);
    const auto measure = context.document->getOthers()->get<others::Measure>(SCORE_PARTID, 1);
    ASSERT_TRUE(measure);

    const auto visited = [&](const ExpressionFilter& filter) {
        std::vector<int> incis;
        EXPECT_TRUE(iterateExpressions(measure, filter, [&](const ScannedExpression& expression) {
            EXPECT_EQ(expression.classification().type, classifyExpression(expression.assignment()).type);
            incis.push_back(expression.assignment()->getInci().value());
            return true;
        }));
        return incis;
    };
    EXPECT_EQ(visited({}), (std::vector<int>{0, 1, 2}));
    EXPECT_EQ(visited({.staffId = std::nullopt, .includeHidden = true}), (std::vector<int>{0, 1, 2, 3}));
    // The floating assignment is on the top staff.
    EXPECT_EQ(visited({.staffId = StaffCmper{1}, .includeHidden = false}), (std::vector<int>{0, 1}));
    EXPECT_EQ(visited({.staffId = StaffCmper{2}, .includeHidden = true}), std::vector<int>{2});

    int visits = 0;
    EXPECT_FALSE(iterateExpressions(measure, {}, [&](const ScannedExpression&) {
        ++visits;
        return false;
    }));
    EXPECT_EQ(visits, 1);

    size_t grouped = 0;
    for (const auto& group : groupExpressionAssignments(measure, {})) {
        grouped += group.members.size();
    }
    EXPECT_EQ(grouped, 3u);
    EXPECT_THROW(iterateExpressions({}, {}, [](const ScannedExpression&) { return true; }), std::invalid_argument);
}

TEST(FormattedTextClassification, SplitsGlyphAndTextRunsAndSnapshotsFonts)
{
    const auto context = makeTextExpressionContext(
        "^fontid(0)^size(12)^nfx(1)Tempo (^fontid(0)^size(24)^nfx(0)" + makeGlyphText(u8"\uECA5") + "^fontid(0)^size(12)^nfx(1)=120)",
        ExpressionCategoryType::TempoMarks, {}, false, "Bravura");
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    EXPECT_EQ(text.plainText, "Tempo (" + makeGlyphText(u8"\uECA5") + "=120)");
    ASSERT_EQ(text.runs.size(), 3);
    EXPECT_EQ(text.runs[0].text, "Tempo (");
    EXPECT_FALSE(text.runs[0].isGlyphRun());
    EXPECT_EQ(text.runs[0].font.name, "Bravura");
    EXPECT_EQ(text.runs[0].font.size, 12);
    EXPECT_TRUE(text.runs[0].font.bold);
    EXPECT_TRUE(text.runs[1].isGlyphRun());
    ASSERT_EQ(text.runs[1].glyphNames.size(), 1);
    EXPECT_EQ(text.runs[1].glyphNames[0], "metNoteQuarterUp");
    EXPECT_EQ(text.runs[1].font.size, 24);
    EXPECT_FALSE(text.runs[1].font.bold);
    EXPECT_TRUE(text.runs[1].font.isSmufl);
    EXPECT_EQ(text.runs[2].text, "=120)");
    EXPECT_TRUE(text.runs[2].font.bold);
}

TEST(FormattedTextClassification, DropsHiddenTextAndSplitsWithinAChunk)
{
    const auto context = makeTextExpressionContext("^fontid(0)^size(12)^nfx(0)a" + makeGlyphText(u8"\uECA5") + "b^fontid(0)^size(12)^nfx(128)hidden",
        ExpressionCategoryType::Misc, {}, false, "Bravura");
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    EXPECT_EQ(text.plainText, "a" + makeGlyphText(u8"\uECA5") + "b");
    ASSERT_EQ(text.runs.size(), 3);
    EXPECT_EQ(text.runs[0].text, "a");
    EXPECT_TRUE(text.runs[1].isGlyphRun());
    EXPECT_EQ(text.runs[2].text, "b");
}

TEST(FormattedTextClassification, ConvertsStandardSymbolFontText)
{
    const auto context = makeTextExpressionContext(
        "^fontid(0)^size(12)^nfx(0)Kurie elehson", ExpressionCategoryType::Misc, {}, false, "Symbol", others::FontDefinition::SYMBOL_CHARSET_MAC);
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    const std::string greek = musx::util::EnigmaString::fromU8(u8"\u039A\u03C5\u03C1\u03B9\u03B5 \u03B5\u03BB\u03B5\u03B7\u03C3\u03BF\u03BD");
    EXPECT_EQ(text.plainText, greek);
    ASSERT_EQ(text.runs.size(), 1);
    EXPECT_EQ(text.runs[0].text, greek);
    EXPECT_EQ(text.runs[0].symbolText, text::SymbolText::Converted);
    EXPECT_FALSE(text.runs[0].isGlyphRun());
}

TEST(FormattedTextClassification, FlagsStandardSymbolFontCodesWithoutAUnicodeCharacter)
{
    // Symbol's 0x60 is a radical extender, a glyph fragment with no Unicode character of its own.
    const auto context = makeTextExpressionContext(
        "^fontid(0)^size(12)^nfx(0)a`b", ExpressionCategoryType::Misc, {}, false, "Symbol", others::FontDefinition::SYMBOL_CHARSET_MAC);
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    ASSERT_EQ(text.runs.size(), 1);
    EXPECT_EQ(text.runs[0].text, musx::util::EnigmaString::fromU8(u8"\u03B1`\u03B2"));
    EXPECT_EQ(text.runs[0].symbolText, text::SymbolText::Unmapped);
}

TEST(FormattedTextClassification, FlagsTextInAnUndescribedSymbolFont)
{
    const auto context = makeTextExpressionContext(
        "^fontid(0)^size(12)^nfx(0)#Anw scw'men", ExpressionCategoryType::Misc, {}, false, "SymbolGreek", others::FontDefinition::SYMBOL_CHARSET_MAC);
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    ASSERT_EQ(text.runs.size(), 1);
    EXPECT_EQ(text.runs[0].text, "#Anw scw'men");
    EXPECT_EQ(text.runs[0].symbolText, text::SymbolText::Unmapped);
}

TEST(FormattedTextClassification, TreatsTextInADescribedLegacyMusicFontAsText)
{
    // A legacy music font that smufl-mapping describes draws ordinary text where its table names no glyph.
    const auto context = makeTextExpressionContext(
        "^fontid(0)^size(12)^nfx(0)Swing", ExpressionCategoryType::Misc, {}, false, "JazzText", others::FontDefinition::SYMBOL_CHARSET_MAC);
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    ASSERT_FALSE(text.runs.empty());
    for (const auto& run : text.runs) {
        EXPECT_EQ(run.symbolText, text::SymbolText::None) << run.text;
    }
}

TEST(FormattedTextClassification, LeavesAFontNamedSymbolWithATextCharsetAlone)
{
    const auto context = makeTextExpressionContext("^fontid(0)^size(12)^nfx(0)Kurie", ExpressionCategoryType::Misc, {}, false, "Symbol");
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    ASSERT_EQ(text.runs.size(), 1);
    EXPECT_EQ(text.runs[0].text, "Kurie");
    EXPECT_EQ(text.runs[0].symbolText, text::SymbolText::None);
}

TEST(FormattedTextClassification, ReportsInsertsAsTheirOwnRuns)
{
    const auto context = makeTextExpressionContext(
        "^fontid(0)^size(12)^nfx(0)B^flat() = ^value()", ExpressionCategoryType::TempoMarks, tempoPlaybackXml(120, 1024), false, "Bravura");
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    EXPECT_EQ(text.plainText, "B" + makeGlyphText(u8"\u266D") + " = 120");
    ASSERT_EQ(text.runs.size(), 4);
    EXPECT_EQ(text.runs[0].text, "B");
    EXPECT_FALSE(text.runs[0].insert);

    // An accidental insert keeps musxdom's Unicode text and names the SMuFL glyph that draws it.
    EXPECT_EQ(text.runs[1].text, makeGlyphText(u8"\u266D"));
    ASSERT_TRUE(text.runs[1].insert);
    EXPECT_EQ(text.runs[1].insert->kind, text::Insert::Kind::Accidental);
    EXPECT_EQ(text.runs[1].insert->command, "flat");
    EXPECT_TRUE(text.runs[1].insert->parameters.empty());
    ASSERT_TRUE(text.runs[1].isGlyphRun());
    EXPECT_EQ(text.runs[1].glyphNames[0], "accidentalFlat");

    EXPECT_EQ(text.runs[2].text, " = ");
    EXPECT_FALSE(text.runs[2].insert);

    EXPECT_EQ(text.runs[3].text, "120");
    ASSERT_TRUE(text.runs[3].insert);
    EXPECT_EQ(text.runs[3].insert->kind, text::Insert::Kind::PlaybackValue);
    EXPECT_EQ(text.runs[3].insert->command, "value");
    EXPECT_FALSE(text.runs[3].isGlyphRun());
}

TEST(FormattedTextClassification, KeepsUnnamedInsertsWithTheirCommand)
{
    const auto context = makeTextExpressionContext("^fontid(0)^size(12)^nfx(0)p. ^page(3)", ExpressionCategoryType::Misc, {}, false, "Bravura");
    const auto text = classifyFormattedText(context.def->getRawTextCtx(SCORE_PARTID));

    ASSERT_EQ(text.runs.size(), 2);
    ASSERT_TRUE(text.runs[1].insert);
    EXPECT_EQ(text.runs[1].insert->kind, text::Insert::Kind::Other);
    EXPECT_EQ(text.runs[1].insert->command, "page");
    ASSERT_EQ(text.runs[1].insert->parameters.size(), 1);
    EXPECT_EQ(text.runs[1].insert->parameters[0], "3");
}

TEST(ExpressionClassification, RecognizesExpressiveTextIndependentlyOfCategory)
{
    for (const auto category : {ExpressionCategoryType::Invalid, ExpressionCategoryType::Misc, ExpressionCategoryType::TechniqueText,
             ExpressionCategoryType::ExpressiveText}) {
        const auto result = classifyTextExpression("dolce", category);
        ASSERT_EQ(result.type, ExpressionType::ExpressiveText);
        EXPECT_EQ(result.expressiveText().text, "dolce");
        const auto expectedBasis = category == ExpressionCategoryType::ExpressiveText  ? ClassificationBasis::FinaleCategoryConfirmed
                                   : category == ExpressionCategoryType::TechniqueText ? ClassificationBasis::FinaleCategoryCorrected
                                                                                       : ClassificationBasis::Heuristic;
        EXPECT_EQ(result.basis, expectedBasis);
    }
    const auto technique = classifyTextExpression("Pizz.", ExpressionCategoryType::ExpressiveText);
    EXPECT_EQ(technique.type, ExpressionType::TechniqueText);
    EXPECT_EQ(classifyTextExpression("mf", ExpressionCategoryType::Misc).type, ExpressionType::GenericText);
    EXPECT_EQ(classifyTextExpression("mf", ExpressionCategoryType::Dynamics).type, ExpressionType::Dynamic);
    EXPECT_EQ(classifyTextExpression("Pizz.", ExpressionCategoryType::Misc).type, ExpressionType::TechniqueText);
}

TEST(ExpressionClassification, RecognizesExpressiveSpellingAndAbbreviationVariants)
{
    for (const std::string text : {"Dolce", "DOLCISSIMO", "dolciss.", "Dolcemente", "Cantabile", "Cantab.", "cantando", "espressivo", "expressivo",
             "expresivo", "espress.", "espr.", "expressif", "espressif", "expressively", "con espressione", "dolce espr.", "dolce e cantabile",
             "molto dolce", "molto espressivo", "  Cantabile.  "}) {
        const auto result = classifyTextExpression(text, ExpressionCategoryType::Misc);
        ASSERT_EQ(result.type, ExpressionType::ExpressiveText) << text;
        EXPECT_EQ(result.expressiveText().text, text);
        EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    }
}

TEST(ExpressionClassification, FallsBackToExpressiveCategoryAndLeavesUnknownMiscTextGeneral)
{
    const auto expressive = classifyTextExpression("some unfamiliar direction", ExpressionCategoryType::ExpressiveText);
    ASSERT_EQ(expressive.type, ExpressionType::ExpressiveText);
    EXPECT_EQ(expressive.basis, ClassificationBasis::FinaleCategory);
    for (const auto category : {ExpressionCategoryType::Invalid, ExpressionCategoryType::Misc, ExpressionCategoryType::TechniqueText}) {
        for (const std::string text : {"some unfamiliar direction", "dolce text extra", "cantilever", "espr. extra"}) {
            const auto result = classifyTextExpression(text, category);
            EXPECT_EQ(result.type, ExpressionType::GenericText) << text;
        }
    }
}

TEST(ExpressionClassification, RecognizesAdditionalExpressiveFamilies)
{
    for (const std::string text : {"leggiero", "leggero", "leggierissimo", "leggerissimo", "leggiermente", "leggermente", "con leggierezza",
             "con leggerezza", "legg.", "grazioso", "con grazia", "teneramente", "con tenerezza", "affettuoso", "con affetto", "con amore", "dolente",
             "doloroso", "con dolore", "giocoso", "scherzando", "appassionato", "con passione"}) {
        const auto result = classifyTextExpression(text, ExpressionCategoryType::Misc);
        ASSERT_EQ(result.type, ExpressionType::ExpressiveText) << text;
        EXPECT_EQ(result.expressiveText().text, text);
        EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    }
}

TEST(ExpressionClassification, IgnoresExpressiveModifiersWhilePreservingDisplayText)
{
    for (const std::string text : {"molto leggiero", "poco dolce", "sempre cantabile", "dolce molto", "espr. sempre", "sempre molto grazioso",
             "con molto amore", "poco appassionato", "molto dolce e cantabile", "  Sempre   LEGGERO.  "}) {
        const auto result = classifyTextExpression(text, ExpressionCategoryType::Misc);
        ASSERT_EQ(result.type, ExpressionType::ExpressiveText) << text;
        EXPECT_EQ(result.expressiveText().text, text);
        EXPECT_EQ(result.basis, ClassificationBasis::Heuristic);
    }
    for (const std::string text : {"molto", "poco sempre", "molto unknown", "dolce extra", "non dolce", "poco allegro", "sempre pizzicato"}) {
        EXPECT_NE(classifyTextExpression(text, ExpressionCategoryType::Misc).type, ExpressionType::ExpressiveText) << text;
    }
}

TEST(ExpressionClassification, RequiresExpressiveCategoryForAmbiguousCharacterText)
{
    for (const std::string text : {"con anima", "con brio", "con fuoco", "molto con brio", "con fuoco sempre"}) {
        const auto expressive = classifyTextExpression(text, ExpressionCategoryType::ExpressiveText);
        ASSERT_EQ(expressive.type, ExpressionType::ExpressiveText) << text;
        EXPECT_EQ(expressive.basis, ClassificationBasis::FinaleCategory);
        EXPECT_EQ(expressive.expressiveText().text, text);
        for (const auto category : {ExpressionCategoryType::Invalid, ExpressionCategoryType::Misc, ExpressionCategoryType::TechniqueText}) {
            EXPECT_EQ(classifyTextExpression(text, category).type, ExpressionType::GenericText) << text;
        }
    }
}

TEST(ExpressionClassification, ClassifiesTypedLettersAsADynamicOnlyUnderDynamics)
{
    for (const std::string text : {"f", "ff", "più f"}) {
        EXPECT_EQ(classifyTextExpression(text, ExpressionCategoryType::Misc).type, ExpressionType::GenericText) << text;
        EXPECT_EQ(classifyTextExpression(text).type, ExpressionType::GenericText) << text;
        EXPECT_EQ(classifyTextExpression(text, ExpressionCategoryType::Dynamics).type, ExpressionType::Dynamic) << text;
    }
    const auto qualified = classifyTextExpression("più f", ExpressionCategoryType::Dynamics);
    EXPECT_EQ(firstDynamicMark(qualified).dynamic, dynamics::Dynamic::f);
    EXPECT_EQ(firstDynamicQualifier(qualified).change, dynamics::Change::RelativeIncrease);

    const auto term = classifyTextExpression("forte", ExpressionCategoryType::Misc);
    EXPECT_EQ(term.type, ExpressionType::Dynamic);
    EXPECT_EQ(firstDynamicMark(term).dynamic, dynamics::Dynamic::f);
}

TEST(ExpressionClassification, DoesNotClassifyEnclosedTypedLettersAsADynamic)
{
    // A boxed letter is a label, such as a rehearsal letter, even when it spells a dynamic.
    const std::string enclosure = R"xml(    <textExpressionEnclosure cmper="1">
      <lineWidth>256</lineWidth>
      <sides>1</sides>
    </textExpressionEnclosure>
)xml";
    for (const std::string text : {"F", "f"}) {
        const auto context = makeTextExpressionContext(
            text, ExpressionCategoryType::Dynamics, {}, false, "Times New Roman", 0, "      <newEnclosure/>\n", {}, 0, {}, enclosure);
        EXPECT_NE(classifyExpression(context.def).type, ExpressionType::Dynamic) << text;
    }
}

TEST(ExpressionClassification, DoesNotClassifyGroupAssignedTypedTextAsADynamic)
{
    EXPECT_NE(classifyTextExpression("ff", ExpressionCategoryType::TempoMarks).type, ExpressionType::Dynamic);
    EXPECT_NE(classifyTextExpression("forte", ExpressionCategoryType::TempoAlterations).type, ExpressionType::Dynamic);

    const auto rehearsalStyled = makeTextExpressionContext(
        "f", ExpressionCategoryType::Dynamics, {}, false, "Times New Roman", 0, "      <rehearsalMarkStyle>letters</rehearsalMarkStyle>\n");
    EXPECT_NE(classifyExpression(rehearsalStyled.def).type, ExpressionType::Dynamic);

    const auto staffListContext = makeTextExpressionContext("f", ExpressionCategoryType::Dynamics);
    auto staffListAssignment =
        std::make_shared<others::MeasureExprAssign>(staffListContext.document, SCORE_PARTID, EnigmaBase::ShareMode::All, Cmper{1}, Inci{0});
    staffListAssignment->textExprId = 1;
    staffListAssignment->staffAssign = 1;
    staffListAssignment->staffList = 1;
    EXPECT_NE(classifyExpression(MusxInstance<others::MeasureExprAssign>(staffListAssignment)).type, ExpressionType::Dynamic);

    // The same typed text assigned to one staff is a dynamic.
    EXPECT_EQ(classifyExpression(makeStaffTextAssignment(staffListContext.document, 1, 1)).type, ExpressionType::Dynamic);

    // Glyphs are a dynamic on their own, whatever the category.
    const auto glyphContext =
        makeTextExpressionContext("^fontid(0)^size(24)^nfx(0)f", ExpressionCategoryType::TempoMarks, {}, false, "Maestro", 4095);
    EXPECT_EQ(classifyExpression(glyphContext.def).type, ExpressionType::Dynamic);
}
