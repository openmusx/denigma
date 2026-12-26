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

#include <functional>
#include <optional>
#include <vector>

#include "musx/musx.h"

namespace denigma {
namespace classify {

namespace staff_state {

/// @struct Transposition
/// @brief Written-to-concert transposition of a staff.
struct Transposition
{
    /// Diatonic displacement, as returned by `others::Staff::calcTranspositionInterval`.
    int displacement{};
    /// Chromatic alteration, as returned by `others::Staff::calcTranspositionInterval`.
    int alteration{};
    /// Clef the staff uses throughout at written pitch, replacing all its clef changes. Set only
    /// when the transposition forces one (`others::Staff::Transposition::setToClef`).
    std::optional<musx::dom::ClefIndex> clef;

    bool operator==(const Transposition&) const = default;
};

/// @struct Tablature
/// @brief The tablature settings of a staff that Finale draws as tablature.
struct Tablature
{
    /// The fretted instrument whose strings the staff draws. Null when the staff names none, in which
    /// case Finale draws no fret numbers.
    musx::dom::MusxInstance<musx::dom::others::FretInstrument> fretInstrument;
    /// The fret of the capo, counted from the nut. Zero means no capo.
    int capoPosition{};
    /// Whether frets are shown as letters rather than numbers.
    bool useLetters{};

    /// Two settings are equal when they name the same fret instrument, capo and fret display.
    bool operator==(const Tablature& other) const
    {
        const auto fretInstrumentId = [](const Tablature& tablature) {
            return tablature.fretInstrument ? tablature.fretInstrument->getCmper() : musx::dom::Cmper{};
        };
        return fretInstrumentId(*this) == fretInstrumentId(other) && capoPosition == other.capoPosition && useLetters == other.useLetters;
    }

    /// @brief Calculates the open strings as spelled sounding pitches.
    /// @param includeCapo Whether each string is raised to the pitch it sounds with the capo in place.
    /// @param preferFlats Whether a pitch that is not a natural note is spelled with a flat rather than a sharp.
    /// @return One pitch per string, from the top string (Finale's string 1) to the bottom string.
    /// @throws std::invalid_argument if #fretInstrument is null.
    std::vector<music_theory::Pitch> calcStringPitches(bool includeCapo, bool preferFlats) const;
};

/// @struct AlternateNotation
/// @brief What Finale draws in place of a staff's ordinary notation, and the layers it applies to.
struct AlternateNotation
{
    /// The notation drawn. The other members keep their defaults when it is `Normal`.
    musx::dom::others::Staff::AlternateNotation style{};
    /// The layer the notation is drawn for.
    musx::dom::LayerIndex layer{};
    /// Whether the notes of every layer other than #layer are hidden.
    bool hideOtherNotes{};
    /// Whether slashes on beats show dots in compound meters.
    bool slashDots{};

    bool operator==(const AlternateNotation&) const = default;
};

/// @struct VisibleVoice
/// @brief A voice that stays in ordinary notation on a staff with alternate notation.
struct VisibleVoice
{
    /// The layer the voice is in.
    musx::dom::LayerIndex layer{};
    /// 1 for the layer's v1 entries, 2 for its v2 entries.
    int voice{1};

    bool operator==(const VisibleVoice&) const = default;
};

} // namespace staff_state

/// @struct StaffState
/// @brief Effective values of the staff settings that staff styles and systems can change.
///
/// A default-constructed instance holds Finale's defaults.
struct StaffState
{
    /// Number of staff lines. Zero means the staff draws no lines.
    int numberOfLines{music_theory::STANDARD_NUMBER_OF_STAFFLINES};
    /// Staff positions, from top to bottom, of the lines the staff leaves out between its top and bottom
    /// lines, as `others::Staff::calcOmittedLinePositions` reports. Empty when the lines are contiguous.
    std::vector<int> omittedLinePositions;
    /// Whether the staff hides all its lines while keeping their positions, as `others::Staff::hideStaffLines` reports.
    bool hideStaffLines{};
    /// Distance between staff lines.
    musx::dom::Evpu lineSpace{static_cast<musx::dom::Evpu>(musx::dom::EVPU_PER_SPACE)};
    /// Staff scaling of the system containing the point, from its staff list. It is 1 when the
    /// part's layout is not calculated.
    musx::util::Fraction staffScaling{1};
    /// Transposition interval and any clef it forces.
    staff_state::Transposition transposition{};
    /// Full name @ref musx::dom::others::TextBlock of the staff. Zero means the staff has none.
    musx::dom::Cmper fullNameTextId{};
    /// Abbreviated name @ref musx::dom::others::TextBlock of the staff. Zero means the staff has none.
    musx::dom::Cmper abbreviatedNameTextId{};
    /// Whether the staff's names are displayed in the part, as `others::Staff::showNamesForPart` reports.
    bool showNames{true};
    /// Tablature settings, present when the staff is drawn as tablature.
    std::optional<staff_state::Tablature> tablature;
    /// Alternate notation in effect.
    staff_state::AlternateNotation alternateNotation;
    /// How Force Hide Staff shows or hides the staff in the part, as `others::Staff::calcVisibility` reports.
    musx::dom::StaffVisibility visibility{musx::dom::StaffVisibility::Show};

    bool operator==(const StaffState&) const = default;
};

/// @brief Reports whether the concert key signature of a staff in a measure has flats.
/// @details A non-linear key reports false.
bool calcKeyPrefersFlats(const musx::dom::MusxInstance<musx::dom::others::Measure>& measure, musx::dom::StaffCmper staffId);

/// @struct StaffStateChange
/// @brief One point at which the effective staff state changes.
struct StaffStateChange
{
    /// Location of the change, in staff-level time.
    musx::dom::MusicPoint point;
    /// State before the change: the previously reported state, or the caller's baseline.
    StaffState previous;
    /// State from #point onward. At least one member differs from #previous.
    StaffState current;
    /// Effective staff at #point.
    musx::dom::MusxInstance<musx::dom::others::StaffComposite> staff;
};

/// Calculates the effective staff state at a point.
/// @param document The source document.
/// @param partId The part whose staff styles and systems apply.
/// @param staffId The staff.
/// @param point The location, in staff-level time.
/// @return The state.
/// @throws std::invalid_argument if @p partId has no staff @p staffId.
StaffState calcStaffState(
    const musx::dom::DocumentPtr& document, musx::dom::Cmper partId, musx::dom::StaffCmper staffId, const musx::dom::MusicPoint& point);

/// Reports each point, in order, at which the effective state of a staff changes.
///
/// Staff state can change only at the start of the document, where a staff style begins or ends,
/// and, when the part's layout is calculated, at the start of a system that contains the staff.
/// @param document The source document.
/// @param partId The part whose staff styles and systems apply.
/// @param staffId The staff.
/// @param baseline State the caller already holds before the first measure. The start of the
/// document is reported only when it differs from this.
/// @param callback Called once per change. Return false to stop the walk.
/// @return True if every change was reported. False if @p callback stopped the walk.
/// @throws std::invalid_argument if @p partId has no staff @p staffId.
bool iterateStaffStateChanges(const musx::dom::DocumentPtr& document, musx::dom::Cmper partId, musx::dom::StaffCmper staffId,
    const StaffState& baseline, const std::function<bool(const StaffStateChange&)>& callback);

/// @struct MeasureRepeat
/// @brief A one- or two-bar repeat sign on one staff.
struct MeasureRepeat
{
    /// The first measure the sign covers.
    musx::dom::MeasCmper startMeasure{};
    /// The number of measures the sign covers: 1 or 2. The sign repeats the same number of measures from just before it.
    int length{};
    /// Whether another layer shows entries in a measure the sign covers. The sign replaces only one layer unless the
    /// staff hides the others.
    bool showsOtherLayers{};
    /// Nonzero when a staff style with a different repeat sign begins in the second measure of this two-bar sign. The
    /// value is the length of that other sign, which is not reported for the measure they share.
    int conflictingLength{};
    /// Whether the sign covers measures past the end of the document.
    bool extendsPastEnd{};

    /// Returns true if fewer than #length measures come before the sign, so there is not enough music for it to repeat.
    /// For example, a two-bar sign in measure 2 has only measure 1 before it.
    bool reachesBeforeStart() const { return startMeasure <= length; }
};

/// @brief Finds the voices that alternate notation leaves in ordinary notation in one measure of a staff.
/// @param document The source document.
/// @param partId The part whose view of the staff applies.
/// @param staffId The staff.
/// @param measureId The measure.
/// @param notation The alternate notation in effect. Its style is not consulted.
/// @return The voices of the layers it does not apply to that have an entry that is not hidden. Empty when the staff
/// hides those layers.
std::vector<staff_state::VisibleVoice> calcVisibleVoices(const musx::dom::DocumentPtr& document, musx::dom::Cmper partId,
    musx::dom::StaffCmper staffId, musx::dom::MeasCmper measureId, const staff_state::AlternateNotation& notation);

/// @brief Adds the one- and two-bar repeat signs of a stretch of a staff's alternate notation to those before it.
///
/// Call this for each stretch of the staff's notation, in order. Notation without repeat signs adds nothing.
///
/// A two-bar sign covers a pair of measures, counted from the one that contains @p start, so the last pair of an odd
/// number of measures covers a measure beyond them.
/// @param repeats The signs of the staff so far, in measure order. No two cover the same measure. They include signs that
/// reach outside the document.
/// @param notation The notation in effect.
/// @param start Where @p notation takes effect.
/// @param end Where the staff's next notation takes effect, or the start of the measure after the last. No sign begins in
/// a measure that contains or follows it.
/// @param document The source document.
/// @param partId The part whose staff styles apply.
/// @param staffId The staff.
void appendMeasureRepeats(std::vector<MeasureRepeat>& repeats, const staff_state::AlternateNotation& notation, const musx::dom::MusicPoint& start,
    const musx::dom::MusicPoint& end, const musx::dom::DocumentPtr& document, musx::dom::Cmper partId, musx::dom::StaffCmper staffId);

} // namespace classify
} // namespace denigma
