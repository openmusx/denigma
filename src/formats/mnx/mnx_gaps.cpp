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

#include "mnx_gaps.h"

#include <algorithm>
#include <vector>

#include "core/element_ids.h"
#include "core/positions.h"
#include "mnx.h"

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

classify::GapCollector* gapCollectorFor(const MnxMusxMappingPtr& context)
{
    return context->denigmaContext->gapCollector;
}

classify::GapAnchor measureAnchor(const std::string& measureId, std::optional<int> mnxStaffNumber, const Fraction& position)
{
    return {measureId, mnxStaffNumber, position};
}

std::optional<classify::GapAnchor> partMeasureAnchor(
    const MnxMusxMappingPtr& context, StaffCmper staff, MeasCmper measure, std::optional<Fraction> position)
{
    const auto partId = context->partForStaffAt(staff, measure);
    if (!partId) {
        return std::nullopt;
    }
    const auto& staves = context->part2Inst.at(*partId);
    const auto staffIt = std::find(staves.begin(), staves.end(), staff);
    const auto staffNumber = (staves.size() > 1 && staffIt != staves.end()) ? std::optional<int>(int(staffIt - staves.begin()) + 1) : std::nullopt;
    return classify::GapAnchor{core::calcPartMeasureId(*partId, measure), staffNumber, position};
}

bool isGapOwnerOfStaff(const MnxMusxMappingPtr& context, StaffCmper staff, const std::string& partId)
{
    const auto partIt = context->inst2Part.find(staff);
    return partIt != context->inst2Part.end() && partIt->second == partId;
}

/// @brief The position of @p point in its measure's time, or std::nullopt at the start of the measure.
static std::optional<Fraction> calcStaffPointMeasurePosition(const MnxMusxMappingPtr& context, StaffCmper staff, const MusicPoint& point)
{
    if (!point.position) {
        return std::nullopt;
    }
    const auto measure = context->document->getOthers()->get<others::Measure>(SCORE_PARTID, point.measureId);
    const auto position = measure ? core::calcMeasurePosition(measure, staff, point.position) : point.position;
    return position ? std::make_optional(position) : std::nullopt;
}

std::optional<classify::GapAnchor> staffPointAnchor(const MnxMusxMappingPtr& context, StaffCmper staff, const MusicPoint& point)
{
    return partMeasureAnchor(context, staff, point.measureId, calcStaffPointMeasurePosition(context, staff, point));
}

classify::GapAnchor globalStaffPointAnchor(const MnxMusxMappingPtr& context, StaffCmper staff, const MusicPoint& point)
{
    return {core::calcGlobalMeasureId(point.measureId), std::nullopt, calcStaffPointMeasurePosition(context, staff, point)};
}

namespace {

using StaffStateGapMember = classify::StaffStateGap::Member;

/// A staff-state member MNX cannot carry, where it is reported, and how a change to it is detected.
struct LostStaffStateMember
{
    StaffStateGapMember member;
    bool onLayoutStaff;
    bool (*differs)(const classify::StaffState&, const classify::StaffState&);
};

// Staff scaling and Force Hide visibility belong to a system's layout; the others are staff settings that can change
// anywhere in a measure. See the gap report's design decisions.
constexpr LostStaffStateMember lostStaffStateMembers[] = {
    {StaffStateGapMember::StaffScaling, true, [](const auto& a, const auto& b) { return a.staffScaling != b.staffScaling; }},
    {StaffStateGapMember::LineSpace, false, [](const auto& a, const auto& b) { return a.lineSpace != b.lineSpace; }},
    {StaffStateGapMember::OmittedLinePositions, false, [](const auto& a, const auto& b) { return a.omittedLinePositions != b.omittedLinePositions; }},
    {StaffStateGapMember::HideStaffLines, false, [](const auto& a, const auto& b) { return a.hideStaffLines != b.hideStaffLines; }},
    {StaffStateGapMember::Visibility, true, [](const auto& a, const auto& b) { return a.visibility != b.visibility; }},
};

} // namespace

std::vector<classify::StaffStateGap::Member> calcLostStaffStateMembers(
    const classify::StaffState& previous, const classify::StaffState& current, bool layoutMembers)
{
    std::vector<classify::StaffStateGap::Member> result;
    for (const auto& entry : lostStaffStateMembers) {
        if (entry.onLayoutStaff == layoutMembers && entry.differs(previous, current)) {
            result.push_back(entry.member);
        }
    }
    return result;
}

void recordLayoutStaffStateChange(const MnxMusxMappingPtr& context, Cmper linkedPartId, StaffCmper staff, const classify::StaffStateChange& change)
{
    auto changed = calcLostStaffStateMembers(change.previous, change.current, /*layoutMembers*/ true);
    if (!changed.empty()) {
        context->layoutStaffStateChanges[{linkedPartId, staff}].emplace(
            change.point, MnxMusxMapping::LayoutStaffStateChange{change.current, std::move(changed)});
    }
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
