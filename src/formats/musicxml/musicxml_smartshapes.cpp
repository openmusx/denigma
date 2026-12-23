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
#include <array>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

#include "core/positions.h"
#include "denigma/classify/smartshapes.h"
#include "musicxml_formatted_text.h"
#include "mx/api/CurveData.h"
#include "mx/api/DirectionData.h"
#include "mx/api/GlissandoData.h"
#include "mx/api/LineData.h"
#include "mx/api/MarkData.h"
#include "mx/api/OttavaData.h"
#include "mx/api/SpannerData.h"
#include "mx/api/SpannerNumber.h"
#include "mx/api/WavyLineData.h"
#include "mx/api/WedgeData.h"
#include "mx/api/WordsData.h"

using namespace musx::dom;
using namespace musx::util;

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

namespace {

struct MusicXmlOttavaEndpointAdjustment
{
    bool enabled{};
    bool startBeforeGraceNotes{};
    bool stopAfterEntriesAtEnd{};
};

constexpr MusicXmlOttavaEndpointAdjustment MUSICXML_OTTAVA_ENDPOINT_ADJUSTMENT{
    .enabled = true,
    .startBeforeGraceNotes = true,
    .stopAfterEntriesAtEnd = true,
};

// Start/continue/stop events sharing an identity are one logical spanner; mx::api
// assigns the MusicXML number attribute from true serialization order at write time.
mx::api::SpannerNumber smartShapeSpannerNumber(const MusxInstance<others::SmartShape>& shape)
{
    return mx::api::SpannerNumber{std::to_string(shape->getCmper())};
}

std::optional<MusicXmlNoteLocation> findEntryNoteLocation(const MusicXmlMusxMapping& context, const EntryInfoPtr& entryInfo, NoteNumber noteId)
{
    if (!entryInfo) {
        return std::nullopt;
    }

    const auto entryNumber = entryInfo->getEntry()->getEntryNumber();
    if (noteId != 0) {
        const auto noteIt = context.noteLocations.find(musicXmlNoteKey(entryNumber, noteId));
        if (noteIt != context.noteLocations.end()) {
            return noteIt->second;
        }
    }

    const auto entryIt = context.entryNumberToFirstNote.find(entryNumber);
    if (entryIt != context.entryNumberToFirstNote.end()) {
        return entryIt->second;
    }
    return std::nullopt;
}

int calcEndpointTick(const MusicXmlMusxMapping& context, const std::shared_ptr<smartshape::EndPoint>& endpoint)
{
    return context.timing.calcNearestMusicXmlDivisions(core::calcMeasurePosition(*endpoint));
}

int calcTickAfterEntriesStartingAt(const mx::api::StaffData& staff, int tick)
{
    auto adjustedTick = tick;
    for (const auto& [voiceIndex, voice] : staff.voices) {
        static_cast<void>(voiceIndex);
        for (const auto& note : voice.notes) {
            if (note.tickTimePosition == tick) {
                const auto noteEndTick = note.tickTimePosition + (std::max)(0, note.durationData.durationTimeTicks);
                adjustedTick = (std::max)(adjustedTick, noteEndTick);
            }
        }
    }
    return adjustedTick;
}

int calcOttavaStopTick(const MusicXmlMusxMapping& context, const std::shared_ptr<smartshape::EndPoint>& endpoint, const mx::api::StaffData& staff)
{
    const auto tick = calcEndpointTick(context, endpoint);
    if (!MUSICXML_OTTAVA_ENDPOINT_ADJUSTMENT.enabled || !MUSICXML_OTTAVA_ENDPOINT_ADJUSTMENT.stopAfterEntriesAtEnd) {
        return tick;
    }
    return calcTickAfterEntriesStartingAt(staff, tick);
}

struct MusicXmlEndpointStaffLocation
{
    size_t measureIndex{};
    size_t staffIndex{};
};

std::optional<MusicXmlEndpointStaffLocation> staffLocationForEndpoint(
    MusicXmlMusxMapping& context, const std::shared_ptr<smartshape::EndPoint>& endpoint)
{
    if (!context.currentPart || !endpoint) {
        return std::nullopt;
    }

    const auto measureNumber = std::to_string(endpoint->measId);
    const auto& measures = context.currentPart->measures;
    const auto measureIt =
        std::ranges::find_if(measures, [&measureNumber](const mx::api::MeasureData& measure) { return measure.number == measureNumber; });
    if (measureIt == measures.end()) {
        return std::nullopt;
    }

    const auto stavesIt = context.partIdToStaves.find(context.currentPart->uniqueId);
    if (stavesIt == context.partIdToStaves.end()) {
        return std::nullopt;
    }
    const auto staffIt = std::ranges::find(stavesIt->second, endpoint->staffId);
    if (staffIt == stavesIt->second.end()) {
        return std::nullopt;
    }

    const auto measureIndex = static_cast<size_t>(std::distance(measures.begin(), measureIt));
    const auto staffIndex = static_cast<size_t>(std::distance(stavesIt->second.begin(), staffIt));
    if (staffIndex >= measureIt->staves.size()) {
        return std::nullopt;
    }
    return MusicXmlEndpointStaffLocation{measureIndex, staffIndex};
}

mx::api::StaffData* staffDataForEndpoint(MusicXmlMusxMapping& context, const std::shared_ptr<smartshape::EndPoint>& endpoint)
{
    if (!endpoint || !endpoint->calcIsAssigned()) {
        return nullptr;
    }
    const auto location = staffLocationForEndpoint(context, endpoint);
    if (!location) {
        return nullptr;
    }
    return &context.currentPart->measures[location->measureIndex].staves[location->staffIndex];
}

mx::api::DirectionData createSmartShapeDirection(MusicXmlMusxMapping& context, const std::shared_ptr<smartshape::EndPoint>& endpoint,
    StaffCmper staffId, size_t staffIndex, VerticalPlacement placement, std::optional<int> tickTimePosition = std::nullopt)
{
    auto direction = mx::api::DirectionData{};
    direction.tickTimePosition = tickTimePosition.value_or(calcEndpointTick(context, endpoint));
    direction.placement = enumConvert<mx::api::Placement>(placement);
    direction.isStaffValueSpecified = true;
    if (endpoint->entryNumber && !tickTimePosition) {
        if (const auto* const staff = staffDataForEndpoint(context, endpoint)) {
            direction.graceNotePosition = musicXmlGraceNotePosition(context, *staff, endpoint->calcAssociatedEntry());
        }
    }
    (void)staffId;
    (void)staffIndex;
    return direction;
}

// Hosts a floating span endpoint. The MusicXML notations that span two points -- curves, wavy
// lines -- can only hang off a <note>, so an endpoint with no coinciding entry anchors to a hidden
// rest at the endpoint's tick in a reserved voice. The tick, not graphical offsets, carries the
// horizontal position: readers re-lay out these notations from their anchors and ignore exported
// offsets. Idempotent: concurrent floating endpoints at one tick share a single anchor rest, and
// re-resolving an endpoint returns its current location.
std::optional<MusicXmlNoteLocation> createFloatingSpanAnchor(MusicXmlMusxMapping& context, const std::shared_ptr<smartshape::EndPoint>& endpoint)
{
    const auto staffLocation = staffLocationForEndpoint(context, endpoint);
    if (!staffLocation) {
        return std::nullopt;
    }
    const auto musxMeasure = context.document->getOthers()->get<others::Measure>(context.forPartId, endpoint->measId);
    if (!musxMeasure) {
        return std::nullopt;
    }
    const auto measureTicks = context.timing.calcMusicXmlDivisions(musxMeasure->calcDuration());
    auto tick = std::clamp(calcEndpointTick(context, endpoint), 0, (std::max)(0, measureTicks - 1));

    const int userVoiceNumber = musicXmlFloatingAnchorVoiceNumber(staffLocation->staffIndex);
    auto& staff = context.currentPart->measures[staffLocation->measureIndex].staves[staffLocation->staffIndex];

    if (calcEndpointTick(context, endpoint) >= measureTicks) {
        // An endpoint at the measure end anchors at the start of the last beat or at
        // the last entry of the staff, whichever comes later. A rest one tick before
        // the barline renders poorly: readers give the phantom sub-beat segment
        // minimal width, cramming the curve against the barline.
        /// @todo Search the whole measure stack (every staff, not just the endpoint's)
        /// for the last entry tick, so the anchor aligns with the latest sounding event
        /// under the endpoint. Probably belongs in a musxdom helper.
        // The staff's own time signature counts its beats in the staff's time.
        const auto staffDurationEdu = musxMeasure->calcDuration(endpoint->staffId).calcEduDuration();
        const auto beatValue = musxMeasure->createTimeSignature(endpoint->staffId)->calcBeatValueAt((std::max)(0, staffDurationEdu - 1));
        // A beat's length is not a position, so it is stretched without being matched to an entry.
        const auto beatTicks = context.timing.calcNearestMusicXmlDivisions(beatValue * musxMeasure->calcTimeStretch(endpoint->staffId));
        int anchorTick = (std::max)(0, measureTicks - beatTicks);
        for (const auto& [voiceIndex, staffVoice] : staff.voices) {
            if (voiceIndex == userVoiceNumber - 1) {
                continue;
            }
            for (const auto& note : staffVoice.notes) {
                if (note.tickTimePosition > anchorTick && note.tickTimePosition < measureTicks) {
                    anchorTick = note.tickTimePosition;
                }
            }
        }
        tick = anchorTick;
    }

    auto& voice = staff.voices[userVoiceNumber - 1];

    auto insertIt = voice.notes.begin();
    while (insertIt != voice.notes.end() && insertIt->tickTimePosition < tick) {
        ++insertIt;
    }
    const auto noteIndex = static_cast<size_t>(std::distance(voice.notes.begin(), insertIt));
    const auto location = MusicXmlNoteLocation{
        .measureIndex = staffLocation->measureIndex,
        .staffIndex = staffLocation->staffIndex,
        .userVoiceNumber = userVoiceNumber,
        .noteIndex = noteIndex,
    };
    if (insertIt != voice.notes.end() && insertIt->tickTimePosition == tick) {
        return location;
    }

    // Anchors must carry a coherent type/duration pair: readers reconcile <type>
    // against <duration> and may re-place a rest whose two disagree. Use the largest
    // subdivision of a quarter that the divisions grid expresses exactly and that
    // fits the available gap.
    const auto anchorDuration = [&context](int maxTicks) -> std::pair<int, mx::api::DurationName> {
        constexpr std::array<std::pair<int, mx::api::DurationName>, 6> subdivisions{{
            {1, mx::api::DurationName::quarter},
            {2, mx::api::DurationName::eighth},
            {4, mx::api::DurationName::dur16th},
            {8, mx::api::DurationName::dur32nd},
            {16, mx::api::DurationName::dur64th},
            {32, mx::api::DurationName::dur128th},
        }};
        for (const auto& [divisor, name] : subdivisions) {
            if (context.timing.divisions % divisor != 0) {
                continue;
            }
            const int ticks = context.timing.divisions / divisor;
            if (ticks <= maxTicks) {
                return {ticks, name};
            }
        }
        return {(std::max)(1, maxTicks), mx::api::DurationName::dur128th};
    };

    const auto nextTick = insertIt != voice.notes.end() ? insertIt->tickTimePosition : measureTicks;
    auto rest = mx::api::NoteData{};
    rest.isRest = true;
    rest.userRequestedVoiceNumber = userVoiceNumber;
    rest.tickTimePosition = tick;
    std::tie(rest.durationData.durationTimeTicks, rest.durationData.durationName) = anchorDuration(nextTick - tick);
    rest.printData.printObject = mx::api::Bool::no;
    if (insertIt != voice.notes.begin()) {
        // Keep the anchor voice non-overlapping: truncate the previous anchor if it
        // reaches past the new one.
        auto& previous = *std::prev(insertIt);
        if (previous.tickTimePosition + previous.durationData.durationTimeTicks > tick) {
            std::tie(previous.durationData.durationTimeTicks, previous.durationData.durationName) = anchorDuration(tick - previous.tickTimePosition);
        }
    }
    voice.notes.insert(insertIt, std::move(rest));
    return location;
}

struct MusicXmlSpanEndpoint
{
    std::optional<MusicXmlNoteLocation> location;
    bool isFloating{};  ///< True when the endpoint coincided with no entry and was anchored.
};

struct MusicXmlSpanEndpoints
{
    MusicXmlSpanEndpoint start;
    MusicXmlSpanEndpoint end;
};

// Resolves both ends of a note-attached span to notes. Endpoints with no coinciding entry anchor
// to synthesized hidden rests. The end anchor is created after the start anchor, so the start is
// re-resolved afterward: when both share the anchor voice, the second insertion can shift the
// first anchor's note index.
MusicXmlSpanEndpoints resolveSpanEndpoints(
    MusicXmlMusxMapping& context, const MusxInstance<others::SmartShape>& shape, const EntryInfoPtr& startEntry, const EntryInfoPtr& endEntry)
{
    MusicXmlSpanEndpoints result;
    result.start.location = findEntryNoteLocation(context, startEntry, shape->startNoteId);
    result.end.location = findEntryNoteLocation(context, endEntry, shape->endNoteId);
    result.start.isFloating = !result.start.location;
    result.end.isFloating = !result.end.location;

    if (result.start.isFloating) {
        result.start.location = createFloatingSpanAnchor(context, shape->startTermSeg->endPoint);
    }
    if (result.end.isFloating) {
        result.end.location = createFloatingSpanAnchor(context, shape->endTermSeg->endPoint);
        if (result.start.isFloating && result.start.location) {
            result.start.location = createFloatingSpanAnchor(context, shape->startTermSeg->endPoint);
        }
    }
    return result;
}

bool processSlur(
    MusicXmlMusxMapping& context, const MusxInstance<others::SmartShape>& shape, const classify::SmartShapeClassification& classification)
{
    const auto* slur = classification.as<classify::smartshape::Slur>();
    if (!slur) {
        return false;
    }

    const auto endpoints = resolveSpanEndpoints(context, shape, slur->startEntry, slur->endEntry);
    const bool startIsFloating = endpoints.start.isFloating;
    const bool endIsFloating = endpoints.end.isFloating;
    if (!endpoints.start.location || !endpoints.end.location) {
        context.logMessage(LogMsg() << "Omitting slur smart shape " << shape->getCmper() << " because an endpoint could not be attached or anchored.",
            MessageSeverity::Verbose);
        return false;
    }

    auto* startNote = noteDataAt(context, *endpoints.start.location);
    auto* endNote = noteDataAt(context, *endpoints.end.location);
    if (!startNote || !endNote) {
        return false;
    }

    // A floating endpoint's vertical position is layout-independent (EVPU relative to
    // the top staff line, as is MusicXML default-y), so it survives the anchor hop.
    const auto applyFloatingOffset = [&context](
                                         mx::api::CurvePoints& curvePoints, const std::shared_ptr<others::SmartShape::TerminationSeg>& termSeg) {
        curvePoints.positionData.isDefaultYSpecified = true;
        curvePoints.positionData.defaultY = context.musicXmlTenthsFromEvpu(termSeg->endPointAdj->calcVertOffset());
    };

    auto start = mx::api::CurveStart{mx::api::CurveType::slur};
    start.number = smartShapeSpannerNumber(shape);
    start.curveOrientation = enumConvert<mx::api::CurveOrientation>(slur->contour);
    if (shape->calcIsDashed()) {
        start.lineData.lineType = mx::api::LineType::dashed;
    }
    if (startIsFloating) {
        applyFloatingOffset(start.curvePoints, shape->startTermSeg);
    }
    startNote->noteAttachmentData.curveStarts.emplace_back(std::move(start));
    auto stop = mx::api::CurveStop{mx::api::CurveType::slur};
    stop.number = smartShapeSpannerNumber(shape);
    if (endIsFloating) {
        applyFloatingOffset(stop.curvePoints, shape->endTermSeg);
    }
    endNote->noteAttachmentData.curveStops.emplace_back(std::move(stop));
    return true;
}

void processArpeggiatedTie(MusicXmlMusxMapping& context, const classify::smartshape::ArpeggiatedTie& arpeggiatedTie)
{
    ASSERT_IF (!arpeggiatedTie.tiedFrom || !arpeggiatedTie.tiedTo) {
        return;
    }

    const auto startLocation = findEntryNoteLocation(context, arpeggiatedTie.tiedFrom.getEntryInfo(), arpeggiatedTie.tiedFrom->getNoteId());
    const auto endLocation = findEntryNoteLocation(context, arpeggiatedTie.tiedTo.getEntryInfo(), arpeggiatedTie.tiedTo->getNoteId());
    if (!startLocation || !endLocation) {
        return;
    }

    auto* startNote = noteDataAt(context, *startLocation);
    auto* endNote = noteDataAt(context, *endLocation);
    if (!startNote || !endNote) {
        return;
    }

    startNote->isTieStart = true;
    endNote->isTieStop = true;
}

void appendHairpin(MusicXmlMusxMapping& context, mx::api::StaffData& staff, StaffCmper staffId, size_t staffIndex,
    const MusxInstance<others::SmartShape>& shape, mx::api::WedgeType wedgeType)
{
    if (shape->hidden) {
        return;
    }
    const auto startPoint = shape->startTermSeg->endPoint;
    const auto endPoint = shape->endTermSeg->endPoint;
    if (!startPoint->calcIsAssigned() || !endPoint->calcIsAssigned()) {
        return;
    }
    if (endPoint->calcStaff() != staffId) {
        return;
    }

    const auto placement = shape->calcVerticalPlacementForBeatAttached();
    auto startDirection = createSmartShapeDirection(context, startPoint, staffId, staffIndex, placement);
    auto wedgeStart = mx::api::WedgeStart{};
    wedgeStart.number = smartShapeSpannerNumber(shape);
    wedgeStart.wedgeType = wedgeType;
    wedgeStart.lineData.lineType = mx::api::LineType::solid;
    startDirection.directionTypes.emplace_back(std::move(wedgeStart));
    staff.directions.emplace_back(std::move(startDirection));

    auto stopDirection = createSmartShapeDirection(context, endPoint, staffId, staffIndex, placement);
    auto wedgeStop = mx::api::WedgeStop{};
    wedgeStop.number = smartShapeSpannerNumber(shape);
    stopDirection.directionTypes.emplace_back(std::move(wedgeStop));
    if (auto* stopStaff = staffDataForEndpoint(context, endPoint)) {
        stopStaff->directions.emplace_back(std::move(stopDirection));
    }
}

std::optional<mx::api::OttavaType> ottavaTypeFromOctaveShift(int octaveShift)
{
    switch (octaveShift) {
    case 1: return mx::api::OttavaType::o8va;
    case -1: return mx::api::OttavaType::o8vb;
    case 2: return mx::api::OttavaType::o15ma;
    case -2: return mx::api::OttavaType::o15mb;
    case 3: return mx::api::OttavaType::o22ma;
    case -3: return mx::api::OttavaType::o22mb;
    default: return std::nullopt;
    }
}

void appendOttava(MusicXmlMusxMapping& context, mx::api::StaffData& staff, StaffCmper staffId, size_t staffIndex,
    const MusxInstance<others::SmartShape>& shape, const classify::smartshape::Ottava& ottava)
{
    if (!ottava.calcIsSemanticCarrier()) {
        // A paired visual custom line: its hidden counterpart carries the octave shift.
        return;
    }
    const auto startPoint = shape->startTermSeg->endPoint;
    const auto endPoint = shape->endTermSeg->endPoint;
    if (!startPoint->calcIsAssigned() || !endPoint->calcIsAssigned()) {
        return;
    }
    if (startPoint->staffId != staffId) {
        return;
    }
    // A hidden ottava is written only for the notes it displaces, so it is omitted when it covers no notes this export
    // writes. Hidden notes are written, but cue notes that do not show in this score or part are not. A hidden ottava
    // whose visible custom line stands in for it is written like a visible one.
    if (shape->hidden && !ottava.hasVisualProxy) {
        const auto coverage = calcOttavaNoteCoverage(context.document, context.forPartId, shape, staffId, context.denigmaContext->cueLayer);
        if (!coverage.hasVisibleRegularNotes && !coverage.hasHiddenRegularNotes && !coverage.hasVisibleCueNotes) {
            return;
        }
    }
    const auto ottavaType = ottavaTypeFromOctaveShift(ottava.octaveShift);
    if (!ottavaType) {
        context.logMessage(LogMsg() << "Skipping ottava smart shape " << shape->getCmper() << " with octave shift " << ottava.octaveShift
                                    << " because mx::api cannot express this octave shift.",
            MessageSeverity::Warning);
        return;
    }

    // A hidden carrier has no meaningful endpoint geometry of its own; place it by
    // its direction, which is how its (possibly text-expression) proxy reads.
    const auto placement = shape->hidden ? (ottava.octaveShift > 0 ? VerticalPlacement::Above : VerticalPlacement::Below)
                                         : shape->calcVerticalPlacementForBeatAttached();
    auto startDirection = createSmartShapeDirection(context, startPoint, staffId, staffIndex, placement);
    if (MUSICXML_OTTAVA_ENDPOINT_ADJUSTMENT.enabled && MUSICXML_OTTAVA_ENDPOINT_ADJUSTMENT.startBeforeGraceNotes
        && !startDirection.graceNotePosition) {
        startDirection.graceNotePosition = musicXmlPositionBeforeGraceNotes(staff, startDirection.tickTimePosition);
    }
    auto ottavaStart = mx::api::OttavaStart{};
    ottavaStart.ottavaType = *ottavaType;
    ottavaStart.writeDefaultSize = true;
    ottavaStart.spannerStart.tickTimePosition = startDirection.tickTimePosition;
    ottavaStart.spannerStart.number = smartShapeSpannerNumber(shape);
    startDirection.directionTypes.emplace_back(std::move(ottavaStart));
    staff.directions.emplace_back(std::move(startDirection));

    if (auto* stopStaff = staffDataForEndpoint(context, endPoint)) {
        auto stopDirection =
            createSmartShapeDirection(context, endPoint, staffId, staffIndex, placement, calcOttavaStopTick(context, endPoint, *stopStaff));
        if (stopDirection.tickTimePosition > calcEndpointTick(context, endPoint)) {
            // The stop stands where the next entry starts, whose grace notes are not under the ottava.
            stopDirection.graceNotePosition = musicXmlPositionBeforeGraceNotes(*stopStaff, stopDirection.tickTimePosition);
        }
        auto ottavaStop = mx::api::OttavaStop{};
        ottavaStop.spannerStop.tickTimePosition = stopDirection.tickTimePosition;
        ottavaStop.spannerStop.number = smartShapeSpannerNumber(shape);
        stopDirection.directionTypes.emplace_back(std::move(ottavaStop));
        stopStaff->directions.emplace_back(std::move(stopDirection));
    }
}

bool isPedalChange(const std::optional<classify::KeyboardPedalClassification>& marking, classify::smartshape::KeyboardPedal::CapType cap)
{
    return cap == classify::smartshape::KeyboardPedal::CapType::PedalChange
           || (marking && marking->type == classify::keyboardpedal::Type::PedalChange);
}

bool isPedalDownSign(const std::optional<classify::KeyboardPedalClassification>& marking)
{
    using Type = classify::keyboardpedal::Type;
    return marking && (marking->type == Type::PedalOne || marking->type == Type::PedalTwo);
}

bool isPedalUpSign(const std::optional<classify::KeyboardPedalClassification>& marking)
{
    using Type = classify::keyboardpedal::Type;
    return marking && (marking->type == Type::PedalUp || marking->type == Type::PedalUpNotch || marking->type == Type::PedalUpSpecial);
}

void appendGeneralLine(MusicXmlMusxMapping& context, mx::api::StaffData& staff, StaffCmper staffId, size_t staffIndex,
    const MusxInstance<others::SmartShape>& shape, const classify::smartshape::GeneralLine& line);

void appendKeyboardPedal(MusicXmlMusxMapping& context, mx::api::StaffData& staff, StaffCmper staffId, size_t staffIndex,
    const MusxInstance<others::SmartShape>& shape, const classify::smartshape::KeyboardPedal& pedal)
{
    const auto startPoint = shape->startTermSeg->endPoint;
    const auto endPoint = shape->endTermSeg->endPoint;
    if (!startPoint->calcIsAssigned() || !endPoint->calcIsAssigned() || startPoint->staffId != staffId) {
        return;
    }
    if (pedal.isUnaCorda()) {
        // MusicXML represents visible una-corda notation with words and brackets rather than a
        // pedal direction. mx::api::SoundData does not yet expose its soft-pedal playback
        // attribute, so preserve the source appearance without misrepresenting its semantics.
        appendGeneralLine(context, staff, staffId, staffIndex, shape, pedal.line);
        return;
    }

    const auto placement = shape->calcVerticalPlacementForBeatAttached();
    auto startDirection = createSmartShapeDirection(context, startPoint, staffId, staffIndex, placement);
    auto* stopStaff = staffDataForEndpoint(context, endPoint);
    if (!stopStaff) {
        return;
    }
    auto stopDirection = createSmartShapeDirection(context, endPoint, endPoint->calcStaff(), staffIndex, placement);

    if (!pedal.line.lineVisible) {
        if (pedal.isSostPedal()) {
            // The MusicXML sostenuto pedal event is inherently line-based. Preserve a source
            // marking without a line as formatted text rather than dropping it.
            appendGeneralLine(context, staff, staffId, staffIndex, shape, pedal.line);
            return;
        }
        // mx::api's pedal marks are the way to request sign="yes" with line="no".
        /// @todo Number each Ped. and * pair with smartShapeSpannerNumber(shape) once
        /// mx::api::PedalMarkData::number is a resolved SpannerNumber, as PedalLineData::number is.
        auto pedalMark = mx::api::MarkData{enumConvert<mx::api::Placement>(placement), mx::api::MarkType::pedal};
        if (pedal.startText && pedal.startText->shortForm) {
            mx::api::PedalMarkData payload;
            payload.abbreviated = mx::api::Bool::yes;
            pedalMark.choice = mx::api::MarkDataChoice(payload);
        }
        startDirection.directionTypes.emplace_back(std::move(pedalMark));
        stopDirection.directionTypes.emplace_back(mx::api::MarkData{enumConvert<mx::api::Placement>(placement), mx::api::MarkType::damp});
    } else {
        auto start = mx::api::PedalLineData{};
        auto stop = mx::api::PedalLineData{};
        const auto pedalNumber = smartShapeSpannerNumber(shape);
        start.tickTimePosition = startDirection.tickTimePosition;
        stop.tickTimePosition = stopDirection.tickTimePosition;
        start.number = pedalNumber;
        stop.number = pedalNumber;
        start.positionData.placement = enumConvert<mx::api::Placement>(placement);
        stop.positionData.placement = enumConvert<mx::api::Placement>(placement);
        start.kind = isPedalChange(pedal.startText, pedal.startCap)
                         ? mx::api::PedalLineKind::change
                         : (pedal.isSostPedal() ? mx::api::PedalLineKind::sostenuto : mx::api::PedalLineKind::start);
        stop.kind = isPedalChange(pedal.endText, pedal.endCap) ? mx::api::PedalLineKind::change : mx::api::PedalLineKind::stop;
        // A line whose text names its pedal action draws the Ped. or * sign as well as the line.
        // Pedal caps are hooks on the line itself, so a line marked only by its caps is a plain
        // pedal bracket.
        if (start.kind != mx::api::PedalLineKind::change && isPedalDownSign(pedal.startText)) {
            start.sign = mx::api::Bool::yes;
            if (pedal.startText->shortForm) {
                start.abbreviated = mx::api::Bool::yes;
            }
        }
        if (stop.kind == mx::api::PedalLineKind::stop && isPedalUpSign(pedal.endText)) {
            stop.sign = mx::api::Bool::yes;
        }
        startDirection.directionTypes.emplace_back(std::move(start));
        stopDirection.directionTypes.emplace_back(std::move(stop));
    }

    staff.directions.emplace_back(std::move(startDirection));
    stopStaff->directions.emplace_back(std::move(stopDirection));
}

mx::api::LineHook lineHookFromCap(const classify::smartshape::LineCap& cap)
{
    using CapType = classify::smartshape::LineCap::Type;
    switch (cap.type) {
    case CapType::Hook:
        if (cap.hookLength == 0) {
            return mx::api::LineHook::none;
        }
        return cap.hookLength > 0 ? mx::api::LineHook::up : mx::api::LineHook::down;
    case CapType::ArrowheadPreset:
    case CapType::ArrowheadCustom:
        // Arrowhead geometry is unrepresentable in MusicXML; line-end="arrow" is the
        // closest expressible form.
        return mx::api::LineHook::arrow;
    case CapType::None: break;
    }
    return mx::api::LineHook::none;
}

mx::api::LineType lineTypeFromGeneralLine(const classify::smartshape::GeneralLine& line)
{
    using LineStyle = others::SmartShapeCustomLine::LineStyle;
    switch (line.lineStyle) {
    case LineStyle::Solid: return mx::api::LineType::solid;
    case LineStyle::Dashed: return mx::api::LineType::dashed;
    case LineStyle::Char: return mx::api::LineType::wavy;
    }
    return mx::api::LineType::unspecified;
}

void applyGeneralLineDashes(const MusicXmlMusxMapping& context, const classify::smartshape::GeneralLine& line, mx::api::LineData& lineData)
{
    if (line.lineStyle != others::SmartShapeCustomLine::LineStyle::Dashed) {
        return;
    }
    if (line.dashOn != 0) {
        lineData.isDashLengthSpecified = true;
        lineData.dashLength = context.musicXmlTenthsFromEfix(line.dashOn);
    }
    if (line.dashOff != 0) {
        lineData.isSpaceLengthSpecified = true;
        lineData.spaceLength = context.musicXmlTenthsFromEfix(line.dashOff);
    }
}

void appendGeneralLine(MusicXmlMusxMapping& context, mx::api::StaffData& staff, StaffCmper staffId, size_t staffIndex,
    const MusxInstance<others::SmartShape>& shape, const classify::smartshape::GeneralLine& line)
{
    const auto startPoint = shape->startTermSeg->endPoint;
    const auto endPoint = shape->endTermSeg->endPoint;
    if (!startPoint->calcIsAssigned() || !endPoint->calcIsAssigned() || startPoint->staffId != staffId) {
        return;
    }
    auto* stopStaff = staffDataForEndpoint(context, endPoint);
    if (!stopStaff) {
        return;
    }

    if (line.continuationText) {
        context.logMessage(LogMsg() << "Omitting continuation text of custom line smart shape " << shape->getCmper()
                                    << ": MusicXML has no continuation-text concept.",
            MessageSeverity::Verbose);
    }
    if (line.centerFullText || line.centerAbbrText) {
        context.logMessage(LogMsg() << "Omitting center text of custom line smart shape " << shape->getCmper()
                                    << ": MusicXML has no equivalent outside of glissando text.",
            MessageSeverity::Verbose);
    }

    const auto placement = shape->calcVerticalPlacementForBeatAttached();
    auto startDirection = createSmartShapeDirection(context, startPoint, staffId, staffIndex, placement);
    auto stopDirection = createSmartShapeDirection(context, endPoint, endPoint->calcStaff(), staffIndex, placement);
    auto startWords = musicXmlWordsFromEnigmaText(context, line.startText);
    auto stopWords = musicXmlWordsFromEnigmaText(context, line.endText);
    const bool startHasWords = !startWords.empty();
    appendMusicXmlWordsRun(startDirection, std::move(startWords));

    if (line.lineVisible) {
        const bool hasCaps =
            line.startCap.type != classify::smartshape::LineCap::Type::None || line.endCap.type != classify::smartshape::LineCap::Type::None;
        auto start = mx::api::SpannerStart{};
        auto stop = mx::api::SpannerStop{};
        start.tickTimePosition = startDirection.tickTimePosition;
        stop.tickTimePosition = stopDirection.tickTimePosition;
        start.number = smartShapeSpannerNumber(shape);
        stop.number = smartShapeSpannerNumber(shape);
        applyGeneralLineDashes(context, line, start.lineData);
        applyGeneralLineDashes(context, line, stop.lineData);
        if (!hasCaps && startHasWords) {
            // The MusicXML idiom for a hookless text line is words followed by dashes.
            startDirection.directionTypes.emplace_back(mx::api::DirectionChoice::dashesStart(std::move(start)));
            stopDirection.directionTypes.emplace_back(mx::api::DirectionChoice::dashesStop(std::move(stop)));
        } else {
            start.lineData.lineType = lineTypeFromGeneralLine(line);
            stop.lineData.lineType = start.lineData.lineType;
            start.lineData.lineHook = lineHookFromCap(line.startCap);
            stop.lineData.lineHook = lineHookFromCap(line.endCap);
            if (start.lineData.lineHook == mx::api::LineHook::up || start.lineData.lineHook == mx::api::LineHook::down) {
                start.lineData.isStopLengthSpecified = true;
                start.lineData.endLength = context.musicXmlTenthsFromEfix(std::abs(line.startCap.hookLength));
            }
            if (stop.lineData.lineHook == mx::api::LineHook::up || stop.lineData.lineHook == mx::api::LineHook::down) {
                stop.lineData.isStopLengthSpecified = true;
                stop.lineData.endLength = context.musicXmlTenthsFromEfix(std::abs(line.endCap.hookLength));
            }
            startDirection.directionTypes.emplace_back(mx::api::DirectionChoice::bracketStart(std::move(start)));
            stopDirection.directionTypes.emplace_back(mx::api::DirectionChoice::bracketStop(std::move(stop)));
        }
    }
    // End text follows the terminating line component, parallel to start text preceding
    // the starting component.
    appendMusicXmlWordsRun(stopDirection, std::move(stopWords));

    const bool startHasContent = !startDirection.directionTypes.empty();
    const bool stopHasContent = !stopDirection.directionTypes.empty();
    if (!startHasContent && !stopHasContent) {
        context.logMessage(LogMsg() << "Omitting custom line smart shape " << shape->getCmper() << " with no expressible MusicXML content.",
            MessageSeverity::Verbose);
        return;
    }
    if (startHasContent) {
        staff.directions.emplace_back(std::move(startDirection));
    }
    if (stopHasContent) {
        stopStaff->directions.emplace_back(std::move(stopDirection));
    }
}

// `<glissando>` and `<slide>` are notated identically and differ only in the pitch motion they
// imply: a glissando sounds the discrete pitches in between, a slide is a continuous portamento.
// That is a statement of intent, and the tool the user reached for is where the intent lives. The
// line's appearance travels separately in `line-type`, so nothing is lost by not consulting it
// here, and consulting it would only restate what `line-type` already says. This is also what
// Finale's own export does.
//
// Only the two dedicated tools produce a Glissando classification, because Finale attaches a line
// to noteheads only for those and for bends, so there is no third case to fall back on.
mx::api::GlissandoType glissandoTypeForShape(const MusxInstance<others::SmartShape>& shape)
{
    switch (shape->shapeType) {
    case others::SmartShape::ShapeType::Glissando: return mx::api::GlissandoType::glissando;
    case others::SmartShape::ShapeType::TabSlide: return mx::api::GlissandoType::slide;
    default: break;
    }
    ASSERT_IF (true) {
        throw std::logic_error("Glissando classification from unexpected smart shape type.");
    }
    return mx::api::GlissandoType::glissando;
}

// The printed label alongside the line. Center text is where Finale keeps a "gliss." label, and
// these elements are the one place MusicXML has for it; the start and end texts stand in when
// there is no center text. The element carries a single unformatted string, so a label's own font
// and styling cannot survive.
std::string glissandoText(MusicXmlMusxMapping& context, const classify::smartshape::GeneralLine& line)
{
    const auto& source = line.centerFullText   ? line.centerFullText
                         : line.centerAbbrText ? line.centerAbbrText
                         : line.startText      ? line.startText
                                               : line.endText;
    if (!source) {
        return {};
    }

    std::string result;
    auto options = MusicXmlFormattedTextOptions{};
    options.symbolPolicy = utils::SmuflSymbolPolicy::PreserveText;
    options.onChunk = [&result](const mx::api::FontData&, const std::string& text) { result += text; };
    parseMusicXmlFormattedText(context, source, options);
    return result;
}

void appendGlissando(MusicXmlMusxMapping& context, const MusxInstance<others::SmartShape>& shape, const classify::smartshape::Glissando& glissando)
{
    const auto startLocation = findEntryNoteLocation(context, glissando.startNote.getEntryInfo(), glissando.startNote->getNoteId());
    const auto endLocation = findEntryNoteLocation(context, glissando.endNote.getEntryInfo(), glissando.endNote->getNoteId());
    auto* startNote = startLocation ? noteDataAt(context, *startLocation) : nullptr;
    auto* endNote = endLocation ? noteDataAt(context, *endLocation) : nullptr;
    if (!startNote || !endNote) {
        // These markings are note-attached by nature, so unlike a curve there is no anchor rest
        // that could stand in for a missing endpoint note.
        context.logMessage(
            LogMsg() << "Omitting glissando smart shape " << shape->getCmper() << " because an endpoint note is not in the exported music.",
            MessageSeverity::Verbose);
        return;
    }

    const auto glissandoType = glissandoTypeForShape(shape);
    const auto lineType = lineTypeFromGeneralLine(glissando.line);

    auto start = mx::api::GlissandoStart{glissandoType};
    start.number = smartShapeSpannerNumber(shape);
    start.text = glissandoText(context, glissando.line);
    start.lineData.lineType = lineType;
    applyGeneralLineDashes(context, glissando.line, start.lineData);
    startNote->noteAttachmentData.glissandoStarts.emplace_back(std::move(start));

    auto stop = mx::api::GlissandoStop{glissandoType};
    stop.number = smartShapeSpannerNumber(shape);
    stop.lineData.lineType = lineType;
    applyGeneralLineDashes(context, glissando.line, stop.lineData);
    endNote->noteAttachmentData.glissandoStops.emplace_back(std::move(stop));
}

// Whether a SMuFL glyph name is expressible as a MusicXML wavy-line `smufl` attribute, whose
// vocabulary is the multi-segment `wiggle*` lines plus the guitar vibrato strokes. A name outside
// it must be omitted: mx repairs an unparseable value to a placeholder rather than rejecting it,
// so passing one through would silently substitute the wrong glyph.
bool isMusicXmlWavyLineGlyph(std::string_view glyphName)
{
    return glyphName.starts_with("wiggle") || (glyphName.starts_with("guitar") && glyphName.ends_with("VibratoStroke"));
}

// True when the shape covers music rather than sitting at a single point. A trill drawn without a
// drag is just the tr symbol and has no extension line to write. A position is measured within its
// own measure, so the measures have to be compared first.
bool shapeSpansMusic(const MusxInstance<others::SmartShape>& shape)
{
    const auto& startPoint = shape->startTermSeg->endPoint;
    const auto& endPoint = shape->endTermSeg->endPoint;
    if (startPoint->calcMeasure() != endPoint->calcMeasure()) {
        return endPoint->calcMeasure() > startPoint->calcMeasure();
    }
    return core::calcMeasurePosition(*endPoint) > core::calcMeasurePosition(*startPoint);
}

// Finds the note sounding at an endpoint's tick, meaning the one whose duration spans it rather
// than one that happens to begin there.
//
// An ornament belongs to a note. A curve endpoint can hang in empty space and needs an anchor of
// its own, but a trill that begins halfway through a whole note is still that whole note's trill,
// and MusicXML has no way to say otherwise. Finale's own export attaches these the same way.
std::optional<MusicXmlNoteLocation> findSoundingNoteLocation(MusicXmlMusxMapping& context, const std::shared_ptr<smartshape::EndPoint>& endpoint)
{
    const auto staffLocation = staffLocationForEndpoint(context, endpoint);
    if (!staffLocation) {
        return std::nullopt;
    }
    const auto& staff = context.currentPart->measures[staffLocation->measureIndex].staves[staffLocation->staffIndex];
    const auto tick = calcEndpointTick(context, endpoint);

    for (const auto& [voiceIndex, voice] : staff.voices) {
        for (size_t noteIndex = 0; noteIndex < voice.notes.size(); ++noteIndex) {
            const auto& note = voice.notes[noteIndex];
            if (note.isRest || note.isChord || note.printData.printObject == mx::api::Bool::no) {
                continue;
            }
            const auto noteEnd = note.tickTimePosition + (std::max)(0, note.durationData.durationTimeTicks);
            if (note.tickTimePosition <= tick && tick < noteEnd) {
                return MusicXmlNoteLocation{
                    .measureIndex = staffLocation->measureIndex,
                    .staffIndex = staffLocation->staffIndex,
                    .userVoiceNumber = int(voiceIndex) + 1,
                    .noteIndex = noteIndex,
                };
            }
        }
    }
    return std::nullopt;
}

// Trill extensions and vibrato lines are both `<ornaments><wavy-line>` pairs.
void appendWavyLine(MusicXmlMusxMapping& context, const MusxInstance<others::SmartShape>& shape, const std::optional<std::string>& glyphName)
{
    // An endpoint that coincides with no entry still belongs to whatever is sounding under it, so
    // unlike a curve this looks for a spanning note before resorting to an anchor rest. The same
    // goes for an endpoint whose entry is hidden: plugins realize a trill as hidden playback
    // entries in another layer and attach the line to them, but an ornament on a note nobody sees
    // is an ornament on nothing, and a reader that draws the line from the visible notes can
    // trip over it (OpenSheetMusicDisplay does).
    const auto resolveEnd = [&context](const std::shared_ptr<smartshape::EndPoint>& endpoint, const EntryInfoPtr& entry, NoteNumber noteId) {
        if (auto location = findEntryNoteLocation(context, entry, noteId)) {
            const auto* note = noteDataAt(context, *location);
            if (note && note->printData.printObject != mx::api::Bool::no) {
                return location;
            }
        }
        if (auto location = findSoundingNoteLocation(context, endpoint)) {
            return location;
        }
        return createFloatingSpanAnchor(context, endpoint);
    };

    MusicXmlSpanEndpoints endpoints;
    endpoints.start.location = resolveEnd(shape->startTermSeg->endPoint, shape->startTermSeg->endPoint->calcAssociatedEntry(), shape->startNoteId);
    endpoints.end.location = resolveEnd(shape->endTermSeg->endPoint, shape->endTermSeg->endPoint->calcAssociatedEntry(), shape->endNoteId);
    auto* startNote = endpoints.start.location ? noteDataAt(context, *endpoints.start.location) : nullptr;
    auto* endNote = endpoints.end.location ? noteDataAt(context, *endpoints.end.location) : nullptr;
    if (!startNote || !endNote) {
        context.logMessage(
            LogMsg() << "Omitting wavy line of smart shape " << shape->getCmper() << " because an endpoint could not be attached or anchored.",
            MessageSeverity::Verbose);
        return;
    }

    const auto placement = enumConvert<mx::api::Placement>(shape->calcVerticalPlacementForBeatAttached());
    auto start = mx::api::WavyLineStart{};
    start.number = smartShapeSpannerNumber(shape);
    start.positionData.placement = placement;
    if (glyphName && isMusicXmlWavyLineGlyph(*glyphName)) {
        start.smufl = *glyphName;
    }
    startNote->noteAttachmentData.wavyLineStarts.emplace_back(std::move(start));

    auto stop = mx::api::WavyLineStop{};
    stop.number = smartShapeSpannerNumber(shape);
    stop.positionData.placement = placement;
    endNote->noteAttachmentData.wavyLineStops.emplace_back(std::move(stop));
}

void appendTrillLine(MusicXmlMusxMapping& context, const MusxInstance<others::SmartShape>& shape, const classify::smartshape::TrillLine& trillLine)
{
    if (trillLine.includesTrSymbol) {
        const auto startEntry = shape->startTermSeg->endPoint->calcAssociatedEntry();
        const auto location = findEntryNoteLocation(context, startEntry, shape->startNoteId);
        auto* note = location ? noteDataAt(context, *location) : nullptr;
        if (note) {
            auto mark = musicXmlMark(mx::api::MarkType::trillMark, shape->calcVerticalPlacementForBeatAttached());
            mark.tickTimePosition = note->tickTimePosition;
            note->noteAttachmentData.marks.emplace_back(std::move(mark));
        } else {
            // The extension can still be anchored, so lose only the symbol.
            context.logMessage(
                LogMsg() << "Omitting trill symbol of smart shape " << shape->getCmper() << " because no note is associated with its start point.",
                MessageSeverity::Verbose);
        }
    }
    if (shapeSpansMusic(shape)) {
        appendWavyLine(context, shape, trillLine.line ? trillLine.line->lineCharGlyphName : std::nullopt);
    } else if (!trillLine.includesTrSymbol) {
        // No symbol and no extent leaves nothing to write.
        context.logMessage(
            LogMsg() << "Omitting trill extension smart shape " << shape->getCmper() << " because it spans no music.", MessageSeverity::Verbose);
    }
}

void processSmartShapesForStaff(
    MusicXmlMusxMapping& context, mx::api::StaffData& staff, const MusxInstance<others::Measure>& musxMeasure, StaffCmper staffId, size_t staffIndex)
{
    if (!musxMeasure->hasSmartShape) {
        return;
    }

    const auto assigns =
        context.document->getOthers()->getArray<others::SmartShapeMeasureAssign>(musxMeasure->getRequestedPartId(), musxMeasure->getCmper());
    for (const auto& assign : assigns) {
        ASSERT_IF (!assign) {
            continue;
        }
        if (assign->centerShapeNum != 0) {
            continue;
        }
        const auto shape = context.document->getOthers()->get<others::SmartShape>(musxMeasure->getRequestedPartId(), assign->shapeNum);
        ASSERT_IF (!shape) {
            continue;
        }
        // The recorded staff and measure, not calcStaff/calcMeasure: this is the measure whose
        // assignment names the shape, and Finale keeps the assignment where the endpoint was recorded.
        if (shape->startTermSeg->endPoint->staffId != staffId || shape->startTermSeg->endPoint->measId != musxMeasure->getCmper()) {
            continue;
        }

        const auto classification = classify::classifySmartShape(shape);
        if (shape->hidden && !std::holds_alternative<classify::smartshape::Ottava>(classification.value)) {
            // Hidden ottavas can be semantic carriers for visible custom lines and
            // must be processed; all other hidden shapes are skipped.
            continue;
        }
        if (processSlur(context, shape, classification)) {
            continue;
        }

        std::visit(
            [&](const auto& value) {
                using Value = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Value, classify::smartshape::Crescendo>) {
                    appendHairpin(context, staff, staffId, staffIndex, shape, mx::api::WedgeType::crescendo);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::Decrescendo>) {
                    appendHairpin(context, staff, staffId, staffIndex, shape, mx::api::WedgeType::diminuendo);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::Ottava>) {
                    appendOttava(context, staff, staffId, staffIndex, shape, value);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::KeyboardPedal>) {
                    appendKeyboardPedal(context, staff, staffId, staffIndex, shape, value);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::TrillLine>) {
                    appendTrillLine(context, shape, value);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::VibratoLine>) {
                    appendWavyLine(context, shape, value.line.lineCharGlyphName);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::Glissando>) {
                    appendGlissando(context, shape, value);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::GeneralLine>) {
                    appendGeneralLine(context, staff, staffId, staffIndex, shape, value);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::ArpeggiatedTie>) {
                    processArpeggiatedTie(context, value);
                } else if constexpr (std::is_same_v<Value, classify::PseudoTie>) {
                    deferPseudoTies(context, shape->startTermSeg->endPoint->calcAssociatedEntry(), value.type);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::NonArpeggio>) {
                    appendArpeggioCandidate(context, value.candidate);
                } else if constexpr (std::is_same_v<Value, classify::smartshape::Suppress>) {
                    // Belongs to another feature, which exports it.
                } else if constexpr (std::is_same_v<Value, std::monostate>) {
                    // A silent omission is indistinguishable from a shape Denigma never saw.
                    context.logMessage(LogMsg() << "Omitting " << (shape->calcIsValid() ? "unclassified" : "invalid") << " smart shape "
                                                << shape->getCmper() << " of type " << int(classification.shapeType) << ".",
                        MessageSeverity::Verbose);
                }
            },
            classification.value);
    }
}

} // namespace

void processSmartShapes(MusicXmlMusxMapping& context, const MusxInstanceList<others::Measure>& musxMeasures, const std::vector<StaffCmper>& staves)
{
    if (!context.currentPart) {
        return;
    }

    for (size_t measureIndex = 0; measureIndex < musxMeasures.size(); ++measureIndex) {
        auto& measure = context.currentPart->measures[measureIndex];
        for (size_t staffIndex = 0; staffIndex < staves.size(); ++staffIndex) {
            auto& staff = measure.staves[staffIndex];
            processSmartShapesForStaff(context, staff, musxMeasures[measureIndex], staves[staffIndex], staffIndex);
        }
    }
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
