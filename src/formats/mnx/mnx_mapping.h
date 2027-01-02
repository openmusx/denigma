/*
 * Copyright (C) 2024, Robert Patterson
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

#include <filesystem>
#include <optional>
#include <string>

#include "core/denigma.h"
#include "denigma/classify/expressions.h"
#include "mnxdom.h"
#include "musx/musx.h"

 //placeholder function

using namespace musx::dom;
using namespace musx::util;

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

struct MnxMusxMapping;

mnxdom::NoteValue::Required mnxNoteValueFromEdu(Edu duration);
std::optional<mnxdom::NoteValue::Required> mnxExactNoteValueFromEdu(Edu duration);
mnxdom::global::Tempo::Required mnxTempoFromMetronomeMark(const classify::expression::MetronomeMark& metronomeMark);
mnxdom::global::Tempo::Required mnxTempoFromPlayback(double beatsPerMinute, Edu beatUnitEdu);
mnxdom::NoteValueQuantity::Required mnxNoteValueQuantityFromFraction(const std::shared_ptr<MnxMusxMapping>& context, musx::util::Fraction duration);
mnxdom::LyricLineType mnxLineTypeFromLyric(const MusxInstance<LyricsSyllableInfo>& syl);

musx::util::Fraction fractionFromMnxFraction(const mnxdom::FractionValue& mnxFraction);
mnxdom::FractionValue mnxFractionFromFraction(const musx::util::Fraction& fraction);
mnxdom::FractionValue mnxFractionFromEdu(Edu eduValue);

/// @brief Converts a smart shape endpoint to an MNX position, which is in the measure's time.
///
/// An endpoint within one Edu of an entry on its instrument's staves becomes that entry's exact position (see design-decisions.md).
mnxdom::FractionValue mnxFractionFromSmartShapeEndPoint(const MusxInstance<smartshape::EndPoint>& smartShape);

/// @brief Converts a position in a staff's own time to an MNX position, which is in the measure's time.
///
/// A position within one Edu of an entry on the instrument's staves becomes that entry's exact position (see design-decisions.md).
/// @param measure The measure the position is in.
/// @param staffId The staff whose time the position is in.
/// @param staffPosition The position, as a fraction of a whole note in the staff's time.
/// @throws std::logic_error if @p measure is null.
mnxdom::FractionValue mnxFractionFromStaffPosition(
    const MusxInstance<others::Measure>& measure, StaffCmper staffId, const musx::util::Fraction& staffPosition);

/// @brief Calculates the position of an expression in the measure's time.
///
/// An expression is located in the time of the staff it is assigned to. A position within one Edu of an entry on that
/// staff becomes that entry's exact position (see design-decisions.md).
/// @throws std::logic_error if the expression's measure does not exist.
musx::util::Fraction calcExpressionMeasurePosition(const MusxInstance<others::MeasureExprAssign>& assignment);

int mnxStaffPosition(const MusxInstance<others::Staff>& staff, int musxStaffPosition);

mnxdom::MultiStaffPlacement mnxMultiStaffPlacementFromVerticalPlacement(const std::optional<int>& mnxStaffNumber, VerticalPlacement placement);

/// @brief When an object positioned against a part's staves names its staff.
enum class MnxStaffPolicy {
    OmitFirstUnlessVoiced, ///< Staff 1 is omitted, so the object applies to the whole part, unless a voice is named.
    AlwaysInMultistaff,    ///< Every staff of a multistaff part is named, because the object belongs to that staff alone.
};

/// @brief Sets the placement, staff, and voice of a part-measure dynamic or positioned text.
/// @param mnxObject The dynamic or positioned text.
/// @param mnxStaffNumber The staff within the part, or nullopt for a single-staff part.
/// @param placement The placement relative to that staff.
/// @param voice The voice the object is limited to, if any.
/// @param staffPolicy Whether staff 1 of a multistaff part is named when no voice is.
template <typename MnxObject>
void setMultiStaffPosition(MnxObject& mnxObject, const std::optional<int>& mnxStaffNumber, VerticalPlacement placement,
    const std::optional<std::string>& voice, MnxStaffPolicy staffPolicy)
{
    mnxObject.set_or_clear_placement(mnxMultiStaffPlacementFromVerticalPlacement(mnxStaffNumber, placement));
    if (voice) {
        mnxObject.set_staff(mnxStaffNumber.value_or(1));
        mnxObject.set_voice(*voice);
        return;
    }
    switch (staffPolicy) {
    case MnxStaffPolicy::OmitFirstUnlessVoiced:
        // Importers handle a part-wide object on staff 1 better than one naming it.
        if (mnxStaffNumber > 1) {
            mnxObject.set_staff(mnxStaffNumber.value());
        }
        break;
    case MnxStaffPolicy::AlwaysInMultistaff:
        if (mnxStaffNumber) {
            mnxObject.set_staff(mnxStaffNumber.value());
        }
        break;
    }
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
