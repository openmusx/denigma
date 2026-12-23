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
#include "core/positions.h"

#include <stdexcept>
#include <string>

#include "core/denigma.h"

using namespace musx::dom;
using musx::util::Fraction;

namespace denigma {
namespace core {

Fraction calcMeasurePosition(const MusxInstance<others::Measure>& measure, StaffCmper staffId, const Fraction& staffPosition)
{
    ASSERT_IF (!measure) {
        throw std::logic_error("A position in staff " + std::to_string(staffId) + "'s time needs its measure to be converted.");
    }
    if (staffPosition == 0) {
        return 0;
    }
    // Entries are located in the staff's time, so the position is matched to one before it is converted.
    auto position = staffPosition;
    if (const auto frameHold = details::GFrameHoldContext(measure->getDocument(), measure->getRequestedPartId(), staffId, measure->getCmper())) {
        position = frameHold.snapLocationToEntryOrKeep(position, /*findExact*/ true);
    }
    return position * measure->calcTimeStretch(staffId);
}

Fraction calcMeasurePosition(const smartshape::EndPoint& endPoint)
{
    if (const auto entryInfo = endPoint.calcAssociatedEntry(/*findExact*/ true)) {
        return entryInfo.calcGlobalElapsedDuration();
    }
    return endPoint.calcGlobalPosition();
}

bool calcIsSamePosition(const Fraction& left, const Fraction& right)
{
    return (left - right).abs() <= Fraction::fromEdu(1);
}

} // namespace core
} // namespace denigma
