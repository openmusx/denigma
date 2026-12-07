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

#include "musicxml.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "utils/stringutils.h"

#include "mx/api/NameDisplayData.h"
#include "mx/api/PartData.h"
#include "mx/api/PartGroupData.h"
#include "mx/api/PartSymbolData.h"

using namespace musx::dom;
using namespace musx::util;

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

namespace {

/// @brief Reads an instrument name as Unicode text and as MusicXML display pieces.
///
/// Each accidental insert becomes an accidental piece, and the text around it becomes text pieces. Both results
/// are trimmed of the ASCII whitespace that surrounds the whole name.
/// @return The name with Unicode accidentals, and its display pieces.
std::pair<std::string, MusicXmlNameDisplay> parsePartNameDisplay(const EnigmaParsingContext& nameContext)
{
    if (!nameContext) {
        return {};
    }
    std::string text;
    MusicXmlNameDisplay display;
    EnigmaString::EnigmaParsingOptions options(EnigmaString::AccidentalStyle::Unicode);
    options.stripUnknownTags = true;
    const EnigmaString::TextChunkWithInsertCallback onText = [&](const std::string& chunk, const EnigmaStyles&, const EnigmaTextInsert* insert) {
        text += chunk;
        if (insert) {
            if (const auto accidental = EnigmaString::commandIsAccidentalType(insert->command)) {
                display.continuations.emplace_back(enumConvert<mx::api::Accidental>(*accidental));
                return true;
            }
        }
        if (display.continuations.empty()) {
            display.text += chunk;
        } else if (display.continuations.back().isText()) {
            display.continuations.back() = mx::api::NameDisplaySegment(display.continuations.back().text() + chunk);
        } else {
            display.continuations.emplace_back(chunk);
        }
        return true;
    };
    nameContext.parseEnigmaText(onText, EnigmaString::defaultInsertsCallback, options);

    // Only the whole name's ends are trimmed, so a space beside an accidental is kept.
    display.text = utils::trimAsciiStart(display.text);
    if (display.continuations.empty()) {
        display.text = utils::trimAsciiEnd(display.text);
    } else if (display.continuations.back().isText()) {
        const auto lastText = utils::trimAsciiEnd(display.continuations.back().text());
        if (lastText.empty()) {
            display.continuations.pop_back();
        } else {
            display.continuations.back() = mx::api::NameDisplaySegment(lastText);
        }
    }
    return {utils::trimAscii(text), std::move(display)};
}

void mapPartToInstrumentStaves(MusicXmlMusxMapping& context, const std::string& id, const InstrumentInfo& instInfo)
{
    const auto staves = instInfo.getSequentialStaves();
    if (staves.empty()) {
        return;
    }
    auto& mappedStaves = context.partIdToStaves[id];
    mappedStaves.reserve(staves.size());
    for (StaffCmper staffId : staves) {
        context.staffToPartId.emplace(staffId, id);
        mappedStaves.emplace_back(staffId);
    }
}

void populatePartMetadata(
    MusicXmlMusxMapping& context, mx::api::PartData& part, const std::string& id, const MusxInstance<others::StaffComposite>& staff)
{
    part.uniqueId = id;
    part.instrumentData.uniqueId = createPartInstrumentId(id);
    part.instrumentData.name = staff->getPlaybackRouteName();
    if (const auto sound = musicXmlInstrumentSoundFromUuid(staff->instUuid)) {
        part.instrumentData.soundID = sound->soundId;
        part.instrumentData.soloOrEnsemble = enumConvert<mx::api::SoloOrEnsemble>(sound->soloOrEnsemble);
        if (part.instrumentData.name.empty()) {
            part.instrumentData.name = mx::api::SoundIDToString(sound->soundId);
        }
    }

    if (part.instrumentData.name.empty()) {
        part.instrumentData.name = staff->instUuid;
    }
    const auto names = musicXmlPartNames(context, staff);
    // A name display is shown or hidden by its own print-object, which mx::api cannot write on a score part (see
    // mx-api-gaps.md), so a hidden name has no display.
    if (!names.fullName.empty()) {
        part.name = utils::trimNewLineFromString(names.fullName);
        if (!names.isVisible) {
            part.namePrintObject = mx::api::Bool::no;
        } else if (part.name != names.fullName || !names.fullNameDisplay.continuations.empty()) {
            part.displayName = names.fullNameDisplay.text;
            part.displayNameContinuations = names.fullNameDisplay.continuations;
        }
    }

    if (!names.abbreviatedName.empty()) {
        part.abbreviation = utils::trimNewLineFromString(names.abbreviatedName);
        if (!names.isVisible) {
            part.abbreviationPrintObject = mx::api::Bool::no;
        } else if (part.abbreviation != names.abbreviatedName || !names.abbreviatedNameDisplay.continuations.empty()) {
            part.displayAbbreviation = names.abbreviatedNameDisplay.text;
            part.displayAbbreviationContinuations = names.abbreviatedNameDisplay.continuations;
        }
    }

    // Later changes of name are compared with these. A part without a full name writes no print-object, so it
    // starts out visible.
    auto& startingNames = context.partIdToStartingNames[id];
    startingNames = names;
    startingNames.isVisible = part.namePrintObject != mx::api::Bool::no;
}

void sortGroups(std::vector<details::StaffGroupInfo>& groups)
{
    std::sort(groups.begin(), groups.end(), [](const details::StaffGroupInfo& lhs, const details::StaffGroupInfo& rhs) {
        if (lhs.startSlot < rhs.startSlot) {
            return true;
        }
        if (lhs.startSlot > rhs.startSlot) {
            return false;
        }
        if (lhs.endSlot > rhs.endSlot) {
            return true;
        }
        if (lhs.endSlot < rhs.endSlot) {
            return false;
        }
        if (lhs.group->bracket && rhs.group->bracket) {
            return lhs.group->bracket->horzAdjLeft < rhs.group->bracket->horzAdjLeft;
        }
        return false;
    });
}

std::unordered_map<StaffCmper, int> createStaffToPartIndex(const MusicXmlMusxMapping& context)
{
    std::unordered_map<StaffCmper, int> result;
    for (int partIndex = 0; partIndex < static_cast<int>(context.musicXmlScore->parts.size()); ++partIndex) {
        const auto& part = context.musicXmlScore->parts.at(static_cast<size_t>(partIndex));
        const auto stavesIt = context.partIdToStaves.find(part.uniqueId);
        if (stavesIt == context.partIdToStaves.end()) {
            continue;
        }
        for (StaffCmper staffId : stavesIt->second) {
            result.emplace(staffId, partIndex);
        }
    }
    return result;
}

std::unordered_map<StaffCmper, int> createStaffToLocalStaffNumber(const MusicXmlMusxMapping& context)
{
    std::unordered_map<StaffCmper, int> result;
    for (const auto& [partId, staves] : context.partIdToStaves) {
        for (size_t index = 0; index < staves.size(); ++index) {
            result.emplace(staves[index], static_cast<int>(index + 1));
        }
    }
    return result;
}

void populateGroupNames(mx::api::PartGroupData& groupData, const MusxInstance<details::StaffGroup>& staffGroup)
{
    if (staffGroup->hideName) {
        return;
    }

    const auto fullName = utils::trimAscii(staffGroup->getFullInstrumentName(EnigmaString::AccidentalStyle::Unicode));
    if (!fullName.empty()) {
        groupData.name = utils::trimNewLineFromString(fullName);
        groupData.displayName = fullName;
    }

    const auto abbreviatedName = utils::trimAscii(staffGroup->getAbbreviatedInstrumentName(EnigmaString::AccidentalStyle::Unicode));
    if (!abbreviatedName.empty()) {
        groupData.abbreviation = utils::trimNewLineFromString(abbreviatedName);
        groupData.displayAbbreviation = abbreviatedName;
    }
}

void createPartGroups(MusicXmlMusxMapping& context)
{
    auto& score = *context.musicXmlScore;
    score.partGroups.clear();
    context.partIdToPartSymbol.clear();

    const auto scrollView = context.document->getScrollViewStaves(context.forPartId);
    auto groups = details::StaffGroupInfo::getGroupsAtMeasure(1, context.forPartId, scrollView);
    sortGroups(groups);

    const auto staffToPartIndex = createStaffToPartIndex(context);
    const auto staffToLocalStaffNumber = createStaffToLocalStaffNumber(context);
    int groupNumber = 0;
    for (const auto& groupInfo : groups) {
        if (!groupInfo.startSlot || !groupInfo.endSlot) {
            continue;
        }
        if (!groupInfo.group->bracket) {
            continue;
        }
        const auto startSlot = groupInfo.startSlot.value();
        const auto endSlot = groupInfo.endSlot.value();
        if (startSlot >= scrollView.size() || endSlot >= scrollView.size()) {
            continue;
        }

        const auto startStaffId = scrollView[startSlot]->staffId;
        const auto endStaffId = scrollView[endSlot]->staffId;
        const auto startPartIt = staffToPartIndex.find(startStaffId);
        const auto endPartIt = staffToPartIndex.find(endStaffId);
        if (startPartIt == staffToPartIndex.end() || endPartIt == staffToPartIndex.end()) {
            continue;
        }
        if (startPartIt->second == endPartIt->second) {
            const auto startPartIdIt = context.staffToPartId.find(startStaffId);
            const auto endPartIdIt = context.staffToPartId.find(endStaffId);
            const auto topStaffIt = staffToLocalStaffNumber.find(startStaffId);
            const auto bottomStaffIt = staffToLocalStaffNumber.find(endStaffId);
            if (startPartIdIt != context.staffToPartId.end() && endPartIdIt != context.staffToPartId.end()
                && startPartIdIt->second == endPartIdIt->second && topStaffIt != staffToLocalStaffNumber.end()
                && bottomStaffIt != staffToLocalStaffNumber.end()) {
                auto& partSymbol = context.partIdToPartSymbol[startPartIdIt->second];
                partSymbol.value = enumConvert<mx::api::BracketType>(groupInfo.group->bracket->style);
                partSymbol.topStaff = topStaffIt->second;
                partSymbol.bottomStaff = bottomStaffIt->second;
            }
            continue;
        }

        auto& partGroup = score.partGroups.emplace_back(mx::api::PartGroupData{});
        partGroup.firstPartIndex = startPartIt->second;
        partGroup.lastPartIndex = endPartIt->second;
        partGroup.number = ++groupNumber;
        partGroup.bracketType = enumConvert<mx::api::BracketType>(groupInfo.group->bracket->style);
        partGroup.groupBarline = enumConvert<mx::api::GroupBarline>(groupInfo.group->drawBarlines);
        populateGroupNames(partGroup, groupInfo.group);
    }
}

} // namespace

MusicXmlPartNames musicXmlPartNames(const MusicXmlMusxMapping& context, const MusxInstance<others::StaffComposite>& staff)
{
    auto [fullName, fullNameDisplay] = parsePartNameDisplay(staff->getFullInstrumentNameCtx(staff->getRequestedPartId()));
    auto [abbreviatedName, abbreviatedNameDisplay] = parsePartNameDisplay(staff->getAbbreviatedInstrumentNameCtx(staff->getRequestedPartId()));
    return MusicXmlPartNames{
        std::move(fullName),
        std::move(abbreviatedName),
        staff->showNamesForPart(context.finaleOptions.forPartId),
        std::move(fullNameDisplay),
        std::move(abbreviatedNameDisplay),
    };
}

void createParts(MusicXmlMusxMapping& context)
{
    auto& parts = context.musicXmlScore->parts;
    parts.clear();
    context.musicXmlScore->partGroups.clear();
    context.staffToPartId.clear();
    context.partIdToStaves.clear();
    context.partIdToStartingNames.clear();

    const auto scrollView = context.document->getScrollViewStaves(context.forPartId);
    const std::string scorePartGroup = context.forPartId == SCORE_PARTID ? "score" : "part";
    int partNumber = 0;
    for (const auto& item : scrollView) {
        const auto staff = item->getStaffInstance(1, 0);
        const auto instIt = context.document->getInstruments().find(staff->getCmper());
        if (instIt == context.document->getInstruments().end()) {
            continue;
        }

        const auto& [topStaffId, instInfo] = *instIt;
        static_cast<void>(topStaffId);
        const std::string id = createPartId(++partNumber);
        auto& part = parts.emplace_back(mx::api::PartData{});
        populatePartMetadata(context, part, id, staff);
        part.groups.emplace_back(scorePartGroup);
        mapPartToInstrumentStaves(context, id, instInfo);
    }

    createPartGroups(context);
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
