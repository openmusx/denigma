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
#include "denigma/classify/multimeasure_rests.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>

namespace denigma {
namespace classify {

using namespace musx::dom;
using musx::util::Fraction;

namespace {

/// @brief Returns true if the staff has entries in the measure, entered rests included.
///
/// A voiced staff of a linked part has entries when a layer has a note the part shows, or has only rests.
bool staffMeasureHasEntries(const details::GFrameHoldContext& gfHold)
{
    if (!gfHold) {
        return false;
    }
    const auto voicing = gfHold.getPartVoicing();
    if (!voicing || !voicing->enabled) {
        return std::ranges::any_of(gfHold->frames, [](Cmper frame) { return frame != 0; });
    }
    for (LayerIndex layer = 0; layer < gfHold->frames.size(); ++layer) {
        const auto frame = gfHold->frames[layer] ? gfHold.createEntryFrame(layer) : nullptr;
        if (!frame || frame->getEntries().empty()) {
            continue;
        }
        bool hasNotes = false;
        for (size_t entryIndex = 0; entryIndex < frame->getEntries().size(); ++entryIndex) {
            const EntryInfoPtr entry(frame, entryIndex);
            if (!entry->getEntry()->isNote) {
                continue;
            }
            hasNotes = true;
            for (size_t noteIndex = 0; noteIndex < entry->getEntry()->notes.size(); ++noteIndex) {
                if (NoteInfoPtr(entry, noteIndex).calcIsIncludedInVoicing()) {
                    return true;
                }
            }
        }
        if (!hasNotes) {
            return true;
        }
    }
    return false;
}

/// @brief Returns true if a multimeasure rest can take in the measure on this staff.
///
/// Slashes on beats and repeat signs rule it out. Otherwise the staff must have no entries, unless it is hidden or in
/// blank notation with rests for the whole measure.
bool staffCanShowMultimeasureRest(const DocumentPtr& document, Cmper partId, StaffCmper staffId, MeasCmper measureId)
{
    std::set<Fraction> positions{Fraction{}};
    if (const auto rawStaff = document->getOthers()->get<others::Staff>(partId, staffId); rawStaff && rawStaff->hasStyles) {
        for (const auto& styleAssign : document->getOthers()->getArray<others::StaffStyleAssign>(partId, staffId)) {
            if (styleAssign->startMeas == measureId) {
                positions.emplace(Fraction::fromEdu(styleAssign->startEdu));
            }
            if (const auto next = styleAssign->nextLocation(staffId); next && next->measureId == measureId) {
                positions.emplace(next->position);
            }
        }
    }

    using AlternateNotation = others::Staff::AlternateNotation;
    bool entriesMatter = false;
    for (const auto& position : positions) {
        const auto staff = others::StaffComposite::createCurrent(document, partId, staffId, measureId, position.calcEduDuration());
        if (!staff) {
            continue;
        }
        switch (staff->altNotation) {
        case AlternateNotation::SlashBeats:
        case AlternateNotation::OneBarRepeat:
        case AlternateNotation::TwoBarRepeat: return false;
        default: break;
        }
        if (staff->calcVisibility() == StaffVisibility::Show && staff->altNotation != AlternateNotation::BlankWithRests) {
            entriesMatter = true;
        }
    }
    return !entriesMatter || !staffMeasureHasEntries(details::GFrameHoldContext(document, partId, staffId, measureId));
}

/// @brief Returns the staves that page view shows in the measure's system, or those of Scroll View without a calculated layout.
MusxInstanceList<others::StaffUsed> calcMeasureStaves(const DocumentPtr& document, Cmper partId, MeasCmper measureId)
{
    const auto part = document->getOthers()->get<others::PartDefinition>(SCORE_PARTID, partId);
    if (part && part->isLayoutCalculated()) {
        if (const auto system = document->calcSystemFromMeasure(partId, measureId)) {
            return document->getOthers()->getArray<others::StaffUsed>(partId, system->getCmper()).calcUniqueStaves();
        }
    }
    return document->calcUniqueScrollViewStaves(partId);
}

/// @brief Returns true if the assignment is on one of @p staves in its requested score or part.
bool isAssignedToStaves(const MusxInstance<others::MeasureExprAssign>& assignment, const MusxInstanceList<others::StaffUsed>& staves)
{
    constexpr bool forPageView = true;
    return assignment->calcIsAssignedInRequestedPart() && staves.getIndexForStaff(assignment->calcAssignedStaffId(forPageView)).has_value();
}

/// @brief Returns true if the assignment visibly shows the multimeasure rest number @p number on one of @p staves.
bool showsRestNumber(const MusxInstance<others::MeasureExprAssign>& assignment, const ExpressionClassification& classification, int number,
    const MusxInstanceList<others::StaffUsed>& staves)
{
    return classification.type == ExpressionType::MultimeasureRestNumber && classification.multimeasureRestNumber().number == number
           && !assignment->hidden && isAssignedToStaves(assignment, staves);
}

} // namespace

bool isExpressionOneBarRest(const MusxInstance<others::MeasureExprAssign>& assignment, const ExpressionClassification& classification)
{
    if (classification.type != ExpressionType::MultimeasureRestNumber) {
        return false;
    }
    const auto document = assignment->getDocument();
    const auto partId = assignment->getRequestedPartId();
    const auto measureId = static_cast<MeasCmper>(assignment->getCmper());
    const auto staves = calcMeasureStaves(document, partId, measureId);
    if (!showsRestNumber(assignment, classification, 1, staves)) {
        return false;
    }
    return std::ranges::all_of(
        staves, [&](const auto& staffUsed) { return staffCanShowMultimeasureRest(document, partId, staffUsed->staffId, measureId); });
}

MultimeasureRestCollector::MultimeasureRestCollector(const DocumentPtr& document, Cmper partId)
{
    std::map<MeasCmper, MusxInstance<others::MultimeasureRest>> records;
    for (const auto& record : document->getOthers()->getArray<others::MultimeasureRest>(partId)) {
        if (record->calcNumberOfMeasures() > 0) {
            records.emplace(record->getStartMeasure(), record);
        }
    }
    for (const auto& [startMeasure, record] : records) {
        if (!isInsideRest(startMeasure)) {
            m_rests.emplace(startMeasure, MultimeasureRestSpan{
                                              .startMeasure = startMeasure,
                                              .length = record->calcNumberOfMeasures(),
                                              .usesSymbols = record->calcUsesSymbols(),
                                              .hasVisibleNumber = record->calcIsNumberVisible(),
                                          });
        }
    }
}

bool MultimeasureRestCollector::addExpression(
    const MusxInstance<others::MeasureExprAssign>& assignment, const ExpressionClassification& classification)
{
    const auto measureId = static_cast<MeasCmper>(assignment->getCmper());
    if (classification.type == ExpressionType::MultimeasureRestLabel) {
        const auto it = m_rests.find(measureId);
        if (it == m_rests.end()) {
            return false;
        }
        it->second.label = classification.multimeasureRestLabel().text;
        return true;
    }
    if (classification.type != ExpressionType::MultimeasureRestNumber) {
        return false;
    }
    if (isInsideRest(measureId)) {
        return true;
    }
    if (const auto it = m_rests.find(measureId); it != m_rests.end()) {
        const auto staves = calcMeasureStaves(assignment->getDocument(), assignment->getRequestedPartId(), measureId);
        if (!showsRestNumber(assignment, classification, it->second.length, staves)) {
            return false;
        }
        it->second.hasVisibleNumber = true;
        return true;
    }
    if (!isExpressionOneBarRest(assignment, classification)) {
        return false;
    }
    m_rests.emplace(measureId, MultimeasureRestSpan{.startMeasure = measureId, .length = 1, .usesSymbols = true, .hasVisibleNumber = true});
    return true;
}

bool MultimeasureRestCollector::isInsideRest(MeasCmper measureId) const
{
    const auto next = m_rests.lower_bound(measureId);
    if (next == m_rests.begin()) {
        return false;
    }
    const auto& prior = std::prev(next)->second;
    return measureId < prior.startMeasure + prior.length;
}

} // namespace classify
} // namespace denigma
