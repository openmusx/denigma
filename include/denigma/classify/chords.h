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

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "musx/musx.h"

namespace denigma {
namespace classify {

namespace chord {

/// @enum BassArrangement
/// @brief Visual arrangement of an alternate bass relative to the chord root.
enum class BassArrangement {
    Horizontal,
    Vertical,
    Diagonal
};

/// @enum Quality
/// @brief Harmonic quality recognized in a Finale chord suffix.
///
/// These are the qualities MusicXML models as chord kinds. Anything the suffix adds beyond the
/// quality is reported separately as a @ref chord::Degree.
enum class Quality {
    Major,              ///< Major triad. Also the quality of a chord with no displayed suffix.
    Minor,              ///< Minor triad.
    Augmented,          ///< Augmented triad.
    Diminished,         ///< Diminished triad.
    Dominant,           ///< Dominant (minor) seventh.
    AugmentedSeventh,   ///< Augmented triad with a minor seventh.
    MajorSeventh,       ///< Major seventh.
    MinorSeventh,       ///< Minor seventh.
    DiminishedSeventh,  ///< Diminished seventh.
    HalfDiminished,     ///< Half-diminished seventh.
    MajorMinor,         ///< Minor triad with a major seventh.
    MajorSixth,         ///< Major sixth.
    MinorSixth,         ///< Minor sixth.
    DominantNinth,      ///< Dominant ninth.
    MajorNinth,         ///< Major ninth.
    MinorNinth,         ///< Minor ninth.
    DominantEleventh,   ///< Dominant eleventh.
    MajorEleventh,      ///< Major eleventh.
    MinorEleventh,      ///< Minor eleventh.
    DominantThirteenth, ///< Dominant thirteenth.
    MajorThirteenth,    ///< Major thirteenth.
    MinorThirteenth,    ///< Minor thirteenth.
    SuspendedSecond,    ///< Suspended second.
    SuspendedFourth,    ///< Suspended fourth.
    Pedal,              ///< Pedal point.
    None,               ///< No chord sounds ("N.C.").
    Power               ///< Power chord (root and fifth).
};

/// @struct Degree
/// @brief One degree alteration that a chord suffix applies on top of its #chord::Quality.
struct Degree
{
    /// @enum Type
    /// @brief How the degree modifies the chord.
    enum class Type {
        Add,    ///< The degree is added to the chord.
        Remove, ///< The degree is omitted from the chord.
        Alter   ///< A degree already present in the chord is chromatically altered.
    };

    int value{};                ///< Degree number relative to the root, such as 9, 11, or 13.
    int alteration{};           ///< Chromatic alteration in semitones: -1 for flat, 1 for sharp, 0 for none.
    Type type{Type::Add};     ///< How the degree modifies the chord.
    bool impliedByText{};       ///< True when the suffix text already spells this degree out, such as
                                ///< the seventh in "7sus4". The chord sounds it, but a consumer that
                                ///< renders the suffix text must not draw the degree a second time.
};

/// @struct SuffixString
/// @brief One contiguous logical text string within a Finale chord suffix.
///
/// A Finale suffix is a sequence of individually positioned glyphs. Consecutive glyphs that share a
/// vertical offset form one string, so a suffix that stacks text produces more than one of these.
struct SuffixString
{
    /// @enum Position
    /// @brief Logical vertical position of a Finale chord-suffix string.
    ///
    /// Finale nudges parentheses and accidentals slightly off the baseline within a single line of
    /// text. Only a shift of at least half the em counts as a separately stacked line.
    enum class Position {
        Inline, ///< On the suffix baseline.
        Above,  ///< Stacked above the suffix baseline.
        Below   ///< Stacked below the suffix baseline.
    };

    std::string text;                       ///< The string's text as Unicode.
    Position position{Position::Inline};  ///< The string's position relative to the suffix baseline.
};

/// @struct SuffixFontRun
/// @brief A stretch of chord-suffix text that reads as intended in one font.
///
/// A suffix may change font from glyph to glyph, such as a letter in a text font followed by an arrow
/// in a symbol font. A consumer that can give each stretch of text its own font uses these runs.
/// A glyph that a font mapping resolved to Unicode text, such as a flat in a music font, does not
/// depend on its font, so it joins the run beside it instead of starting its own.
struct SuffixFontRun
{
    std::string text;                                ///< The run's text as Unicode, as it appears in the suffix's strings.
    std::shared_ptr<const musx::dom::FontInfo> font; ///< The font of the run's character codes. Null when they have none.
};

} // namespace chord

/// @struct ChordSuffixClassification
/// @brief Classified logical strings reconstructed from Finale chord-suffix elements.
struct ChordSuffixClassification
{
    /// The suffix's logical strings in Finale's source order. (See @ref chord::SuffixString.)
    std::vector<chord::SuffixString> strings;
    /// The suffix's text split where a character's font changes, in Finale's source order. Joined, the
    /// runs give the same text as #calcText. (See @ref chord::SuffixFontRun.)
    std::vector<chord::SuffixFontRun> fontRuns;
    /// The recognized harmonic quality, or std::nullopt when the suffix text could not be parsed.
    std::optional<chord::Quality> quality;
    /// Degrees the suffix applies on top of #quality, in source order.
    std::vector<chord::Degree> degrees;
    /// True when the suffix shows @ref degrees inside parentheses.
    bool parenthesizeDegrees{};
    /// True when the suffix shows @ref degrees stacked vertically instead of running left to right.
    bool stackDegrees{};
    /// True when a single pair of parentheses encloses the entire suffix text.
    bool hasOuterParentheses{};
    /// True when the suffix contains a private-use character, or a symbol-font glyph code, that no known
    /// font mapping resolved. The character is preserved in #strings, but it may not render outside its
    /// original font.
    bool hasUnrecognizedGlyphs{};

    /// @brief Concatenates the classified strings in Finale's source order.
    /// @return The suffix as a single line of Unicode text, with any stacking flattened.
    std::string calcText() const;
};

/// @struct FontFretboard
/// @brief A fretboard that Finale draws as a character from the fretboard font, with no diagram data.
struct FontFretboard
{};

/// @brief The fretboard Finale displays with a chord: a structured diagram or a font character.
///
/// A diagram is musxdom's display data as Finale stores it: every cell in source order with its
/// shape, and each barre with its own fret and string range.
using FretboardClassification = std::variant<musx::util::FretboardDisplayData, FontFretboard>;

/// @struct ChordSymbolClassification
/// @brief Target-neutral musical and display semantics of a Finale chord assignment.
struct ChordSymbolClassification
{
    /// The written root spelling. A chord symbol has no octave, so only the note name and alteration are meaningful.
    music_theory::Pitch root;
    bool rootLowerCase{};
    bool showRoot{};
    ChordSuffixClassification suffix;
    bool showSuffix{};
    /// The written alternate-bass spelling, when the chord shows one. Its octave is not meaningful either.
    std::optional<music_theory::Pitch> bass;
    bool bassLowerCase{};
    std::optional<chord::BassArrangement> bassArrangement;
    /// The fretboard Finale displays with the chord, if any.
    std::optional<FretboardClassification> fretboard;
};

/// @brief Reconstructs a Finale chord suffix as Unicode text, resolving SMuFL and known legacy-font glyphs.
/// @param suffix The chord suffix elements, normally from `details::ChordAssign::getChordSuffix`.
ChordSuffixClassification classifyChordSuffix(const musx::dom::MusxInstanceList<musx::dom::others::ChordSuffixElement>& suffix);

/// @brief Classifies a Finale chord with no displayed suffix as a major triad.
ChordSuffixClassification classifyChordSuffix();

/// @struct ChordAssignmentClassification
/// @brief Classification paired with the Finale chord assignment that produced it.
struct ChordAssignmentClassification
{
    /// @brief Source chord assignment.
    musx::dom::MusxInstance<musx::dom::details::ChordAssign> assignment;
    /// @brief Position of the chord from the start of its measure, as a fraction of a whole note.
    musx::util::Fraction position;
    /// @brief Semantic classification of the assigned chord.
    ChordSymbolClassification classification;
};

/// @brief Classifies the fretboard displayed with a Finale chord assignment.
/// @param assignment The chord assignment.
/// @param keySignature The effective key signature for the assignment's measure and staff.
/// @param keyContext Whether the root is interpreted as written or as sounding.
/// @return A FontFretboard when the assignment shows a font fretboard, the diagram when Finale
/// displays a structured one, or std::nullopt when no fretboard is displayed or either argument is null.
std::optional<FretboardClassification> classifyFretboard(const musx::dom::MusxInstance<musx::dom::details::ChordAssign>& assignment,
    const musx::dom::MusxInstance<musx::dom::KeySignature>& keySignature, musx::dom::KeySignature::KeyContext keyContext);

/// @brief Classifies a Finale chord assignment using the effective key signature.
/// @return The classification, or std::nullopt when @p assignment or @p keySignature is null.
std::optional<ChordSymbolClassification> classifyChordSymbol(const musx::dom::MusxInstance<musx::dom::details::ChordAssign>& assignment,
    const musx::dom::MusxInstance<musx::dom::KeySignature>& keySignature, musx::dom::KeySignature::KeyContext keyContext);

/// @brief Classifies a list of Finale chord assignments, normally one staff's assignments in one measure.
/// @param assignments Source assignments to classify.
/// @param keySignature The effective key signature for the assignments' measure and staff.
/// @param keyContext Whether pitches are spelled as written or as sounding.
/// @return One assignment/classification pair for each input assignment, in input order.
/// @throws std::invalid_argument if @p keySignature is null.
std::vector<ChordAssignmentClassification> classifyChordAssignments(const musx::dom::MusxInstanceList<musx::dom::details::ChordAssign>& assignments,
    const musx::dom::MusxInstance<musx::dom::KeySignature>& keySignature, musx::dom::KeySignature::KeyContext keyContext);

} // namespace classify
} // namespace denigma
