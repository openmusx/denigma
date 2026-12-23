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

#include "core/denigma.h"
#include "denigma/classify/gaps.h"
#include "musx/musx.h"

#include "mnx_fwd.h"

using namespace musx::dom;
using namespace musx::util;

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

/// @brief The gap collector, or null when no report was requested.
classify::GapCollector* gapCollectorFor(const MnxMusxMappingPtr& context);

/// @brief An anchor within a measure already known by its id, at a position in the measure's time.
classify::GapAnchor measureAnchor(const std::string& measureId, std::optional<int> mnxStaffNumber, const Fraction& position);

/// @brief An anchor for a place on a Finale staff, in target ids: the part measure, the staff number when
/// the part has several staves, and the position when one is given. The part is the one the staff draws from in that measure.
/// @return std::nullopt when the staff belongs to no exported instrument.
std::optional<classify::GapAnchor> partMeasureAnchor(
    const MnxMusxMappingPtr& context, StaffCmper staff, MeasCmper measure, std::optional<Fraction> position);

/// @brief Whether @p partId is the first part @p staff draws from.
///
/// A staff whose instrument changes belongs to the part of each instrument, so a walk of each part's staves meets it once
/// per part. A gap about the staff itself is recorded only by the walk of this part, so that it is reported once.
bool isGapOwnerOfStaff(const MnxMusxMappingPtr& context, StaffCmper staff, const std::string& partId);

/// @brief A #partMeasureAnchor for a point in a staff's own time, with the position converted to the measure's time
/// and left out at the start of the measure.
std::optional<classify::GapAnchor> staffPointAnchor(const MnxMusxMappingPtr& context, StaffCmper staff, const MusicPoint& point);

/// @brief An anchor for a point in a staff's own time that names no part: the global measure, with the position
/// converted to the measure's time and left out at the start of the measure.
classify::GapAnchor globalStaffPointAnchor(const MnxMusxMappingPtr& context, StaffCmper staff, const MusicPoint& point);

/// @brief The staff-state members MNX cannot carry that differ between @p previous and @p current, in the order
/// StaffStateGap::Member declares them.
/// @param layoutMembers True for the members reported on layout staves, false for those reported in part measures.
std::vector<classify::StaffStateGap::Member> calcLostStaffStateMembers(
    const classify::StaffState& previous, const classify::StaffState& current, bool layoutMembers);

/// @brief Records @p change in MnxMusxMapping::layoutStaffStateChanges for the layout staves of @p linkedPartId,
/// when it changes a member layouts report.
void recordLayoutStaffStateChange(const MnxMusxMappingPtr& context, Cmper linkedPartId, StaffCmper staff, const classify::StaffStateChange& change);

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
