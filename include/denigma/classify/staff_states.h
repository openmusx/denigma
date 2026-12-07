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
    /// State from #point onward. At least one member differs from #previous, except in a change from
    /// #foldStaffStateChanges whose folded changes cancel out.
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

/// Reports, in order, the changes in the effective state of a staff, one measure at a time.
///
/// The changes are those #iterateStaffStateChanges reports, batched by the measure they occur in.
/// @param document The source document.
/// @param partId The part whose staff styles and systems apply.
/// @param staffId The staff.
/// @param baseline State the caller already holds before the first measure.
/// @param callback Called once per measure that has a change, with its changes in order. Return
/// false to stop the walk.
/// @return True if every measure was reported. False if @p callback stopped the walk.
/// @throws std::invalid_argument if @p partId has no staff @p staffId.
bool iterateStaffStateChangesByMeasure(const musx::dom::DocumentPtr& document, musx::dom::Cmper partId, musx::dom::StaffCmper staffId,
    const StaffState& baseline, const std::function<bool(const std::vector<StaffStateChange>& changes)>& callback);

/// Folds consecutive changes, such as one measure's from #iterateStaffStateChangesByMeasure, into
/// one, for a consumer that can record at most one change in that span.
///
/// Every change advances the folded state, but only one that @p isCounted accepts moves its location.
/// The folded change is located at the last counted change, with the effective staff there, the state
/// before the first change as its `previous`, and the state after the last change as its `current`.
/// When the changes cancel out, `previous` and `current` are equal.
/// @param changes The changes, in order.
/// @param isCounted Given the states before and after one change, reports whether the change counts.
/// @param[out] foldsEarlierChanges Set to whether more than one change counts, so that the earlier
/// ones are not at their own locations.
/// @return The folded change, or std::nullopt if no change counts.
std::optional<StaffStateChange> foldStaffStateChanges(const std::vector<StaffStateChange>& changes,
    const std::function<bool(const StaffState& previous, const StaffState& current)>& isCounted, bool& foldsEarlierChanges);

} // namespace classify
} // namespace denigma
