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
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#pragma once

#include "musx/musx.h"

namespace denigma {
namespace core {

/// @brief Converts a position in a staff's own time to the measure's time.
///
/// Finale stores a position as a whole number of Edus, but an entry in a tuplet can start between two of them. A
/// position within one Edu of an entry on the staff is therefore taken to be that entry's exact position.
/// @param measure The measure the position is in.
/// @param staffId The staff whose time the position is in.
/// @param staffPosition The position, as a fraction of a whole note in the staff's time.
/// @throws std::logic_error if @p measure is null.
musx::util::Fraction calcMeasurePosition(
    const musx::dom::MusxInstance<musx::dom::others::Measure>& measure, musx::dom::StaffCmper staffId, const musx::util::Fraction& staffPosition);

/// @brief Calculates the position of a smart shape endpoint in the measure's time, resolved to an entry in the same way.
musx::util::Fraction calcMeasurePosition(const musx::dom::smartshape::EndPoint& endPoint);

/// @brief Whether two positions differ by no more than the rounding of a stored Edu.
bool calcIsSamePosition(const musx::util::Fraction& left, const musx::util::Fraction& right);

} // namespace core
} // namespace denigma
