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
#pragma once

#include <cassert>
#include <cstddef>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "denigma/classify/articulations.h"
#include "denigma/classify/classifier_common.h"
#include "denigma/classify/dynamics.h"
#include "denigma/classify/keyboard_pedals.h"
#include "musx/musx.h"

namespace denigma {
namespace classify {

/// @brief Finale marking-category type used while classifying expressions.
using ExpressionCategoryType = musx::dom::others::MarkingCategory::CategoryType;

/// @enum ExpressionType
/// @brief Exporter-neutral semantic classes for Finale/MUSX text expressions.
enum class ExpressionType {
    GenericText, ///< Text with no more specific recognized semantic.
    Dynamic, ///< A dynamic mark.
    Fermata, ///< A fermata symbol.
    BreathMark, ///< A breath-mark symbol.
    Caesura, ///< A caesura symbol.
    StringMute, ///< A string-mute on/off symbol.
    AccordionRegistration, ///< An accordion-registration glyph or combining glyph sequence.
    HarpDiagram, ///< A harp-pedal diagram.
    KeyboardPedal, ///< A keyboard-pedal marking.
    PseudoTie, ///< A shape expression used as a stand-in for a tie.
    NonArpeggio, ///< A shape expression used as a non-arpeggio sign.
    TempoMark, ///< A tempo indication.
    MetronomeMark, ///< A standalone metronome-note equation.
    TempoAlteration, ///< A relative tempo alteration.
    TechniqueText, ///< Text identifying a performance technique.
    ExpressiveText, ///< Text describing expressive character.
    RehearsalMark, ///< A rehearsal mark.
    MultimeasureRestNumber, ///< A numeric label for a multimeasure rest.
    MultimeasureRestLabel, ///< A word such as "TACET" that labels a multimeasure rest.
    MeasureRepeatCount, ///< A count of the iterations of a measure repeat.
    Error, ///< An expression that could not be classified because of invalid source data.
    Suppress ///< An expression that should not be exported.
};

/// @enum ClassificationBasis
/// @brief Diagnostic reason for the selected expression classification.
enum class ClassificationBasis {
    FinaleCategory, ///< Classification follows the assigned Finale category.
    Heuristic, ///< Classification was inferred without a usable Finale category.
    FinaleCategoryConfirmed, ///< Content analysis confirmed the assigned Finale category.
    FinaleCategoryCorrected, ///< Content analysis overrode the assigned Finale category.
    FallbackToGenericText ///< No specialized classification matched the expression.
};

/// @enum ExpressionScope
/// @brief Where a Finale measure-expression assignment draws its expression.
///
/// Staff-list membership is orthogonal to the scope: a staff list produces one assignment per
/// staff it names, each with its own scope, and the members share a Finale staff group. See
/// @ref ExpressionAssignmentGroup.
enum class ExpressionScope {
    Unassigned, ///< Classified from a definition alone; no assignment says where it is drawn.
    Staff, ///< Drawn on the one staff it is assigned to.
    TopStaff, ///< Floating assignment drawn on the top staff of every system.
    BottomStaff ///< Floating assignment drawn on the bottom staff of every system.
};

/// @brief True for the scopes that float to a system edge rather than naming a staff.
bool isFloatingScope(ExpressionScope scope);

namespace expression {

/// @struct TechniqueText
/// @brief Classified text identifying a performance technique.
struct TechniqueText
{
    /// @enum Type
    /// @brief Common performance technique text values recognized by the classifier.
    enum class Type {
        None, ///< No technique value.
        Arco, ///< Bowed string technique.
        Pizzicato, ///< Plucked string technique.
        ColLegno, ///< Unqualified col legno technique.
        ColLegnoBattuto, ///< Strike the string with the wood of the bow.
        ColLegnoTratto, ///< Draw the wood of the bow across the string.
        SulPonticello, ///< Play near the bridge.
        SulTasto, ///< Play over the fingerboard.
        Flautando, ///< Use a flute-like tone.
        Ordinario, ///< Return to ordinary technique.
        Mute, ///< Apply an unspecified mute.
        StraightMute, ///< Apply a straight mute.
        CupMute, ///< Apply a cup mute.
        HarmonMute, ///< Apply a Harmon mute.
        PlungerMute, ///< Apply a plunger mute.
        BucketMute, ///< Apply a bucket mute.
        SolotoneMute, ///< Apply a Solotone mute.
        StopMute, ///< Apply a stop mute.
        Stopped, ///< Use the stopped-horn technique.
        Open, ///< Return to an open or unmuted technique.
        Other ///< A recognized technique not represented by another value.
    };

    /// @brief Semantic technique identified by the classifier.
    Type type{};
    /// @brief Source display text.
    std::string text;
};

/// @struct ExpressiveText
/// @brief Text describing expressive character, recognized by wording or Finale category.
struct ExpressiveText
{
    /// @brief Source display text.
    std::string text;
};

/// @struct TempoInfo
/// @brief Text and playback data associated with a tempo expression.
struct TempoInfo
{
    /// @brief Source display text.
    std::string text;
    /// @brief Finale playback tempo in beats per minute, or zero when unspecified.
    int beatsPerMinute{};
    /// @brief Finale EDU duration of one playback beat, or zero when unspecified.
    int beatUnitEdu{};
};

/// @struct TempoText
/// @brief Classified absolute tempo indication.
struct TempoText
{
    /// @brief Tempo text and playback values.
    TempoInfo tempo;
};

/// @struct MetronomeMark
/// @brief A standalone metronome-note equation.
struct MetronomeMark
{
    /// @brief Source text and any independently configured Finale playback values.
    TempoInfo tempo;
    /// @brief Undotted semantic value of the displayed metronome note.
    musx::dom::NoteType noteType{musx::dom::NoteType::Quarter};
    /// @brief Canonical SMuFL name of the metronome-note glyph.
    std::string noteGlyphName;
    /// @brief Number of augmentation dots following the note.
    std::size_t augmentationDots{};
    /// @brief Number displayed to the right of the equals sign. It may have a fractional part.
    double displayedBeatsPerMinute{};
    /// @brief Font of the metronome-note glyph.
    musx::dom::MusxInstance<musx::dom::FontInfo> noteFont;
    /// @brief Font of the first digit of #displayedBeatsPerMinute.
    musx::dom::MusxInstance<musx::dom::FontInfo> beatsPerMinuteFont;
    /// @brief True when at least one digit of #displayedBeatsPerMinute is drawn by a music-font
    /// numeral glyph, such as a tuplet digit, rather than an ASCII digit.
    bool beatsPerMinuteFromGlyphNames{};
};

/// @struct TempoAlteration
/// @brief Classified relative tempo alteration.
struct TempoAlteration
{
    /// @brief Tempo text and any associated playback values.
    TempoInfo tempo;
};

/// @struct Fermata
/// @brief Fermata expression and its source-specific display properties.
struct Fermata
{
    /// @brief Semantic fermata classification.
    articulation::Fermata fermata{};
    /// @brief SMuFL glyph name when the source glyph can be resolved.
    std::optional<std::string> glyphName;
    /// @brief Visual style encoded by the source glyph.
    GlyphStyle glyphStyle{};
    /// @brief Whether the fermata is assigned to the right barline.
    bool isRightBarline{};
};

/// @struct BreathMark
/// @brief Breath-mark expression and its resolved source glyph.
struct BreathMark
{
    /// @brief Semantic breath-mark classification.
    articulation::BreathMark breathMark{};
    /// @brief SMuFL glyph name when the source glyph can be resolved.
    std::optional<std::string> glyphName;
};

/// @struct Caesura
/// @brief Caesura expression and its resolved source glyph.
struct Caesura
{
    /// @brief Semantic caesura classification.
    articulation::Caesura caesura{};
    /// @brief SMuFL glyph name when the source glyph can be resolved.
    std::optional<std::string> glyphName;
};

/// @struct HarpDiagram
/// @brief Seven-pedal state encoded by a Finale harp-pedal diagram.
struct HarpDiagram
{
    /// @enum PedalPosition
    /// @brief Notated position of one harp pedal.
    enum class PedalPosition {
        Flat, ///< Upper pedal position.
        Natural, ///< Middle pedal position.
        Sharp ///< Lower pedal position.
    };

    /// @brief D-pedal position.
    PedalPosition d{};
    /// @brief C-pedal position.
    PedalPosition c{};
    /// @brief B-pedal position.
    PedalPosition b{};
    /// @brief E-pedal position.
    PedalPosition e{};
    /// @brief F-pedal position.
    PedalPosition f{};
    /// @brief G-pedal position.
    PedalPosition g{};
    /// @brief A-pedal position.
    PedalPosition a{};
};

/// @struct NonArpeggio
/// @brief Shape expression recognized as a non-arpeggio sign.
struct NonArpeggio
{
    /// @brief Source candidate describing the vertical arpeggio span.
    musx::util::ArpeggioSpanCandidate candidate;
};

/// @struct RehearsalMark
/// @brief Classified rehearsal-mark text.
struct RehearsalMark
{
    /// @brief Display text of the rehearsal mark.
    std::string text;
};

/// @struct MultimeasureRestNumber
/// @brief Classified numeric label for a multimeasure rest.
///
/// Finale draws the multimeasure rest number as part of the rest itself. Some documents instead
/// carry the number in a text expression so that it can be repositioned per staff or centered
/// between staves. Such an expression is recognized by its display properties rather than by its
/// marking category, whose name carries no reliable meaning.
struct MultimeasureRestNumber
{
    /// @brief Measure count displayed by the marking.
    int number{};
};

/// @struct MultimeasureRestLabel
/// @brief Classified verbal label for a multimeasure rest, such as "TACET".
///
/// Only an assignment in the first measure of a stored multimeasure rest is classified as one, in the score or linked part
/// it was read for. Whether that rest is drawn is not considered; see #MultimeasureRestCollector. The same text anywhere
/// else, or a definition without an assignment, is classified as any other text.
struct MultimeasureRestLabel
{
    /// @brief The label as written, without surrounding whitespace.
    std::string text;
};

/// @struct MeasureRepeatCount
/// @brief Classified count of the iterations of a measure repeat.
///
/// Finale draws one- and two-bar repeats as staff alternate notation and has no counter of its own,
/// so documents number the iterations with a text expression centered over each repeated measure.
/// Such an expression is recognized by the alternate notation on its staff, because neither its text
/// nor its marking category distinguishes it from any other number.
struct MeasureRepeatCount
{
    /// @brief Iteration number displayed by the marking.
    int count{};
};

/// @struct GenericText
/// @brief Expression text without a more specific semantic classification.
struct GenericText
{
    /// @brief Source display text.
    std::string text;
};

/// @struct DynamicQualifier
/// @brief Text run that qualifies a neighboring dynamic mark.
struct DynamicQualifier
{
    /// @brief Dynamic change indicated by the qualifier.
    dynamics::Change change{dynamics::Change::Absolute};
    /// @brief Source display text.
    std::string text;
};

/// @struct Error
/// @brief Classification failure caused by invalid or unsupported source data.
struct Error
{
    /// @brief Human-readable diagnostic.
    std::string message;
};

/// @struct Suppress
/// @brief Marker payload for an expression that should not be exported.
struct Suppress
{};

/// @brief Semantic payload associated with one classified expression text run.
using RunValue = std::variant<std::monostate, dynamics::Mark, DynamicQualifier, Fermata, BreathMark, TempoText, TempoAlteration, TechniqueText,
    ExpressiveText, RehearsalMark, GenericText, Error, Suppress>;

/// @struct RunClassification
/// @brief Classification of one logical run within an expression.
struct RunClassification
{
    /// @brief Parsed Finale text chunk represented by this run.
    musx::util::EnigmaTextChunk chunk;
    /// @brief Evidence used to select #value.
    ClassificationBasis basis{ClassificationBasis::FallbackToGenericText};
    /// @brief Semantic payload for this run.
    RunValue value{};

    /// @brief Returns the payload as @c T when it contains that type.
    /// @tparam T Requested payload type.
    /// @return A pointer to the payload, or `nullptr` when the active alternative differs.
    template <typename T>
    const T* as() const noexcept
    {
        return std::get_if<T>(&value);
    }
};

} // namespace expression

/// @brief Semantic payload associated with an @ref ExpressionClassification.
using ExpressionValue = std::variant<std::monostate, dynamics::Mark, expression::Fermata, expression::BreathMark, expression::Caesura,
    articulation::StringMute, articulation::AccordionRegistration, expression::HarpDiagram, keyboardpedal::Type, PseudoTie, expression::NonArpeggio,
    expression::TempoText, expression::MetronomeMark, expression::TempoAlteration, expression::TechniqueText, expression::ExpressiveText,
    expression::RehearsalMark, expression::MultimeasureRestNumber, expression::MultimeasureRestLabel, expression::MeasureRepeatCount,
    expression::GenericText, expression::Error, expression::Suppress>;

/// @struct ExpressionMember
/// @brief One assignment of a staff-list group: where it draws the group's expression.
struct ExpressionMember
{
    /// @brief The staff, or the system edge, the member draws on.
    ExpressionScope scope{ExpressionScope::Unassigned};
    /// @brief The staff, when #scope is ExpressionScope::Staff.
    musx::dom::StaffCmper staff{};
    /// @brief Which side of its staff the member is drawn on, or `NotApplicable` when the source does not say.
    musx::dom::VerticalPlacement placement{musx::dom::VerticalPlacement::NotApplicable};
};

/// @struct ExpressionClassification
/// @brief Exporter-neutral semantic classification of one Finale expression.
struct ExpressionClassification
{
    /// @brief Top-level semantic class.
    ExpressionType type{ExpressionType::GenericText};
    /// @brief Evidence used to select #type and #value.
    ClassificationBasis basis{ClassificationBasis::FallbackToGenericText};
    /// @brief Where the classified assignment draws the expression. Unassigned when no assignment was given.
    ExpressionScope scope{ExpressionScope::Unassigned};
    /// @brief Parsing context retained when the source contains Enigma text commands.
    std::optional<musx::util::EnigmaParsingContext> enigmaCtx;
    /// @brief Semantic payload associated with #type.
    ExpressionValue value{};
    /// @brief Per-run classifications for expressions containing mixed content.
    std::vector<expression::RunClassification> runs;
    /// @brief Every member of the assignment group, in the order of ExpressionAssignmentGroup::members.
    /// Filled for a group's classification by #groupExpressionAssignments; empty otherwise.
    std::vector<ExpressionMember> members;

    /// @brief Returns the payload as @c T when it contains that type.
    /// @tparam T Requested payload type.
    /// @return A pointer to the payload, or `nullptr` when the active alternative differs.
    template <typename T>
    const T* as() const noexcept
    {
        return std::get_if<T>(&value);
    }

private:
    template <typename T, ExpressionType EnumVal>
    const T& checkedPayload(const char* enumDesc) const
    {
        assert(type == EnumVal);
        if (type != EnumVal) {
            throw std::logic_error(std::string("ExpressionClassification type is not ") + enumDesc + ".");
        }
        return std::get<T>(value);
    }

public:
    /// @brief Returns the classified dynamic mark.
    /// @throws std::logic_error if #type is not ExpressionType::Dynamic.
    const dynamics::Mark& dynamic() const { return checkedPayload<dynamics::Mark, ExpressionType::Dynamic>("Dynamic"); }

    /// @brief Returns the classified fermata.
    /// @throws std::logic_error if #type is not ExpressionType::Fermata.
    const expression::Fermata& fermata() const { return checkedPayload<expression::Fermata, ExpressionType::Fermata>("Fermata"); }

    /// @brief Returns the classified breath mark.
    /// @throws std::logic_error if #type is not ExpressionType::BreathMark.
    const expression::BreathMark& breathMark() const { return checkedPayload<expression::BreathMark, ExpressionType::BreathMark>("BreathMark"); }

    /// @brief Returns the classified caesura.
    /// @throws std::logic_error if #type is not ExpressionType::Caesura.
    const expression::Caesura& caesura() const { return checkedPayload<expression::Caesura, ExpressionType::Caesura>("Caesura"); }

    /// @brief Returns the classified string-mute symbol.
    /// @throws std::logic_error if #type is not ExpressionType::StringMute.
    const articulation::StringMute& stringMute() const { return checkedPayload<articulation::StringMute, ExpressionType::StringMute>("StringMute"); }

    /// @brief Returns the classified accordion-registration glyph sequence.
    /// @throws std::logic_error if #type is not ExpressionType::AccordionRegistration.
    const articulation::AccordionRegistration& accordionRegistration() const
    {
        return checkedPayload<articulation::AccordionRegistration, ExpressionType::AccordionRegistration>("AccordionRegistration");
    }

    /// @brief Returns the classified harp-pedal diagram.
    /// @throws std::logic_error if #type is not ExpressionType::HarpDiagram.
    const expression::HarpDiagram& harpDiagram() const { return checkedPayload<expression::HarpDiagram, ExpressionType::HarpDiagram>("HarpDiagram"); }

    /// @brief Returns the classified keyboard-pedal marking.
    /// @throws std::logic_error if #type is not ExpressionType::KeyboardPedal.
    keyboardpedal::Type keyboardPedal() const { return checkedPayload<keyboardpedal::Type, ExpressionType::KeyboardPedal>("KeyboardPedal"); }

    /// @brief Returns the classified pseudo-tie.
    /// @throws std::logic_error if #type is not ExpressionType::PseudoTie.
    const PseudoTie& pseudoTie() const { return checkedPayload<PseudoTie, ExpressionType::PseudoTie>("PseudoTie"); }

    /// @brief Returns the classified non-arpeggio sign.
    /// @throws std::logic_error if #type is not ExpressionType::NonArpeggio.
    const expression::NonArpeggio& nonArpeggio() const { return checkedPayload<expression::NonArpeggio, ExpressionType::NonArpeggio>("NonArpeggio"); }

    /// @brief Returns the classified absolute tempo indication.
    /// @throws std::logic_error if #type is not ExpressionType::TempoMark.
    const expression::TempoText& tempoText() const { return checkedPayload<expression::TempoText, ExpressionType::TempoMark>("TempoText"); }

    /// @brief Returns the classified standalone metronome marking.
    /// @throws std::logic_error if #type is not ExpressionType::MetronomeMark.
    const expression::MetronomeMark& metronomeMark() const
    {
        return checkedPayload<expression::MetronomeMark, ExpressionType::MetronomeMark>("MetronomeMark");
    }

    /// @brief Returns the classified relative tempo alteration.
    /// @throws std::logic_error if #type is not ExpressionType::TempoAlteration.
    const expression::TempoAlteration& tempoAlteration() const
    {
        return checkedPayload<expression::TempoAlteration, ExpressionType::TempoAlteration>("TempoAlteration");
    }

    /// @brief Returns the classified performance-technique text.
    /// @throws std::logic_error if #type is not ExpressionType::TechniqueText.
    const expression::TechniqueText& techniqueText() const
    {
        return checkedPayload<expression::TechniqueText, ExpressionType::TechniqueText>("TechniqueText");
    }

    /// @brief Returns the classified expressive text.
    /// @throws std::logic_error if #type is not ExpressionType::ExpressiveText.
    const expression::ExpressiveText& expressiveText() const
    {
        return checkedPayload<expression::ExpressiveText, ExpressionType::ExpressiveText>("ExpressiveText");
    }

    /// @brief Returns the classified rehearsal mark.
    /// @throws std::logic_error if #type is not ExpressionType::RehearsalMark.
    const expression::RehearsalMark& rehearsalMark() const
    {
        return checkedPayload<expression::RehearsalMark, ExpressionType::RehearsalMark>("RehearsalMark");
    }

    /// @brief Returns the classified multimeasure rest number.
    /// @throws std::logic_error if #type is not ExpressionType::MultimeasureRestNumber.
    const expression::MultimeasureRestNumber& multimeasureRestNumber() const
    {
        return checkedPayload<expression::MultimeasureRestNumber, ExpressionType::MultimeasureRestNumber>("MultimeasureRestNumber");
    }

    /// @brief Returns the classified multimeasure rest label.
    /// @throws std::logic_error if #type is not ExpressionType::MultimeasureRestLabel.
    const expression::MultimeasureRestLabel& multimeasureRestLabel() const
    {
        return checkedPayload<expression::MultimeasureRestLabel, ExpressionType::MultimeasureRestLabel>("MultimeasureRestLabel");
    }

    /// @brief Returns the classified measure repeat count.
    /// @throws std::logic_error if #type is not ExpressionType::MeasureRepeatCount.
    const expression::MeasureRepeatCount& measureRepeatCount() const
    {
        return checkedPayload<expression::MeasureRepeatCount, ExpressionType::MeasureRepeatCount>("MeasureRepeatCount");
    }

    /// @brief Returns the unclassified expression text.
    /// @throws std::logic_error if #type is not ExpressionType::GenericText.
    const expression::GenericText& genericText() const { return checkedPayload<expression::GenericText, ExpressionType::GenericText>("GenericText"); }

    /// @brief Returns the classification diagnostic.
    /// @throws std::logic_error if #type is not ExpressionType::Error.
    const expression::Error& error() const { return checkedPayload<expression::Error, ExpressionType::Error>("Error"); }
};

/// @struct ExpressionAssignmentClassification
/// @brief Classification paired with the Finale measure-expression assignment that produced it.
struct ExpressionAssignmentClassification
{
    /// @brief Source measure-expression assignment.
    musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign> assignment;
    /// @brief Semantic classification of the assigned expression.
    ExpressionClassification classification;
};

/// @struct ExpressionAssignmentGroup
/// @brief The assignments Finale created together from one staff list, or a lone assignment as a group of one.
///
/// A staff list places one assignment on each staff it names, and Finale numbers the set with a
/// staff group so that it can edit them together. The group is one marking: it has one expression,
/// one position, and one classification, and the member on the lowest inci (usually the floating
/// top-staff member) names it. Where Finale left the group number off, a floating top-staff
/// assignment gathers the ungrouped assignments of the same expression at the same position and
/// names the group itself.
struct ExpressionAssignmentGroup
{
    /// @brief Finale staff group shared by the members, or zero for a lone assignment.
    int staffGroup{};
    /// @brief The member that names the group: the lowest inci, or the floating top-staff member of an ungrouped set.
    musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign> primary;
    /// @brief Every member shown in the requested score or part, #primary first.
    std::vector<musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>> members;
    /// @brief The group's classification. A floating top-staff member's classification wins.
    ExpressionClassification classification;

    /// @brief True when the group came from a staff list rather than from a single assignment.
    [[nodiscard]] bool isStaffListGroup() const noexcept { return staffGroup != 0; }
};

/// @brief Determines where a Finale measure-expression assignment draws its expression.
ExpressionScope classifyExpressionScope(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment);

/// @brief Classifies the expression referenced by a Finale measure-expression assignment.
/// @param assignment Source assignment whose expression definition is resolved and classified.
/// @return Exporter-neutral expression classification.
ExpressionClassification classifyExpression(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment);

/// @brief Groups one measure's assignments by Finale staff group and classifies each group once.
///
/// Assignments not shown in the requested score or part are left out, so a part sees only the
/// members it draws. Hidden assignments are kept, because Finale still plays them; a caller that
/// draws decides from the primary member's `hidden` flag. Groups are returned in order of their
/// primary member.
/// @param assignments One measure's assignments, as read for the requested score or part.
std::vector<ExpressionAssignmentGroup> groupExpressionAssignments(
    const musx::dom::MusxInstanceList<musx::dom::others::MeasureExprAssign>& assignments);

/// @struct ExpressionFilter
/// @brief Which expression assignments of a measure a scan visits.
///
/// A scan never visits an assignment that is not shown in the measure's requested score or part, or that the active
/// part-voicing policy excludes.
struct ExpressionFilter
{
    /// @brief The only staff to visit, or nullopt for every staff. An assignment that floats to the top or bottom of the
    /// system is on the staff it resolves to in Scroll View.
    std::optional<musx::dom::StaffCmper> staffId;
    /// @brief Whether to visit hidden assignments, which Finale still plays.
    bool includeHidden{};
};

/// @class ScannedExpression
/// @brief One expression assignment that #iterateExpressions visits, classified only if the caller asks.
class ScannedExpression
{
public:
    explicit ScannedExpression(musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign> assignment)
        : m_assignment(std::move(assignment))
    {}

    /// @brief The assignment, as read for the requested score or part. Never null.
    [[nodiscard]] const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment() const noexcept { return m_assignment; }

    /// @brief The assignment's own classification. The first call computes it.
    [[nodiscard]] const ExpressionClassification& classification() const;

private:
    musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign> m_assignment;
    mutable std::optional<ExpressionClassification> m_classification;
};

/// @brief Visits a measure's expression assignments, in inci order.
/// @param measure The measure, as read for the score or part whose expressions are wanted.
/// @param filter Which assignments to visit.
/// @param callback Called once per assignment. Return false to stop the scan.
/// @return True if every assignment was visited. False if @p callback stopped the scan.
/// @throws std::invalid_argument if @p measure is null.
bool iterateExpressions(const musx::dom::MusxInstance<musx::dom::others::Measure>& measure, const ExpressionFilter& filter,
    const std::function<bool(const ScannedExpression&)>& callback);

/// @brief Groups the assignments that #iterateExpressions visits, as the other overload does.
/// @param measure The measure, as read for the score or part whose expressions are wanted.
/// @param filter Which assignments to group. A group has only the members that pass.
/// @throws std::invalid_argument if @p measure is null.
std::vector<ExpressionAssignmentGroup> groupExpressionAssignments(
    const musx::dom::MusxInstance<musx::dom::others::Measure>& measure, const ExpressionFilter& filter);

/// @brief Classifies a list of Finale measure-expression assignments.
///
/// Every member of a staff-list group receives the group's classification (see
/// #groupExpressionAssignments) with its own #ExpressionClassification::scope. Unlike the grouping
/// function, this one keeps assignments not shown in the requested part. Assignments on layers
/// excluded by the active part-voicing policy receive #ExpressionType::Suppress.
/// @param assignments Source assignments to classify.
/// @return One assignment/classification pair for each input assignment, in input order.
std::vector<ExpressionAssignmentClassification> classifyExpressionAssignments(
    const musx::dom::MusxInstanceList<musx::dom::others::MeasureExprAssign>& assignments);

/// @brief Classifies a Finale text-expression definition.
/// @param def Source text-expression definition.
/// @param assignment Optional assignment providing placement and category context.
/// @return Exporter-neutral expression classification.
ExpressionClassification classifyExpression(const musx::dom::MusxInstance<musx::dom::others::TextExpressionDef>& def,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment = {});

/// @brief Classifies a Finale shape-expression definition.
/// @param def Source shape-expression definition.
/// @param assignment Optional assignment providing placement and category context.
/// @return Exporter-neutral expression classification.
ExpressionClassification classifyExpression(const musx::dom::MusxInstance<musx::dom::others::ShapeExpressionDef>& def,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment = {});

} // namespace classify
} // namespace denigma
