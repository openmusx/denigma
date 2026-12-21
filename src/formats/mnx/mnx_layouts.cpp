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
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <unordered_map>

#include "mnx.h"
#include "mnx_gaps.h"

#include "core/element_ids.h"

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

static std::optional<mnxdom::Part> findMnxPart(const MnxMusxMappingPtr& context, const std::string& partId)
{
    return context->mnxDocument->getEntityMap().tryGet<mnxdom::Part>(partId);
}

/// @brief Finds the performer @p staffId belongs to, if the staff changes instruments.
static std::optional<mnxdom::Performer> findMnxPerformer(const MnxMusxMappingPtr& context, StaffCmper staffId)
{
    const auto it = context->staffPerformerId.find(staffId);
    if (it == context->staffPerformerId.end()) {
        return std::nullopt;
    }
    return context->mnxDocument->getEntityMap().tryGet<mnxdom::Performer>(it->second);
}

/// @brief Writes the name of a staff or group as a label ref or a label.
///
/// @p nameRef is the name the layout shows: `auto` for the scroll view, and `name` or `shortName` for a system
/// that shows full or abbreviated names.
///
/// When @p part is supplied, the name is that part's name: the scroll view refers to it with `auto`, and a
/// system refers to it only when the text Finale draws there is exactly the part's name or shortName. Part
/// names stop at their first line break, so a name that continues past one keeps its text as a label.
/// Without @p part, the name is plain text that no part carries.
template <typename LayoutObject>
static void setLayoutName(LayoutObject& mnxObject, mnxdom::LabelRefType nameRef, const std::optional<mnxdom::Part>& part, bool writeTarget,
    const std::string& fullName, const std::string& abrvName)
{
    const auto& name = nameRef == mnxdom::LabelRefType::ShortName ? abrvName : fullName;
    if (part) {
        const bool refersToPart = [&]() {
            switch (nameRef) {
            case mnxdom::LabelRefType::Auto: return part->name() || part->shortName();
            case mnxdom::LabelRefType::Name: return !name.empty() && part->name() == name;
            case mnxdom::LabelRefType::ShortName: return !name.empty() && part->shortName() == name;
            }
            return false;
        }();
        if (refersToPart) {
            auto labelRef = mnxObject.ensure_labelRef();
            labelRef.set_or_clear_ref(nameRef);
            if (writeTarget) {
                labelRef.set_target(part->id().value());
            }
            return;
        }
        if (nameRef == mnxdom::LabelRefType::Auto) {
            return; // the part has no name to show
        }
    }
    if (!name.empty()) {
        mnxObject.set_label(name);
    }
}

/// @brief Reports the staff settings MNX cannot carry on one layout staff of @p system: those in effect where the system
/// starts, and each change before @p endMeas. A layout inherits nothing from the system before it, so a
/// setting is reported on every system it applies to. See the gap report's design decisions.
static void addLayoutStaffStateGaps(const MnxMusxMappingPtr& context, classify::GapCollector& gaps, const MusxInstance<others::StaffSystem>& system,
    MeasCmper endMeas, StaffCmper staffId, const std::string& layoutStaffId)
{
    const auto changesIt = context->layoutStaffStateChanges.find({system->getRequestedPartId(), staffId});
    if (changesIt == context->layoutStaffStateChanges.end()) {
        return;
    }
    const auto& changes = changesIt->second;
    auto next = changes.upper_bound(MusicPoint(system->startMeas, Fraction{}));
    if (next != changes.begin()) {
        const auto& atStart = std::prev(next)->second.state;
        auto lost = calcLostStaffStateMembers(classify::StaffState{}, atStart, /*layoutMembers*/ true);
        if (!lost.empty()) {
            gaps.add(classify::GapAnchor{layoutStaffId, std::nullopt, std::nullopt}, classify::StaffStateGap{atStart, std::move(lost), std::nullopt});
        }
    }
    // A layout staff may draw more than one part, so where a change takes effect names the global measure, not a part.
    for (; next != changes.end() && next->first.measureId < endMeas; ++next) {
        gaps.add(classify::GapAnchor{layoutStaffId, std::nullopt, std::nullopt},
            classify::StaffStateGap{next->second.state, next->second.changed, globalStaffPointAnchor(context, staffId, next->first)});
    }
}

/// @brief Appends a source that draws the notes of @p staffId from @p partId, with the stem direction @p staff forces.
static void appendStaffSource(mnxdom::Array<mnxdom::layout::StaffSource>&& sources, const MnxMusxMappingPtr& context, const std::string& partId,
    StaffCmper staffId, const MusxInstance<others::StaffComposite>& staff)
{
    auto mnxSource = sources.append(partId);
    const auto& instInfo = context->document->getInstrumentForStaff(staffId);
    // As elsewhere in the export, the staff number is written only for a part with several staves.
    if (instInfo.staves.size() > 1) {
        if (const auto& staffIt = instInfo.staves.find(staffId); staffIt != instInfo.staves.end()) {
            mnxSource.set_staff(int(staffIt->second) + 1);
        }
    }
    if (!staff->hideStems) {
        switch (staff->stemDirection) {
        default: break;
        case StemDirection::AlwaysUp: mnxSource.set_stem(mnxdom::StemDirection::Up); break;
        case StemDirection::AlwaysDown: mnxSource.set_stem(mnxdom::StemDirection::Down); break;
        }
    }

    /// @todo Possibly set the source's voice from Finale's voiced-parts settings, if a layout ever needs to draw one voice.
}

/// @brief Builds one staff of a layout.
///
/// A system's staff draws from the part its Finale staff draws from where the system starts; the system's staff changes
/// carry any change of instrument within it. The scroll view has no systems, so the staff of a Finale staff that
/// changes instruments draws from every part of its performer. Each part has content only where the staff plays its
/// instrument, so the staff shows the instrument in effect.
/// @param system The Finale system the layout belongs to, or null for the scroll-view layout.
/// @param systemEndMeas The measure before which the MNX system made from @p system ends. Unused for the scroll-view layout.
static void buildMnxStaff(mnxdom::layout::Staff&& mnxStaff, const MnxMusxMappingPtr& context, const MusxInstance<others::Measure>& meas,
    const MusxInstance<others::StaffUsed>& staffSlot, mnxdom::LabelRefType nameRef, const std::string& layoutId,
    const MusxInstance<others::StaffSystem>& system, MeasCmper systemEndMeas)
{
    const auto layoutStaffId = calcLayoutStaffId(layoutId, staffSlot->staffId);
    context->mnxDocument->assignId(mnxStaff, layoutStaffId);
    if (system) {
        if (auto* gaps = gapCollectorFor(context)) {
            addLayoutStaffStateGaps(context, *gaps, system, systemEndMeas, staffSlot->staffId, layoutStaffId);
        }
    }
    const auto partId = context->partForStaffAt(staffSlot->staffId, meas->getCmper());
    ASSERT_IF (!partId) {
        throw std::logic_error("Staff id " + std::to_string(staffSlot->staffId) + " was not assigned to any MNX part.");
    }
    auto staff = others::StaffComposite::createCurrent(context->document, staffSlot->getRequestedPartId(), staffSlot->staffId, meas->getCmper(), 0);
    ASSERT_IF (!staff) {
        throw std::logic_error("Staff id " + std::to_string(staffSlot->staffId) + " does not have a Staff instance.");
    }
    std::vector<std::string> sourceParts{*partId};
    if (!system) {
        if (const auto performer = findMnxPerformer(context, staffSlot->staffId)) {
            sourceParts.clear();
            for (const auto performerPart : performer->parts()) {
                sourceParts.push_back(performerPart);
            }
        }
    }
    for (const auto& sourcePart : sourceParts) {
        appendStaffSource(mnxStaff.sources(), context, sourcePart, staffSlot->staffId, staff);
    }
    if (staff->showNamesForPart(meas->getRequestedPartId())) {
        constexpr auto accidentalStyle = EnigmaString::AccidentalStyle::Unicode;
        if (staff->multiStaffInstId) {
            // A staff in a multi-staff instrument has its own name; the part's name belongs to the instrument's group.
            setLayoutName(mnxStaff, nameRef, std::nullopt, false, staff->getFullName(accidentalStyle), staff->getAbbreviatedName(accidentalStyle));
        } else {
            // With more than one source, the name says which source's part it is.
            setLayoutName(mnxStaff, nameRef, findMnxPart(context, *partId), sourceParts.size() > 1, staff->getFullInstrumentName(accidentalStyle),
                staff->getAbbreviatedInstrumentName(accidentalStyle));
        }
    }
}

static bool hasInstrumentStaffGroupMapping(const MnxMusxMappingPtr& context, const details::StaffGroupInfo& groupInfo)
{
    if (!groupInfo.startSlot) {
        return false;
    }
    const size_t slot = groupInfo.startSlot.value();
    if (slot >= groupInfo.systemStaves.size()) {
        return false;
    }

    const StaffCmper staffId = groupInfo.systemStaves[slot]->staffId;
    const auto& instInfo = context->document->getInstrumentForStaff(staffId);
    return instInfo.staffGroupId == groupInfo.group->getCmper2();
}

static void buildOrderedContent(mnxdom::layout::LayoutContent&& content, const MnxMusxMappingPtr& context,
    const std::vector<details::StaffGroupInfo>& groups, const MusxInstanceList<others::StaffUsed>& systemStaves,
    const MusxInstance<others::Measure> forMeas, mnxdom::LabelRefType nameRef, const std::string& layoutId,
    const MusxInstance<others::StaffSystem>& system, MeasCmper systemEndMeas, size_t fromIndex = 0,
    size_t toIndex = (std::numeric_limits<size_t>::max)(), size_t groupIndex = 0)
{
    json retval = json::array();
    size_t index = fromIndex;
    while (index < systemStaves.size()) {
        // Skip groups that have already ended
        while (groupIndex < groups.size() && *groups[groupIndex].endSlot < index) {
            groupIndex++;
        }
        if (groupIndex < groups.size() && index >= *groups[groupIndex].startSlot && index <= *groups[groupIndex].endSlot) {
            auto group = groups[groupIndex];
            auto mnxGroup = content.appendGroup();
            switch (group.group->drawBarlines) {
            case details::StaffGroup::DrawBarlineStyle::OnlyOnStaves:
                mnxGroup.set_or_clear_barlineStyle(mnxdom::StaffGroupBarlineStyle::Individual);
                break;
            case details::StaffGroup::DrawBarlineStyle::ThroughStaves:
                mnxGroup.set_or_clear_barlineStyle(hasInstrumentStaffGroupMapping(context, group) ? mnxdom::StaffGroupBarlineStyle::Instrument
                                                                                                  : mnxdom::StaffGroupBarlineStyle::Unified);
                break;
            case details::StaffGroup::DrawBarlineStyle::Mensurstriche:
                mnxGroup.set_or_clear_barlineStyle(mnxdom::StaffGroupBarlineStyle::Mensurstrich);
                break;
            }
            if (!group.group->hideName) {
                // An instrument's own group carries the name of the instrument's part.
                std::optional<mnxdom::Part> part;
                if (hasInstrumentStaffGroupMapping(context, group)) {
                    const StaffCmper staffId = group.systemStaves[group.startSlot.value()]->staffId;
                    if (const auto partId = context->partForStaffAt(staffId, forMeas->getCmper())) {
                        part = findMnxPart(context, *partId);
                    }
                }
                setLayoutName(mnxGroup, nameRef, part, true, group.group->getFullInstrumentName(EnigmaString::AccidentalStyle::Unicode),
                    group.group->getAbbreviatedInstrumentName(EnigmaString::AccidentalStyle::Unicode));
            }
            if (group.startSlot != group.endSlot || group.group->bracket->showOnSingleStaff) {
                mnxGroup.set_or_clear_symbol(enumConvert<mnxdom::LayoutSymbol>(group.group->bracket->style));
            }
            // @todo add group properties to content
            buildOrderedContent(mnxGroup.content(), context, groups, systemStaves, forMeas, nameRef, layoutId, system, systemEndMeas, index,
                *group.endSlot, groupIndex + 1);
            index = (std::max)(*group.endSlot + 1, index);
        } else {
            auto mnxStaff = content.appendStaff();
            buildMnxStaff(std::move(mnxStaff), context, forMeas, systemStaves[index++], nameRef, layoutId, system, systemEndMeas);
        }
        if (index > toIndex) {
            break;
        }
    }
}

static void sortGroups(std::vector<details::StaffGroupInfo>& groups)
{
    std::sort(groups.begin(), groups.end(), [](const details::StaffGroupInfo& lhs, const details::StaffGroupInfo& rhs) {
        if (lhs.startSlot < rhs.startSlot) {
            return true; // Earlier start slot comes first
        }
        if (lhs.startSlot > rhs.startSlot) {
            return false;
        }
        if (lhs.endSlot > rhs.endSlot) {
            return true;    // Wider span comes first
        }
        if (lhs.endSlot < rhs.endSlot) {
            return false;
        }
        // Same span: prioritize by leftmost bracket
        if (lhs.group->bracket && rhs.group->bracket) {
            return lhs.group->bracket->horzAdjLeft < rhs.group->bracket->horzAdjLeft;
        }
        return false;
    });
}

/// @brief Builds one layout for @p linkedPart from the staff list identified by @p staffListCmper,
/// with staff groups as they stand at @p forMeas.
/// @param system The Finale system the layout belongs to, or null for the scroll-view layout, which leaves the choice of
/// full or abbreviated names to the reader.
/// @param systemEndMeas The measure before which the MNX system made from @p system ends. Unused for the scroll-view layout.
static void createLayout(const MnxMusxMappingPtr& context, const MusxInstance<others::PartDefinition>& linkedPart, Cmper staffListCmper,
    MeasCmper forMeas, const MusxInstance<others::StaffSystem>& system, MeasCmper systemEndMeas)
{
    auto& mnxDocument = context->mnxDocument;
    if (!mnxDocument->layouts()) {
        mnxDocument->ensure_layouts();
    }
    auto layout = mnxDocument->layouts().value().append();
    const auto layoutId = calcSystemLayoutId(linkedPart, staffListCmper);
    mnxDocument->assignId(layout, layoutId);

    // Retrieve staff groups and staves in staff-list order.
    const auto systemStaves = context->document->getOthers()->getArray<others::StaffUsed>(linkedPart->getCmper(), staffListCmper);
    std::vector<details::StaffGroupInfo> groups = details::StaffGroupInfo::getGroupsAtMeasure(forMeas, linkedPart->getCmper(), systemStaves);
    sortGroups(groups);
    // Create a sequential content array.
    auto meas = context->document->getOthers()->get<others::Measure>(linkedPart->getCmper(), forMeas);
    if (!meas) {
        throw std::logic_error(
            "No Measure instance found for measure " + std::to_string(forMeas) + " in linked part " + std::to_string(linkedPart->getCmper()));
    }
    const auto nameRef =
        !system ? mnxdom::LabelRefType::Auto : (meas->calcShouldShowFullNames() ? mnxdom::LabelRefType::Name : mnxdom::LabelRefType::ShortName);
    buildOrderedContent(layout.content(), context, groups, systemStaves, meas, nameRef, layoutId, system, systemEndMeas);
}

void createSystemStaffChanges(const MnxMusxMappingPtr& context, mnxdom::score::System& mnxSystem,
    const MusxInstance<others::PartDefinition>& linkedPart, const MusxInstance<others::StaffSystem>& system, MeasCmper endMeas)
{
    const auto layoutId = calcSystemLayoutId(linkedPart, system->getCmper());
    for (const auto& staffSlot : context->document->getOthers()->getArray<others::StaffUsed>(linkedPart->getCmper(), system->getCmper())) {
        const StaffCmper staffId = staffSlot->staffId;
        const auto timelineIt = context->staffPartTimeline.find(staffId);
        if (timelineIt == context->staffPartTimeline.end()) {
            continue;
        }
        const auto& timeline = timelineIt->second;
        // Each change lasts until the next one in the system, or failing that, to the end of the system.
        for (auto it = timeline.upper_bound(system->startMeas); it != timeline.end() && it->first < endMeas; ++it) {
            const auto& [measure, partId] = *it;
            auto staff = others::StaffComposite::createCurrent(context->document, linkedPart->getCmper(), staffId, measure, 0);
            if (!staff) {
                continue;
            }
            auto staffChange = mnxSystem.ensure_staffChanges().append(calcLayoutStaffId(layoutId, staffId),
                mnxdom::MeasureRhythmicPosition::make(core::calcGlobalMeasureId(measure), mnxFractionFromEdu(0)));
            appendStaffSource(staffChange.sources(), context, partId, staffId, staff);
            if (const auto next = std::next(it); next != timeline.end() && next->first < endMeas) {
                staffChange.ensure_end(core::calcGlobalMeasureId(next->first), mnxFractionFromEdu(0));
            }
        }
    }
}

void createLayouts(const MnxMusxMappingPtr& context)
{
    // Iterate over each linked part and generate layouts.
    for (const auto& linkedPart : context->musxParts) {
        // The scroll-view layout derives from calcScrollViewCmper and measure 1, so it needs no page layout.
        createLayout(context, linkedPart, linkedPart->calcScrollViewCmper(), 1, nullptr, 0);
        // Without a calculated layout, StaffSystem::startMeas is a zero placeholder, so per-system
        // layouts cannot be built at all: the measure lookup would find no measure 0. Emit only
        // the scroll-view layout. createScores omits this part's pages to match.
        if (!linkedPart->isLayoutCalculated()) {
            context->denigmaContext->logMessage(LogMsg() << "Part \"" << calcLinkedPartDisplayName(linkedPart)
                                                         << "\" has an uncalculated page layout; omitting its per-system layouts and pages.",
                MessageSeverity::Verbose);
            continue;
        }
        // The score's staff settings were recorded by the walk that exports its staves. A linked part has its own
        // systems and staff styles, so its layouts need a walk of their own, which only a gap report uses.
        if (linkedPart->getCmper() != SCORE_PARTID && gapCollectorFor(context)) {
            for (const auto& staffSlot : context->document->getScrollViewStaves(linkedPart->getCmper())) {
                const StaffCmper staffId = staffSlot->staffId;
                classify::iterateStaffStateChanges(
                    context->document, linkedPart->getCmper(), staffId, {}, [&](const classify::StaffStateChange& change) {
                        recordLayoutStaffStateChange(context, linkedPart->getCmper(), staffId, change);
                        return true;
                    });
            }
        }
        // A system on no page is left over from a layout that ran past the last measure; no page refers to it.
        // The last system of the piece is therefore the last one that is on a page.
        const auto staffSystems = context->document->getOthers()->getArray<others::StaffSystem>(linkedPart->getCmper());
        size_t lastSystemIndex = staffSystems.size();
        for (size_t x = staffSystems.size(); x > 0 && lastSystemIndex == staffSystems.size(); x--) {
            if (staffSystems[x - 1]->pageId) {
                lastSystemIndex = x - 1;
            }
        }
        for (size_t x = 0; x < staffSystems.size(); x++) {
            const auto& staffSystem = staffSystems[x];
            if (staffSystem->pageId) {
                const bool isLastSystem = x == lastSystemIndex;
                createLayout(context, linkedPart, staffSystem->getCmper(), staffSystem->startMeas, staffSystem,
                    calcMnxSystemEndMeas(context, staffSystem, isLastSystem));
            }
        }
    }
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
