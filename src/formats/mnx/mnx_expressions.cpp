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

#include "mnx_expressions.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "core/element_ids.h"
#include "denigma/classify/expressions.h"
#include "denigma/classify/gaps.h"
#include "mnx.h"
#include "mnx_formatted_text.h"
#include "mnx_gaps.h"
#include "utils/stringutils.h"

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

namespace {

/// @brief Which members of a staff-list group #expressionGapForGroup lists.
enum class GroupMembers {
    All, ///< Every member the requested score or part shows.
    FloatingOnly ///< Only the members that float to a system edge.
};

/// @brief The group's classification with the target place of each member it lists.
///
/// A floating member's place is the global measure. A concrete member's is the part measure and,
/// when the part has several staves, the staff. A staff that maps to no part (a staff outside every
/// instrument) is left out.
classify::ExpressionGap expressionGapForGroup(const MnxMusxMappingPtr& context, const classify::ExpressionAssignmentGroup& group,
    const std::string& globalMeasureId, GroupMembers which = GroupMembers::All)
{
    classify::ExpressionGap result{group.classification, {}};
    const auto& members = group.classification.members;
    for (size_t index = 0; index < members.size(); ++index) {
        const auto& member = members[index];
        if (classify::isFloatingScope(member.scope)) {
            result.placements.push_back({index, {globalMeasureId, std::nullopt, std::nullopt}});
        } else if (member.scope == classify::ExpressionScope::Staff && which == GroupMembers::All) {
            if (auto anchor = partMeasureAnchor(context, member.staff, group.members[index]->getCmper(), std::nullopt)) {
                result.placements.push_back({index, std::move(*anchor)});
            }
        }
    }
    return result;
}

/// @brief True for the expression types MNX exports as a global tempo.
bool isTempoFamily(classify::ExpressionType type)
{
    return type == classify::ExpressionType::TempoMark || type == classify::ExpressionType::MetronomeMark;
}

/// @brief True for the staff expression types that draw a marking a floating staff-list member
/// would put on a system edge. The rest draw nothing, so their floating members lose nothing.
bool isDrawnStaffExpressionType(classify::ExpressionType type)
{
    switch (type) {
    case classify::ExpressionType::Suppress:
    case classify::ExpressionType::PseudoTie:
    case classify::ExpressionType::Error: return false;
    default: return true;
    }
}

/// @brief True for the expression types that belong to the global measure rather than to a staff.
/// The choice is by type alone, whatever staff or staff list Finale assigned; see design-decisions.md.
bool isGlobalExpressionType(classify::ExpressionType type)
{
    return isTempoFamily(type) || type == classify::ExpressionType::TempoAlteration || type == classify::ExpressionType::RehearsalMark;
}

struct ExpressionAttachmentContext
{
    EntryInfoPtr entryInfo;
    const EntryTarget* entryTarget{nullptr};
};

ExpressionAttachmentContext calcAttachmentContext(const MnxMusxMappingPtr& context, const MusxInstance<others::MeasureExprAssign>& asgn)
{
    ExpressionAttachmentContext result;
    result.entryInfo = asgn->calcAssociatedEntry();
    if (!result.entryInfo) {
        return result;
    }
    const auto entryNumber = result.entryInfo->getEntry()->getEntryNumber();
    const auto entryIt = context->entryTargetByNumber.find(entryNumber);
    if (entryIt != context->entryTargetByNumber.end()) {
        result.entryTarget = &entryIt->second;
    }
    return result;
}

struct MnxDynamicProjection
{
    classify::dynamics::Dynamic dynamic{};
    classify::dynamics::Composition composition;
    std::string prefixText;
    std::string suffixText;
    std::vector<std::string> glyphs;
    classify::dynamics::Change change{classify::dynamics::Change::Absolute};

    [[nodiscard]] bool containsText() const noexcept { return !prefixText.empty() || !glyphs.empty() || !suffixText.empty(); }
};

std::optional<MnxDynamicProjection> projectPrimaryDynamicForMnx(const classify::ExpressionClassification& classification)
{
    auto appendText = [](std::string& dest, const classify::expression::RunClassification& run) { dest += run.chunk.text; };
    auto mergeQualifier = [](classify::dynamics::Change& current, classify::dynamics::Change next) {
        if (next == classify::dynamics::Change::Absolute) {
            return true;
        }
        if (current == classify::dynamics::Change::Absolute) {
            current = next;
            return true;
        }
        return current == next;
    };

    MnxDynamicProjection result;
    bool sawDynamic = false;
    bool afterDynamic = false;
    for (const auto& run : classification.runs) {
        if (const auto* dynamicMark = run.as<classify::dynamics::Mark>()) {
            if (sawDynamic) {
                return std::nullopt;
            }
            sawDynamic = true;
            result.dynamic = dynamicMark->dynamic;
            result.composition = dynamicMark->composition;
            result.glyphs = dynamicMark->glyphs;
            afterDynamic = true;
            continue;
        }

        if (const auto* genericText = run.as<classify::expression::GenericText>()) {
            (void)genericText;
            if (afterDynamic) {
                appendText(result.suffixText, run);
            } else {
                appendText(result.prefixText, run);
            }
            continue;
        }

        if (const auto* qualifier = run.as<classify::expression::DynamicQualifier>()) {
            if (!mergeQualifier(result.change, qualifier->change)) {
                return std::nullopt;
            }
            if (afterDynamic) {
                appendText(result.suffixText, run);
            } else {
                appendText(result.prefixText, run);
            }
            continue;
        }

        return std::nullopt;
    }

    if (!sawDynamic || result.dynamic == classify::dynamics::Dynamic{}) {
        return std::nullopt;
    }
    result.prefixText = utils::trimAscii(result.prefixText);
    result.suffixText = utils::trimAscii(result.suffixText);
    if (result.dynamic == classify::dynamics::Dynamic::Other && result.glyphs.empty() && result.prefixText.empty() && result.suffixText.empty()) {
        const auto dynamicIt = std::find_if(classification.runs.begin(), classification.runs.end(),
            [](const classify::expression::RunClassification& run) { return std::holds_alternative<classify::dynamics::Mark>(run.value); });
        if (dynamicIt != classification.runs.end()) {
            result.prefixText = utils::trimAscii(dynamicIt->chunk.text);
        }
    }

    return result;
}

/// @brief MNX projection of a classified dynamic's structure.
struct MnxDynamicShape
{
    /// @brief The sounding level. Absent when the source dynamic has no MNX equivalent.
    std::optional<mnxdom::DynamicValue> value;
    /// @brief The level that remains after the attack, e.g. "p" for "fp".
    std::optional<mnxdom::DynamicValue> residualValue;
    /// @brief The leading syllable. MNX defaults this to "s", so it must be set explicitly
    /// for every accent that is not sforzando.
    mnxdom::DynamicPrefix accentPrefix{mnxdom::DynamicPrefix::None};
    /// @brief The trailing syllable. MNX defaults this to "z", so it must be set explicitly
    /// for every accent that is not forzato.
    mnxdom::DynamicSuffix accentSuffix{mnxdom::DynamicSuffix::None};
    /// @brief Whether MNX represents the dynamic as an accent rather than an immediate value.
    bool isAccent{};
};

/// @brief Maps a level to its MNX value, or std::nullopt for a level MNX cannot name.
std::optional<mnxdom::DynamicValue> calcDynamicValue(classify::dynamics::Level level)
{
    using Level = classify::dynamics::Level;
    if (level == Level::None || level == Level::Other) {
        return std::nullopt;
    }
    return enumConvert<mnxdom::DynamicValue>(level);
}

/// @brief Projects a classified dynamic's structure onto MNX. Driven by the composition rather than
/// the dynamics::Dynamic enumerator, so a marking outside that vocabulary, such as "sffffffz",
/// exports in full as long as MNX has a value for each of its levels.
MnxDynamicShape calcDynamicShape(const classify::dynamics::Composition& composition)
{
    MnxDynamicShape result;
    result.value = calcDynamicValue(composition.level);
    result.residualValue = calcDynamicValue(composition.subsequent);
    result.accentPrefix = enumConvert<mnxdom::DynamicPrefix>(composition.reinforcement);
    result.accentSuffix = composition.forzato ? mnxdom::DynamicSuffix::z : mnxdom::DynamicSuffix::None;
    const bool hasAffix = composition.reinforcement != classify::dynamics::Reinforcement::None || composition.forzato
                          || composition.subsequent != classify::dynamics::Level::None;
    result.isAccent = hasAffix && result.value.has_value();
    return result;
}

std::optional<unsigned> calcExpressionGraceIndex(
    const MnxMusxMappingPtr& context, const MusxInstance<others::MeasureExprAssign>& asgn, const EntryInfoPtr& entryInfo)
{
    if (entryInfo) {
        if (entryInfo->graceIndex > 0) {
            return entryInfo.calcReverseGraceIndex();
        }
        if (entryInfo.calcHasGraceNote()) {
            return 0;
        }
    } else if (context->current.staffMeasureContext) {
        if (const auto measure = context->document->getOthers()->get<others::Measure>(asgn->getRequestedPartId(), context->current.meas)) {
            if (musx::util::Fraction::fromEdu(asgn->eduPosition) >= measure->calcDuration(context->current.staff)) {
                // Explicit main position places the expression after any trailing grace notes.
                return 0;
            }
        }
    }
    return std::nullopt;
}

std::optional<std::string> calcExpressionVoice(
    const MusxInstance<others::MeasureExprAssign>& asgn, std::optional<int> mnxStaffNumber, const EntryInfoPtr& entryInfo)
{
    if (asgn->layer == 0 && !asgn->voice2 && !(entryInfo && entryInfo->getEntry()->v2Launch)) {
        return std::nullopt;
    }
    LayerIndex layer = asgn->layer > 0 ? asgn->layer - 1 : 0;
    if (entryInfo && asgn->layer == 0) {
        layer = entryInfo.getLayerIndex();
    }
    const int entryVoice = entryInfo ? static_cast<int>(entryInfo->getEntry()->voice2) + 1 : 1;
    return calcVoice(mnxStaffNumber.value_or(1), layer, entryVoice);
}

void appendGeneralText(const MnxMusxMappingPtr& context, mnxdom::part::Measure& mnxMeasure, std::optional<int> mnxStaffNumber,
    const MusxInstance<others::MeasureExprAssign>& asgn, const classify::ExpressionClassification& classification, VerticalPlacement placement)
{
    if (!asgn->textExprId || (asgn->layer > 0 && context->current.cuePlan.isCueLayer(asgn->layer - 1))) {
        return;
    }
    auto* const gaps = gapCollectorFor(context);
    if (!classification.enigmaCtx) {
        if (gaps) {
            gaps->add(measureAnchor(mnxMeasure.id_or(""), mnxStaffNumber, calcExpressionMeasurePosition(asgn)),
                classify::ExpressionGap{classification, {}});
        }
        return;
    }
    const auto text = classify::classifyFormattedText(*classification.enigmaCtx);
    if (text.runs.empty()) {
        return;
    }
    const auto id = core::calcExpressionId(asgn);
    auto positioned = mnxMeasure.ensure_text().append();
    context->mnxDocument->assignId(positioned, id);
    positioned.set_or_clear_type(enumConvert<mnxdom::TextType>(classification.type));
    const auto entryInfo = asgn->calcAssociatedEntry();
    setMultiStaffPosition(
        positioned, mnxStaffNumber, placement, calcExpressionVoice(asgn, mnxStaffNumber, entryInfo), MnxStaffPolicy::OmitFirstUnlessVoiced);
    const auto position = calcExpressionMeasurePosition(asgn);
    if (position) {
        positioned.ensure_position(mnxFractionFromFraction(position));
    }
    if (const auto graceIndex = calcExpressionGraceIndex(context, asgn, entryInfo)) {
        positioned.ensure_position(mnxFractionFromFraction(position)).set_graceIndex(*graceIndex);
    }
    setFormattedText(positioned.text(), text, id, *context->mnxDocument, gaps);
    if (gaps && classification.type != classify::ExpressionType::GenericText && classification.type != classify::ExpressionType::ExpressiveText) {
        gaps->add({id, std::nullopt, std::nullopt}, classify::ExpressionGap{classification, {}}, classify::GapExtent::Partial);
    }
}

void appendDynamic(const MnxMusxMappingPtr& context, mnxdom::part::Measure& mnxMeasure, std::optional<int> mnxStaffNumber,
    const MusxInstance<others::MeasureExprAssign>& asgn, const classify::ExpressionClassification& classification, VerticalPlacement placement)
{
    if (asgn->layer > 0 && context->current.cuePlan.isCueLayer(asgn->layer - 1)) {
        return;
    }
    const auto appendFallback = [&]() {
        if (asgn->textExprId) {
            appendGeneralText(context, mnxMeasure, mnxStaffNumber, asgn, classification, placement);
        } else if (auto* const gaps = gapCollectorFor(context)) {
            gaps->add(measureAnchor(mnxMeasure.id_or(""), mnxStaffNumber, calcExpressionMeasurePosition(asgn)),
                classify::ExpressionGap{classification, {}});
        }
    };
    auto dynamicClass = projectPrimaryDynamicForMnx(classification);
    if (!dynamicClass) {
        appendFallback();
        return;
    }

    const auto shape = calcDynamicShape(dynamicClass->composition);
    if (!shape.value && (dynamicClass->change == classify::dynamics::Change::Absolute || !dynamicClass->containsText())) {
        appendFallback();
        return;
    }

    // MNX now spells out every dynamic the classifier recognizes, so the source glyphs no longer have
    // to stand in for a value MNX cannot express. They are still passed through, because they describe
    // the appearance the document actually uses and override the default rendering of the value.
    std::vector<std::string> glyphs = std::move(dynamicClass->glyphs);

    auto mnxDynamic = [&]() -> mnxdom::part::DynamicGroupBase {
        using DynRelType = classify::dynamics::Change;
        if (dynamicClass->change != DynRelType::Absolute) {
            auto relValue =
                dynamicClass->change == DynRelType::RelativeIncrease ? mnxdom::DynamicRelativeValue::Louder : mnxdom::DynamicRelativeValue::Softer;
            auto dyn = mnxMeasure.ensure_dynamics().appendRelative(relValue, mnxFractionFromFraction(calcExpressionMeasurePosition(asgn)));
            if (shape.value) {
                dyn.set_value(shape.value.value());
            }
            return dyn;
        } else if (shape.isAccent) {
            auto dyn = mnxMeasure.ensure_dynamics().appendAccent(shape.value.value(), mnxFractionFromFraction(calcExpressionMeasurePosition(asgn)));
            // Both affixes have non-empty defaults in MNX, so an accent that omits them reads as "sfz".
            dyn.set_accentPrefix(shape.accentPrefix);
            dyn.set_accentSuffix(shape.accentSuffix);
            if (shape.residualValue) {
                dyn.set_residualValue(shape.residualValue.value());
            }
            return dyn;
        } else {
            return mnxMeasure.ensure_dynamics().appendImmediate(shape.value.value(), mnxFractionFromFraction(calcExpressionMeasurePosition(asgn)));
        }
    }();
    if (!dynamicClass->prefixText.empty()) {
        mnxDynamic.set_prefix(dynamicClass->prefixText);
    }
    if (!dynamicClass->suffixText.empty()) {
        mnxDynamic.set_suffix(dynamicClass->suffixText);
    }
    if (!glyphs.empty()) {
        mnxDynamic.ensure_glyphs().assign(glyphs);
    }
    const auto entryInfo = asgn->calcAssociatedEntry();
    if (const auto graceIndex = calcExpressionGraceIndex(context, asgn, entryInfo)) {
        mnxDynamic.position().set_graceIndex(*graceIndex);
    }
    setMultiStaffPosition(
        mnxDynamic, mnxStaffNumber, placement, calcExpressionVoice(asgn, mnxStaffNumber, entryInfo), MnxStaffPolicy::OmitFirstUnlessVoiced);
}

void attachFermata(const MnxMusxMappingPtr& context, mnxdom::part::Measure& mnxMeasure, std::optional<int> mnxStaffNumber,
    const MusxInstance<others::MeasureExprAssign>& asgn, const denigma::classify::expression::Fermata& fermataInfo,
    const ExpressionAttachmentContext& attachment, const mnxdom::Fermata& fermata)
{
    if (asgn->calcIsPartOfStaffListAssignment() || fermataInfo.isRightBarline) {
        return;
    }
    if (attachment.entryTarget) {
        switch (attachment.entryTarget->kind) {
        case EntryTargetKind::Event:
            mnxdom::sequence::Event(context->mnxDocument->documentData(), attachment.entryTarget->pointer).set_fermata(fermata);
            break;
        case EntryTargetKind::FullMeasureRest:
            mnxdom::sequence::FullMeasureRest(context->mnxDocument->documentData(), attachment.entryTarget->pointer).set_fermata(fermata);
            break;
        }
    } else if (attachment.entryInfo) {
        context->logMessage(
            LogMsg() << "Entry " << attachment.entryInfo->getEntry()->getEntryNumber() << " was not mapped to an event or full measure rest",
            MessageSeverity::Warning);
    } else {
        const int staffNumber = mnxStaffNumber.value_or(1);
        bool attached = false;
        for (auto seq : mnxMeasure.sequences()) {
            if (seq.staff() == staffNumber && seq.content().empty()) {
                seq.ensure_fullMeasure().set_fermata(fermata);
                attached = true;
            }
        }
        if (!attached) {
            auto seq = mnxMeasure.sequences().append();
            seq.set_or_clear_staff(staffNumber);
            seq.ensure_fullMeasure().set_fermata(fermata);
        }
    }
}

void attachBreathMark(const MnxMusxMappingPtr& context, const ExpressionAttachmentContext& attachment, const mnxdom::sequence::BreathMark& breathMark)
{
    if (attachment.entryTarget && attachment.entryTarget->kind == EntryTargetKind::Event) {
        mnxdom::sequence::Event(context->mnxDocument->documentData(), attachment.entryTarget->pointer).ensure_markings().set_breath(breathMark);
    }
};

void attachCaesura(const MnxMusxMappingPtr& context, const ExpressionAttachmentContext& attachment, const mnxdom::sequence::Caesura& caesura)
{
    if (attachment.entryTarget && attachment.entryTarget->kind == EntryTargetKind::Event) {
        mnxdom::sequence::Event(context->mnxDocument->documentData(), attachment.entryTarget->pointer).ensure_markings().set_caesura(caesura);
    }
}

/// @brief Attaches a measure repeat counter to the measure repeat that @p mnxMeasure declares, or exports it as text if
/// the measure declares none.
///
/// MNX gives a part measure one measure repeat shared by every staff, so it has one counter as well.
/// Finale numbers each staff separately, and the staves of a part normally agree; where they do not,
/// only one count can be kept.
void processMeasureRepeatCount(const MnxMusxMappingPtr& context, mnxdom::part::Measure& mnxMeasure, std::optional<int> mnxStaffNumber,
    const MusxInstance<others::MeasureExprAssign>& asgn, const classify::ExpressionClassification& classification, VerticalPlacement placement)
{
    // The repeat notation that identifies this expression as a counter can also hide it. A counter
    // Finale does not draw is not counting anything the reader can see.
    if (asgn->calcIsHiddenByAlternateNotation()) {
        return;
    }
    auto mnxRepeat = mnxMeasure.measureRepeat();
    if (!mnxRepeat) {
        appendGeneralText(context, mnxMeasure, mnxStaffNumber, asgn, classification, placement);
        return;
    }
    const int count = classification.measureRepeatCount().count;
    if (const auto counter = mnxRepeat->counter()) {
        if (counter->count() != count) {
            context->logMessage(LogMsg() << "Measure repeat counter " << count << " disagrees with counter " << counter->count()
                                         << " on another staff of the same part;"
                                            " MNX has one counter per part measure, so only the first is exported.",
                MessageSeverity::Verbose);
        }
        return;
    }
    mnxRepeat->ensure_counter(count).set_or_clear_placement(mnxMultiStaffPlacementFromVerticalPlacement(mnxStaffNumber, placement));
}
} // namespace

void processExpressions(const MnxMusxMappingPtr& context, const MusxInstance<others::Measure>& musxMeasure, mnxdom::part::Measure& mnxMeasure,
    std::optional<int> mnxStaffNumber)
{
    const classify::ExpressionFilter filter{.staffId = context->current.staff, .includeHidden = false};
    classify::iterateExpressions(musxMeasure, filter, [&](const classify::ScannedExpression& expression) {
        const auto& asgn = expression.assignment();
        // A floating member names no staff of its own; see processGlobalExpressions.
        if (classify::isFloatingScope(classify::classifyExpressionScope(asgn))) {
            return true;
        }
        const auto& classification = expression.classification();
        auto placement = asgn->calcVerticalPlacement();
        switch (classification.type) {
        case classify::ExpressionType::Dynamic: appendDynamic(context, mnxMeasure, mnxStaffNumber, asgn, classification, placement); break;
        case classify::ExpressionType::Fermata: {
            const auto& fermata = classification.fermata();
            if (auto mnxFermata = makeFermata(fermata.fermata, fermata.glyphStyle, placement)) {
                attachFermata(context, mnxMeasure, mnxStaffNumber, asgn, fermata, calcAttachmentContext(context, asgn), mnxFermata.value());
            }
            break;
        }
        case classify::ExpressionType::BreathMark:
            attachBreathMark(context, calcAttachmentContext(context, asgn), makeBreathMark(classification.breathMark().breathMark, placement));
            break;
        case classify::ExpressionType::Caesura:
            attachCaesura(context, calcAttachmentContext(context, asgn), makeCaesura(classification.caesura().caesura));
            break;
        case classify::ExpressionType::NonArpeggio: appendArpeggioCandidate(context, mnxMeasure, classification.nonArpeggio().candidate); break;
        case classify::ExpressionType::MeasureRepeatCount:
            processMeasureRepeatCount(context, mnxMeasure, mnxStaffNumber, asgn, classification, placement);
            break;
        case classify::ExpressionType::PseudoTie: break;
        case classify::ExpressionType::Error: context->logMessage(LogMsg() << classification.error().message, MessageSeverity::Warning); break;
        // Handled by processGlobalExpressions; see isGlobalExpressionType.
        case classify::ExpressionType::TempoMark: break;
        case classify::ExpressionType::MetronomeMark: break;
        case classify::ExpressionType::TempoAlteration: break;
        case classify::ExpressionType::RehearsalMark: break;
        case classify::ExpressionType::TechniqueText:
        case classify::ExpressionType::GenericText:
        case classify::ExpressionType::ExpressiveText:
        case classify::ExpressionType::StringMute:
        case classify::ExpressionType::HarpDiagram:
        case classify::ExpressionType::AccordionRegistration:
        case classify::ExpressionType::KeyboardPedal: appendGeneralText(context, mnxMeasure, mnxStaffNumber, asgn, classification, placement); break;
        // Handled by processExpressionsForScore.
        case classify::ExpressionType::MultimeasureRestLabel: break;
        case classify::ExpressionType::MultimeasureRestNumber:
            // A number that numbers no multimeasure rest of the score is text.
            if (context->multimeasureRests.at(SCORE_PARTID).addExpression(asgn, classification)) {
                break;
            }
            appendGeneralText(context, mnxMeasure, mnxStaffNumber, asgn, classification, placement);
            break;
        case classify::ExpressionType::Suppress: break;
        }
        return true;
    });
}

namespace {

/// @brief One tempo MNX will write for a position, with the source it came from.
struct TempoCandidate
{
    mnxdom::global::Tempo::Required tempo;
    std::string id;
    /// @brief The expression group the tempo came from.
    const classify::ExpressionAssignmentGroup* group{};
};

/// @brief Collects the tempo an expression group plays, if it plays one.
///
/// An MNX tempo is a playback instruction, so it takes the expression's playback settings; a
/// metronome mark without them falls back to its displayed equation. See design-decisions.md.
std::optional<mnxdom::global::Tempo::Required> calcExpressionTempo(const classify::ExpressionClassification& classification)
{
    const auto* tempoText = classification.as<classify::expression::TempoText>();
    const auto* metronomeMark = classification.as<classify::expression::MetronomeMark>();
    const classify::expression::TempoInfo* playback = nullptr;
    if (metronomeMark) {
        playback = &metronomeMark->tempo;
    } else if (tempoText) {
        playback = &tempoText->tempo;
    }
    if (playback && playback->beatsPerMinute > 0 && playback->beatUnitEdu > 0) {
        return mnxTempoFromPlayback(playback->beatsPerMinute, Edu(playback->beatUnitEdu));
    }
    if (metronomeMark) {
        return mnxTempoFromMetronomeMark(*metronomeMark);
    }
    return std::nullopt;
}

/// @brief Writes the tempos the measure's expressions play, one per position, in position order,
/// and records what each expression lost on the way (see design-decisions.md).
void appendTempos(
    const MnxMusxMappingPtr& context, mnxdom::global::Measure& mnxMeasure, const std::vector<classify::ExpressionAssignmentGroup>& groups)
{
    auto* const gapCollector = gapCollectorFor(context);
    const auto globalMeasureId = mnxMeasure.id_or("");
    std::map<Fraction, TempoCandidate> temposAtPositions;

    // A duplicate in an instrument with no entry at the position keeps its stored Edu, so positions match within its rounding.
    const auto isPositionTaken = [&](const Fraction& position) {
        return std::ranges::any_of(temposAtPositions, [&](const auto& taken) { return position.isWithinOneEdu(taken.first); });
    };

    // Search in order of decreasing precedence: text expressions before shape expressions. The
    // first tempo at a position is kept.
    const auto addExpressionTempos = [&](bool textExpressions) {
        for (const auto& group : groups) {
            const auto& primary = group.primary;
            if (!isTempoFamily(group.classification.type) || static_cast<bool>(primary->textExprId) != textExpressions) {
                continue;
            }
            const auto tempo = calcExpressionTempo(group.classification);
            const auto position = calcExpressionMeasurePosition(primary);
            const bool emitted = tempo && !isPositionTaken(position);
            if (emitted) {
                temposAtPositions.emplace(position, TempoCandidate{*tempo, core::calcExpressionId(primary), &group});
            }
            if (emitted || !gapCollector || !textExpressions) {
                continue;
            }
            gapCollector->add(measureAnchor(globalMeasureId, std::nullopt, position), expressionGapForGroup(context, group, globalMeasureId),
                classify::GapExtent::Complete);
        }
    };
    addExpressionTempos(true);
    addExpressionTempos(false);

    for (const auto& [position, candidate] : temposAtPositions) {
        auto tempo = mnxMeasure.ensure_tempos().append(candidate.tempo.bpm, candidate.tempo.noteValue);
        context->mnxDocument->assignId(tempo, candidate.id);
        if (position) {
            tempo.ensure_location(mnxFractionFromFraction(position));
        }
        if (!gapCollector) {
            continue;
        }
        const classify::GapAnchor anchor{candidate.id, std::nullopt, std::nullopt};
        if (candidate.group->primary->hidden) {
            /// @todo hide hidden expressions if MNX ever adds visibility to the tempo object.
            gapCollector->add(anchor, classify::PlaybackOnly{}, classify::GapExtent::Partial);
        }
        // Reported whether or not Finale draws it; see design-decisions.md.
        if (candidate.group->primary->textExprId) {
            gapCollector->add(anchor, expressionGapForGroup(context, *candidate.group, globalMeasureId), classify::GapExtent::Partial);
        }
    }
}

/// @brief Sets the global measure's fermata from an expression that a staff list draws at the right barline. The first one wins.
void processBarlineFermata(mnxdom::global::Measure& mnxMeasure, const classify::ExpressionAssignmentGroup& group)
{
    const auto* fermata = group.classification.as<classify::expression::Fermata>();
    if (!fermata || mnxMeasure.fermata()) {
        return;
    }
    const auto textExpression = group.primary->getTextExpression();
    if (!textExpression || textExpression->horzMeasExprAlign != others::HorizontalMeasExprAlign::RightBarline) {
        return;
    }
    const auto member =
        std::ranges::find_if(group.members, [](const auto& asgn) { return !asgn->hidden && asgn->calcIsPartOfStaffListAssignment(); });
    if (member == group.members.end()) {
        return;
    }
    if (const auto mnxFermata = makeFermata(fermata->fermata, fermata->glyphStyle, (*member)->calcVerticalPlacement())) {
        mnxMeasure.set_fermata(mnxFermata.value());
    }
}

} // namespace

void processGlobalExpressions(const MnxMusxMappingPtr& context, mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    // A hidden tempo still plays.
    const auto groups = classify::groupExpressionAssignments(musxMeasure, {.staffId = std::nullopt, .includeHidden = true});
    if (groups.empty()) {
        return;
    }
    appendTempos(context, mnxMeasure, groups);

    auto* const gapCollector = gapCollectorFor(context);
    const auto globalMeasureId = mnxMeasure.id_or("");
    for (const auto& group : groups) {
        const auto& primary = group.primary;
        const auto& classification = group.classification;
        processBarlineFermata(mnxMeasure, group);
        if (primary->hidden) {
            continue;
        }
        // Handled by processExpressionsForScore.
        if (classification.type == classify::ExpressionType::MultimeasureRestLabel) {
            continue;
        }
        // The number of a multimeasure rest belongs to the rest, wherever the staff list draws it.
        if (context->multimeasureRests.at(SCORE_PARTID).addExpression(primary, classification)) {
            continue;
        }
        if (!isGlobalExpressionType(classification.type)) {
            // A staff expression is exported by processExpressions on each staff it names. A member
            // floating to a system edge names no staff, and MNX has no system-level object for it.
            if (gapCollector && isDrawnStaffExpressionType(classification.type)) {
                if (auto gap = expressionGapForGroup(context, group, globalMeasureId, GroupMembers::FloatingOnly); !gap.placements.empty()) {
                    gapCollector->add(measureAnchor(globalMeasureId, std::nullopt, calcExpressionMeasurePosition(primary)), std::move(gap),
                        classify::GapExtent::Complete);
                }
            }
            continue;
        }
        if (!primary->textExprId) {
            continue;
        }
        switch (classification.type) {
        case classify::ExpressionType::TempoMark: break; // appendTempos
        case classify::ExpressionType::MetronomeMark: break; // appendTempos
        case classify::ExpressionType::TempoAlteration:
        case classify::ExpressionType::RehearsalMark:
            // Until MNX has an object for this marking, its export is a gap.
            if (gapCollector) {
                gapCollector->add(measureAnchor(globalMeasureId, std::nullopt, calcExpressionMeasurePosition(primary)),
                    expressionGapForGroup(context, group, globalMeasureId), classify::GapExtent::Complete);
            }
            break;
        default: break; // not a global type; see isGlobalExpressionType
        }
    }
}

void processExpressionsForScore(const MnxMusxMappingPtr& context, const MusxInstance<others::PartDefinition>& linkedPart)
{
    const auto partId = linkedPart->getCmper();
    for (const auto& musxMeasure : context->document->getOthers()->getArray<others::Measure>(partId)) {
        classify::iterateExpressions(musxMeasure, {}, [&](const classify::ScannedExpression& expression) {
            const auto& classification = expression.classification();
            switch (classification.type) {
            case classify::ExpressionType::MultimeasureRestNumber:
            case classify::ExpressionType::MultimeasureRestLabel:
                context->multimeasureRests.at(partId).addExpression(expression.assignment(), classification);
                break;
            default: break; // exported by processExpressions or processGlobalExpressions
            }
            return true;
        });
    }
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
