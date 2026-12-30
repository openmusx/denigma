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

#include "musicxml.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

MusicXmlMusxMapping::MusicXmlMusxMapping(const DenigmaContext& context, const musx::dom::DocumentPtr& doc, musx::dom::Cmper partId)
    : denigmaContext(&context),
      document(doc),
      finaleOptions(loadFinaleOptions(doc, partId)),
      forPartId(partId),
      pitchMode(enumConvert<musx::dom::PitchMode>(context.pitchDisplayMode)),
      multimeasureRests(doc, partId)
{
    using musx::dom::PitchMode;
    if (pitchMode == PitchMode::CurrentView) {
        pitchMode = finaleOptions.effectivePartGlobals->showTransposed ? PitchMode::Written : PitchMode::ConcertWithOctavePreference;
    }
    const auto part = doc->getOthers()->get<musx::dom::others::PartDefinition>(musx::dom::SCORE_PARTID, partId);
    partLayoutIsCalculated = part && part->isLayoutCalculated();
}

mx::api::NoteData* noteDataAt(MusicXmlMusxMapping& context, const MusicXmlNoteLocation& location)
{
    if (!context.currentPart || location.measureIndex >= context.currentPart->measures.size()) {
        return nullptr;
    }
    auto& measure = context.currentPart->measures[location.measureIndex];
    if (location.staffIndex >= measure.staves.size() || location.userVoiceNumber <= 0) {
        return nullptr;
    }
    auto& staff = measure.staves[location.staffIndex];
    const auto voiceIt = staff.voices.find(static_cast<size_t>(location.userVoiceNumber - 1));
    if (voiceIt == staff.voices.end() || location.noteIndex >= voiceIt->second.notes.size()) {
        return nullptr;
    }
    return &voiceIt->second.notes[location.noteIndex];
}

std::optional<mx::api::GraceNotePosition> musicXmlGraceNotePosition(
    const MusicXmlMusxMapping& context, const mx::api::StaffData& staff, const musx::dom::EntryInfoPtr& entryInfo)
{
    if (!entryInfo || entryInfo->graceIndex == 0 || !context.currentPart) {
        return std::nullopt;
    }
    const auto locationIt = context.entryNumberToFirstNote.find(entryInfo->getEntry()->getEntryNumber());
    if (locationIt == context.entryNumberToFirstNote.end()) {
        return std::nullopt;
    }
    const auto& location = locationIt->second;
    if (&context.currentPart->measures[location.measureIndex].staves[location.staffIndex] != &staff) {
        return std::nullopt;
    }
    return mx::api::GraceNotePosition{location.userVoiceNumber - 1, static_cast<int>(entryInfo->graceIndex) - 1};
}

std::optional<mx::api::GraceNotePosition> musicXmlPositionBeforeGraceNotes(const mx::api::StaffData& staff, int tick)
{
    for (const auto& [voiceKey, voice] : staff.voices) {
        const auto noteIt = std::ranges::find(voice.notes, tick, &mx::api::NoteData::tickTimePosition);
        if (noteIt != voice.notes.end()) {
            return noteIt->isGrace ? std::make_optional(mx::api::GraceNotePosition{voiceKey, 0}) : std::nullopt;
        }
    }
    return std::nullopt;
}

int MusicXmlTimingPlan::calcNearestMusicXmlDivisions(const musx::util::Fraction& wholeNoteFraction) const
{
    const auto result = wholeNoteFraction * 4 * divisions;
    if (result.denominator() == 1) {
        return result.numerator();
    }

    const auto rounded = std::llround(static_cast<double>(result.numerator()) / static_cast<double>(result.denominator()));
    ASSERT_IF (rounded < (std::numeric_limits<int>::min)() || rounded > (std::numeric_limits<int>::max)()) {
        throw std::overflow_error("MusicXML position is outside the supported integer range.");
    }
    return static_cast<int>(rounded);
}

int MusicXmlTimingPlan::calcNearestMusicXmlDivisionsForStaff(const musx::dom::MusxInstance<musx::dom::others::Measure>& measure,
    musx::dom::StaffCmper staffId, const musx::util::Fraction& staffPosition) const
{
    ASSERT_IF (!measure) {
        throw std::logic_error("A position in staff " + std::to_string(staffId) + "'s time needs its measure to be converted.");
    }
    return calcNearestMusicXmlDivisions(measure->calcSnappedGlobalPosition(staffId, staffPosition));
}

void MusicXmlLayoutState::setStaffSize(mx::api::StaffDetailsData& staffDetails, musx::dom::StaffCmper staffId, const musx::util::Fraction& staffSize,
    const musx::util::Fraction& staffScaling)
{
    auto& current = staffLayout[staffId];
    if (current.staffSize != staffSize) {
        staffDetails.staffSize = staffSize.toDouble() * 100.0;
        current.staffSize = staffSize;
    }
    if (current.staffScaling != staffScaling) {
        staffDetails.staffScaling = staffScaling.toDouble() * 100.0;
        current.staffScaling = staffScaling;
    }
}

double MusicXmlMusxMapping::musicXmlTenthsFromEvpu(double evpu, double backoutScaling) const
{
    return evpu * musicXmlScore->defaults.scalingTenths / musx::dom::EVPU_PER_STANDARD_STAFF / backoutScaling;
}

double MusicXmlMusxMapping::musicXmlTenthsFromEfix(double efix, double backoutScaling) const
{
    return musicXmlTenthsFromEvpu(efix / musx::dom::EFIX_PER_EVPU, backoutScaling);
}

int musicXmlStaffPosition(const musx::dom::MusxInstance<musx::dom::others::Staff>& staff, int musxStaffPosition)
{
    // MusicXML line 1 is the bottom line, at twice its staff-line-position.
    constexpr int bottomLinePosition = 2;
    int musxBottomLinePosition = staff->calcBottomLinePosition();
    if (staff->calcNumberOfStafflines() == 0) {
        musxBottomLinePosition = -2 * (music_theory::STANDARD_NUMBER_OF_STAFFLINES - 1);
    }
    return musxStaffPosition - musxBottomLinePosition + bottomLinePosition;
}

MusicXmlStaffLines musicXmlStaffLines(const musx::dom::MusxInstance<musx::dom::others::Staff>& staff)
{
    MusicXmlStaffLines result;
    result.count = staff->calcNumberOfStafflines();
    for (const int position : staff->calcOmittedLinePositions()) {
        result.hiddenLines.push_back(musicXmlStaffPosition(staff, position) / 2);
    }
    result.count += int(result.hiddenLines.size());
    if (staff->hideStaffLines) {
        result.hiddenLines.clear();
        for (int line = 1; line <= result.count; ++line) {
            result.hiddenLines.push_back(line);
        }
        return result;
    }
    // MusicXML lists lines from the bottom up.
    std::sort(result.hiddenLines.begin(), result.hiddenLines.end());
    return result;
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
