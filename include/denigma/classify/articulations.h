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

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "denigma/classify/classifier_common.h"
#include "musx/musx.h"
#include "musx/util/Arpeggio.h"

namespace denigma {

/// @namespace denigma::classify
/// @brief Music classification helpers for Finale symbol extraction.
namespace classify {

namespace articulation {

/// @struct ArticulationMark
/// @brief Classification for one articulation mark represented by a musx articulation symbol.
struct ArticulationMark
{
    /// @enum Type
    /// @brief Articulation mark type recognized by the classifier.
    enum class Type {
        Accent,
        SoftAccent,
        Spiccato,
        Staccatissimo,
        Staccato,
        Stress,
        StrongAccent,
        Tenuto,
        Unstress
    };

    /// Articulation mark type.
    Type type{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct ArticulationMarks
/// @brief Classification for one or more articulation marks represented by a musx articulation symbol.
struct ArticulationMarks
{
    /// One or more articulation marks represented by the source symbol.
    std::vector<ArticulationMark> marks;
};

/// @struct TechniqueMark
/// @brief Classification for one note-attached technique mark represented by a musx articulation symbol.
struct TechniqueMark
{
    /// @enum Type
    /// @brief Technique mark type recognized by the classifier.
    enum class Type {
        BrassBend,
        BrassFlip,
        BrassHalfMuted,
        BrassLift,
        BrassOpen,
        BrassSmear,
        BrassStopped,
        BuzzPizzicato,
        Fingernails,
        LeftHandPizzicato,
        SnapPizzicato,
        ThumbPosition,
        UpBow,
        DownBow,
        StringHarmonic
    };

    /// Technique mark type.
    Type type{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct HarmonMute
/// @brief Classification for one note-attached Harmon mute technique symbol with qualifier state.
struct HarmonMute
{
    /// @enum Qualifier
    /// @brief Distinguishes the displayed stem / closed state of the Harmon mute symbol.
    enum class Qualifier {
        Closed,
        HalfLeft,
        HalfRight,
        Open
    };

    /// Harmon mute qualifier encoded by the source glyph.
    Qualifier qualifier{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct PluckedDamp
/// @brief Classification for a plucked-string damping symbol.
struct PluckedDamp
{
    /// @enum Type
    /// @brief Distinguishes damping selected strings from damping all strings.
    enum class Type {
        Damp,
        DampAll
    };

    /// Damping scope encoded by the source glyph.
    Type type{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct StringMute
/// @brief Classification for a string mute on/off symbol.
struct StringMute
{
    /// @enum Type
    /// @brief Whether the source symbol applies or removes the string mute.
    enum class Type {
        On,
        Off
    };

    /// Mute state encoded by the source glyph.
    Type type{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct AccordionRegistration
/// @brief A precomposed SMuFL accordion-registration glyph found in Finale notation.
///
/// Classification currently covers only a single precomposed registration glyph (e.g.
/// `accdnRH3RanksClarinet`). Combining sequences, where a Finale user assembles a custom
/// diagram from a combining base glyph plus one or more `accdnCombDot` glyphs, are not
/// classified; see the accordion registration entry in the MusicXML roadmap.
struct AccordionRegistration
{
    /// @enum Hand
    /// @brief Hand designation encoded by the registration diagram.
    enum class Hand {
        Other,
        Right,
        Left
    };

    /// @enum RankCount
    /// @brief Number of reed ranks in the registration diagram.
    enum class RankCount {
        Other,
        Two,
        Three,
        Four
    };

    /// @enum InstrumentType
    /// @brief Named accordion instrument or reed preset encoded by a glyph.
    enum class InstrumentType {
        Other,
        Piccolo,
        Clarinet,
        Bassoon,
        Oboe,
        Violin,
        ImitationMusette,
        AuthenticMusette,
        Organ,
        Harmonium,
        Bandoneon,
        Accordion
    };

    /// @enum DotPosition
    /// @brief Logical vertical position of a registration dot, from top to bottom.
    enum class DotPosition {
        Other,
        Top,
        UpperMiddle,
        Middle,
        LowerMiddle,
        Bottom
    };

    /// @struct Dot
    /// @brief One registration dot decoded from the precomposed glyph.
    struct Dot
    {
        /// Logical position decoded from the precomposed glyph.
        DotPosition position{};
    };

    /// Hand encoded by the source glyph family.
    Hand hand{};
    /// Number of ranks encoded by the source glyph family.
    RankCount rankCount{};
    /// Named instrument or reed preset, when the source glyph identifies one.
    InstrumentType instrumentType{};
    /// Registration dots, preserving multiplicity.
    std::vector<Dot> dots;
    /// Canonical SMuFL name for the recognized registration glyph, as a single-element sequence.
    std::vector<std::string> glyphNames;
};

/// @struct Tremolo
/// @brief Classification for tremolo articulation marks.
struct Tremolo
{
    /// @enum Style
    /// @brief Distinguishes measured from unmeasured tremolo marks.
    enum class Style {
        Measured,
        Unmeasured
    };

    /// Tremolo style.
    Style style{};
    /// Number of tremolo strokes.
    int marks{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct Fermata
/// @brief Classification for fermata articulation marks.
struct Fermata
{
    /// @enum Shape
    /// @brief Visual fermata shape.
    enum class Shape {
        Normal,
        Angled,
        DoubleAngled,
        Square,
        DoubleSquare,
        HalfCurve,
        DoubleDot,
        Curlew
    };

    /// @enum Duration
    /// @brief Finale playback-duration class associated with the fermata.
    enum class Duration {
        Auto,
        VeryShort,
        Short,
        Long,
        VeryLong
    };

    /// Visual fermata shape.
    Shape shape{};
    /// Playback-duration class.
    Duration duration{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct BreathMark
/// @brief Classification for breath marks.
struct BreathMark
{
    /// @enum Type
    /// @brief Breath mark type.
    enum class Type {
        Unspecified,
        Comma,
        Tick,
        Upbow,
        Salzedo
    };

    /// Classified breath mark type.
    Type type{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct Caesura
/// @brief Classification for caesura articulation marks.
struct Caesura
{
    /// @enum Type
    /// @brief Caesura type.
    enum class Type {
        Normal,
        Curved,
        Short,
        Thick,
        Chant,
        SingleStroke
    };

    /// Classified caesura type.
    Type type{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct Arpeggio
/// @brief Classification for arpeggio articulation marks.
struct Arpeggio
{
    /// @enum Type
    /// @brief Arpeggio type.
    enum class Type {
        VerticalSegment,
        Normal,
        Up,
        Down
    };

    /// Classified arpeggio type.
    Type type{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
    /// The vertical span the arpeggio covers, or nullopt when no span resolved or the
    /// classification came from a glyph alone, as through classifyArticulationSymbol.
    std::optional<musx::util::ArpeggioSpanCandidate> candidate;
};

/// @struct StrumArrow
/// @brief Classification for an arrow that shows which way to strum a chord.
/// @details A SMuFL strum-direction glyph is one wherever it is placed. A straight arrow is one only when it stands
/// left of the chord, near its top, and its #ArticulationClassification::placement is then
/// `VerticalPlacement::NotApplicable`. The direction is the way the glyph points. Notation conventions differ in how
/// that relates to the order in which the chord's pitches sound.
struct StrumArrow
{
    /// @enum Direction
    /// @brief The way the arrow points.
    enum class Direction {
        Up,
        Down
    };

    /// The way the arrow points.
    Direction direction{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct Ornament
/// @brief Classification for ornament articulation marks.
struct Ornament
{
    /// @enum Accidental
    /// @brief Accidentals attached to an ornament sign.
    enum class Accidental {
        Unspecified,
        Flat,
        Natural,
        Sharp
    };

    /// @enum Type
    /// @brief Ornament types recognized by the classifier.
    enum class Type {
        InvertedMordent,
        InvertedTurn,
        Mordent,
        Shake,
        Trill,
        Turn
    };

    /// @struct AccidentalMark
    /// @brief Accidental sign attached to an ornament.
    struct AccidentalMark
    {
        /// Accidental sign shown with the ornament.
        Accidental accidental{};
        /// Placement of the accidental relative to the ornament sign.
        musx::dom::VerticalPlacement placement{};
    };

    /// Classified ornament type.
    Type type{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
    /// Accidentals attached to the ornament sign.
    std::vector<AccidentalMark> accidentals;
};

/// @struct VerticalEntryBracket
/// @brief Classification for Finale vertical entry bracket shapes.
struct VerticalEntryBracket
{
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct NoteSlide
/// @brief Classification for an indeterminate slide into or out of one note: a scoop, plop, falloff, or doit.
///
/// Finale assigns the mark to the entry. The marks of one kind (into or out of the note) that an entry's visible
/// assignments carry are dealt one per note in assignment order, starting from the note furthest from the stem and
/// moving toward the stem, among the notes included in the part's voicing. A hidden slide takes the note that the
/// next visible slide of its kind would.
struct NoteSlide
{
    /// @enum Type
    /// @brief Slide type.
    enum class Type {
        Scoop,
        Plop,
        Falloff,
        Doit
    };

    /// Classified slide type.
    Type type{};
    /// The note the slide belongs to. Falsy for a rest, for a slide beyond the number of notes, and when the
    /// classification came from a glyph alone, as through classifyArticulationSymbol.
    musx::dom::NoteInfoPtr note;
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};

    /// Returns true for a slide into the note (scoop or plop), false for one out of it (falloff or doit).
    bool isIntoNote() const noexcept { return type == Type::Scoop || type == Type::Plop; }
};

/// @struct BracketEnclosure
/// @brief Classification for a pair of articulations, such as parentheses or brackets, that enclose one note of an
/// entry, as around a ghost note, or a whole rest entry.
///
/// Finale has no such enclosure of its own (its enclosures belong to text), so an author draws one with two positioned
/// articulations, which classify as one enclosure reported at the opening delimiter's assignment:
/// - The opening delimiter lies left of what it encloses, with its handle within a vertical window around the
///   enclosed note's or rest's staff position. A note's window is set mostly below the note, and a rest's is looser.
///   When the handle lies within the windows of more than one note, as in a chord with a second, it encloses the note
///   whose window center is closest.
/// - The closing delimiter draws the same type of enclosure in the same font, is hidden exactly when the opening
///   delimiter is, has its handle within a small vertical tolerance of the opening delimiter's, and lies right of the
///   enclosed note's or rest's center. A closing parenthesis curves away from what it encloses, so its handle can sit
///   close to it.
///
/// The enclosed width is a rule-of-thumb estimate: for a note, by note value and scaled by the notehead's size
/// percentage; for a rest, one width for every rest. Either is scaled by the entry's size and, on a grace entry, by
/// the grace note size.
///
/// A manually positioned delimiter is measured from the entry's origin, the left edge of the primary notehead column or
/// of the rest. A delimiter positioned horizontally by Finale is centered on that column or rest, moved by the
/// definition's and the assignment's horizontal offsets. A note of a second drawn on the other side of the stem is
/// taken to lie one notehead width (before its size percentage) from the column. A delimiter whose position cannot be
/// determined is not paired. Each note or rest has at most one enclosure, and a delimiter that does not pair
/// classifies as std::monostate.
struct BracketEnclosure
{
    /// @enum Type
    /// @brief The delimiters that draw the enclosure.
    enum class Type {
        Parentheses,
        Brackets
    };

    /// Delimiters that draw the enclosure.
    Type type{};
    /// The enclosed note, or falsy when the enclosure encloses the whole entry, as for a rest.
    musx::dom::NoteInfoPtr note;
    /// The assignment of the closing delimiter. The opening delimiter's is #ArticulationClassification::assignment.
    musx::dom::MusxInstance<musx::dom::details::ArticulationAssign> closingAssignment;
};

/// @struct SpanningEnclosure
/// @brief Classification for one end of an enclosure, such as parentheses or brackets, around several entries.
///
/// An author draws such an enclosure with an opening delimiter on the first entry and a closing delimiter on the
/// last. A positioned delimiter that pairs with no other on its entry (see #BracketEnclosure) is one end of a spanning
/// enclosure when the entry has no unpaired delimiter of the other side, positioned or not and of either type, among
/// the assignments with the same hidden state. An opening delimiter must lie left of the entry, and a closing
/// delimiter right of the center of its primary notehead column or rest. The classifier does not pair the two ends
/// across entries.
struct SpanningEnclosure
{
    /// @enum Side
    /// @brief The end of the enclosure the delimiter draws.
    enum class Side {
        Opening,
        Closing
    };

    /// Delimiters that draw the enclosure.
    BracketEnclosure::Type type{};
    /// The end of the enclosure the delimiter draws.
    Side side{};
};

/// @struct ParenthesizedAccidental
/// @brief Classification for a parenthesized accidental drawn as an articulation beside one note of an entry.
///
/// The symbol is a font's parenthesized accidental glyph, such as Finale's optional `accidentalFlatParens`. It belongs
/// to a note whose alteration in the current view matches the glyph's accidental, whether or not the note also
/// displays an accidental of its own; the glyph stands for the note's accidental, so an exporter writes one accidental,
/// in parentheses. Its handle lies within one staff position of the note, and it lies left of the notehead, measured as
/// for #BracketEnclosure. Of notes equally close to the handle, the one further from the stem is chosen. Each note has
/// at most one, and visible and hidden assignments claim notes independently. A glyph that finds no such note
/// classifies as #UnrecognizedMark. Notes on a staff whose notation is not standard are not considered.
struct ParenthesizedAccidental
{
    /// @enum Accidental
    /// @brief The accidental the glyph draws.
    enum class Accidental {
        DoubleFlat,
        Flat,
        Natural,
        Sharp,
        DoubleSharp
    };

    /// The accidental the glyph draws.
    Accidental accidental{};
    /// The note the accidental belongs to. Falsy only when the classification came from a glyph alone, as through
    /// classifyArticulationSymbol.
    musx::dom::NoteInfoPtr note;
    /// Whether an accidental on #note restates the alteration already in force, rather than one the note needs.
    bool isCourtesy{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};

    /// Returns the chromatic alteration of #accidental, in semitones.
    int calcAlteration() const noexcept
    {
        switch (accidental) {
        case Accidental::DoubleFlat: return -2;
        case Accidental::Flat: return -1;
        case Accidental::Natural: return 0;
        case Accidental::Sharp: return 1;
        case Accidental::DoubleSharp: return 2;
        }
        return 0;
    }
};

/// @struct OtherMark
/// @brief Classification for recognized articulation symbols that have no more specific Denigma classification.
struct OtherMark
{
    /// @enum Category
    /// @brief Broad notation category for preserving a known but unclassified mark.
    enum class Category {
        Articulation,
        PerformanceTechnique
    };

    /// Broad notation category for the mark.
    Category category{};
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

/// @struct UnrecognizedMark
/// @brief Classification for an assigned articulation symbol that no other classification recognizes.
/// @details #ArticulationClassification::symbol says what the assignment draws, so that an exporter can still draw it.
struct UnrecognizedMark
{
    /// Visual style encoded by the source glyph variant.
    GlyphStyle glyphStyle{};
};

} // namespace articulation

/// Variant payload for articulation classification.
using ArticulationValue = std::variant<std::monostate, articulation::ArticulationMarks, articulation::TechniqueMark, articulation::HarmonMute,
    articulation::PluckedDamp, articulation::StringMute, articulation::Tremolo, articulation::Fermata, articulation::BreathMark,
    articulation::Caesura, articulation::Arpeggio, articulation::StrumArrow, articulation::Ornament, articulation::AccordionRegistration,
    articulation::VerticalEntryBracket, articulation::NoteSlide, articulation::BracketEnclosure, articulation::SpanningEnclosure,
    articulation::ParenthesizedAccidental, PseudoTie, articulation::OtherMark, articulation::UnrecognizedMark>;

/// @struct ArticulationClassification
/// @brief Result returned by articulation classification.
struct ArticulationClassification
{
    /// Classified articulation payload, or std::monostate when no articulation was recognized.
    ArticulationValue value{};
    /// The classified assignment, or null when the classification came from a glyph alone, as through
    /// #classifyArticulationSymbol. For a #articulation::BracketEnclosure, the opening delimiter's assignment.
    musx::dom::MusxInstance<musx::dom::details::ArticulationAssign> assignment;
    /// Resolved placement of the assigned articulation, when classified from an assignment.
    musx::dom::VerticalPlacement placement{musx::dom::VerticalPlacement::NotApplicable};
    /// The symbol the assignment draws, a character in its font or a Shape Designer shape, when classified from an
    /// assignment whose symbol can be determined. For a #articulation::BracketEnclosure, the opening delimiter's.
    std::optional<musx::dom::others::ArticulationDef::SelectedSymbol> symbol;
    /// Standard SMuFL glyph name of the recognized symbol, when it has one. A font's optional glyph, such as one of
    /// Finale's own, is recognized but has none here.
    std::optional<std::string> glyphName;

    /// Returns true when the source was recognized as an articulation.
    explicit operator bool() const noexcept { return !std::holds_alternative<std::monostate>(value); }

    /// Returns the classified payload as T, or nullptr when it has another type.
    template <typename T>
    const T* as() const noexcept
    {
        return std::get_if<T>(&value);
    }

    /// Returns true when the classified payload has type T.
    template <typename T>
    bool is() const noexcept
    {
        return std::holds_alternative<T>(value);
    }
};

/// Options for #classifyArticulations.
struct ArticulationClassificationOptions
{
    /// Whether hidden assignments are classified. A caller that skips them can save the cost of classifying them.
    bool includeHidden{true};
};

/// Classifies the articulation assignments of an entry.
/// @details The result holds one classification per assignment, in assignment order. An assignment that draws a
/// symbol no other classification recognizes, including a delimiter that neither pairs with another nor ends a
/// #articulation::SpanningEnclosure and a parenthesized accidental that belongs to no note, classifies as
/// #articulation::UnrecognizedMark; one whose symbol cannot be determined classifies as std::monostate. Hidden
/// assignments are included unless @p options excludes them, and each classification's assignment tells whether it
/// is hidden. Excluding hidden assignments does not change how the visible ones classify. The exception is a
/// #articulation::BracketEnclosure, whose two assignments yield one classification, at the position of the opening
/// delimiter.
std::vector<ArticulationClassification> classifyArticulations(
    const musx::dom::EntryInfoPtr& entryInfo, const ArticulationClassificationOptions& options = {});
/// Classifies an articulation symbol from a font and character code.
/// @details An up or down arrow other than a strum-direction glyph is left unclassified, since only its placement beside
/// a chord shows it to be an #articulation::Arpeggio or an #articulation::StrumArrow.
ArticulationClassification classifyArticulationSymbol(const musx::dom::MusxInstance<musx::dom::FontInfo>& fontInfo, char32_t symbol);

} // namespace classify
} // namespace denigma
