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
#include "denigma/classify/expressions.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "classify/classify.h"
#include "core/denigma.h"
#include "denigma/classify/articulations.h"
#include "utils/stringutils.h"
#include "utils/utf8_iterator.h"

namespace denigma {
namespace classify {

using namespace dynamics;
using namespace expression;

namespace {

using CategoryType = ExpressionCategoryType;

struct ResolvedTextExpression
{
    CategoryType categoryType{CategoryType::Invalid};
    musx::dom::MusxInstance<musx::dom::others::TextExpressionDef> expressionDef;
    musx::util::EnigmaParsingContext rawTextCtx;
    std::string text;
    std::string normalizedText;
    std::string errorMessage;
    /// @brief The text block names no text, so the expression draws nothing.
    bool emptyText{};
    /// @brief What the definition and assignment say about whether typed text may be a dynamic.
    dynamics::RunContext dynamicContext;
};

static std::string normalizeExpressionText(std::string_view text)
{
    std::string result;
    result.reserve(text.size());
    bool previousWasSpace = false;
    for (const char ch : text) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (utils::isSpace(uch)) {
            previousWasSpace = true;
            continue;
        }
        if (previousWasSpace && !result.empty()) {
            result.push_back(' ');
        }
        previousWasSpace = false;
        result.push_back(utils::toLowerCase(ch));
    }
    return result;
}

static ClassificationBasis basisForRecognition(CategoryType categoryType, CategoryType expectedCategory)
{
    if (categoryType == expectedCategory) {
        return ClassificationBasis::FinaleCategoryConfirmed;
    }
    if (categoryType == CategoryType::Invalid || categoryType == CategoryType::Misc) {
        return ClassificationBasis::Heuristic;
    }
    return ClassificationBasis::FinaleCategoryCorrected;
}

static ClassificationBasis basisForSymbolRecognition(CategoryType categoryType)
{
    if (categoryType == CategoryType::Invalid || categoryType == CategoryType::Misc) {
        return ClassificationBasis::Heuristic;
    }
    return ClassificationBasis::FinaleCategoryCorrected;
}

static bool hasCategory(CategoryType categoryType)
{
    return categoryType != CategoryType::Invalid;
}

static bool isWeakTextCategory(CategoryType categoryType)
{
    return categoryType == CategoryType::ExpressiveText || categoryType == CategoryType::TechniqueText || categoryType == CategoryType::Misc;
}

static std::string_view withoutFinalPeriods(std::string_view text)
{
    while (!text.empty() && text.back() == '.') {
        text.remove_suffix(1);
    }
    return text;
}

static musx::util::EnigmaTextChunk sliceChunk(const musx::util::EnigmaTextChunk& chunk, size_t start, size_t length)
{
    auto result = chunk;
    result.text = chunk.text.substr(start, length);
    return result;
}

static musx::util::EnigmaTextChunk sliceChunk(const musx::util::EnigmaTextChunk& chunk, std::span<const char> sourceText)
{
    const auto* chunkStart = chunk.text.data();
    const size_t start = static_cast<size_t>(sourceText.data() - chunkStart);
    return sliceChunk(chunk, start, sourceText.size());
}

static Change qualifierChangeForText(std::string_view text)
{
    bool sawIncrease = false;
    bool sawDecrease = false;
    const auto isBoundary = [](unsigned char ch) { return utils::isSpace(ch) || utils::isPunctuation(ch); };

    for (size_t start = 0; start < text.size();) {
        while (start < text.size() && isBoundary(static_cast<unsigned char>(text[start]))) {
            ++start;
        }
        size_t end = start;
        while (end < text.size() && !isBoundary(static_cast<unsigned char>(text[end]))) {
            ++end;
        }
        if (start < end) {
            const std::string_view token = withoutFinalPeriods(text.substr(start, end - start));
            if (token == "piu" || token == "più") {
                sawIncrease = true;
            } else if (token == "meno" || token == "menos") {
                sawDecrease = true;
            }
        }
        start = end;
    }

    if (sawIncrease == sawDecrease) {
        return Change::Absolute;
    }
    return sawIncrease ? Change::RelativeIncrease : Change::RelativeDecrease;
}

static std::vector<musx::util::EnigmaTextChunk> collectVisibleExpressionChunks(const musx::util::EnigmaParsingContext& rawTextCtx)
{
    std::vector<musx::util::EnigmaTextChunk> result;
    auto chunks =
        rawTextCtx.collectEnigmaTextChunks(musx::util::EnigmaString::EnigmaParsingOptions(musx::util::EnigmaString::AccidentalStyle::Unicode));
    for (auto& chunk : chunks) {
        if (!chunk.styles.font || chunk.styles.font->hidden || chunk.text.empty()) {
            continue;
        }
        result.push_back(std::move(chunk));
    }
    return result;
}

static void appendGenericRun(std::vector<RunClassification>& runs, const musx::util::EnigmaTextChunk& chunk)
{
    if (!chunk.text.empty()) {
        const std::string normalizedText = normalizeExpressionText(chunk.text);
        const Change change = qualifierChangeForText(normalizedText);
        if (change != Change::Absolute) {
            runs.push_back({chunk, ClassificationBasis::Heuristic, DynamicQualifier{change, chunk.text}});
        } else {
            runs.push_back({chunk, ClassificationBasis::FallbackToGenericText, GenericText{chunk.text}});
        }
    }
}

static std::vector<RunClassification> classifyChunkRuns(
    const std::vector<musx::util::EnigmaTextChunk>& chunks, CategoryType categoryType, const dynamics::RunContext& dynamicContext)
{
    std::vector<RunClassification> result;
    for (const auto& chunk : chunks) {
        const auto dynamicSpans = detail::findDynamicSpans(chunk, dynamicContext);
        if (dynamicSpans.empty()) {
            if (auto dynamic = classifyDynamicRun(chunk, dynamicContext)) {
                result.push_back({chunk, basisForRecognition(categoryType, CategoryType::Dynamics), *dynamic});
            } else {
                appendGenericRun(result, chunk);
            }
            continue;
        }

        size_t cursor = 0;
        for (const auto& dynamicSpan : dynamicSpans) {
            const size_t dynamicStart = static_cast<size_t>(dynamicSpan.sourceText.data() - chunk.text.data());
            if (dynamicStart > cursor) {
                appendGenericRun(result, sliceChunk(chunk, cursor, dynamicStart - cursor));
            }
            result.push_back({
                sliceChunk(chunk, dynamicSpan.sourceText),
                basisForRecognition(categoryType, CategoryType::Dynamics),
                dynamicSpan.mark,
            });
            cursor = dynamicStart + dynamicSpan.sourceText.size();
        }
        if (cursor < chunk.text.size()) {
            appendGenericRun(result, sliceChunk(chunk, cursor, chunk.text.size() - cursor));
        }
    }
    return result;
}

/// @brief Classifies the runs of an expression.
///
/// A run is a dynamic only when its text or its glyphs spell one. The Dynamics category corroborates
/// typed letters that spell one and never promotes other text. If it promoted text, expressive
/// directions such as "dolce espr." would become dynamics, and the words beside a real dynamic, as
/// in "più f", would become a second dynamic.
static std::vector<RunClassification> classifyExpressionRuns(const ResolvedTextExpression& resolved)
{
    if (!resolved.rawTextCtx) {
        return {};
    }
    return classifyChunkRuns(collectVisibleExpressionChunks(resolved.rawTextCtx), resolved.categoryType, resolved.dynamicContext);
}

static std::optional<ExpressionClassification> makeDynamicExpression(std::vector<RunClassification> runs, CategoryType categoryType)
{
    const auto dynamicIt =
        std::find_if(runs.begin(), runs.end(), [](const RunClassification& run) { return std::holds_alternative<dynamics::Mark>(run.value); });
    if (dynamicIt == runs.end()) {
        return std::nullopt;
    }

    const auto& dynamicMark = std::get<dynamics::Mark>(dynamicIt->value);

    ExpressionClassification result;
    result.type = ExpressionType::Dynamic;
    // Dynamic::Other is reached only through text that spells a dynamic, so the evidence is the
    // content either way; the category no longer stands in for it.
    result.basis = basisForRecognition(categoryType, CategoryType::Dynamics);
    result.value = dynamicMark;
    result.runs = std::move(runs);
    return result;
}

static bool matchesAny(std::string_view text, const std::initializer_list<std::string_view>& values)
{
    const std::string_view comparableText = withoutFinalPeriods(text);
    return std::any_of(values.begin(), values.end(), [&](std::string_view value) { return comparableText == withoutFinalPeriods(value); });
}

static TechniqueText classifyTechniqueText(std::string_view text, std::string_view normalizedText)
{
    if (matchesAny(normalizedText, {"arco"})) {
        return {TechniqueText::Type::Arco, std::string(text)};
    }
    if (matchesAny(normalizedText, {"pizz", "pizzicato"})) {
        return {TechniqueText::Type::Pizzicato, std::string(text)};
    }
    if (matchesAny(normalizedText, {"col legno", "c. legno"})) {
        return {TechniqueText::Type::ColLegno, std::string(text)};
    }
    if (matchesAny(normalizedText, {"col legno battuto", "col legno batt", "c. legno battuto", "c. legno batt"})) {
        return {TechniqueText::Type::ColLegnoBattuto, std::string(text)};
    }
    if (matchesAny(normalizedText, {"col legno tratto", "col legno tratt", "c. legno tratto", "c. legno tratt"})) {
        return {TechniqueText::Type::ColLegnoTratto, std::string(text)};
    }
    if (matchesAny(normalizedText, {"sul pont", "sul ponticello", "s. pont"})) {
        return {TechniqueText::Type::SulPonticello, std::string(text)};
    }
    if (matchesAny(normalizedText, {"sul tasto", "s. tasto"})) {
        return {TechniqueText::Type::SulTasto, std::string(text)};
    }
    if (matchesAny(normalizedText, {"flautando", "flaut"})) {
        return {TechniqueText::Type::Flautando, std::string(text)};
    }
    if (matchesAny(normalizedText, {"ord", "ordinario"})) {
        return {TechniqueText::Type::Ordinario, std::string(text)};
    }
    if (matchesAny(normalizedText,
            {"straight mute", "straight", "con sordino straight", "straight sord", "metal mute", "wood mute", "fiber mute", "fibre mute"})) {
        return {TechniqueText::Type::StraightMute, std::string(text)};
    }
    if (matchesAny(normalizedText, {"cup mute", "cup", "con sordino cup", "cup sord"})) {
        return {TechniqueText::Type::CupMute, std::string(text)};
    }
    if (matchesAny(normalizedText, {"harmon mute", "harmon", "wah-wah mute", "wah wah mute", "wah-wah", "wah wah"})) {
        return {TechniqueText::Type::HarmonMute, std::string(text)};
    }
    if (matchesAny(normalizedText, {"plunger mute", "plunger"})) {
        return {TechniqueText::Type::PlungerMute, std::string(text)};
    }
    if (matchesAny(normalizedText, {"bucket mute", "bucket"})) {
        return {TechniqueText::Type::BucketMute, std::string(text)};
    }
    if (matchesAny(normalizedText, {"solotone mute", "solotone"})) {
        return {TechniqueText::Type::SolotoneMute, std::string(text)};
    }
    if (matchesAny(normalizedText, {"stop mute", "brass mute"})) {
        return {TechniqueText::Type::StopMute, std::string(text)};
    }
    if (matchesAny(normalizedText, {"stopped", "stop"})) {
        return {TechniqueText::Type::Stopped, std::string(text)};
    }
    return {};
}

static std::optional<ExpressionClassification> classifyTechnique(std::string_view text, std::string_view normalizedText, CategoryType categoryType)
{
    TechniqueText technique = classifyTechniqueText(text, normalizedText);
    if (technique.type == TechniqueText::Type::None) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::TechniqueText;
    result.basis = basisForRecognition(categoryType, CategoryType::TechniqueText);
    result.value = std::move(technique);
    return result;
}

static std::optional<ExpressionClassification> classifyExpressiveText(
    std::string_view text, std::string_view normalizedText, CategoryType categoryType)
{
    static const std::unordered_set<std::string_view> recognized{
        "dolce",
        "dolcemente",
        "dolcissimo",
        "dolciss",
        "cantabile",
        "cantab",
        "cantando",
        "espressivo",
        "espressiva",
        "espressivi",
        "espressive",
        "expressivo",
        "expresivo",
        "espress",
        "espr",
        "espressif",
        "expressif",
        "expressive",
        "expressively",
        "con espressione",
        "dolce espr",
        "dolce espressivo",
        "dolce e cantabile",
        "dolce cantabile",
        "leggiero",
        "leggero",
        "leggierissimo",
        "leggerissimo",
        "leggiermente",
        "leggermente",
        "con leggierezza",
        "con leggerezza",
        "legg",
        "grazioso",
        "con grazia",
        "teneramente",
        "con tenerezza",
        "affettuoso",
        "con affetto",
        "con amore",
        "dolente",
        "doloroso",
        "con dolore",
        "giocoso",
        "scherzando",
        "appassionato",
        "con passione",
    };
    static const std::unordered_set<std::string_view> modifiers{
        "molto",
        "poco",
        "sempre",
    };
    std::string expressivePhrase;
    while (!normalizedText.empty()) {
        const auto separator = normalizedText.find(' ');
        const auto token = withoutFinalPeriods(normalizedText.substr(0, separator));
        if (!token.empty() && !modifiers.contains(token)) {
            if (!expressivePhrase.empty()) {
                expressivePhrase += ' ';
            }
            expressivePhrase += token;
        }
        if (separator == std::string_view::npos) {
            break;
        }
        normalizedText.remove_prefix(separator + 1);
    }
    const bool recognizedText = recognized.contains(expressivePhrase);
    if (!recognizedText && categoryType != CategoryType::ExpressiveText) {
        return std::nullopt;
    }
    ExpressionClassification result;
    result.type = ExpressionType::ExpressiveText;
    result.basis = recognizedText ? basisForRecognition(categoryType, CategoryType::ExpressiveText) : ClassificationBasis::FinaleCategory;
    result.value = ExpressiveText{std::string(text)};
    return result;
}

static bool isTempoAlterationText(std::string_view normalizedText)
{
    return matchesAny(normalizedText, {"accel", "accelerando", "rit", "ritardando", "rall", "rallentando", "a tempo", "tempo i", "tempo iº",
                                          "tempo primo", "meno mosso", "piu mosso"});
}

static bool isTempoMarkText(std::string_view normalizedText)
{
    if (normalizedText.find('=') != std::string_view::npos) {
        return true;
    }
    return matchesAny(normalizedText, {"largo", "adagio", "andante", "moderato", "allegro", "presto", "vivace"});
}

/// Describes an expression's tempo from its playback settings. An executable shape replaces the definition's value, so the
/// expression then has no playback tempo.
template <typename ExpressionDef>
static TempoInfo makeTempoInfo(const musx::dom::MusxInstance<ExpressionDef>& def, std::string_view text)
{
    TempoInfo result{.text = std::string(text), .playback = std::nullopt};
    if (def && def->playbackType == musx::dom::others::PlaybackType::Tempo && def->execShape == 0 && def->value > 0 && def->auxData1 > 0) {
        result.playback = musx::dom::Tempo{double(def->value), musx::dom::Edu(def->auxData1)};
    }
    return result;
}

/// Recognizes a complete, simple metronome equation across source font runs. Resolving each
/// character against its own font makes a one-font legacy marking and a split SMuFL/text marking
/// equivalent here, while the retained Enigma context leaves that source distinction to callers.
static std::optional<ExpressionClassification> classifyMetronomeMark(const ResolvedTextExpression& resolved)
{
    const auto chunks = collectVisibleExpressionChunks(resolved.rawTextCtx);
    if (chunks.empty()) {
        return std::nullopt;
    }
    auto mark = detail::recognizeMetronomeMark(chunks);
    if (!mark) {
        return std::nullopt;
    }

    mark->tempo = makeTempoInfo(resolved.expressionDef, resolved.text);

    ExpressionClassification result;
    result.type = ExpressionType::MetronomeMark;
    result.basis = basisForRecognition(resolved.categoryType, CategoryType::TempoMarks);
    result.value = std::move(*mark);
    return result;
}

static bool isAsciiUpperAlphaNumeric(std::string_view text)
{
    return !text.empty()
           && std::all_of(text.begin(), text.end(), [](unsigned char ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'); });
}

static bool isRehearsalMarkText(std::string_view text)
{
    return !text.empty() && text.size() <= 3 && isAsciiUpperAlphaNumeric(text);
}

static std::optional<ExpressionClassification> classifyTempoAlteration(
    std::string_view text, std::string_view normalizedText, CategoryType categoryType, bool allowCategoryFallback = true)
{
    const bool recognizedText = isTempoAlterationText(normalizedText);
    if (!recognizedText && (!allowCategoryFallback || categoryType != CategoryType::TempoAlterations)) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::TempoAlteration;
    result.basis = recognizedText ? basisForRecognition(categoryType, CategoryType::TempoAlterations) : ClassificationBasis::FinaleCategory;
    result.value = TempoAlteration{TempoInfo{.text = std::string(text), .playback = std::nullopt}};
    return result;
}

static std::optional<ExpressionClassification> classifyTempo(
    std::string_view text, std::string_view normalizedText, CategoryType categoryType, bool allowCategoryFallback = true)
{
    const bool recognizedText = isTempoMarkText(normalizedText);
    if (!recognizedText && (!allowCategoryFallback || categoryType != CategoryType::TempoMarks)) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::TempoMark;
    result.basis = recognizedText ? basisForRecognition(categoryType, CategoryType::TempoMarks) : ClassificationBasis::FinaleCategory;
    result.value = TempoText{TempoInfo{.text = std::string(text), .playback = std::nullopt}};
    return result;
}

static std::optional<ExpressionClassification> classifyTempo(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def,
    std::string_view text, std::string_view normalizedText, CategoryType categoryType)
{
    if (def && def->playbackType == musx::dom::others::PlaybackType::Tempo && def->auxData1 > 0) {
        ExpressionClassification result;
        result.type = ExpressionType::TempoMark;
        result.basis = basisForRecognition(categoryType, CategoryType::TempoMarks);
        result.value = TempoText{makeTempoInfo(def, text)};
        return result;
    }
    return classifyTempo(text, normalizedText, categoryType);
}

static bool hasTempoPlayback(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def)
{
    return def && def->playbackType == musx::dom::others::PlaybackType::Tempo && def->auxData1 > 0;
}

static std::optional<ExpressionClassification> classifyTempo(
    const musx::dom::MusxInstance<musx::dom::others::ShapeExpressionDef>& def, CategoryType categoryType)
{
    if (def && def->playbackType == musx::dom::others::PlaybackType::Tempo && def->auxData1 > 0) {
        ExpressionClassification result;
        result.type = ExpressionType::TempoMark;
        result.basis = basisForRecognition(categoryType, CategoryType::TempoMarks);
        result.value = TempoText{makeTempoInfo(def, {})};
        return result;
    }
    return std::nullopt;
}

static std::optional<ExpressionClassification> classifyRehearsalMark(std::string_view text, CategoryType categoryType)
{
    if (categoryType != CategoryType::RehearsalMarks) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::RehearsalMark;
    result.basis = ClassificationBasis::FinaleCategory;
    result.value = RehearsalMark{std::string(text)};
    return result;
}

static bool hasExplicitRehearsalMarkStyle(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def)
{
    return def && def->rehearsalMarkStyle != musx::dom::others::RehearsalMarkStyle::None;
}

static std::optional<ExpressionClassification> classifyRehearsalMarkText(std::string_view text, CategoryType categoryType)
{
    if (!isRehearsalMarkText(text)) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::RehearsalMark;
    result.basis = basisForRecognition(categoryType, CategoryType::RehearsalMarks);
    result.value = RehearsalMark{std::string(text)};
    return result;
}

static bool assignmentUsesTopStaff(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    return classifyExpressionScope(assignment) == ExpressionScope::TopStaff;
}

static ExpressionClassification classifySystemTextExpression(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def,
    std::string_view text, std::string_view normalizedText, CategoryType categoryType)
{
    if (hasExplicitRehearsalMarkStyle(def)) {
        ExpressionClassification result;
        result.type = ExpressionType::RehearsalMark;
        result.basis = ClassificationBasis::Heuristic;
        result.value = RehearsalMark{std::string(text)};
        return result;
    }
    if (const auto tempoAlteration = classifyTempoAlteration(text, normalizedText, categoryType, false)) {
        return *tempoAlteration;
    }
    if (const auto tempo = classifyTempo(text, normalizedText, categoryType, false)) {
        return *tempo;
    }
    if (const auto rehearsalMark = classifyRehearsalMarkText(text, categoryType)) {
        return *rehearsalMark;
    }
    if (categoryType == CategoryType::TempoMarks) {
        return *classifyTempo(text, normalizedText, categoryType);
    }
    if (categoryType == CategoryType::TempoAlterations) {
        return *classifyTempoAlteration(text, normalizedText, categoryType);
    }

    ExpressionClassification result;
    result.type = ExpressionType::TempoMark;
    result.basis = ClassificationBasis::Heuristic;
    result.value = TempoText{TempoInfo{.text = std::string(text), .playback = std::nullopt}};
    return result;
}

static ExpressionClassification classifyGenericText(std::string_view text, CategoryType categoryType)
{
    ExpressionClassification result;
    result.type = ExpressionType::GenericText;
    if (isWeakTextCategory(categoryType)) {
        result.basis = ClassificationBasis::FinaleCategory;
    } else if (hasCategory(categoryType)) {
        result.basis = ClassificationBasis::FinaleCategoryCorrected;
    } else {
        result.basis = ClassificationBasis::FallbackToGenericText;
    }
    result.value = GenericText{std::string(text)};
    return result;
}

static ExpressionClassification suppressExpression()
{
    ExpressionClassification result;
    result.type = ExpressionType::Suppress;
    result.basis = ClassificationBasis::FallbackToGenericText;
    result.value = Suppress{};
    return result;
}

static CategoryType categoryTypeForExpression(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def)
{
    if (!def) {
        return CategoryType::Invalid;
    }
    return categoryTypeFromId(def->categoryId);
}

static CategoryType categoryTypeForExpression(const musx::dom::MusxInstance<musx::dom::others::ShapeExpressionDef>& def)
{
    if (!def) {
        return CategoryType::Invalid;
    }
    return categoryTypeFromId(def->categoryId);
}

static bool hasVisibleEnclosure(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def)
{
    if (!def->hasEnclosure) {
        return false;
    }
    const auto enclosure = def->getEnclosure();
    return enclosure && enclosure->lineWidth > 0 && enclosure->shape != musx::dom::others::Enclosure::Shape::NoEnclosure;
}

/// A dynamic belongs to the staff it is drawn on. Tempo categories, rehearsal-mark styles, floating
/// assignments, and staff lists all mark text that speaks for a whole system or a group of staves.
static bool isGroupAssigned(CategoryType categoryType, const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    if (categoryType == CategoryType::TempoMarks || categoryType == CategoryType::TempoAlterations) {
        return true;
    }
    if (hasExplicitRehearsalMarkStyle(def)) {
        return true;
    }
    return assignment && (isFloatingScope(classifyExpressionScope(assignment)) || assignment->calcIsPartOfStaffListAssignment());
}

static ResolvedTextExpression resolveTextExpression(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment = nullptr)
{
    ResolvedTextExpression result;
    result.expressionDef = def;
    result.categoryType = categoryTypeForExpression(def);
    if (!def) {
        return result;
    }
    result.dynamicContext = {
        .filedUnderDynamics = result.categoryType == CategoryType::Dynamics,
        .enclosed = hasVisibleEnclosure(def),
        .groupAssigned = isGroupAssigned(result.categoryType, def, assignment),
    };
    if (const auto textBlock = def->getTextBlock(); !textBlock) {
        result.errorMessage = (LogMsg() << "Text expression " << def->getCmper() << " has non-existent text block " << def->textIdKey).str();
        return result;
    } else if (textBlock->textId == 0) {
        // Finale's Human Playback authors expressions of this shape for its MIDI data, so they are
        // routine rather than a defect.
        result.emptyText = true;
        return result;
    }
    result.rawTextCtx = assignment ? assignment->getRawTextCtx(musx::dom::SCORE_PARTID) : def->getRawTextCtx(musx::dom::SCORE_PARTID);
    if (!result.rawTextCtx) {
        result.errorMessage =
            (LogMsg() << "Text expression " << def->getCmper() << " could not load EnigmaParsingContext for text block " << def->textIdKey).str();
        return result;
    }
    result.text = result.rawTextCtx.getText(true, musx::util::EnigmaString::AccidentalStyle::Unicode);
    result.normalizedText = normalizeExpressionText(result.text);
    return result;
}

static std::optional<ExpressionClassification> classifyTextExpressionError(const ResolvedTextExpression& resolved)
{
    if (resolved.errorMessage.empty()) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::Error;
    result.basis = ClassificationBasis::FallbackToGenericText;
    result.value = Error{resolved.errorMessage};
    return result;
}

static std::optional<ExpressionClassification> classifySymbolExpression(const ResolvedTextExpression& resolved)
{
    if (!resolved.rawTextCtx) {
        return std::nullopt;
    }

    const auto symbol = utils::utf8ToCodepoint(resolved.text);
    if (!symbol) {
        return std::nullopt;
    }

    const auto classification = classifyArticulationSymbol(resolved.rawTextCtx.parseFirstFontInfo(), *symbol);
    if (const auto* accordion = classification.as<articulation::AccordionRegistration>()) {
        ExpressionClassification result;
        result.type = ExpressionType::AccordionRegistration;
        result.basis = basisForSymbolRecognition(resolved.categoryType);
        result.value = *accordion;
        return result;
    }
    if (const auto* fermata = classification.as<articulation::Fermata>()) {
        ExpressionClassification result;
        result.type = ExpressionType::Fermata;
        result.basis = basisForSymbolRecognition(resolved.categoryType);
        result.value = Fermata{*fermata, classification.glyphName, fermata->glyphStyle,
            resolved.expressionDef->horzMeasExprAlign == musx::dom::others::HorizontalMeasExprAlign::RightBarline};
        return result;
    }
    if (const auto* breathMark = classification.as<articulation::BreathMark>()) {
        ExpressionClassification result;
        result.type = ExpressionType::BreathMark;
        result.basis = basisForSymbolRecognition(resolved.categoryType);
        result.value = BreathMark{*breathMark, classification.glyphName};
        return result;
    }
    if (const auto* caesura = classification.as<articulation::Caesura>()) {
        ExpressionClassification result;
        result.type = ExpressionType::Caesura;
        result.basis = basisForSymbolRecognition(resolved.categoryType);
        result.value = Caesura{*caesura, classification.glyphName};
        return result;
    }
    if (const auto* stringMute = classification.as<articulation::StringMute>()) {
        ExpressionClassification result;
        result.type = ExpressionType::StringMute;
        result.basis = basisForSymbolRecognition(resolved.categoryType);
        result.value = *stringMute;
        return result;
    }
    return std::nullopt;
}

static std::optional<HarpDiagram::PedalPosition> harpPedalPositionFromGlyphName(std::string_view glyphName)
{
    using PedalPosition = HarpDiagram::PedalPosition;
    if (glyphName == "harpPedalRaised") {
        return PedalPosition::Flat;
    }
    if (glyphName == "harpPedalCentered") {
        return PedalPosition::Natural;
    }
    if (glyphName == "harpPedalLowered") {
        return PedalPosition::Sharp;
    }
    return std::nullopt;
}

static std::optional<HarpDiagram::PedalPosition> harpPedalPositionFromCodepoint(char32_t codepoint)
{
    using PedalPosition = HarpDiagram::PedalPosition;
    switch (codepoint) {
    case 0xE680: return PedalPosition::Flat;
    case 0xE681: return PedalPosition::Natural;
    case 0xE682: return PedalPosition::Sharp;
    default: return std::nullopt;
    }
}

static bool isHarpPedalDividerCodepoint(char32_t codepoint)
{
    return codepoint == 0xE683;
}

static std::optional<ExpressionClassification> classifyHarpDiagramExpression(const ResolvedTextExpression& resolved)
{
    const auto chunks = collectVisibleExpressionChunks(resolved.rawTextCtx);
    if (chunks.empty()) {
        return std::nullopt;
    }

    std::array<HarpDiagram::PedalPosition, 7> pedalPositions{};
    size_t pedalIndex = 0;
    bool sawDivider = false;

    for (const auto& chunk : chunks) {
        const auto font = chunk.styles.font;
        if (!font) {
            return std::nullopt;
        }
        bool utf8Valid = true;
        for (utils::Utf8Iterator iter(chunk.text); !iter.atEnd(); iter.next()) {
            if (!iter.valid()) {
                utf8Valid = false;
                break;
            }
            const auto glyphName = detail::glyphNameForFont(font, iter->codepoint);
            if ((glyphName && *glyphName == "harpPedalDivider") || isHarpPedalDividerCodepoint(iter->codepoint)) {
                if (sawDivider || pedalIndex != 3) {
                    return std::nullopt;
                }
                sawDivider = true;
                continue;
            }

            const auto pedalPosition = glyphName ? harpPedalPositionFromGlyphName(*glyphName) : harpPedalPositionFromCodepoint(iter->codepoint);
            if (!pedalPosition || pedalIndex >= pedalPositions.size()) {
                return std::nullopt;
            }
            pedalPositions[pedalIndex++] = pedalPosition.value();
        }
        if (!utf8Valid) {
            return std::nullopt;
        }
    }

    if (!sawDivider || pedalIndex != pedalPositions.size()) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::HarpDiagram;
    result.basis = basisForSymbolRecognition(resolved.categoryType);
    result.value = HarpDiagram{
        pedalPositions[0], pedalPositions[1], pedalPositions[2], pedalPositions[3], pedalPositions[4], pedalPositions[5], pedalPositions[6]};
    return result;
}

static std::optional<ExpressionClassification> classifyKeyboardPedalExpression(const ResolvedTextExpression& resolved)
{
    auto pedal = classifyKeyboardPedal(resolved.rawTextCtx);
    if (!pedal) {
        pedal = classifyKeyboardPedal(resolved.normalizedText);
    }
    if (!pedal) {
        return std::nullopt;
    }
    ExpressionClassification result;
    result.type = ExpressionType::KeyboardPedal;
    result.basis =
        pedal->fromGlyph ? basisForSymbolRecognition(resolved.categoryType) : basisForRecognition(resolved.categoryType, CategoryType::TechniqueText);
    result.value = pedal->type;
    return result;
}

/// Returns the document default font for multimeasure rest numbers, or null when unavailable.
static musx::dom::MusxInstance<musx::dom::FontInfo> multimeasureRestNumberFont(const musx::dom::DocumentPtr& document)
{
    using musx::dom::options::FontOptions;

    if (!document) {
        return nullptr;
    }
    const auto& options = document->getOptions();
    if (!options) {
        return nullptr;
    }
    const auto fontOptions = options->get<FontOptions>();
    if (!fontOptions) {
        return nullptr;
    }
    // Indexed directly because FontOptions::getFontInfo throws when the type is absent.
    const auto it = fontOptions->fontOptions.find(FontOptions::FontType::MultiMeasRest);
    if (it == fontOptions->fontOptions.end()) {
        return nullptr;
    }
    return it->second;
}

/// Returns true if the expression is horizontally centered on the measure.
///
/// The marking category is not consulted. Categories synchronize the positioning stored on each
/// expression definition rather than overriding it, so the definition always carries its own
/// effective values. Should the two ever disagree, the definition is what Finale draws.
static bool hasCenteredHorizontalAlignment(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def)
{
    using musx::dom::others::HorizontalMeasExprAlign;

    return (def->horzMeasExprAlign == HorizontalMeasExprAlign::CenterOverMusic
               || def->horzMeasExprAlign == HorizontalMeasExprAlign::CenterOverBarlines)
           && def->horzExprJustification == musx::dom::AlignJustify::Center;
}

/// Returns the digit encoded by a SMuFL time-signature glyph name, if the name is one.
static std::optional<char> timeSignatureDigitFromGlyphName(std::string_view glyphName)
{
    constexpr std::string_view prefix = "timeSig";
    if (glyphName.size() != prefix.size() + 1 || glyphName.compare(0, prefix.size(), prefix) != 0) {
        return std::nullopt;
    }
    const char digit = glyphName.back();
    if (digit < '0' || digit > '9') {
        return std::nullopt;
    }
    return digit;
}

/// Reads the chunks as a decimal number rendered in @p expectedFont, or returns nullopt when they
/// are not entirely digits in that typeface. Music fonts render multimeasure rest numbers with their
/// time-signature digits: SMuFL fonts encode them at U+E080-U+E089, while legacy fonts such as
/// Maestro map them onto ASCII digits.
static std::optional<int> parseMultimeasureRestNumber(const std::vector<musx::util::EnigmaTextChunk>& chunks, const musx::dom::FontInfo& expectedFont)
{
    constexpr size_t maxDigits = 4;

    std::string digits;
    for (const auto& chunk : chunks) {
        const auto font = chunk.styles.font;
        if (!font || !font->isSame(expectedFont)) {
            return std::nullopt;
        }
        for (utils::Utf8Iterator iter(chunk.text); !iter.atEnd(); iter.next()) {
            if (!iter.valid()) {
                return std::nullopt;
            }
            const char32_t codepoint = iter->codepoint;
            if (codepoint < 0x80 && utils::isSpace(static_cast<unsigned char>(codepoint))) {
                continue;
            }
            if (codepoint >= U'0' && codepoint <= U'9') {
                digits.push_back(static_cast<char>(codepoint));
            } else if (const auto glyphName = detail::glyphNameForFont(font, codepoint)) {
                const auto digit = timeSignatureDigitFromGlyphName(*glyphName);
                if (!digit) {
                    return std::nullopt;
                }
                digits.push_back(*digit);
            } else {
                return std::nullopt;
            }
            if (digits.size() > maxDigits) {
                return std::nullopt;
            }
        }
    }
    if (digits.empty()) {
        return std::nullopt;
    }
    return std::stoi(digits);
}

/// Recognizes an expression that carries the number of a multimeasure rest. Finale normally draws
/// that number as part of the rest, but documents may place it in an expression so that it can be
/// repositioned per staff or centered between staves. The marking category is deliberately not
/// consulted: its name is user-defined and carries no reliable meaning.
static std::optional<ExpressionClassification> classifyMultimeasureRestNumberExpression(const ResolvedTextExpression& resolved)
{
    if (!resolved.expressionDef || !resolved.rawTextCtx) {
        return std::nullopt;
    }
    if (!hasCenteredHorizontalAlignment(resolved.expressionDef)) {
        return std::nullopt;
    }
    const auto expectedFont = multimeasureRestNumberFont(resolved.expressionDef->getDocument());
    if (!expectedFont) {
        return std::nullopt;
    }
    const auto chunks = collectVisibleExpressionChunks(resolved.rawTextCtx);
    if (chunks.empty()) {
        return std::nullopt;
    }
    const auto number = parseMultimeasureRestNumber(chunks, *expectedFont);
    if (!number) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::MultimeasureRestNumber;
    result.basis = ClassificationBasis::Heuristic;
    result.value = MultimeasureRestNumber{*number};
    return result;
}

/// Recognizes text that says a player is silent. "Tacet" and its close variants count wherever they stand in the text, as in
/// "Tacet al fine". The others are short or unusual enough that they must be the whole text.
static bool isTacetText(std::string_view normalizedText)
{
    std::vector<std::string> words;
    bool inWord = false;
    for (const char ch : normalizedText) {
        const bool isWordChar = static_cast<unsigned char>(ch) >= 0x80 || utils::isAlphaNumeric(ch);
        if (isWordChar) {
            if (!inWord) {
                words.emplace_back();
            }
            words.back().push_back(ch);
        }
        inWord = isWordChar;
    }
    // Letterspaced text, as in "T A C E T"
    if (words.size() > 1 && std::ranges::all_of(words, [](const std::string& word) { return word.size() == 1; })) {
        std::string joined;
        for (const auto& word : words) {
            joined += word;
        }
        words.assign(1, joined);
    }

    static const std::unordered_set<std::string_view> anywhere = {"tacet", "tacent", "tacit"};
    static const std::unordered_set<std::string_view> alone = {"tac", "tace", "tacciono"};
    return std::ranges::any_of(words, [&](const std::string& word) { return anywhere.contains(word); })
           || (words.size() == 1 && alone.contains(words.front()));
}

/// Recognizes a label only where a stored multimeasure rest starts, in the score or part the assignment was read for.
static std::optional<ExpressionClassification> classifyMultimeasureRestLabelExpression(
    const ResolvedTextExpression& resolved, const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    // The assignment is null by design when a definition is classified on its own.
    if (!assignment) {
        return std::nullopt;
    }
    const auto others = assignment->getDocument()->getOthers();
    if (!others->get<musx::dom::others::MultimeasureRest>(assignment->getRequestedPartId(), assignment->getCmper())
        || !isTacetText(resolved.normalizedText)) {
        return std::nullopt;
    }
    ExpressionClassification result;
    result.type = ExpressionType::MultimeasureRestLabel;
    result.basis = ClassificationBasis::Heuristic;
    result.value = MultimeasureRestLabel{utils::trimAscii(resolved.text)};
    return result;
}

/// Returns true if the assignment's staff displays its measure as a one- or two-bar repeat.
static bool staffShowsMeasureRepeat(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    using musx::dom::others::Staff;

    const auto staff = assignment->createCurrentStaff();
    if (!staff) {
        return false;
    }
    return staff->altNotation == Staff::AlternateNotation::OneBarRepeat || staff->altNotation == Staff::AlternateNotation::TwoBarRepeat;
}

/// Reads the chunks as a decimal iteration count, or returns nullopt when they contain anything
/// else. Counters are ordinary text in whatever typeface the document uses, so no font is expected.
/// A count needs only enough digits to number the iterations of one passage.
static std::optional<int> parseMeasureRepeatCount(const std::vector<musx::util::EnigmaTextChunk>& chunks)
{
    constexpr size_t maxDigits = 3;

    std::string digits;
    for (const auto& chunk : chunks) {
        for (utils::Utf8Iterator iter(chunk.text); !iter.atEnd(); iter.next()) {
            if (!iter.valid()) {
                return std::nullopt;
            }
            const char32_t codepoint = iter->codepoint;
            if (codepoint < 0x80 && utils::isSpace(static_cast<unsigned char>(codepoint))) {
                continue;
            }
            if (codepoint < U'0' || codepoint > U'9') {
                return std::nullopt;
            }
            digits.push_back(static_cast<char>(codepoint));
            if (digits.size() > maxDigits) {
                return std::nullopt;
            }
        }
    }
    if (digits.empty()) {
        return std::nullopt;
    }
    const int count = std::stoi(digits);
    if (count <= 0) {
        return std::nullopt;
    }
    return count;
}

/// Recognizes an expression that counts the iterations of a measure repeat. Finale draws one- and
/// two-bar repeats as staff alternate notation and supplies no counter, so documents number the
/// iterations with an expression centered over each repeated measure. The alternate notation on the
/// staff is what identifies the expression: a bare number is otherwise indistinguishable from a
/// rehearsal mark or a multimeasure rest number, and the marking category is user-defined and
/// carries no reliable meaning.
///
/// Whether the counter is drawn is left to the consumer, which decides what to do about an
/// assignment that is hidden, that belongs to a view other than the one being exported, or that the
/// alternate notation itself suppresses. Note that the last of those is the same alternate notation
/// this function reads to identify the counter, so it argues for the classification rather than
/// against it.
static std::optional<ExpressionClassification> classifyMeasureRepeatCountExpression(
    const ResolvedTextExpression& resolved, const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    if (!resolved.expressionDef || !resolved.rawTextCtx || !assignment) {
        return std::nullopt;
    }
    // A counter numbers the notation of one staff, so an assignment spread over a list of staves is
    // unlikely to be one. Neither plugin known to create counters uses a staff list, and a plugin is
    // the likeliest source of them.
    if (assignment->calcIsPartOfStaffListAssignment()) {
        return std::nullopt;
    }
    if (!hasCenteredHorizontalAlignment(resolved.expressionDef)) {
        return std::nullopt;
    }
    if (!staffShowsMeasureRepeat(assignment)) {
        return std::nullopt;
    }
    const auto chunks = collectVisibleExpressionChunks(resolved.rawTextCtx);
    if (chunks.empty()) {
        return std::nullopt;
    }
    const auto count = parseMeasureRepeatCount(chunks);
    if (!count) {
        return std::nullopt;
    }

    ExpressionClassification result;
    result.type = ExpressionType::MeasureRepeatCount;
    result.basis = ClassificationBasis::Heuristic;
    result.value = MeasureRepeatCount{*count};
    return result;
}

static ExpressionClassification withEnigmaCtx(ExpressionClassification result, const ResolvedTextExpression& resolved)
{
    if (resolved.rawTextCtx) {
        result.enigmaCtx = resolved.rawTextCtx;
    }
    return result;
}

/// Runs the steps that the classification of a definition and of an assignment share. @p assignment is null for a definition.
static std::optional<ExpressionClassification> classifyResolvedTextExpressionCommon(
    const ResolvedTextExpression& resolved, const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    const CategoryType categoryType = resolved.categoryType;
    const std::string_view normalizedText = resolved.normalizedText;

    if (resolved.emptyText) {
        return suppressExpression();
    }
    if (const auto error = classifyTextExpressionError(resolved)) {
        return error;
    }
    if (const auto harpDiagram = classifyHarpDiagramExpression(resolved)) {
        return withEnigmaCtx(*harpDiagram, resolved);
    }
    if (const auto pedal = classifyKeyboardPedalExpression(resolved)) {
        return withEnigmaCtx(*pedal, resolved);
    }
    if (const auto symbol = classifySymbolExpression(resolved)) {
        return withEnigmaCtx(*symbol, resolved);
    }
    if (const auto metronomeMark = classifyMetronomeMark(resolved)) {
        return withEnigmaCtx(*metronomeMark, resolved);
    }
    if (hasTempoPlayback(resolved.expressionDef)) {
        return withEnigmaCtx(*classifyTempo(resolved.expressionDef, resolved.text, normalizedText, categoryType), resolved);
    }
    if (categoryType == CategoryType::RehearsalMarks) {
        return withEnigmaCtx(*classifyRehearsalMark(resolved.text, categoryType), resolved);
    }
    // Must precede the generic-text and system-text paths, whose rehearsal-mark heuristic would
    // otherwise claim a bare number such as "12".
    if (const auto mmRestNumber = classifyMultimeasureRestNumberExpression(resolved)) {
        return withEnigmaCtx(*mmRestNumber, resolved);
    }
    if (const auto mmRestLabel = classifyMultimeasureRestLabelExpression(resolved, assignment)) {
        return withEnigmaCtx(*mmRestLabel, resolved);
    }
    if (const auto dynamic = makeDynamicExpression(classifyExpressionRuns(resolved), categoryType)) {
        return withEnigmaCtx(*dynamic, resolved);
    }
    if (categoryType == CategoryType::TempoMarks || categoryType == CategoryType::TempoAlterations) {
        if (const auto tempoAlteration = classifyTempoAlteration(resolved.text, normalizedText, categoryType, false)) {
            return withEnigmaCtx(*tempoAlteration, resolved);
        }
        if (const auto tempo = classifyTempo(resolved.text, normalizedText, categoryType, false)) {
            return withEnigmaCtx(*tempo, resolved);
        }
        if (categoryType == CategoryType::TempoMarks) {
            return withEnigmaCtx(*classifyTempo(resolved.text, normalizedText, categoryType), resolved);
        }
        return withEnigmaCtx(*classifyTempoAlteration(resolved.text, normalizedText, categoryType), resolved);
    }
    return std::nullopt;
}

static ExpressionClassification classifyResolvedTextExpressionDefinition(const ResolvedTextExpression& resolved)
{
    const CategoryType categoryType = resolved.categoryType;
    const std::string_view normalizedText = resolved.normalizedText;

    if (const auto classification = classifyResolvedTextExpressionCommon(resolved, nullptr)) {
        return *classification;
    }
    if (const auto technique = classifyTechnique(resolved.text, normalizedText, categoryType)) {
        return withEnigmaCtx(*technique, resolved);
    }
    if (const auto expressive = classifyExpressiveText(resolved.text, normalizedText, categoryType)) {
        return withEnigmaCtx(*expressive, resolved);
    }
    return withEnigmaCtx(classifyGenericText(resolved.text, categoryType), resolved);
}

static ExpressionClassification classifyAssignedTextExpression(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    const ResolvedTextExpression resolved = resolveTextExpression(def, assignment);
    const CategoryType categoryType = resolved.categoryType;
    const std::string_view normalizedText = resolved.normalizedText;

    if (const auto classification = classifyResolvedTextExpressionCommon(resolved, assignment)) {
        return *classification;
    }
    // Must precede the system-text path, whose rehearsal-mark heuristic would otherwise claim a bare
    // number such as "12".
    if (const auto repeatCount = classifyMeasureRepeatCountExpression(resolved, assignment)) {
        return withEnigmaCtx(*repeatCount, resolved);
    }
    if (assignmentUsesTopStaff(assignment)) {
        return withEnigmaCtx(classifySystemTextExpression(def, resolved.text, normalizedText, categoryType), resolved);
    }
    if (const auto technique = classifyTechnique(resolved.text, normalizedText, categoryType)) {
        return withEnigmaCtx(*technique, resolved);
    }
    if (const auto expressive = classifyExpressiveText(resolved.text, normalizedText, categoryType)) {
        return withEnigmaCtx(*expressive, resolved);
    }
    return withEnigmaCtx(classifyGenericText(resolved.text, categoryType), resolved);
}

static ExpressionClassification classifyTextExpressionDefinition(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def)
{
    return classifyResolvedTextExpressionDefinition(resolveTextExpression(def));
}

static ExpressionClassification classifyShapeExpressionDefinition(const musx::dom::MusxInstance<musx::dom::others::ShapeExpressionDef>& def)
{
    if (const auto tempo = classifyTempo(def, categoryTypeForExpression(def))) {
        return *tempo;
    }
    return suppressExpression();
}

static musx::dom::CurveContourDirection calcShapeExpressionContour(const musx::dom::MusxInstance<musx::dom::others::ShapeDef>& shape)
{
    return shape ? shape->calcSlurContour() : musx::dom::CurveContourDirection::Unspecified;
}

static std::optional<ExpressionClassification> classifyPseudoTieExpression(const musx::dom::MusxInstance<musx::dom::others::ShapeDef>& shape,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    ASSERT_IF (!assignment) {
        return std::nullopt;
    }
    const auto entryInfo = assignment->calcAssociatedEntry();
    if (!entryInfo) {
        return std::nullopt;
    }

    auto makeResult = [&](PseudoTie::Type type) {
        ExpressionClassification result;
        result.type = ExpressionType::PseudoTie;
        result.basis = ClassificationBasis::Heuristic;
        result.value = PseudoTie{type, calcShapeExpressionContour(shape)};
        return result;
    };

    if (assignment->calcIsPseudoTie(musx::utils::PseudoTieMode::LaissezVibrer, entryInfo)) {
        return makeResult(PseudoTie::Type::LaissezVibrer);
    }
    if (assignment->calcIsPseudoTie(musx::utils::PseudoTieMode::TieEnd, entryInfo)) {
        return makeResult(PseudoTie::Type::TieEnd);
    }
    return std::nullopt;
}

static ExpressionClassification classifyAssignedShapeExpression(const musx::dom::MusxInstance<musx::dom::others::ShapeExpressionDef>& def,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    const CategoryType categoryType = categoryTypeForExpression(def);
    const auto shape = def ? def->getShape() : musx::dom::MusxInstance<musx::dom::others::ShapeDef>{};
    const auto shapeType = shape ? shape->recognize() : musx::dom::KnownShapeDefType::Unrecognized;

    switch (shapeType) {
    case musx::dom::KnownShapeDefType::SlurTieCurveLeft:
    case musx::dom::KnownShapeDefType::SlurTieCurveRight:
        if (const auto pseudoTie = classifyPseudoTieExpression(shape, assignment)) {
            return *pseudoTie;
        }
        break;
    case musx::dom::KnownShapeDefType::VerticalLineRightHooks:
        if (const auto nonArpeggio = musx::util::calcNonArpeggioSpanForAssignment(assignment)) {
            ExpressionClassification result;
            result.type = ExpressionType::NonArpeggio;
            result.basis = ClassificationBasis::FinaleCategory;
            result.value = NonArpeggio{nonArpeggio.value()};
            return result;
        }
        break;
    default: break;
    }

    if (const auto tempo = classifyTempo(def, categoryType)) {
        return *tempo;
    }
    if (assignmentUsesTopStaff(assignment)) {
        return classifySystemTextExpression(nullptr, {}, {}, categoryType);
    }
    return suppressExpression();
}

static bool assignmentExcludedByVoicing(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    ASSERT_IF (!assignment) {
        return false;
    }
    if (assignment->layer == 0) {
        return false;
    }
    const musx::dom::details::GFrameHoldContext frame(
        assignment->getDocument(), assignment->getRequestedPartId(), assignment->calcAssignedStaffId(false), assignment->getCmper());
    const auto voicing = frame.getPolicyPartVoicing();
    return voicing && !voicing->calcShowsLayer(assignment->layer - 1, frame && frame->calcIsMultiLayer());
}

static ExpressionClassification withScope(
    ExpressionClassification result, const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    result.scope = classifyExpressionScope(assignment);
    return result;
}

} // namespace

bool isFloatingScope(ExpressionScope scope)
{
    return scope == ExpressionScope::TopStaff || scope == ExpressionScope::BottomStaff;
}

ExpressionScope classifyExpressionScope(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    ASSERT_IF (!assignment) {
        return ExpressionScope::Unassigned;
    }
    using FloatingValues = musx::dom::others::StaffList::FloatingValues;
    switch (static_cast<FloatingValues>(assignment->staffAssign)) {
    case FloatingValues::TopStaff: return ExpressionScope::TopStaff;
    case FloatingValues::BottomStaff: return ExpressionScope::BottomStaff;
    }
    return ExpressionScope::Staff;
}

ExpressionClassification classifyExpression(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    if (assignment) {
        if (assignmentExcludedByVoicing(assignment)) {
            return withScope(suppressExpression(), assignment);
        }
        return withScope(classifyAssignedTextExpression(def, assignment), assignment);
    }
    return classifyTextExpressionDefinition(def);
}

ExpressionClassification classifyExpression(const musx::dom::MusxInstance<musx::dom::others::ShapeExpressionDef>& def,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    if (assignment) {
        if (assignmentExcludedByVoicing(assignment)) {
            return withScope(suppressExpression(), assignment);
        }
        return withScope(classifyAssignedShapeExpression(def, assignment), assignment);
    }
    return classifyShapeExpressionDefinition(def);
}

ExpressionClassification classifyExpression(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment)
{
    ASSERT_IF (!assignment) {
        return {};
    }
    if (const auto textExpression = assignment->getTextExpression()) {
        return classifyExpression(textExpression, assignment);
    }
    if (const auto shapeExpression = assignment->getShapeExpression()) {
        return classifyExpression(shapeExpression, assignment);
    }
    return withScope(suppressExpression(), assignment);
}

namespace {

/// @brief Collects the assignments into groups, in order of each group's first assignment.
///
/// A staff group number identifies the members Finale created from one staff list. An assignment
/// outside any staff group is a group of one. Classification is left to the caller.
static std::vector<ExpressionAssignmentGroup> collectAssignmentGroups(
    const musx::dom::MusxInstanceList<musx::dom::others::MeasureExprAssign>& assignments, bool includeUnshown)
{
    std::vector<ExpressionAssignmentGroup> groups;
    std::unordered_map<int, size_t> groupIndexByStaffGroup;
    for (const auto& assignment : assignments) {
        ASSERT_IF (!assignment) {
            continue;
        }
        if (!includeUnshown && (!assignment->calcIsAssignedInRequestedPart() || assignmentExcludedByVoicing(assignment))) {
            continue;
        }
        if (assignment->staffGroup != 0) {
            const auto [it, inserted] = groupIndexByStaffGroup.try_emplace(assignment->staffGroup, groups.size());
            if (!inserted) {
                groups[it->second].members.push_back(assignment);
                continue;
            }
        }
        ExpressionAssignmentGroup group;
        group.staffGroup = assignment->staffGroup;
        group.primary = assignment;
        group.members.push_back(assignment);
        groups.push_back(std::move(group));
    }

    // A floating top-staff assignment outside any staff group still speaks for the same expression
    // assigned at the same position to real staves without a group: Finale leaves the group number
    // off some staff-list members, and the marking is one either way.
    for (size_t topIndex = 0; topIndex < groups.size(); ++topIndex) {
        const auto& top = groups[topIndex];
        if (top.staffGroup != 0 || !assignmentUsesTopStaff(top.primary)) {
            continue;
        }
        for (size_t otherIndex = 0; otherIndex < groups.size(); ++otherIndex) {
            const auto& other = groups[otherIndex];
            if (otherIndex == topIndex || other.staffGroup != 0 || other.members.size() != 1 || assignmentUsesTopStaff(other.primary)
                || other.primary->eduPosition != top.primary->eduPosition || !top.primary->calcIsSameDefinition(*other.primary)) {
                continue;
            }
            groups[topIndex].members.push_back(other.primary);
            groups.erase(groups.begin() + static_cast<std::ptrdiff_t>(otherIndex));
            if (otherIndex < topIndex) {
                --topIndex;
            }
            --otherIndex;
        }
    }
    return groups;
}

/// @brief Classifies a group from its first included floating top-staff member, else its first included member.
static ExpressionClassification classifyAssignmentGroup(const ExpressionAssignmentGroup& group)
{
    for (const auto& member : group.members) {
        if (assignmentUsesTopStaff(member) && !assignmentExcludedByVoicing(member)) {
            return classifyExpression(member);
        }
    }
    for (const auto& member : group.members) {
        if (!assignmentExcludedByVoicing(member)) {
            return classifyExpression(member);
        }
    }
    return classifyExpression(group.primary);
}

/// @brief Returns true if a scan with @p filter visits the assignment. Every scan of a measure's expressions decides here.
static bool passesExpressionFilter(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment, const ExpressionFilter& filter)
{
    if (assignment->hidden && !filter.includeHidden) {
        return false;
    }
    constexpr bool forPageView = false;
    if (filter.staffId && assignment->calcAssignedStaffId(forPageView) != *filter.staffId) {
        return false;
    }
    return assignment->calcIsAssignedInRequestedPart() && !assignmentExcludedByVoicing(assignment);
}

} // namespace

const ExpressionClassification& ScannedExpression::classification() const
{
    if (!m_classification) {
        m_classification = classifyExpression(m_assignment);
    }
    return *m_classification;
}

bool iterateExpressions(const musx::dom::MusxInstance<musx::dom::others::Measure>& measure, const ExpressionFilter& filter,
    const std::function<bool(const ScannedExpression&)>& callback)
{
    if (!measure) {
        throw std::invalid_argument("iterateExpressions requires a measure.");
    }
    if (!measure->hasExpression) {
        return true;
    }
    const auto assignments =
        measure->getDocument()->getOthers()->getArray<musx::dom::others::MeasureExprAssign>(measure->getRequestedPartId(), measure->getCmper());
    for (const auto& assignment : assignments) {
        if (passesExpressionFilter(assignment, filter) && !callback(ScannedExpression(assignment))) {
            return false;
        }
    }
    return true;
}

std::vector<ExpressionAssignmentGroup> groupExpressionAssignments(
    const musx::dom::MusxInstance<musx::dom::others::Measure>& measure, const ExpressionFilter& filter)
{
    if (!measure) {
        throw std::invalid_argument("groupExpressionAssignments requires a measure.");
    }
    musx::dom::MusxInstanceList<musx::dom::others::MeasureExprAssign> assignments(measure->getDocument(), measure->getRequestedPartId());
    iterateExpressions(measure, filter, [&](const ScannedExpression& expression) {
        assignments.push_back(expression.assignment());
        return true;
    });
    return groupExpressionAssignments(assignments);
}

std::vector<ExpressionAssignmentGroup> groupExpressionAssignments(
    const musx::dom::MusxInstanceList<musx::dom::others::MeasureExprAssign>& assignments)
{
    auto groups = collectAssignmentGroups(assignments, false);
    for (auto& group : groups) {
        group.classification = classifyAssignmentGroup(group);
        group.classification.members.reserve(group.members.size());
        for (const auto& member : group.members) {
            group.classification.members.push_back({classifyExpressionScope(member), member->staffAssign, member->calcVerticalPlacement()});
        }
    }
    return groups;
}

std::vector<ExpressionAssignmentClassification> classifyExpressionAssignments(
    const musx::dom::MusxInstanceList<musx::dom::others::MeasureExprAssign>& assignments)
{
    std::vector<ExpressionAssignmentClassification> results;
    results.reserve(assignments.size());
    for (const auto& group : collectAssignmentGroups(assignments, true)) {
        const auto classification = classifyAssignmentGroup(group);
        for (const auto& member : group.members) {
            results.push_back({member, assignmentExcludedByVoicing(member) ? suppressExpression() : classification});
            results.back().classification.scope = classifyExpressionScope(member);
        }
    }
    std::stable_sort(
        results.begin(), results.end(), [](const ExpressionAssignmentClassification& lhs, const ExpressionAssignmentClassification& rhs) {
            return lhs.assignment->getInci().value_or(0) < rhs.assignment->getInci().value_or(0);
        });
    return results;
}

} // namespace classify
} // namespace denigma
