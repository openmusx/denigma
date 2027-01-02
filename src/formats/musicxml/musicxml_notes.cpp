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

#include "denigma/classify/tuplets.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/cue_plan.h"
#include "core/element_ids.h"
#include "denigma/classify/lyrics.h"
#include "musicxml_formatted_text.h"
#include "mx/api/DurationData.h"
#include "mx/api/MarkData.h"
#include "mx/api/NoteData.h"
#include "mx/api/PitchData.h"
#include "mx/api/PrintData.h"
#include "mx/api/SpannerNumber.h"
#include "mx/api/VoiceData.h"

using namespace musx::dom;
using namespace musx::util;

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

namespace {

// The character that joins an auto-generated verse/chorus/section display number to its syllable
// (U+00A0, non-breaking space), the same marker an author types to elide two words. MusicXML has
// no dedicated way to represent a display number separately from the lyric text, so this is
// denigma's own choice of representation for the format it targets today - not a fact imported
// from musx data - and may change independently as MusicXML itself evolves.
constexpr char32_t kDisplayNumberJoinMarker = char32_t(0x00A0);

// MusicXML's note-type-value stops at 1024th, two steps short of Finale's 4096th. An entry
// shorter than that exports without <type>, as Finale's own export does: <duration> still carries
// its length. Such entries are mostly hidden playback tricks (a plugin's trill), which lose nothing.
constexpr NoteType kShortestMusicXmlNoteType = NoteType::Note1024th;

bool hasMusicXmlNoteType(NoteType noteType)
{
    return Edu(noteType) >= Edu(kShortestMusicXmlNoteType);
}

mx::api::DurationData createDurationData(
    const MusicXmlMusxMapping& context, const EntryInfoPtr& entryInfo, const Fraction& start, const Fraction& actualDuration, bool hidden)
{
    auto duration = mx::api::DurationData{};
    const auto [durationName, dots] = [&]() {
        for (size_t tupletIndex : entryInfo.findTupletInfo()) {
            const auto& tupletInfo = entryInfo.getFrame()->tupletInfo[tupletIndex];
            if (tupletInfo.calcIsTremolo()) {
                return calcDurationInfoFromEdu(tupletInfo.tuplet->calcReferenceDuration().calcEduDuration());
            }
        }
        return entryInfo->getEntry()->calcDurationInfo();
    }();
    if (hasMusicXmlNoteType(durationName)) {
        duration.durationName = enumConvert<mx::api::DurationName>(durationName);
        duration.durationDots = int(dots);
    } else {
        // A dot without a type would have nothing to augment, so the dots go with the type.
        duration.isDurationNameSpecified = false;
        context.logMessage(LogMsg() << "Layer " << entryInfo.getLayerIndex() + 1 << " entry index " << entryInfo.getIndexInFrame() << " is a "
                                    << Edu(NoteType::Whole) / Edu(durationName)
                                    << "th note, which MusicXML cannot name; exporting it without a type.",
            hidden ? MessageSeverity::Info : MessageSeverity::Warning);
    }
    duration.durationTimeTicks = context.timing.calcMusicXmlDurationAt(start, actualDuration);
    for (size_t tupletIndex : entryInfo.findTupletInfo()) {
        const auto& tupletInfo = entryInfo.getFrame()->tupletInfo[tupletIndex];
        if (tupletInfo.calcIsTremolo()) {
            constexpr int tremoloActualNotes = 2;
            constexpr int tremoloNormalNotes = 1;
            duration.timeModificationActualNotes = tremoloActualNotes;
            duration.timeModificationNormalNotes = tremoloNormalNotes;
            break;
        }
    }
    return duration;
}

bool shouldExportAsTuplet(const EntryFrame::TupletInfo& tupletInfo)
{
    if (tupletInfo.tuplet->calcRatio() == 0) {
        /// @todo Decide whether any non-singleton zero-length tuplets need MusicXML representation.
        return false;
    }
    if (tupletInfo.calcIsTremolo()) {
        return false;
    }
    return true;
}

int calcTremoloMarks(const EntryInfoPtr& entryInfo, const EntryFrame::TupletInfo& tupletInfo)
{
    constexpr unsigned maxMusicXmlTremoloMarks = 8;
    const unsigned numBeams = entryInfo.calcNumberOfBeams();
    const unsigned numReferenceBeams = calcNumberOfBeamsInEdu(tupletInfo.tuplet->calcReferenceDuration().calcEduDuration());
    const unsigned marks = numBeams > numReferenceBeams ? numBeams - numReferenceBeams : 0;
    return static_cast<int>((std::min)(marks, maxMusicXmlTremoloMarks));
}

void applyTremoloData(mx::api::NoteData& note, const EntryInfoPtr& entryInfo)
{
    for (size_t tupletIndex : entryInfo.findTupletInfo()) {
        const auto& tupletInfo = entryInfo.getFrame()->tupletInfo[tupletIndex];
        if (!tupletInfo.calcIsTremolo()) {
            continue;
        }

        const auto entryIndex = entryInfo.getIndexInFrame();
        const auto markType = entryIndex == tupletInfo.startIndex ? mx::api::MarkType::tremoloStart
                              : entryIndex == tupletInfo.endIndex ? mx::api::MarkType::tremoloStop
                                                                  : mx::api::MarkType::unspecified;
        if (markType == mx::api::MarkType::unspecified) {
            continue;
        }

        auto mark = mx::api::MarkData(markType);
        auto tremoloData = mx::api::TremoloMarkData{};
        tremoloData.tremoloMarks = calcTremoloMarks(entryInfo, tupletInfo);
        mark.choice = std::move(tremoloData);
        note.noteAttachmentData.marks.emplace_back(std::move(mark));
    }
}

mx::api::TupletStart createTupletStart(
    const EntryFrame::TupletInfo& tupletInfo, const EntryInfoPtr& firstEntryInfo, const mx::api::SpannerNumber& number)
{
    const auto& tupletDef = tupletInfo.tuplet;
    const auto tupletClassification = classify::classifyTuplet(tupletInfo, firstEntryInfo);
    const auto [actualDurationName, actualDots] = calcDurationInfoFromEdu(tupletDef->displayDuration);
    const auto [normalDurationName, normalDots] = calcDurationInfoFromEdu(tupletDef->referenceDuration);

    auto result = mx::api::TupletStart{};
    result.number = number;
    result.actualNumber = tupletDef->displayNumber;
    if (hasMusicXmlNoteType(actualDurationName)) {
        result.actualDurationName = enumConvert<mx::api::DurationName>(actualDurationName);
        result.actualDots = int(actualDots);
    }
    result.normalNumber = tupletDef->referenceNumber;
    if (hasMusicXmlNoteType(normalDurationName)) {
        result.normalDurationName = enumConvert<mx::api::DurationName>(normalDurationName);
        result.normalDots = int(normalDots);
    }
    result.positionData.placement = enumConvert<mx::api::Placement>(tupletClassification.placement);
    result.lineShape =
        tupletDef->brackStyle == details::TupletDef::BracketStyle::Slur ? mx::api::TupletLineShape::curved : mx::api::TupletLineShape::straight;
    if (tupletDef->hidden) {
        result.bracket = mx::api::Bool::no;
        result.showActualNumber = mx::api::Bool::no;
        result.showNormalNumber = mx::api::Bool::no;
        result.showActualType = mx::api::Bool::no;
        result.showNormalType = mx::api::Bool::no;
        return result;
    }
    result.bracket = tupletClassification.showBracket ? mx::api::Bool::yes : mx::api::Bool::no;
    std::tie(result.showActualNumber, result.showNormalNumber) = [&]() {
        if (!tupletClassification.showNumber) {
            return std::pair{mx::api::Bool::no, mx::api::Bool::no};
        }
        switch (tupletDef->numStyle) {
        case details::TupletDef::NumberStyle::Nothing: return std::pair{mx::api::Bool::no, mx::api::Bool::no};
        case details::TupletDef::NumberStyle::Number: return std::pair{mx::api::Bool::yes, mx::api::Bool::no};
        case details::TupletDef::NumberStyle::UseRatio:
        case details::TupletDef::NumberStyle::RatioPlusDenominatorNote:
        case details::TupletDef::NumberStyle::RatioPlusBothNotes: return std::pair{mx::api::Bool::yes, mx::api::Bool::yes};
        }
        return std::pair{mx::api::Bool::yes, mx::api::Bool::no};
    }();
    switch (tupletDef->numStyle) {
    case details::TupletDef::NumberStyle::Nothing:
    case details::TupletDef::NumberStyle::Number:
    case details::TupletDef::NumberStyle::UseRatio:
        result.showActualType = mx::api::Bool::no;
        result.showNormalType = mx::api::Bool::no;
        break;
    case details::TupletDef::NumberStyle::RatioPlusDenominatorNote:
    case details::TupletDef::NumberStyle::RatioPlusBothNotes:
        // MusicXML has no normal-only show-type value; showing both retains the requested normal note value.
        result.showActualType = mx::api::Bool::yes;
        result.showNormalType = mx::api::Bool::yes;
        break;
    }
    return result;
}

void applyTupletData(mx::api::NoteData& note, const EntryInfoPtr& entryInfo)
{
    if (entryInfo->getEntry()->graceNote) {
        return;
    }

    auto activeTuplets = std::vector<size_t>{};
    for (size_t tupletIndex : entryInfo.findTupletInfo()) {
        const auto& tupletInfo = entryInfo.getFrame()->tupletInfo[tupletIndex];
        if (shouldExportAsTuplet(tupletInfo)) {
            activeTuplets.emplace_back(tupletIndex);
        }
    }

    if (!activeTuplets.empty()) {
        const auto cumulativeRatio = entryInfo->cumulativeRatio;
        if (cumulativeRatio != 1) {
            note.durationData.timeModificationActualNotes = cumulativeRatio.denominator();
            note.durationData.timeModificationNormalNotes = cumulativeRatio.numerator();
            // <normal-type> names the reference duration of the tuplet the ratio came from, so one
            // tuplet has to supply both. Nesting makes the ratio cumulative while no single
            // reference duration describes it, so the element is left out and MusicXML's default,
            // the note's own type, applies. See design-decisions.md.
            if (activeTuplets.size() == 1) {
                const auto& tupletDef = entryInfo.getFrame()->tupletInfo[activeTuplets.front()].tuplet;
                const auto [normalDurationName, normalDots] = calcDurationInfoFromEdu(tupletDef->referenceDuration);
                const auto [entryDurationName, entryDots] = entryInfo->getEntry()->calcDurationInfo();
                if ((normalDurationName != entryDurationName || normalDots != entryDots) && hasMusicXmlNoteType(normalDurationName)) {
                    note.durationData.timeModificationNormalType = enumConvert<mx::api::DurationName>(normalDurationName);
                    note.durationData.timeModificationNormalTypeDots = int(normalDots);
                }
            }
        }
    }

    // The kept entry of a singleton beam workaround stands in for the extra entry that the interpreted
    // iterator skips, so a tuplet that starts or ends on the extra entry starts or ends here. Finding the
    // extra entry is costly, so it is sought only for a tuplet boundary elsewhere in a frame that has a
    // zero-length tuplet, which every singleton beam workaround uses.
    const auto& frame = entryInfo.getFrame();
    EntryInfoPtr extraEntryInfo;
    bool isExtraEntrySought = false;
    const auto isAtIndexInFrame = [&](size_t indexInFrame) {
        if (indexInFrame == entryInfo.getIndexInFrame()) {
            return true;
        }
        if (!isExtraEntrySought) {
            isExtraEntrySought = true;
            if (std::ranges::any_of(frame->tupletInfo, [](const auto& tupletInfo) { return tupletInfo.tuplet->calcRatio() == 0; })) {
                extraEntryInfo = entryInfo.findSingletonBeamExtraEntry();
            }
        }
        return extraEntryInfo && extraEntryInfo.getFrame() == frame && indexInFrame == extraEntryInfo.getIndexInFrame();
    };

    for (size_t tupletIndex : activeTuplets) {
        const auto& tupletInfo = entryInfo.getFrame()->tupletInfo[tupletIndex];
        const auto firstEntryInfo = EntryInfoPtr(entryInfo.getFrame(), tupletInfo.startIndex);
        const auto number = mx::api::SpannerNumber{core::calcTupletId(firstEntryInfo, tupletInfo.tuplet)};
        if (isAtIndexInFrame(tupletInfo.startIndex)) {
            note.noteAttachmentData.tupletStarts.emplace_back(createTupletStart(tupletInfo, firstEntryInfo, number));
        }
        if (isAtIndexInFrame(tupletInfo.endIndex)) {
            auto& stop = note.noteAttachmentData.tupletStops.emplace_back();
            stop.number = number;
        }
    }
}

// The staff whose lines the MusicXML staff details in effect at the entry describe, for the staff the clef is on.
// It is the staff at the entry, which differs from what was written only in a measure whose staff details change
// more than once.
MusxInstance<others::StaffComposite> declaredLinesStaff(const EntryInfoPtr& entryInfo, const EffectiveClef& clef)
{
    return entryInfo.createCurrentStaff(clef.staff->getCmper());
}

// Whether the clef exports as a percussion clef.
bool exportsAsPercussionClef(const EffectiveClef& clef)
{
    return clef && isPercussionClef(clef.calcInfo().first);
}

// The display step and octave of a staff position under clef, the clef in effect at entryInfo. MusicXML places
// rests and unpitched notes by these.
mx::api::PitchData createDisplayPitchData(
    const MusicXmlMusxMapping& context, const EntryInfoPtr& entryInfo, const EffectiveClef& clef, int staffPosition)
{
    if (exportsAsPercussionClef(clef)) {
        // A percussion clef reads positions as a treble clef does, counted from the bottom line the staff has,
        // so the position moves with the staff's lines.
        constexpr int trebleClefLinePosition = 4; // MusicXML line 2
        const music_theory::Pitch g4{music_theory::NoteName::G, 4};
        int octave = 0;
        const auto step = music_theory::positiveModulus(
            int(g4.noteName) + musicXmlStaffPosition(declaredLinesStaff(entryInfo, clef), staffPosition) - trebleClefLinePosition,
            music_theory::STANDARD_DIATONIC_STEPS, &octave);
        return mx::api::PitchData(enumConvert<mx::api::Step>(music_theory::NoteName(step)), 0, g4.octave + octave);
    }
    // Under a pitched clef the clef's line moves with the staff's lines, so the position relative to the clef,
    // and with it the pitch, is the one Finale shows.
    std::optional<StaffCmper> forStaffId;
    if (clef) {
        forStaffId = clef.staff->getCmper();
    }
    const auto pitch = entryInfo.calcPitchFromStaffPosition(staffPosition, {.pitchMode = context.pitchMode, .forStaffId = forStaffId});
    return mx::api::PitchData(enumConvert<mx::api::Step>(pitch.noteName), 0, pitch.octave);
}

void applyRestPositionIfNeeded(const MusicXmlMusxMapping& context, mx::api::NoteData& rest, const EntryInfoPtr& entryInfo)
{
    if (!entryInfo) {
        return;
    }
    const auto entry = entryInfo->getEntry();
    if (entry->floatRest) {
        return;
    }
    EffectiveClef clef;
    const auto staffPosition = [&]() -> std::optional<int> {
        if (entry->notes.empty()) {
            clef = entryInfo.calcEffectiveClef(context.pitchMode);
            return entryInfo.calcZeroNotePosition();
        }
        const NoteInfoPtr restNoteInfo(entryInfo, 0);
        if (restNoteInfo->getNoteId() != Note::RESTID) {
            return std::nullopt;
        }
        // A rest's note can be crossed to another staff, whose clef then places it.
        clef = restNoteInfo.calcEffectiveClef(context.pitchMode);
        return restNoteInfo.calcNoteProperties({.pitchMode = context.pitchMode}).staffPosition;
    }();
    if (!staffPosition) {
        return;
    }
    int adjustedStaffPosition = *staffPosition;
    const auto restPositionOffset = calcFinaleToSmuflRestPositionOffset(NoteType::Whole);
    if (!context.denigmaContext->useFinaleRestPosition && rest.durationData.durationName == mx::api::DurationName::whole && restPositionOffset != 0) {
        adjustedStaffPosition += restPositionOffset;
    }
    rest.isDisplayStepOctaveSpecified = true;
    rest.pitchData = createDisplayPitchData(context, entryInfo, clef, adjustedStaffPosition);
}

void applyAccidentalData(mx::api::NoteData& note, const NoteInfoPtr& noteInfo, PitchMode pitchMode)
{
    if (!noteInfo->showAcci || (!noteInfo->freezeAcci && !noteInfo->parenAcci)) {
        return;
    }

    note.pitchData.showAccidental();
    note.pitchData.isAccidentalParenthetical = noteInfo->parenAcci;
    // Finale's automatic rules never display a courtesy accidental, so every one is written here. (See
    // design-decisions.md.)
    note.pitchData.isAccidentalCautionary = noteInfo.calcAccidentalIsCourtesy(pitchMode);
}

// A note's pitch, or for a percussion note its display position and the kit piece that plays it.
mx::api::NoteData createNoteData(MusicXmlMusxMapping& context, const NoteInfoPtr& noteInfo)
{
    mx::api::NoteData note;
    const auto clef = noteInfo.calcEffectiveClef(context.pitchMode);
    if (const auto percussionNote = classify::classifyPercussionNote(noteInfo, context.pitchMode); percussionNote.isOnPercussionStaff) {
        note.isUnpitched = true;
        note.isDisplayStepOctaveSpecified = true;
        note.pitchData = createDisplayPitchData(context, noteInfo.getEntryInfo(), clef, percussionNote.staffReferencePosition);
        if (auto instrumentId = ensurePercussionInstrument(context, percussionNote)) {
            note.instruments.emplace_back(std::move(*instrumentId));
        }
        return note;
    }
    const auto properties = noteInfo.calcNoteProperties({.pitchMode = context.pitchMode});
    // Finale exports a note under a percussion clef as unpitched, at its staff position, even without a
    // percussion map.
    if (exportsAsPercussionClef(clef)) {
        note.isUnpitched = true;
        note.isDisplayStepOctaveSpecified = true;
        note.pitchData = createDisplayPitchData(context, noteInfo.getEntryInfo(), clef, properties.staffPosition);
        return note;
    }
    const auto octaveAdjustment = calcOttavaOctaveAdjustment(context.current.ottavasApplicableInMeasure, noteInfo, [&](const NoteInfoPtr&) {
        context.logMessage(
            LogMsg() << "skipping ottava octave setting for tied-to note since the tied-from note is not under the ottava", MessageSeverity::Verbose);
    });
    note.pitchData = mx::api::PitchData(enumConvert<mx::api::Step>(properties.noteName), properties.alteration, properties.octave + octaveAdjustment);
    applyAccidentalData(note, noteInfo, context.pitchMode);
    return note;
}

std::uint64_t noteKey(const NoteInfoPtr& noteInfo)
{
    return (std::uint64_t(noteInfo.getEntryInfo()->getEntry()->getEntryNumber()) << 32) | std::uint64_t(noteInfo.getNoteIndex());
}

void applyTieAlterStart(const MusicXmlMusxMapping& context, mx::api::TieLetRing& tieLetRing, const NoteInfoPtr& noteInfo)
{
    if (auto tieAlter = context.document->getDetails()->getForNote<details::TieAlterStart>(noteInfo)) {
        if (tieAlter->freezeDirection) {
            tieLetRing.curveOrientation =
                enumConvert<mx::api::CurveOrientation>(tieAlter->down ? CurveContourDirection::Down : CurveContourDirection::Up);
        }
    }
}

/// @brief Records the start of each visible tie that reaches a visible note through a repeat or other jump.
///
/// Such a tie comes from a note that does not precede this one, so it is drawn into this note from the left.
/// A note that the tie from the note before it already reaches needs no second tie, but the jump tie still
/// ends there, so its start is recorded either way.
/// @return The direction of the tie to draw into the note, or nullopt when no jump tie reaches it.
std::optional<CurveContourDirection> recordJumpTieStarts(MusicXmlMusxMapping& context, const NoteInfoPtr& noteInfo)
{
    const auto entryInfo = noteInfo.getEntryInfo();
    if (entryInfo->getEntry()->isHidden || entryInfo->elapsedDuration != 0) {
        return std::nullopt;
    }
    // Most measures are reached by no jump, and finding the jumps scans every repeat of the part.
    const auto measureId = entryInfo.getMeasure();
    auto jumpedToIt = context.measuresReachedByJump.find(measureId);
    if (jumpedToIt == context.measuresReachedByJump.end()) {
        const auto origins = context.document->calcJumpFromMeasures(entryInfo.getFrame()->getRequestedPartId(), measureId);
        const bool reached = std::any_of(origins.begin(), origins.end(), [&](MeasCmper origin) { return origin != measureId; });
        jumpedToIt = context.measuresReachedByJump.emplace(measureId, reached).first;
    }
    if (!jumpedToIt->second) {
        return std::nullopt;
    }
    std::optional<CurveContourDirection> incomingDirection;
    for (const auto& [startNote, direction] : noteInfo.calcJumpTieContinuationsFrom()) {
        ASSERT_IF (!startNote) {
            continue;
        }
        if (startNote.getEntryInfo()->getEntry()->isHidden) {
            continue;
        }
        context.jumpTieStartKeys.emplace_back(musicXmlNoteKey(startNote.getEntryInfo()->getEntry()->getEntryNumber(), startNote->getNoteId()));
        incomingDirection = incomingDirection.value_or(direction);
    }
    return incomingDirection;
}

void applyMusicXmlTies(MusicXmlMusxMapping& context, mx::api::NoteData& note, const NoteInfoPtr& noteInfo)
{
    if (context.pendingTieStopKeys.erase(noteKey(noteInfo)) > 0) {
        note.isTieStop = true;
    }
    // A stand-in tie end can also end a jump tie. finalizePseudoTies handles those, because the
    // stand-ins are classified after the note is created.
    if (noteInfo.calcHasTieEnd()) {
        const auto incomingDirection = recordJumpTieStarts(context, noteInfo);
        if (incomingDirection && !note.isTieStop) {
            auto& partialTie = note.incomingPartialTie.emplace();
            partialTie.curveOrientation = enumConvert<mx::api::CurveOrientation>(*incomingDirection);
        }
    }

    if (!noteInfo.calcHasTieStart()) {
        return;
    }
    const auto tiedTo = noteInfo.calcTieTo();
    if (!tiedTo || !tiedTo.calcHasTieEnd() || tiedTo.getEntryInfo()->getEntry()->isHidden) {
        note.tieLetRing = mx::api::TieLetRing{};
        applyTieAlterStart(context, *note.tieLetRing, noteInfo);
        return;
    }
    note.isTieStart = true;
    context.pendingTieStopKeys.emplace(noteKey(tiedTo));
    /// @todo Apply TieAlterStart orientation here too once mx::api can express it on a regular
    /// (paired) tie without duplicating <tied>. See "Curve orientation on a regular (paired) tie"
    /// in mx-api-gaps.md.
}

void applyLyrics(MusicXmlMusxMapping& context, mx::api::NoteData& note, const EntryInfoPtr& entryInfo)
{
    const auto entry = entryInfo->getEntry();
    const auto entryNumber = entry->getEntryNumber();

    auto applyLyricType = [&](const auto& lyricAssignments) {
        using PtrType = typename std::decay_t<decltype(lyricAssignments)>::value_type;
        using T = typename PtrType::element_type;
        static_assert(std::is_base_of_v<details::LyricAssign, T>, "lyricAssignments must contain LyricAssign subtypes");

        const auto classified = classify::classifyLyricAssignments(lyricAssignments);
        for (const auto& assignment : classified.invalid) {
            if (assignment->getLyricText()) {
                context.logMessage(LogMsg() << "Layer " << entryInfo.getLayerIndex() + 1 << " entry index " << entryInfo.getIndexInFrame()
                                            << " has an invalid syllable number (" << assignment->syllable << ").",
                    MessageSeverity::Info);
            }
        }
        for (const auto& assignment : classified.discarded) {
            context.logMessage(LogMsg() << "Layer " << entryInfo.getLayerIndex() + 1 << " entry index " << entryInfo.getIndexInFrame()
                                        << " has more than one " << T::TextType::XmlNodeName << " " << assignment->lyricNumber
                                        << " syllable; skipping syllable " << assignment->syllable << ".",
                MessageSeverity::Verbose);
        }

        for (const auto& line : classified.lines) {
            const auto& assignment = line.assignment;
            const auto lyricText = assignment->getLyricText();
            const size_t syllableIndex = line.syllableIndex;
            // A blank syllable is kept only for its extension, so it exports no text, syllabic or number.
            auto lyric = line.blank ? mx::api::LyricData{} : musicXmlLyricFromSyllable(context, *lyricText, syllableIndex);
            if (const auto numberText = line.blank ? std::nullopt : assignment->calcDisplayNumberText()) {
                mx::api::LyricTextSegment numberedSyllable;
                numberedSyllable.text = std::move(lyric.text);
                numberedSyllable.syllabic = lyric.syllabic;
                numberedSyllable.elisionText = EnigmaString::toU8(kDisplayNumberJoinMarker);
                lyric.continuations.insert(lyric.continuations.begin(), std::move(numberedSyllable));
                lyric.text = *numberText;
                lyric.syllabic = mx::api::LyricSyllabic::single;
            }
            // `number` is the block's own number and `name` is its type, which is how MusicXML
            // divides the two. Identity is the pair, so Verse 1 and Chorus 1 stay distinct while
            // both keep the plain number readers place lines by.
            lyric.verseNumber = std::to_string(assignment->lyricNumber);
            lyric.verseName = std::string(T::TextType::XmlNodeName);
            // The classified kind says whether the syllable has an extension; its end entry says where
            // the extension stops. One that reaches another entry is written as a start/stop span; one
            // with no end entry elsewhere, like stripped underscores, is a bare <extend/>.
            const auto& wordExtension = line.wordExtension;
            const bool extensionSpansEntries = wordExtension.endEntry && wordExtension.endEntry->getEntry()->getEntryNumber() != entryNumber;
            lyric.hasExtend = bool(wordExtension);
            if (extensionSpansEntries) {
                lyric.extendType = mx::api::LyricExtendType::start;
                auto stopLyric = mx::api::LyricData{};
                stopLyric.verseNumber = lyric.verseNumber;
                stopLyric.verseName = lyric.verseName;
                stopLyric.hasExtend = true;
                stopLyric.extendType = mx::api::LyricExtendType::stop;
                context.pendingLyricStops[wordExtension.endEntry->getEntry()->getEntryNumber()].emplace_back(std::move(stopLyric));
            }
            if (assignment->horzOffset != 0) {
                lyric.positionData.relativeX = context.musicXmlTenthsFromEvpu(assignment->horzOffset);
                lyric.positionData.isRelativeXSpecified = true;
            }
            if (assignment->vertOffset != 0) {
                lyric.positionData.relativeY = context.musicXmlTenthsFromEvpu(assignment->vertOffset);
                lyric.positionData.isRelativeYSpecified = true;
            }
            if (const auto lyricEntryInfo = entry->getDocument()->getDetails()->get<details::LyricEntryInfo>(SCORE_PARTID, entry->getEntryNumber());
                lyricEntryInfo && lyricEntryInfo->justify) {
                lyric.positionData.horizontalAlignment = enumConvert<mx::api::HorizontalAlignment>(*lyricEntryInfo->justify);
            }
            if constexpr (requires { assignment->hide; }) {
                lyric.printData.printObject = assignment->hide ? mx::api::Bool::no : mx::api::Bool::yes;
            }
            note.lyrics.emplace_back(std::move(lyric));
        }
    };

    applyLyricType(entry->getDocument()->getDetails()->getArray<details::LyricAssignVerse>(SCORE_PARTID, entry->getEntryNumber()));
    applyLyricType(entry->getDocument()->getDetails()->getArray<details::LyricAssignChorus>(SCORE_PARTID, entry->getEntryNumber()));
    applyLyricType(entry->getDocument()->getDetails()->getArray<details::LyricAssignSection>(SCORE_PARTID, entry->getEntryNumber()));

    if (const auto stops = context.pendingLyricStops.find(entryNumber); stops != context.pendingLyricStops.end()) {
        for (auto& stopLyric : stops->second) {
            note.lyrics.emplace_back(std::move(stopLyric));
        }
        context.pendingLyricStops.erase(stops);
    }
}

std::vector<mx::api::BeamData> createBeamData(const MusicXmlMusxMapping& context, const EntryInfoPtr& entryInfo)
{
    const auto isTremolo = [&entryInfo]() {
        const auto tupletIndices = entryInfo.findTupletInfo();
        for (size_t x : tupletIndices) {
            const auto& tuplet = entryInfo.getFrame()->tupletInfo[x];
            if (tuplet.includesEntry(entryInfo) && tuplet.calcIsTremolo()) {
                return true;
            }
        }
        return false;
    };

    if (!entryInfo.calcCanBeBeamed() || entryInfo.calcUnbeamed() || isTremolo()) {
        return {};
    }

    const auto calcVisibleBeamCount = [&]() {
        if (entryInfo.calcDisplaysAsRest()) {
            if (!context.finaleOptions.beamOptions->extendSecBeamsOverRests) {
                return 1U;
            }
        }
        return entryInfo.calcNumberOfBeams();
    };

    constexpr unsigned maxMusicXmlBeamLevels = 8;
    const unsigned numBeams = (std::min)(calcVisibleBeamCount(), maxMusicXmlBeamLevels);
    const unsigned lowestBeamStart = entryInfo.calcLowestBeamStart(/*considerBeamOverBarlines*/ true);
    const unsigned lowestBeamEnd = entryInfo.calcLowestBeamEndAcrossBarlines();
    const unsigned lowestBeamStub = lowestBeamStart && lowestBeamEnd ? (std::max)(lowestBeamStart, lowestBeamEnd) : 0;
    const bool stubIsLeft = lowestBeamStub && entryInfo.calcBeamStubIsLeft();

    auto beams = std::vector<mx::api::BeamData>{};
    beams.reserve(numBeams);
    for (unsigned beamNumber = 1; beamNumber <= numBeams; ++beamNumber) {
        if (lowestBeamStub && beamNumber >= lowestBeamStub) {
            beams.emplace_back(stubIsLeft ? mx::api::Beam::backwardBroken : mx::api::Beam::forwardBroken);
        } else if (lowestBeamStart && beamNumber >= lowestBeamStart) {
            /// @todo When mx::api exposes beam fans, set fan on the first beam at the start of a beam group using
            /// EntryInfoPtr::calcIsFeatheredBeamStart.
            beams.emplace_back(mx::api::Beam::begin);
        } else if (lowestBeamEnd && beamNumber >= lowestBeamEnd) {
            beams.emplace_back(mx::api::Beam::end);
        } else {
            beams.emplace_back(mx::api::Beam::extend);
        }
    }
    return beams;
}

mx::api::NoteData createRestData(MusicXmlMusxMapping& context, mx::api::StaffData& staff, const EntryInfoPtr::InterpretedIterator& entryIt,
    const MusxInstance<others::Measure>& musxMeasure, const MusxInstance<others::StaffComposite>& measureStartStaff, int userVoiceNumber, bool isCue,
    bool isStaffValueSpecified, bool floatFullMeasureRest)
{
    const auto& entryInfo = entryIt.getEntryInfo();

    auto rest = mx::api::NoteData{};
    rest.isRest = true;
    rest.isCue = isCue;
    rest.userRequestedVoiceNumber = userVoiceNumber;

    if (entryInfo) {
        const auto entry = entryInfo->getEntry();
        rest.isGrace = entry->graceNote;
        rest.durationData = createDurationData(context, entryInfo, entryIt.getEffectiveElapsedDuration(/*global*/ true),
            entryIt.getEffectiveActualDuration(/*global*/ true), entryIt.getEffectiveHidden());
        rest.id = mx::api::Id{core::calcEventId(entryInfo)};
    } else {
        rest.durationData.durationName = mx::api::DurationName::whole;
    }

    const bool isFullMeasureRest = !entryInfo || entryInfo.calcIsFullMeasureRest();
    if (isFullMeasureRest) {
        rest.isMeasureRest = mx::api::Bool::yes;
        rest.durationData.durationTimeTicks = context.timing.calcNearestMusicXmlDivisions(musxMeasure->calcDuration());
    } else {
        rest.tickTimePosition = context.timing.calcNearestMusicXmlDivisions(entryIt.getEffectiveElapsedDuration(/*global*/ true));
    }

    const auto effectiveStaff = entryInfo ? entryInfo.createCurrentStaff() : measureStartStaff;
    if (entryInfo) {
        rest.beams = createBeamData(context, entryInfo);
        applyTupletData(rest, entryInfo);
        if (!isFullMeasureRest || !floatFullMeasureRest) {
            applyRestPositionIfNeeded(context, rest, entryInfo);
        }
        processArticulations(context, staff, std::span(&rest, 1), entryInfo, isStaffValueSpecified);
        if (entryIt.getEffectiveHidden() || (effectiveStaff && effectiveStaff->hideRests)) {
            rest.printData.printObject = mx::api::Bool::no;
        }
    } else if (effectiveStaff && effectiveStaff->blankMeasure) {
        rest.printData.printObject = mx::api::Bool::no;
    }

    return rest;
}

void addSyntheticFullMeasureRest(MusicXmlMusxMapping& context, mx::api::StaffData& staff, const MusxInstance<others::Measure>& musxMeasure,
    StaffCmper staffId, int userVoiceNumber)
{
    const auto measureStartStaff = others::StaffComposite::createCurrent(context.document, context.forPartId, staffId, musxMeasure->getCmper(), 0);
    auto rest =
        createRestData(context, staff, EntryInfoPtr::InterpretedIterator{}, musxMeasure, measureStartStaff, userVoiceNumber, false, false, true);

    auto& voice = staff.voices[userVoiceNumber - 1];
    voice.notes.emplace_back(std::move(rest));
}

/// @brief Calculates the strings and frets on which Finale displays the notes of an entry on a tablature staff.
/// @return One position per note of the entry, or none when the entry is not on a tablature staff.
std::vector<musx::util::TablaturePosition> calcEntryTablaturePositions(const MusicXmlMusxMapping& context, const EntryInfoPtr& entryInfo)
{
    // Building the effective staff for every entry is costly, and only a staff that is tablature, or has staff styles
    // that could make it so, needs one.
    const auto rawStaff = context.document->getOthers()->get<others::Staff>(context.forPartId, entryInfo.getStaff());
    if (!rawStaff || (rawStaff->notationStyle != others::Staff::NotationStyle::Tablature && !rawStaff->hasStyles)) {
        return {};
    }
    return musx::util::Tablature::calcPositions(entryInfo);
}

/// @brief Adds the string and fret on which Finale displays a note of a tablature staff.
void applyTablatureData(
    MusicXmlMusxMapping& context, mx::api::NoteData& note, const NoteInfoPtr& noteInfo, const musx::util::TablaturePosition& position)
{
    const auto entryNumber = noteInfo.getEntryInfo()->getEntry()->getEntryNumber();
    if (position.stringNumber < 1 || position.fret < 0) {
        context.logMessage(LogMsg() << "Note " << noteInfo->getNoteId() << " of entry " << entryNumber
                                    << " is below the open string of every string it could be on, and is exported without a string or fret.",
            MessageSeverity::Info);
        return;
    }
    auto stringMark = mx::api::MarkData(mx::api::MarkType::string_);
    stringMark.name = std::to_string(position.stringNumber);
    note.noteAttachmentData.marks.emplace_back(std::move(stringMark));
    auto fretMark = mx::api::MarkData(mx::api::MarkType::fret);
    fretMark.name = std::to_string(position.fret);
    note.noteAttachmentData.marks.emplace_back(std::move(fretMark));
    if (!position.fretExact) {
        context.logMessage(LogMsg() << "Note " << noteInfo->getNoteId() << " of entry " << entryNumber << " falls between frets on string "
                                    << position.stringNumber << "; it is exported at fret " << position.fret << ", where Finale shows it.",
            MessageSeverity::Info);
    }
    if (position.sharesString) {
        context.logMessage(LogMsg() << "Note " << noteInfo->getNoteId() << " of entry " << entryNumber << " shares string " << position.stringNumber
                                    << " with another note of the same chord.",
            MessageSeverity::Info);
    }
}

void appendEntryNotes(MusicXmlMusxMapping& context, mx::api::StaffData& staff, mx::api::VoiceData& voice,
    const EntryInfoPtr::InterpretedIterator& entryIt, const MusxInstance<others::Measure>& musxMeasure, int userVoiceNumber, size_t measureIndex,
    size_t staffIndex, bool hasMultipleLayers, bool hasVoice1Voice2, bool isCue, bool isStaffValueSpecified, bool floatFullMeasureRest)
{
    const auto& entryInfo = entryIt.getEntryInfo();
    const auto entry = entryInfo->getEntry();
    auto rememberFirstNote = [&](size_t noteIndex) {
        context.entryNumberToFirstNote.try_emplace(entry->getEntryNumber(), MusicXmlNoteLocation{
                                                                                .measureIndex = measureIndex,
                                                                                .staffIndex = staffIndex,
                                                                                .userVoiceNumber = userVoiceNumber,
                                                                                .noteIndex = noteIndex,
                                                                            });
    };
    auto rememberExactNote = [&](const NoteInfoPtr& noteInfo, size_t noteIndex) {
        context.noteLocations.try_emplace(musicXmlNoteKey(entry->getEntryNumber(), noteInfo->getNoteId()), MusicXmlNoteLocation{
                                                                                                               .measureIndex = measureIndex,
                                                                                                               .staffIndex = staffIndex,
                                                                                                               .userVoiceNumber = userVoiceNumber,
                                                                                                               .noteIndex = noteIndex,
                                                                                                           });
    };
    // Finale allows a note entry with no notes. It keeps its duration (and any tuplet it starts) as an invisible rest,
    // but a zero-note grace entry takes no time and is omitted.
    const bool isZeroNoteEntry = entry->isNote && entry->notes.empty();
    if (isZeroNoteEntry && entry->graceNote) {
        return;
    }
    if (isZeroNoteEntry || entryInfo.calcIsFullMeasureRest() || entryInfo.calcDisplaysAsRest()) {
        auto rest =
            createRestData(context, staff, entryIt, musxMeasure, nullptr, userVoiceNumber, isCue, isStaffValueSpecified, floatFullMeasureRest);
        if (isZeroNoteEntry) {
            rest.printData.printObject = mx::api::Bool::no;
        }
        rememberFirstNote(voice.notes.size());
        voice.notes.emplace_back(rest);
        return;
    }

    const auto entryNoteheads = classify::classifyEntryNoteheads(entryInfo);
    // The document is created with PartVoicingPolicy::Apply, so a voiced linked part may
    // include only a subset of a chord's notes. (calcDisplaysAsRest above covers the case
    // where voicing excludes every note.)
    std::vector<size_t> includedNoteIndices;
    includedNoteIndices.reserve(entry->notes.size());
    for (size_t noteIndex = 0; noteIndex < entry->notes.size(); ++noteIndex) {
        if (NoteInfoPtr(entryInfo, noteIndex).calcIsIncludedInVoicing()) {
            includedNoteIndices.push_back(noteIndex);
        }
    }
    const size_t firstNoteInVoice = voice.notes.size();
    const auto tablaturePositions = calcEntryTablaturePositions(context, entryInfo);
    for (size_t includedPosition = 0; includedPosition < includedNoteIndices.size(); ++includedPosition) {
        const size_t noteIndex = includedNoteIndices[includedPosition];
        NoteInfoPtr noteInfo(entryInfo, noteIndex);
        auto note = createNoteData(context, noteInfo);
        note.id = mx::api::Id{core::calcNoteId(noteInfo)};
        note.isCue = isCue;
        // MX uses this as "is in a chord group"; it suppresses <chord/> on the first note internally.
        note.isChord = includedNoteIndices.size() > 1;
        note.isGrace = entry->graceNote;
        if (note.isGrace) {
            note.graceSlash = entryInfo.calcGraceNoteSlash(context.finaleOptions.graceOptions) ? mx::api::Bool::yes : mx::api::Bool::no;
        }
        note.userRequestedVoiceNumber = userVoiceNumber;
        note.tickTimePosition = context.timing.calcNearestMusicXmlDivisions(entryIt.getEffectiveElapsedDuration(/*global*/ true));
        note.durationData = createDurationData(context, entryInfo, entryIt.getEffectiveElapsedDuration(/*global*/ true),
            entryIt.getEffectiveActualDuration(/*global*/ true), entryIt.getEffectiveHidden());
        if (const auto stavesIt = context.partIdToStaves.find(context.currentPart->uniqueId); stavesIt != context.partIdToStaves.end()) {
            ASSERT_IF (staffIndex >= stavesIt->second.size()) {
                throw std::logic_error("Containing staff index is outside the current MusicXML part staff list.");
            }
            const auto containingStaffId = stavesIt->second[staffIndex];
            if (const auto noteStaffId = noteInfo.calcStaff(); noteStaffId != containingStaffId) {
                const auto noteStaffIt = std::find(stavesIt->second.begin(), stavesIt->second.end(), noteStaffId);
                if (noteStaffIt != stavesIt->second.end()) {
                    note.crossStaffIndex = static_cast<int>(std::distance(stavesIt->second.begin(), noteStaffIt));
                } else {
                    context.logMessage(LogMsg() << "Cross-staff note in entry " << entry->getEntryNumber() << " points to staff " << noteStaffId
                                                << ", which is not included in MusicXML part " << context.currentPart->uniqueId << ".",
                        MessageSeverity::Warning);
                }
            }
        }
        applyNoteheadData(note, noteInfo, entryNoteheads);
        if (noteIndex < tablaturePositions.size()) {
            applyTablatureData(context, note, noteInfo, tablaturePositions[noteIndex]);
        }
        if (includedPosition == 0) {
            note.beams = createBeamData(context, entryInfo);
            applyTupletData(note, entryInfo);
            applyLyrics(context, note, entryInfo);
        }
        if (entry->hasStem()) {
            const auto customStem = details::CustomStem::getForStem(entryInfo);
            if (customStem && customStem->calcIsHiddenStem()) {
                note.stem = mx::api::Stem::none;
            } else {
                const auto [freezeStem, upStem] = entryInfo.calcEntryStemSettings();
                if (freezeStem) {
                    note.stem = upStem ? mx::api::Stem::up : mx::api::Stem::down;
                } else if (hasVoice1Voice2 || hasMultipleLayers) {
                    /// @todo Ideally importers would infer these from independent voices, but explicit stems currently import better.
                    note.stem = entryInfo.calcUpStem() ? mx::api::Stem::up : mx::api::Stem::down;
                }
            }
        }
        applyMusicXmlTies(context, note, noteInfo);
        if (entryIt.getEffectiveHidden()) {
            note.printData.printObject = mx::api::Bool::no;
        } else if (entry->noLeger) {
            note.printLeger = mx::api::Bool::no;
        }
        if (includedPosition == 0) {
            rememberFirstNote(voice.notes.size());
        }
        rememberExactNote(noteInfo, voice.notes.size());
        voice.notes.emplace_back(note);
    }
    // After the loop, so that note-level marks can reach every note of the chord.
    const auto entryNotes = std::span(voice.notes).subspan(firstNoteInVoice);
    processArticulations(context, staff, entryNotes, entryInfo, isStaffValueSpecified);
    applyTremoloData(entryNotes.front(), entryInfo);
}

} // namespace

void deferPseudoTies(MusicXmlMusxMapping& context, const EntryInfoPtr& entryInfo, classify::PseudoTie::Type type)
{
    ASSERT_IF (!entryInfo) {
        return;
    }
    if (context.deferredPseudoTieKeys.emplace(entryInfo->getEntry()->getEntryNumber(), type).second) {
        context.deferredPseudoTies.emplace_back(entryInfo, type);
    }
}

void finalizePseudoTies(MusicXmlMusxMapping& context)
{
    using PseudoTieType = classify::PseudoTie::Type;
    for (const auto& [entryInfo, type] : context.deferredPseudoTies) {
        const auto entry = entryInfo->getEntry();
        if (type == PseudoTieType::TieEnd && entry->isHidden) {
            continue;
        }
        for (size_t noteIndex = 0; noteIndex < entry->notes.size(); ++noteIndex) {
            const NoteInfoPtr noteInfo(entryInfo, noteIndex);
            const auto locationIt = context.noteLocations.find(musicXmlNoteKey(entry->getEntryNumber(), noteInfo->getNoteId()));
            if (locationIt == context.noteLocations.end()) {
                continue;
            }
            auto* note = noteDataAt(context, locationIt->second);
            ASSERT_IF (!note) {
                continue;
            }
            switch (type) {
            case PseudoTieType::LaissezVibrer:
                if (note->isTieStart || note->tieLetRing || noteInfo.calcHasTieStart() || noteInfo.calcArpeggiatedTieInfo()) {
                    break;
                }
                if (const auto pseudoTieInfo = noteInfo.calcPseudoLvTieInfo()) {
                    auto& tieLetRing = note->tieLetRing.emplace();
                    tieLetRing.curveOrientation = enumConvert<mx::api::CurveOrientation>(pseudoTieInfo.direction);
                }
                break;
            case PseudoTieType::TieEnd:
                // A stand-in tie end is drawn into its note from the left, whether or not a jump leads
                // there. A note with a tie end of its own was handled by applyMusicXmlTies.
                if (noteInfo.calcHasTieEnd()) {
                    break;
                }
                if (const auto pseudoTieEnd = noteInfo.calcPseudoTieEndInfo()) {
                    recordJumpTieStarts(context, noteInfo);
                    if (!note->isTieStop) {
                        auto& partialTie = note->incomingPartialTie.emplace();
                        partialTie.curveOrientation = enumConvert<mx::api::CurveOrientation>(pseudoTieEnd.direction);
                    }
                }
                break;
            }
        }
    }
}

void finalizeJumpTies(MusicXmlMusxMapping& context)
{
    // A tie whose only end is reached through a jump has no following note to stop on, so it was
    // written as a let-ring tie. It joins two notes, so it leaves its note as a partial tie instead.
    // A note whose tie also reaches the note after it keeps that ordinary tie.
    for (const auto key : context.jumpTieStartKeys) {
        const auto locationIt = context.noteLocations.find(key);
        if (locationIt == context.noteLocations.end()) {
            continue;
        }
        auto* note = noteDataAt(context, locationIt->second);
        ASSERT_IF (!note) {
            continue;
        }
        if (!note->tieLetRing) {
            continue;
        }
        auto& partialTie = note->outgoingPartialTie.emplace();
        partialTie.curveOrientation = note->tieLetRing->curveOrientation;
        note->tieLetRing.reset();
    }
}

void createNotesForMeasureStaff(MusicXmlMusxMapping& context, mx::api::MeasureData& measure, mx::api::StaffData& staff,
    const MusxInstance<others::Measure>& musxMeasure, StaffCmper staffId, size_t measureIndex, size_t staffIndex)
{
    (void)measure;

    context.current.ottavasApplicableInMeasure = collectOttavasForMeasureStaff(context.document, context.forPartId, musxMeasure, staffId);
    const Fraction legacyPickupSpacer = musxMeasure->calcMinLegacyPickupSpacer(staffId);
    musx::dom::details::GFrameHoldContext staffMeasureContext(
        context.document, context.forPartId, staffId, musxMeasure->getCmper(), legacyPickupSpacer);
    if (!staffMeasureContext) {
        return;
    }

    /// @todo Honor Blank/BlankWithRests alternate notation by suppressing the affected entries and
    /// their attachments with print-object once its layer semantics have been mapped to MusicXML.
    const auto cuePlan = createCueStaffMeasurePlan(staffMeasureContext, context.denigmaContext->cueLayer);
    context.cuePlansByMeasureStaff.emplace(musicXmlMeasureStaffKey(musxMeasure->getCmper(), staffId), cuePlan);
    // An authored full-measure rest is moved to clear the cue, so without the cue it belongs at its default position.
    const bool floatFullMeasureRest = cuePlan.content == CueMeasureContent::CuesOnly && cuePlan.visibleCueLayers.empty();
    const auto layerVoices = staffMeasureContext.calcVoices();
    const bool hasMultipleLayers = layerVoices.size() > 1;
    for (const auto& [layer, numVoice2Entries] : layerVoices) {
        const bool isCue = cuePlan.isCueLayer(layer);
        const int maxVoice = numVoice2Entries ? 2 : 1;
        const auto entryFrame = staffMeasureContext.createEntryFrame(layer);
        ASSERT_IF (!entryFrame) {
            continue;
        }
        const bool usesV1V2 = numVoice2Entries && entryFrame->getFirstInterpretedIterator(2);
        for (int voiceNumber = 1; voiceNumber <= maxVoice; ++voiceNumber) {
            const int userVoiceNumber = musicXmlVoiceNumber(staffIndex, layer, voiceNumber);
            auto& voice = staff.voices[userVoiceNumber - 1];
            for (auto entryIt = entryFrame->getFirstInterpretedIterator(voiceNumber); entryIt; entryIt = entryIt.getNext()) {
                if (entryIt.calcIsPastLogicalEndOfFrame()) {
                    break;
                }
                if (isCue && !musx::util::Cue::calcIsVisibleInRequestedContext(entryIt.getEntryInfo())) {
                    continue;
                }
                appendEntryNotes(context, staff, voice, entryIt, musxMeasure, userVoiceNumber, measureIndex, staffIndex, hasMultipleLayers, usesV1V2,
                    isCue, measure.staves.size() > 1, floatFullMeasureRest);
            }
        }
    }
}

int syntheticRestVoiceNumber(const mx::api::PartData& part, size_t staffIndex)
{
    int voiceNumber = musicXmlVoiceNumber(staffIndex, 0, 1);
    bool foundRealVoice = false;
    for (const auto& measure : part.measures) {
        if (staffIndex >= measure.staves.size()) {
            continue;
        }
        for (const auto& [voiceIndex, voice] : measure.staves[staffIndex].voices) {
            if (!voice.notes.empty() && (!foundRealVoice || voiceIndex + 1 < voiceNumber)) {
                voiceNumber = voiceIndex + 1;
                foundRealVoice = true;
            }
        }
    }
    return voiceNumber;
}

void finalizeEmptyMeasureRests(MusicXmlMusxMapping& context, mx::api::PartData& part, const std::vector<StaffCmper>& staffIds)
{
    const auto musxMeasures = context.document->getOthers()->getArray<others::Measure>(context.forPartId);
    ASSERT_IF (part.measures.size() != musxMeasures.size()) {
        throw std::logic_error("MusicXML and Finale measure counts differ while finalizing empty measure rests.");
    }

    auto syntheticVoiceNumbers = std::vector<int>{};
    syntheticVoiceNumbers.reserve(staffIds.size());
    for (size_t staffIndex = 0; staffIndex < staffIds.size(); ++staffIndex) {
        syntheticVoiceNumbers.emplace_back(syntheticRestVoiceNumber(part, staffIndex));
    }

    for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
        auto& measure = part.measures[measureIndex];
        ASSERT_IF (measure.staves.size() != staffIds.size()) {
            throw std::logic_error("MusicXML staff count changed while finalizing empty measure rests.");
        }
        for (size_t staffIndex = 0; staffIndex < staffIds.size(); ++staffIndex) {
            auto& staff = measure.staves[staffIndex];
            const bool hasNotes = std::ranges::any_of(staff.voices, [](const auto& item) { return !item.second.notes.empty(); });
            if (hasNotes) {
                continue;
            }
            const int userVoiceNumber = syntheticVoiceNumbers[staffIndex];
            const auto& musxMeasure = musxMeasures[measureIndex];
            addSyntheticFullMeasureRest(context, staff, musxMeasure, staffIds[staffIndex], userVoiceNumber);
        }
    }
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
