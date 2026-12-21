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
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "mnx.h"
#include "mnx_chords.h"
#include "mnx_expressions.h"
#include "mnx_gaps.h"
#include "mnx_smartshapes.h"
#include "mnx_text_blocks.h"

#include "core/element_ids.h"
#include "denigma/classify/clefs.h"
#include "denigma/classify/dynamics.h"
#include "denigma/classify/staff_states.h"
#include "utils/stringutils.h"

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

static void createBeams(const MnxMusxMappingPtr& context, mnxdom::part::Measure mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    const auto& musxDocument = musxMeasure->getDocument();
    const auto mnxMeasures = mnxMeasure.parent<mnxdom::Array<mnxdom::part::Measure>>();
    const auto partId = musxMeasure->getRequestedPartId();
    if (context->current.staffMeasureContext) {
        if (context->current.cuePlan.isDetectedCueOnly) {
            return; // skip cues until MNX spec includes them
        }
        auto processEntry = [&](const EntryInfoPtr& entryInfo) -> bool {
            auto processBeam = [&](mnxdom::Array<mnxdom::part::Beam>&& mnxBeams, unsigned beamNumber, const EntryInfoPtr& firstInBeam,
                                   auto&& self) -> void {
                assert(firstInBeam.calcLowestBeamStart(/*considerBeamOverBarlines*/ true) <= beamNumber);
                auto beam = mnxBeams.append();
                for (auto next = firstInBeam; next; next = next.getNextInBeamGroupAcrossBars(EntryInfoPtr::BeamIterationMode::Interpreted)) {
                    const auto entry = next->getEntry();
                    const EntryNumber entryNumber = entry->getEntryNumber();
                    context->beamedEntries.emplace(entryNumber);
                    if (isInOmittedZeroLengthTuplet(next) || (entry->isNote && entry->notes.empty())) {
                        continue; // the entry has no event to beam (a zero-note entry is exported as a spacer)
                    }
                    beam.events().push_back(core::calcEventId(next));
                    if (unsigned lowestBeamStart = next.calcLowestBeamStart(/*considerBeamOverBarlines*/ true)) {
                        unsigned nextBeamNumber = beamNumber + 1;
                        unsigned lowestBeamStub = next.calcLowestBeamStub();
                        if (lowestBeamStub && lowestBeamStub <= nextBeamNumber && next.calcNumberOfBeams() >= nextBeamNumber) {
                            auto hookBeam = beam.ensure_beams().append();
                            hookBeam.events().push_back(core::calcEventId(next));
                            if (entry->stemDetail) {
                                if (auto manual = musxDocument->getDetails()->get<details::BeamStubDirection>(partId, entryNumber)) {
                                    mnxdom::BeamHookDirection hookDir =
                                        manual->isLeft() ? mnxdom::BeamHookDirection::Left : mnxdom::BeamHookDirection::Right;
                                    hookBeam.set_or_clear_direction(hookDir);
                                }
                            }
                        } else if (lowestBeamStart <= nextBeamNumber && next.calcNumberOfBeams() >= nextBeamNumber) {
                            self(beam.ensure_beams(), nextBeamNumber, next, self);
                        }
                    }
                    if (unsigned lowestBeamEnd = next.calcLowestBeamEndAcrossBarlines()) {
                        if (lowestBeamEnd <= beamNumber) {
                            break;
                        }
                    }
                }
            };
            if (context->beamedEntries.contains(entryInfo->getEntry()->getEntryNumber())) {
                return true; // skip any entry that is already in a primary beam.
            }
            if (entryInfo.calcIsBeamStart(EntryInfoPtr::BeamIterationMode::Interpreted)) {
                const auto tupletIndices = entryInfo.findTupletInfo();
                for (size_t x : tupletIndices) {
                    const auto& tuplet = entryInfo.getFrame()->tupletInfo[x];
                    if (tuplet.includesEntry(entryInfo)) {
                        if (tuplet.calcIsTremolo()) {
                            /// @todo this may need to be more sophisticated in the future, but Finale can't really put a tremolo inside a beam.
                            return true; // skip any beam that is also a tremolo.
                        }
                    }
                }
                if (auto sourceEntry = entryInfo.findHiddenSourceForBeamOverBarline()) {
                    const auto sourceMeasureId = static_cast<size_t>(sourceEntry.getMeasure());
                    ASSERT_IF (sourceMeasureId >= mnxMeasures.size() || sourceMeasureId == 0) {
                        throw std::logic_error("Source entry's measure " + std::to_string(sourceMeasureId) + " is not a valid measure.");
                    }
                    mnxMeasure = mnxMeasures.at(sourceMeasureId - 1);
                } else {
                    mnxMeasure = mnxMeasures.at(entryInfo.getMeasure() - 1);
                }
                processBeam(mnxMeasure.ensure_beams(), 1, entryInfo, processBeam);
            }
            return true;
        };
        for (const auto& [layer, _] : context->current.layerVoices) {
            if (context->current.cuePlan.isCueLayer(layer)) {
                continue;
            }
            // The entries these beams belong to are not exported, so neither are the beams.
            if (context->current.layersHiddenByAltNotation.contains(layer)) {
                continue;
            }
            if (auto entryFrame = context->current.staffMeasureContext->createEntryFrame(layer)) {
                entryFrame->iterateEntries(processEntry);
            }
        }
    }
}

/// @brief Writes the clef at @p location in Finale measure @p measure.
/// @return The clef index, also for a clef that is not written and is reported as a gap instead, so that a restatement
/// of it is neither retried nor reported again. std::nullopt only when @p musxStaff is missing.
static std::optional<ClefIndex> createClef(const MnxMusxMappingPtr& context, mnxdom::part::Measure& mnxMeasure, std::optional<int> mnxStaffNumber,
    ClefIndex clefIndex, MeasCmper measure, musx::util::Fraction location, const MusxInstance<others::Staff>& musxStaff, bool hide)
{
    ASSERT_IF (!musxStaff) {
        context->logMessage(LogMsg() << "invalid or unmapped staff passed to createClef", MessageSeverity::Warning);
        return std::nullopt;
    }
    const auto& musxClef = context->finaleOptions.clefOptions->getClefDef(clefIndex);
    const auto clef = classify::classifyClef(musxClef, musxStaff);
    std::optional<mnxdom::ClefSign> clefSign;
    int octave = clef.octave;
    int staffPosition = mnxStaffPosition(musxStaff, musxClef->staffPosition);
    if (clef && std::abs(clef.octave) <= 3) {
        switch (clef.type) {
        case music_theory::ClefType::G: clefSign = mnxdom::ClefSign::GClef; break;
        case music_theory::ClefType::C: clefSign = mnxdom::ClefSign::CClef; break;
        case music_theory::ClefType::F: clefSign = mnxdom::ClefSign::FClef; break;
        case music_theory::ClefType::Percussion1: clefSign = mnxdom::ClefSign::PercussionClef; break;
        case music_theory::ClefType::Percussion2: clefSign = mnxdom::ClefSign::PercussionClef; break;
        default: break;
        }
    }
    if (clef.isBlank) {
        // A blank clef draws nothing, so it becomes a hidden clef. On a pitched staff whose blank clef
        // does not read as a letter clef, a treble clef stands in, as it does in Finale's own blank clefs.
        hide = true;
        constexpr int trebleClefStaffPosition = -2; // the second line of a five-line staff, relative to its middle line
        if (musxStaff->notationStyle == others::Staff::NotationStyle::Percussion) {
            clefSign = mnxdom::ClefSign::PercussionClef;
        } else if (clefSign == mnxdom::ClefSign::PercussionClef || !clefSign) {
            if (musxStaff->notationStyle != others::Staff::NotationStyle::Tablature) {
                clefSign = mnxdom::ClefSign::GClef;
                octave = 0;
                staffPosition = trebleClefStaffPosition;
            }
        }
    }
    if (clefSign) {
        auto mnxClef = mnxMeasure.ensure_clefs().append(clefSign.value(), staffPosition, mnxdom::OttavaAmountOrZero(octave));
        if (location) {
            const auto musxMeasure = musxStaff->getDocument()->getOthers()->get<others::Measure>(musxStaff->getRequestedPartId(), measure);
            mnxClef.ensure_position(mnxFractionFromStaffPosition(musxMeasure, musxStaff->getCmper(), location));
        }
        // MNX defines showOctave only for a transposing clef, so it is left out of any other.
        if (octave != 0) {
            mnxClef.clef().set_or_clear_showOctave(clef.showOctave);
        }
        if (mnxStaffNumber) {
            mnxClef.set_staff(mnxStaffNumber.value());
        }
        // MNX asks for the glyph to be used sparingly, so an ordinary glyph, which the sign, octave and showOctave
        // already express, is left out. A percussion glyph is never ordinary: MNX's sign does not say which of the
        // SMuFL percussion clefs to draw. A hidden clef draws nothing, so its glyph would have no effect.
        if (!hide && clef.glyphName && !clef.glyphIsOrdinary) {
            mnxClef.clef().set_glyph(*clef.glyphName);
        }
        mnxClef.clef().set_or_clear_hide(hide);
        return clefIndex;
    }
    // MNX has no sign for this clef, such as a tablature clef, or it was not recognized. One Finale draws is a gap.
    if (!hide) {
        if (auto* gaps = gapCollectorFor(context)) {
            const auto position = location ? std::optional<Fraction>(location) : std::nullopt;
            if (auto anchor = partMeasureAnchor(context, musxStaff->getCmper(), measure, position)) {
                gaps->add(std::move(*anchor), clef);
            }
        }
    }
    if (!clef) {
        context->logMessage(LogMsg() << "Clef char " << int(musxClef->clefChar) << " has no clef info. " << " (glyph name is "
                                     << clef.glyphName.value_or("") << ")"
                                     << " Clef change was skipped.",
            MessageSeverity::Verbose);
    }
    return clefIndex;
}

static void createClefs(const MnxMusxMappingPtr& context, const mnxdom::Part& mnxPart, mnxdom::part::Measure& mnxMeasure,
    std::optional<int> mnxStaffNumber, const MusxInstance<others::Measure>& musxMeasure, std::optional<ClefIndex>& prevClefIndex)
{
    const auto& musxDocument = musxMeasure->getDocument();
    const StaffCmper staffCmper = context->current.staff;

    // MNX models a clef as a positioned, drawn clef rather than as a clef change, and its schema
    // places no uniqueness requirement on a measure's clefs. Restating the prevailing clef is
    // therefore valid MNX, and it is the only way to carry Finale's forced (ShowClefMode::Always)
    // clef display: MNX has no counterpart to MusicXML's clef@additional, so a consumer that
    // dedupes against the prevailing clef will still drop the restatement.
    //
    // A clef Finale does not draw (ShowClefMode::Never, or a staff that hides clefs) is still exported,
    // because it determines the staff positions of the following notes. It is marked hidden instead.
    auto addClef = [&](const others::Staff::ClefChange& clefChange) {
        const auto clefIndex = clefChange.clefIndex;
        const auto location = clefChange.position;
        if (clefIndex == prevClefIndex && clefChange.showClefMode != ShowClefMode::Always) {
            return;
        }
        auto musxStaff = musx::dom::others::StaffComposite::createCurrent(
            musxDocument, musxMeasure->getRequestedPartId(), staffCmper, musxMeasure->getCmper(), location.calcEduDuration());
        if (!musxStaff) {
            context->logMessage(
                LogMsg() << mnxPartDisplayName(context, mnxPart) << " has no staff information for staff " << staffCmper, MessageSeverity::Warning);
            return;
        }
        const bool hide =
            clefChange.showClefMode == ShowClefMode::Never || (clefChange.showClefMode == ShowClefMode::WhenNeeded && musxStaff->hideClefs);
        if (auto newClefIndex = createClef(context, mnxMeasure, mnxStaffNumber, clefIndex, musxMeasure->getCmper(), location, musxStaff, hide)) {
            prevClefIndex = newClefIndex;
        }
    };

    auto staff = others::StaffComposite::createCurrent(musxDocument, musxMeasure->getRequestedPartId(), staffCmper, musxMeasure->getCmper(), 0);
    if (!staff) {
        context->logMessage(
            LogMsg() << mnxPartDisplayName(context, mnxPart) << " has no staff information for staff " << staffCmper, MessageSeverity::Warning);
        return;
    }
    bool foundClef = false;
    staff->iterateClefsAtMeasure(musxMeasure->getCmper(),
        /*forWrittenPitch*/ true, [&](const others::Staff::ClefChange& clefChange) {
            foundClef = true;
            addClef(clefChange);
            return true;
        });
    // A measure with no frame on the staff has no clef to iterate. Where the staff starts drawing from this part again
    // there, after another instrument's part, the part's prevailing clef can differ from the staff's, so the clef in
    // effect is written unless it is already the part's prevailing clef.
    if (!foundClef && musxMeasure->getCmper() > 1 && !context->isCurrentPartAt(staffCmper, musxMeasure->getCmper() - 1)) {
        const auto clefIndex = staff->calcClefIndex(/*forWrittenPitch*/ true);
        if (clefIndex != prevClefIndex) {
            if (auto newClefIndex = createClef(context, mnxMeasure, mnxStaffNumber, clefIndex, musxMeasure->getCmper(), 0, staff, staff->hideClefs)) {
                prevClefIndex = newClefIndex;
            }
        }
    }
}

/// @brief Number of measures repeated by the alternate notation on a staff, or 0 for no repeat.
static int calcRepeatSpan(others::Staff::AlternateNotation altNotation)
{
    switch (altNotation) {
    case others::Staff::AlternateNotation::OneBarRepeat: return 1;
    case others::Staff::AlternateNotation::TwoBarRepeat: return 2;
    default: return 0;
    }
}

/// @brief Returns the measure repeat span that applies to an entire part at a measure, or 0 for none.
///
/// MNX gives a part measure a single measure repeat shared by every staff, so a repeat that applies
/// to only some of a part's staves cannot be expressed and is skipped.
static int calcPartRepeatSpan(const MnxMusxMappingPtr& context, mnxdom::Part& part, const MusxInstance<others::Measure>& musxMeasure)
{
    std::optional<int> partSpan;
    for (const StaffCmper staffCmper : context->currPartStaves) {
        // A measure repeat goes only to the part whose instrument the staff plays there.
        if (!context->isCurrentPartAt(staffCmper, musxMeasure->getCmper())) {
            return 0;
        }
        const auto musxStaff =
            others::StaffComposite::createCurrent(context->document, musxMeasure->getRequestedPartId(), staffCmper, musxMeasure->getCmper(), 0);
        const int staffSpan = musxStaff ? calcRepeatSpan(musxStaff->altNotation) : 0;
        if (partSpan && partSpan.value() != staffSpan) {
            context->logMessage(LogMsg() << mnxPartDisplayName(context, part) << " has a measure repeat in measure " << musxMeasure->getCmper()
                                         << " that does not apply to every staff of the part;"
                                            " MNX has no per-staff measure repeat, so it is not exported.",
                MessageSeverity::Verbose);
            return 0;
        }
        partSpan = staffSpan;
    }
    return partSpan.value_or(0);
}

/// @brief Exports Finale's one- and two-bar repeat alternate notation as MNX measure repeats.
///
/// A measure repeat occupies the `number` measures beginning with the one that declares it, and
/// repeats the `number` measures before that, so only the first measure of a group carries the
/// marking. Finale instead flags every measure the notation covers, and when a two-bar region spans
/// an odd number of measures its last group still occupies two measures, the second of which falls
/// outside the region and carries no flag. Pairing therefore advances from the first flagged measure
/// of a region rather than following the flags measure by measure.
///
/// Sequence content is left in place. The measure repeat object permits a marking and notation in
/// the same bar, and Finale's alternate notation likewise hides the content without removing it.
static void createMeasureRepeats(const MnxMusxMappingPtr& context, mnxdom::Part& part, mnxdom::Array<mnxdom::part::Measure>& mnxMeasures,
    const MusxInstanceList<others::Measure>& musxMeasures)
{
    // Measure repeats are a property of the part rather than of any one measure and staff, so the
    // current measure and staff no longer apply to messages logged from here.
    context->current.clear();
    const size_t measureCount = musxMeasures.size();
    for (size_t index = 0; index < measureCount;) {
        const int span = calcPartRepeatSpan(context, part, musxMeasures[index]);
        if (span <= 0) {
            index++;
            continue;
        }
        // Skip repeats that would reach back before the first measure or past the last one. Both are
        // semantic violations in MNX, and neither can be represented by a shorter repeat.
        const bool reachesBackTooFar = static_cast<size_t>(span) > index;
        const bool extendsPastEnd = index + static_cast<size_t>(span) > measureCount;
        if (reachesBackTooFar || extendsPastEnd) {
            context->logMessage(LogMsg() << mnxPartDisplayName(context, part) << " has a " << span << "-bar repeat in measure "
                                         << musxMeasures[index]->getCmper() << " that would "
                                         << (reachesBackTooFar ? "reach back before the first measure" : "extend past the last measure")
                                         << "; it is not exported.",
                MessageSeverity::Warning);
        } else {
            auto mnxRepeat = mnxMeasures.at(index).ensure_measureRepeat(span);
            // A counter belongs to the repeat, so only one found on the measure that declares the
            // repeat can be attached. Counters on the measures a group covers are reported below.
            if (const auto counter = context->measureRepeatCounts.extract(musxMeasures[index]->getCmper())) {
                auto mnxCounter = mnxRepeat.ensure_counter(counter.mapped().count);
                mnxCounter.set_or_clear_placement(counter.mapped().placement);
            }
        }
        // Finale flags every measure a repeat region covers, so a covered measure repeating the same
        // number of bars is the continuation of this group and needs no comment. A covered measure
        // asking for a different number of bars is a conflict, and MNX can only keep one of them,
        // because it allows only the first measure of a group to declare a repeat.
        for (size_t covered = index + 1; covered < index + static_cast<size_t>(span) && covered < measureCount; covered++) {
            const int coveredSpan = calcPartRepeatSpan(context, part, musxMeasures[covered]);
            if (coveredSpan > 0 && coveredSpan != span) {
                context->logMessage(LogMsg() << mnxPartDisplayName(context, part) << " has a " << coveredSpan << "-bar repeat in measure "
                                             << musxMeasures[covered]->getCmper() << " that falls inside the " << span
                                             << "-bar repeat beginning in measure " << musxMeasures[index]->getCmper()
                                             << "; only the repeat that begins the group is exported.",
                    MessageSeverity::Warning);
            }
        }
        index += static_cast<size_t>(span);
    }
    // Whatever is left counts a repeat that was not exported, or a measure that a repeat covers
    // rather than declares. MNX has nowhere to put either, and the count is no longer available to
    // the expression export that would otherwise have carried its text.
    for (const auto& [measureId, counter] : context->measureRepeatCounts) {
        context->logMessage(LogMsg() << mnxPartDisplayName(context, part) << " has measure repeat counter " << counter.count << " in measure "
                                     << measureId
                                     << ", which does not begin an exported measure repeat;"
                                        " the counter is not exported.",
            MessageSeverity::Warning);
    }
    context->measureRepeatCounts.clear();
}

/// @brief Exports, in one walk of each staff's state changes, the settings MNX carries for a staff: its staff configs
/// and the tuning of the part's tablature strings.
///
/// Each staff config is a complete description of the staff, so every exported setting is written even when only one
/// of them changed.
///
/// MNX gives a part one tuning at a time, so the string configs follow the first staff drawn as tablature. Another
/// tablature staff shares them if, wherever it is tablature, it is tuned as the string config in effect: this is
/// checked where its own tuning changes and where a new string config takes effect. Each tablature setting is also a
/// gap, because MNX has no way to say that a staff is drawn as tablature, nor to carry a capo, fret letters or the
/// spacing of frets.
///
/// When a gap report is requested, the same walk reports the other staff settings MNX cannot carry, and records for
/// the score's layouts the settings they report.
static void processStaffStateChanges(const MnxMusxMappingPtr& context, const mnxdom::Part& part, mnxdom::Array<mnxdom::part::Measure>& mnxMeasures)
{
    // The walk starts from what the MNX part already states: the staff-config default of a standard
    // five-line staff, the part's transposition, and no tablature.
    classify::StaffState baseline;
    baseline.numberOfLines = music_theory::STANDARD_NUMBER_OF_STAFFLINES;
    if (const auto partTransposition = part.transposition()) {
        const auto interval = partTransposition->interval();
        baseline.transposition = {
            interval.staffDistance(),
            music_theory::calcAlterationFrom12EdoHalfsteps(interval.staffDistance(), interval.halfSteps()),
            std::nullopt,
        };
    }
    // The tuning a reader works frets out from: each string as it sounds with the capo in place, since Finale
    // counts frets from the capo.
    const auto calcSoundingTuning = [](const std::optional<classify::staff_state::Tablature>& tablature) {
        std::vector<int> result;
        if (tablature && tablature->fretInstrument) {
            const int capoOffset = tablature->fretInstrument->calcPitchOffsetForFret(tablature->capoPosition);
            for (const auto& stringInfo : tablature->fretInstrument->strings) {
                result.push_back((stringInfo ? stringInfo->pitch : 0) + capoOffset);
            }
        }
        return result;
    };
    std::optional<StaffCmper> tuningStaff;
    // The tuning of each string config written, where it takes effect. The first tablature staff is walked before any
    // other staff that is ever tablature, so this is complete by the time another tablature staff is checked against it.
    std::map<MusicPoint, std::vector<int>> stringConfigTunings;
    for (size_t x = 0; x < context->currPartStaves.size(); x++) {
        const StaffCmper staffCmper = context->currPartStaves[x];
        const std::optional<int> staffNumber = (context->currPartStaves.size() > 1) ? std::optional<int>(int(x) + 1) : std::nullopt;
        bool sharesTuning = true;
        bool hasTablature = false;
        std::vector<int> writtenTuning;
        // Gaps about the staff itself, not this part's view of it, come from one part's walk only.
        auto* const staffGaps = isGapOwnerOfStaff(context, staffCmper, part.id_or("")) ? gapCollectorFor(context) : nullptr;

        // Notes on a staff other than the first tablature staff carry strings only if it is tuned as the string
        // config in effect wherever it is tablature.
        const auto checkSharedTuning = [&](const MusicPoint& point, const std::vector<int>& tuning) {
            if (!sharesTuning) {
                return;
            }
            const auto next = stringConfigTunings.upper_bound(point);
            if (next != stringConfigTunings.begin() && std::prev(next)->second == tuning) {
                return;
            }
            sharesTuning = false;
            context->logMessage(LogMsg() << "Tablature staff " << staffCmper << " is tuned differently from tablature staff " << *tuningStaff
                                         << " in measure " << point.measureId << ", and MNX allows " << mnxPartDisplayName(context, part)
                                         << " one tuning. Its notes are exported without strings or frets.",
                MessageSeverity::Warning);
        };

        const auto writeStaffConfig = [&](const classify::StaffStateChange& change) {
            auto mnxStaffConfig = mnxMeasures.at(static_cast<size_t>(change.point.measureId - 1)).ensure_staffConfigs().append();
            if (change.point.position) {
                const auto musxMeasure = context->document->getOthers()->get<others::Measure>(SCORE_PARTID, change.point.measureId);
                mnxStaffConfig.ensure_position(mnxFractionFromStaffPosition(musxMeasure, staffCmper, change.point.position));
            }
            if (staffNumber) {
                mnxStaffConfig.set_staff(staffNumber.value());
            }
            // A config is written only where the count changes, so a count of 5 here is a return to
            // five lines. Stating it says so explicitly, where an empty config would leave the change
            // to the schema default. See design-decisions.md.
            mnxStaffConfig.config().set_lines(static_cast<unsigned>((std::max)(0, change.current.numberOfLines)));
        };

        const auto processTablature = [&](const classify::StaffStateChange& change) {
            const auto& tablature = change.current.tablature;
            const auto tuning = calcSoundingTuning(tablature);
            if (tuning.empty()) {
                return;
            }
            if (auto* gaps = staffGaps) {
                const auto position = change.point.position ? std::optional<Fraction>(change.point.position) : std::nullopt;
                if (auto anchor = partMeasureAnchor(context, staffCmper, change.point.measureId, position)) {
                    gaps->add(std::move(*anchor), *tablature, classify::GapExtent::Partial);
                }
            }
            // A string config, which nothing can cancel, goes only to the part whose instrument the staff plays there.
            if (!context->isCurrentPartAt(staffCmper, change.point.measureId)) {
                return;
            }
            hasTablature = true;
            if (!tuningStaff) {
                tuningStaff = staffCmper;
            }
            if (*tuningStaff != staffCmper) {
                checkSharedTuning(change.point, tuning);
                return;
            }
            if (tuning == writtenTuning) {
                return;
            }
            const auto musxMeasure = context->document->getOthers()->get<others::Measure>(SCORE_PARTID, change.point.measureId);
            const bool preferFlats = musxMeasure && classify::calcKeyPrefersFlats(musxMeasure, staffCmper);
            auto stringConfig = mnxMeasures.at(static_cast<size_t>(change.point.measureId - 1)).ensure_stringConfigs().append();
            if (change.point.position) {
                stringConfig.ensure_position(mnxFractionFromStaffPosition(musxMeasure, staffCmper, change.point.position));
            }
            for (const auto& pitch : tablature->calcStringPitches(/*includeCapo*/ true, preferFlats)) {
                stringConfig.config().strings().append(
                    mnxdom::sequence::Pitch::make(enumConvert<mnxdom::NoteStep>(pitch.noteName), pitch.octave, pitch.alteration));
            }
            writtenTuning = tuning;
            stringConfigTunings[change.point] = tuning;
        };

        classify::iterateStaffStateChanges(context->document, SCORE_PARTID, staffCmper, baseline, [&](const classify::StaffStateChange& change) {
            // A staff config goes only to the part whose instrument the staff plays there.
            if (change.current.numberOfLines != change.previous.numberOfLines && context->isCurrentPartAt(staffCmper, change.point.measureId)) {
                writeStaffConfig(change);
            }
            if (change.current.tablature != change.previous.tablature) {
                processTablature(change);
            }
            if (auto* gaps = staffGaps) {
                auto lost = calcLostStaffStateMembers(change.previous, change.current, /*layoutMembers*/ false);
                if (!lost.empty()) {
                    if (auto anchor = staffPointAnchor(context, staffCmper, change.point)) {
                        gaps->add(std::move(*anchor), classify::StaffStateGap{change.current, std::move(lost), std::nullopt});
                    }
                }
                // The score's layouts take their staff settings from this walk; each linked part's come from its own.
                recordLayoutStaffStateChange(context, SCORE_PARTID, staffCmper, change);
            }
            return true;
        });
        // A string config that takes effect while this staff is tablature must match it too, even where this staff
        // does not change.
        if (hasTablature && staffCmper != *tuningStaff) {
            for (const auto& [point, configTuning] : stringConfigTunings) {
                static_cast<void>(configTuning);
                const auto tuning = calcSoundingTuning(classify::calcStaffState(context->document, SCORE_PARTID, staffCmper, point).tablature);
                if (!tuning.empty()) {
                    checkSharedTuning(point, tuning);
                }
            }
        }
        if (hasTablature && sharesTuning) {
            context->currStringConfigStaves.insert(staffCmper);
        }
    }
}

static void createMeasures(const MnxMusxMappingPtr& context, mnxdom::Part& part)
{
    auto& musxDocument = context->document;
    context->clearCounts();
    context->currPartId = part.id_or("");

    // Retrieve the linked parts in order.
    auto musxMeasures = musxDocument->getOthers()->getArray<others::Measure>(SCORE_PARTID);
    auto mnxMeasures = part.create_measures();
    const auto it = context->part2Inst.find(part.id_or(""));
    if (it == context->part2Inst.end() || it->second.empty()) {
        context->logMessage(LogMsg() << mnxPartDisplayName(context, part) << " is not mapped", MessageSeverity::Warning);
    } else {
        context->currPartStaves = it->second;
    }
    std::vector<std::optional<ClefIndex>> prevClefs;
    for (size_t x = 0; x < context->currPartStaves.size(); x++) {
        prevClefs.push_back(std::nullopt);
    }
    for (std::size_t i = 0; i < musxMeasures.size(); ++i) {
        // create measures in one go, so that createBeams can add a beam to any measure
        mnxMeasures.append();
    }
    // Staff state comes first, because notes carry strings only on the staves the string configs describe.
    processStaffStateChanges(context, part, mnxMeasures);
    size_t measureIndex = 0;
    for (const auto& musxMeasure : musxMeasures) {
        auto mnxMeasure = mnxMeasures.at(measureIndex++);
        if (const auto partId = part.id()) {
            context->mnxDocument->assignId(mnxMeasure, core::calcPartMeasureId(partId.value(), musxMeasure->getCmper()));
        }
        for (size_t x = 0; x < context->currPartStaves.size(); x++) {
            const StaffCmper staffCmper = context->currPartStaves[x];
            std::optional<int> staffNumber = (context->currPartStaves.size() > 1) ? std::optional<int>(int(x) + 1) : std::nullopt;
            // Every part starts with the staff's clef, including a part whose instrument the staff plays only later.
            if (musxMeasure->getCmper() == 1) {
                const auto musxStaff = others::StaffComposite::createCurrent(musxDocument, musxMeasure->getRequestedPartId(), staffCmper, 1, 0);
                prevClefs[x] = createClef(context, mnxMeasure, staffNumber, musxStaff->calcClefIndex(/*forWrittenPitch*/ true),
                    musxMeasure->getCmper(), 0, musxStaff, musxStaff->hideClefs);
            }
            // A measure in which the staff draws from another instrument's part has nothing for this part.
            if (!context->isCurrentPartAt(staffCmper, musxMeasure->getCmper())) {
                continue;
            }
            context->setCurrentMeasureStaff(musxMeasure, staffCmper);
            processChords(context, mnxMeasure, staffNumber, musxMeasure, staffCmper);
            createBeams(context, mnxMeasure, musxMeasure);
            createClefs(context, part, mnxMeasure, staffNumber, musxMeasure, prevClefs[x]);
            // ottaves must be created before sequences, so that the ottava octaves can be correctly calculated for events
            createOttavas(context, musxMeasure, mnxMeasure, staffNumber);
            createSequences(context, mnxMeasure, staffNumber, musxMeasure);
            // the following must come after sequences, in case we need to attach to events (e.g., fermatas);
            processExpressions(context, musxMeasure, mnxMeasure, staffNumber);
            processMeasureTexts(context, musxMeasure, mnxMeasure, staffNumber);
            processSmartShapes(context, musxMeasure, mnxMeasure, staffNumber);
        }
    }
    createMeasureRepeats(context, part, mnxMeasures, musxMeasures);
    context->clearCounts();
}

static void mapPartToInstrumentStaves(const MnxMusxMappingPtr& context, const std::string& id, const InstrumentInfo& instInfo)
{
    if (instInfo.staves.size() > 1) {
        for (const auto& [staffId, index] : instInfo.staves) {
            static_cast<void>(index);
            context->inst2Part.emplace(staffId, id);
        }
        context->part2Inst.emplace(id, instInfo.getSequentialStaves());
    } else {
        const auto staves = instInfo.getSequentialStaves();
        if (!staves.empty()) {
            context->inst2Part.emplace(staves.front(), id);
            context->part2Inst.emplace(id, std::vector<StaffCmper>({staves.front()}));
        }
    }
}

static void populatePartMetadata(const MnxMusxMappingPtr& context, mnxdom::Part& part, const std::string& id, const InstrumentInfo& instInfo,
    const MusxInstance<others::StaffComposite>& staff)
{
    const auto musxMiscOptions = context->finaleOptions.miscOptions;

    context->mnxDocument->assignId(part, id);
    const auto fullName = staff->getFullInstrumentName(EnigmaString::AccidentalStyle::Unicode);
    if (!fullName.empty()) {
        part.set_name(utils::trimNewLineFromString(fullName));
    }
    const auto abrvName = staff->getAbbreviatedInstrumentName(EnigmaString::AccidentalStyle::Unicode);
    if (!abrvName.empty()) {
        part.set_shortName(utils::trimNewLineFromString(abrvName));
    }
    if (instInfo.staves.size() > 1) {
        part.set_staves(int(instInfo.staves.size()));
    }
    const auto [transpositionDisp, transpositionAlt] = staff->calcTranspositionInterval();
    if (transpositionDisp || transpositionAlt) {
        auto transposition = part.ensure_transposition(
            mnxdom::Interval::make(transpositionDisp, music_theory::calc12EdoHalfstepsInInterval(transpositionDisp, transpositionAlt)));
        if (staff->transposition && !staff->transposition->noSimplifyKey && staff->transposition->keysig) {
            transposition.set_keyFifthsFlipAt(7 * music_theory::sign(staff->transposition->keysig->adjust));
        }
        if (music_theory::calcTranspositionIsOctave(transpositionDisp, transpositionAlt)) {
            if (musxMiscOptions->keepWrittenOctaveInConcertPitch) {
                transposition.set_prefersWrittenPitches(true);
            }
        }
    }
}

/// @brief A span in a performer's part that ends after the part stops being active.
struct PerformerCrossingSpan
{
    std::string_view kind; ///< What the span is, for a log message.
    MeasCmper startMeas{}; ///< The measure where the span starts.
    MeasCmper endMeas{}; ///< The last measure the span reaches.
};

/// @brief Finds the first hairpin, ottava or measure repeat in @p partIds that crosses an instrument change of @p timeline.
///
/// MNX allows a performer's part content only where the part is active. Content is written only in the measures where
/// its part is active, but a span that starts there can end after the next instrument change. A span may end exactly
/// where the part stops being active. Must be called after #createGlobal, because it reads the global measures.
/// @param context The mapping, whose MNX document holds the parts.
/// @param partIds The performer's parts.
/// @param timeline The part in effect from each measure where the staff's instrument changes.
/// @return The first crossing span found, or std::nullopt if none crosses.
static std::optional<PerformerCrossingSpan> findPerformerCrossingSpan(
    const MnxMusxMappingPtr& context, const std::vector<std::string>& partIds, const std::map<MeasCmper, std::string>& timeline)
{
    const auto& entityMap = context->mnxDocument->getEntityMap();
    const auto endOfPiece = MeasCmper(context->mnxDocument->global().measures().size() + 1);
    for (const auto& partId : partIds) {
        const auto part = entityMap.tryGet<mnxdom::Part>(partId);
        if (!part) {
            continue;
        }
        for (const auto mnxMeasure : part->measures()) {
            const auto startMeas = MeasCmper(mnxMeasure.calcArrayIndex() + 1);
            // The stretch in which the part is active and which contains this measure ends where the timeline next changes.
            const auto stretchIt = timeline.upper_bound(startMeas);
            const auto stretchEnd = stretchIt == timeline.end() ? endOfPiece : stretchIt->first;
            const bool isActive = stretchIt != timeline.begin() && std::prev(stretchIt)->second == partId;
            const auto crossesAt = [&](MeasCmper endMeas, bool endsAtBarline) {
                return !isActive || endMeas > stretchEnd || (endMeas == stretchEnd && !endsAtBarline);
            };
            const auto crossesTo = [&](const mnxdom::MeasureRhythmicPosition& end) -> std::optional<MeasCmper> {
                const auto endMeasure = entityMap.tryGet<mnxdom::global::Measure>(end.measure());
                if (!endMeasure) {
                    return std::nullopt;
                }
                const auto endMeas = MeasCmper(endMeasure->calcArrayIndex() + 1);
                if (crossesAt(endMeas, end.position().fraction() == mnxdom::FractionValue(0))) {
                    return endMeas;
                }
                return std::nullopt;
            };
            if (const auto dynamics = mnxMeasure.dynamics()) {
                for (const auto dynamic : dynamics.value()) {
                    if (dynamic.type() == mnxdom::part::DynamicGradual::ContentTypeValue) {
                        if (const auto endMeas = crossesTo(dynamic.get<mnxdom::part::DynamicGradual>().end())) {
                            return PerformerCrossingSpan{"hairpin", startMeas, *endMeas};
                        }
                    }
                }
            }
            if (const auto ottavas = mnxMeasure.ottavas()) {
                for (const auto ottava : ottavas.value()) {
                    if (const auto endMeas = crossesTo(ottava.end())) {
                        return PerformerCrossingSpan{"ottava", startMeas, *endMeas};
                    }
                }
            }
            if (const auto measureRepeat = mnxMeasure.measureRepeat()) {
                const auto endMeas = MeasCmper(startMeas + (std::max)(measureRepeat->number(), 1));
                if (crossesAt(endMeas, true)) {
                    return PerformerCrossingSpan{"measure repeat", startMeas, MeasCmper(endMeas - 1)};
                }
            }
        }
    }
    return std::nullopt;
}

/// @brief Writes the performer of a Finale staff, or the staves of a multi-staff instrument, that change instruments.
///
/// The performer's parts are those of @p pending, and its instrument changes are the entries of the staves' timeline.
/// A span in one of the parts that crosses an instrument change means the performer is written without instrument
/// changes. Its name is that of the first linked part, in user order, whose staves are exactly those of @p pending.
static void createPerformer(const MnxMusxMappingPtr& context, const MnxMusxMapping::PendingPerformer& pending)
{
    const StaffCmper topStaffId = pending.topStaffId;
    const auto& staves = pending.staves;
    const auto& instrumentParts = pending.parts;
    const auto& timeline = context->staffPartTimeline.at(topStaffId);
    auto performer = context->mnxDocument->ensure_performers().append();
    const auto performerId = calcPerformerId(topStaffId);
    context->mnxDocument->assignId(performer, performerId);
    for (const auto& partId : instrumentParts) {
        performer.parts().push_back(partId);
    }
    // Of several linked parts with exactly these staves, the first in user order names the performer, as the first of
    // their scores in the MNX document.
    const auto matchingParts = others::PartDefinition::findByStaves(context->document, staves);
    const auto namingPart = std::min_element(
        matchingParts.begin(), matchingParts.end(), [](const auto& lhs, const auto& rhs) { return lhs->partOrder < rhs->partOrder; });
    if (namingPart != matchingParts.end()) {
        const auto name = utils::trimNewLineFromString((*namingPart)->getName(EnigmaString::AccidentalStyle::Unicode));
        if (!name.empty()) {
            performer.set_name(name);
        }
    }
    for (const StaffCmper staffId : staves) {
        context->staffPerformerId.insert_or_assign(staffId, performerId);
    }

    if (const auto crossing = findPerformerCrossingSpan(context, instrumentParts, timeline)) {
        context->logMessage(LogMsg() << "Staff " << topStaffId << " changes instruments, but the " << crossing->kind << " from measure "
                                     << crossing->startMeas << " to measure " << crossing->endMeas
                                     << " crosses an instrument change, so its performer has no instrument changes.",
            MessageSeverity::Info);
        return;
    }
    auto instrumentChanges = performer.ensure_instrumentChanges();
    for (const auto& [measure, partId] : timeline) {
        instrumentChanges.append(partId, mnxdom::MeasureRhythmicPosition::make(core::calcGlobalMeasureId(measure), mnxFractionFromEdu(0)));
    }
}

void createPerformers(const MnxMusxMappingPtr& context)
{
    for (const auto& pending : context->pendingPerformers) {
        createPerformer(context, pending);
    }
    context->pendingPerformers.clear();
}

void createParts(const MnxMusxMappingPtr& context)
{
    const auto scrollView = context->document->getScrollViewStaves(SCORE_PARTID);
    int partNumber = 0;
    auto parts = context->mnxDocument->parts();
    for (const auto& item : scrollView) {
        const auto staff = item->getStaffInstance(1, 0);
        const auto instIt = context->document->getInstruments().find(staff->getCmper());
        if (instIt == context->document->getInstruments().end()) {
            continue;
        }
        const auto& [topStaffId, instInfo] = *instIt;

        // An instrument change inside a measure starts at the beginning of the measure. Of several changes in one
        // measure, the instrument in effect at the end of the measure plays all of it.
        const auto changes = instInfo.getChanges();
        std::map<MeasCmper, const InstrumentInfo::InstrumentChange*> changeByMeasure;
        for (const auto& [point, change] : changes) {
            if (point.position != musx::util::Fraction{}) {
                context->logMessage(LogMsg() << "Instrument change for staff " << topStaffId << " at edu " << point.position.calcEduDuration()
                                             << " of measure " << point.measureId << " starts at the beginning of the measure.",
                    MessageSeverity::Info);
            }
            changeByMeasure.insert_or_assign(std::max(point.measureId, MeasCmper(1)), &change);
        }

        // One MNX part for each instrument the staves play, numbered in the order the instruments first appear.
        std::vector<std::pair<std::string, MusxInstance<others::StaffComposite>>> instrumentParts;
        std::unordered_map<std::string, std::string> partByInstUuid;
        std::map<MeasCmper, std::string> timeline;
        for (const auto& [measure, change] : changeByMeasure) {
            auto [partIt, inserted] = partByInstUuid.emplace(change->identity.instUuid, std::string());
            if (inserted) {
                partIt->second = "P" + std::to_string(++partNumber);
                // The scroll-view staff describes the instrument the staves start with.
                instrumentParts.emplace_back(partIt->second, timeline.empty() ? staff : change->topStaffComposite);
            }
            if (timeline.empty()) {
                timeline.emplace(MeasCmper(1), partIt->second);
            } else if (timeline.rbegin()->second != partIt->second) {
                timeline.emplace(measure, partIt->second);
            }
        }
        if (instrumentParts.empty()) {
            const std::string id = "P" + std::to_string(++partNumber);
            instrumentParts.emplace_back(id, staff);
            timeline.emplace(MeasCmper(1), id);
        }
        for (const StaffCmper staffId : instInfo.getSequentialStaves()) {
            context->staffPartTimeline.insert_or_assign(staffId, timeline);
        }

        // Every part is mapped before any is exported, because a part's content can refer to another instrument's part.
        for (const auto& [id, partStaff] : instrumentParts) {
            static_cast<void>(partStaff);
            mapPartToInstrumentStaves(context, id, instInfo);
        }
        for (const auto& [id, partStaff] : instrumentParts) {
            auto part = parts.append();
            populatePartMetadata(context, part, id, instInfo, partStaff);
            createMeasures(context, part);
        }
        if (instrumentParts.size() > 1) {
            MnxMusxMapping::PendingPerformer pending{topStaffId, {}, {}};
            for (const auto& [staffId, index] : instInfo.staves) {
                static_cast<void>(index);
                pending.staves.insert(staffId);
            }
            for (const auto& [id, partStaff] : instrumentParts) {
                static_cast<void>(partStaff);
                pending.parts.push_back(id);
            }
            context->pendingPerformers.push_back(std::move(pending));
        }
    }
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
