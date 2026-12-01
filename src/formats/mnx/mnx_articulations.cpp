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
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "core/element_ids.h"
#include "denigma/classify/articulations.h"
#include "mnx.h"
#include "mnx_formatted_text.h"
#include "mnx_gaps.h"
#include "mnx_mapping.h"

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

std::optional<mnxdom::Fermata> makeFermata(
    const classify::articulation::Fermata& fermata, const classify::GlyphStyle& glyphStyle, VerticalPlacement placement)
{
    if (placement == VerticalPlacement::NotApplicable) {
        return std::nullopt;
    }

    mnxdom::Fermata result;
    result.set_or_clear_symbol(enumConvert<mnxdom::FermataSymbol>(fermata.shape));
    result.set_or_clear_duration(enumConvert<mnxdom::FermataDuration>(fermata.duration));
    result.set_or_clear_placement(enumConvert<mnxdom::Placement>(placement));
    result.set_or_clear_pointing(enumConvert<mnxdom::MarkingUpDownAuto>(glyphStyle.placement));
    return result;
}

mnxdom::sequence::BreathMark makeBreathMark(const classify::articulation::BreathMark& breathMark, VerticalPlacement placement)
{
    mnxdom::sequence::BreathMark result;
    result.set_or_clear_symbol(enumConvert<mnxdom::BreathMarkSymbol>(breathMark.type));
    result.set_or_clear_placement(enumConvert<mnxdom::Placement>(placement));
    return result;
}

mnxdom::sequence::Caesura makeCaesura(const classify::articulation::Caesura& caesura)
{
    constexpr unsigned singleStroke = 1;
    constexpr unsigned doubleStroke = 2;
    mnxdom::sequence::Caesura result;
    result.set_or_clear_shape(enumConvert<mnxdom::CaesuraShape>(caesura.type));
    switch (caesura.type) {
    case classify::articulation::Caesura::Type::SingleStroke: result.set_or_clear_marks(singleStroke); break;
    case classify::articulation::Caesura::Type::Chant: result.set_or_clear_marks(singleStroke); break;
    default: result.set_or_clear_marks(doubleStroke); break;
    }
    return result;
}

static std::optional<NoteInfoPtr> findArepggioBoundaryNote(const EntryInfoPtr& entryInfo, bool topNote)
{
    if (!entryInfo) {
        return std::nullopt;
    }
    const auto entry = entryInfo->getEntry();
    for (size_t noteIndex = 0; noteIndex < entry->notes.size(); ++noteIndex) {
        NoteInfoPtr note(entryInfo, noteIndex);
        if (topNote ? note.calcIsTop() : note.calcIsBottom()) {
            return note;
        }
    }
    return std::nullopt;
}

static std::optional<std::string> findMnxPartForNote(const MnxMusxMappingPtr& context, const NoteInfoPtr& note)
{
    const auto it = context->inst2Part.find(note.calcStaff());
    if (it == context->inst2Part.end()) {
        return std::nullopt;
    }
    return it->second;
}

static bool noteIsInCurrentPart(const MnxMusxMappingPtr& context, const NoteInfoPtr& note)
{
    return context->mnxPartStaffFromStaff(note.calcStaff()).has_value();
}

static std::optional<NoteInfoPtr> findArpeggioBoundaryNoteInCurrentPart(
    const MnxMusxMappingPtr& context, const EntryInfoPtr& preferredEntry, const EntryInfoPtr& fallbackEntry, bool topNote)
{
    auto findInEntry = [&](const EntryInfoPtr& entryInfo) -> std::optional<NoteInfoPtr> {
        if (!entryInfo) {
            return std::nullopt;
        }
        const auto entry = entryInfo->getEntry();
        if (topNote) {
            for (size_t noteIndex = entry->notes.size(); noteIndex-- > 0;) {
                NoteInfoPtr note(entryInfo, noteIndex);
                if (noteIsInCurrentPart(context, note)) {
                    return note;
                }
            }
        } else {
            for (size_t noteIndex = 0; noteIndex < entry->notes.size(); ++noteIndex) {
                NoteInfoPtr note(entryInfo, noteIndex);
                if (noteIsInCurrentPart(context, note)) {
                    return note;
                }
            }
        }
        return std::nullopt;
    };

    if (auto note = findInEntry(preferredEntry)) {
        return note;
    }
    return findInEntry(fallbackEntry);
}

/// The grace index that places a marking at @p entryInfo: its reverse grace index for a grace note, zero for a main
/// note that grace notes precede, and none otherwise.
static std::optional<unsigned> calcEntryGraceIndex(const EntryInfoPtr& entryInfo)
{
    if (entryInfo->graceIndex) {
        return entryInfo.calcReverseGraceIndex();
    }
    if (auto prevEntry = entryInfo.getPreviousSameV(); prevEntry && prevEntry->graceIndex) {
        return 0;
    }
    return std::nullopt;
}

static void setArpeggioGraceIndex(mnxdom::RhythmicPosition position, const musx::util::ArpeggioSpanCandidate& candidate)
{
    if (const auto graceIndex = calcEntryGraceIndex(candidate.sourceEntry)) {
        position.set_graceIndex(*graceIndex);
    }
}

static void appendArpeggio(const NoteInfoPtr& topNote, const NoteInfoPtr& bottomNote, mnxdom::part::Measure& mnxPartMeasure,
    const musx::util::ArpeggioSpanCandidate& candidate)
{
    const auto startId = [&]() -> std::string {
        switch (candidate.direction) {
        case musx::util::ArpeggioDirection::Down: return core::calcNoteId(topNote);
        case musx::util::ArpeggioDirection::Auto:
        case musx::util::ArpeggioDirection::Up: return core::calcNoteId(bottomNote);
        }
        ASSERT_IF (true) {
            throw std::logic_error("Unhandled arpeggio direction.");
        }
        return {};
    }();
    const auto endId = [&]() -> std::string {
        switch (candidate.direction) {
        case musx::util::ArpeggioDirection::Down: return core::calcNoteId(bottomNote);
        case musx::util::ArpeggioDirection::Auto:
        case musx::util::ArpeggioDirection::Up: return core::calcNoteId(topNote);
        }
        ASSERT_IF (true) {
            throw std::logic_error("Unhandled arpeggio direction.");
        }
        return {};
    }();

    auto mnxArpeggio = mnxPartMeasure.ensure_arpeggios().append(
        mnxFractionFromFraction(candidate.sourceEntry.calcGlobalElapsedDuration()), mnxdom::IdPair::make(startId, endId));
    setArpeggioGraceIndex(mnxArpeggio.position(), candidate);

    switch (candidate.direction) {
    case musx::util::ArpeggioDirection::Auto: mnxArpeggio.set_or_clear_direction(mnxdom::MarkingUpDownAuto::Auto); break;
    case musx::util::ArpeggioDirection::Up: mnxArpeggio.set_or_clear_direction(mnxdom::MarkingUpDownAuto::Up); break;
    case musx::util::ArpeggioDirection::Down: mnxArpeggio.set_or_clear_direction(mnxdom::MarkingUpDownAuto::Down); break;
    }

    switch (candidate.arrow) {
    case musx::util::ArpeggioArrow::Auto:
    case musx::util::ArpeggioArrow::None: mnxArpeggio.set_or_clear_arrow(false); break;
    case musx::util::ArpeggioArrow::Up:
    case musx::util::ArpeggioArrow::Down: mnxArpeggio.set_or_clear_arrow(true); break;
    }
}

static void appendNonArpeggio(const NoteInfoPtr& topNote, const NoteInfoPtr& bottomNote, mnxdom::part::Measure& mnxPartMeasure,
    const musx::util::ArpeggioSpanCandidate& candidate)
{
    auto mnxNonArpeggio = mnxPartMeasure.ensure_nonArpeggios().append(mnxFractionFromFraction(candidate.sourceEntry.calcGlobalElapsedDuration()),
        mnxdom::IdPair::make(core::calcNoteId(bottomNote), core::calcNoteId(topNote)));
    setArpeggioGraceIndex(mnxNonArpeggio.position(), candidate);
}

static void appendArpeggioOrNonArpeggio(const NoteInfoPtr& topNote, const NoteInfoPtr& bottomNote, mnxdom::part::Measure& mnxPartMeasure,
    const musx::util::ArpeggioSpanCandidate& candidate)
{
    using SpanType = musx::util::ArpeggioSpanType;
    switch (candidate.type) {
    case SpanType::Normal: appendArpeggio(topNote, bottomNote, mnxPartMeasure, candidate); break;
    case SpanType::Bracket: appendNonArpeggio(topNote, bottomNote, mnxPartMeasure, candidate); break;
    }
}

void appendArpeggioCandidate(const MnxMusxMappingPtr& context, mnxdom::part::Measure&, const musx::util::ArpeggioSpanCandidate& candidate)
{
    const auto topNote = findArepggioBoundaryNote(candidate.topEntry, true);
    const auto bottomNote = findArepggioBoundaryNote(candidate.bottomEntry, false);
    if (!topNote || !bottomNote) {
        context->logMessage(LogMsg() << "skipping arpeggio because its note span could not be resolved.", MessageSeverity::Warning);
        return;
    }

    if (context->deferredArpeggioKeys.emplace(candidate.key()).second) {
        context->deferredArpeggios.push_back(candidate);
    }
}

static std::vector<std::string> findAffectedMnxPartsForArpeggio(const MnxMusxMappingPtr& context, const musx::util::ArpeggioSpanCandidate& candidate)
{
    std::vector<std::string> result;
    std::unordered_set<std::string> seen;
    auto collectEntryParts = [&](const EntryInfoPtr& entryInfo) {
        if (!entryInfo) {
            return;
        }
        const auto entry = entryInfo->getEntry();
        for (size_t noteIndex = 0; noteIndex < entry->notes.size(); ++noteIndex) {
            NoteInfoPtr note(entryInfo, noteIndex);
            if (auto partId = findMnxPartForNote(context, note); partId && seen.emplace(partId.value()).second) {
                result.push_back(partId.value());
            }
        }
    };
    collectEntryParts(candidate.topEntry);
    collectEntryParts(candidate.bottomEntry);
    return result;
}

static bool appendDeferredArpeggioToPart(
    const MnxMusxMappingPtr& context, const std::string& partId, const musx::util::ArpeggioSpanCandidate& candidate)
{
    const auto partIt = context->part2Inst.find(partId);
    if (partIt == context->part2Inst.end() || partIt->second.empty()) {
        return false;
    }

    auto savedPartStaves = context->currPartStaves;
    auto savedMeas = context->current.meas;
    auto savedStaff = context->current.staff;
    context->currPartStaves = partIt->second;
    context->current.meas = candidate.sourceEntry.getMeasure();
    context->current.staff = context->currPartStaves.front();

    const auto splitTopNote = findArpeggioBoundaryNoteInCurrentPart(context, candidate.topEntry, candidate.bottomEntry, true);
    const auto splitBottomNote = findArpeggioBoundaryNoteInCurrentPart(context, candidate.bottomEntry, candidate.topEntry, false);

    context->currPartStaves = savedPartStaves;
    context->current.meas = savedMeas;
    context->current.staff = savedStaff;

    if (!splitTopNote || !splitBottomNote) {
        return false;
    }
    const auto splitTopPart = findMnxPartForNote(context, splitTopNote.value());
    const auto splitBottomPart = findMnxPartForNote(context, splitBottomNote.value());
    if (!splitTopPart || !splitBottomPart || splitTopPart.value() != partId || splitBottomPart.value() != partId) {
        return false;
    }

    auto parts = context->mnxDocument->parts();
    for (size_t partIndex = 0; partIndex < parts.size(); ++partIndex) {
        auto part = parts[partIndex];
        if (!part.id() || part.id().value() != partId) {
            continue;
        }
        auto measures = part.measures();
        const auto measureIndex = static_cast<size_t>(candidate.sourceEntry.getMeasure() - 1);
        if (measureIndex >= measures.size()) {
            return false;
        }
        auto mnxMeasure = measures.at(measureIndex);
        appendArpeggioOrNonArpeggio(splitTopNote.value(), splitBottomNote.value(), mnxMeasure, candidate);
        return true;
    }
    return false;
}

void finalizeArpeggios(const MnxMusxMappingPtr& context)
{
    for (const auto& candidate : context->deferredArpeggios) {
        const auto topNote = findArepggioBoundaryNote(candidate.topEntry, true);
        const auto bottomNote = findArepggioBoundaryNote(candidate.bottomEntry, false);
        if (!topNote || !bottomNote) {
            context->logMessage(LogMsg() << "skipping arpeggio because its note span could not be resolved.", MessageSeverity::Warning);
            continue;
        }

        const auto topPart = findMnxPartForNote(context, topNote.value());
        const auto bottomPart = findMnxPartForNote(context, bottomNote.value());
        if (!topPart || !bottomPart) {
            context->logMessage(
                LogMsg() << "skipping arpeggio because its note span includes a staff that is not assigned to an MNX part.", MessageSeverity::Info);
            continue;
        }

        std::vector<std::string> targetParts;
        if (topPart.value() == bottomPart.value()) {
            targetParts.push_back(topPart.value());
        } else {
            targetParts = findAffectedMnxPartsForArpeggio(context, candidate);
            context->logMessage(LogMsg() << "splitting arpeggio across MNX part boundary into " << mnxPartDisplayList(context, targetParts) << ".",
                MessageSeverity::Verbose);
        }

        bool emittedAny = false;
        for (const auto& partId : targetParts) {
            emittedAny = appendDeferredArpeggioToPart(context, partId, candidate) || emittedAny;
        }
        if (!emittedAny) {
            context->logMessage(LogMsg() << "skipping arpeggio because no valid MNX part span could be resolved.", MessageSeverity::Warning);
        }
    }
}

static std::optional<mnxdom::sequence::EventMarkingBase> createEventMarking(
    mnxdom::sequence::EventMarkings mnxMarkings, const classify::articulation::ArticulationMark& mark)
{
    const auto setPointing = [&](auto marking) -> mnxdom::sequence::EventMarkingBase {
        marking.set_or_clear_pointing(enumConvert<mnxdom::MarkingUpDownAuto>(mark.glyphStyle.placement));
        return marking;
    };

    switch (mark.type) {
    case classify::articulation::ArticulationMark::Type::Accent: return mnxMarkings.ensure_accent();
    case classify::articulation::ArticulationMark::Type::SoftAccent: return mnxMarkings.ensure_softAccent();
    case classify::articulation::ArticulationMark::Type::Spiccato: return mnxMarkings.ensure_spiccato();
    case classify::articulation::ArticulationMark::Type::Staccatissimo: return mnxMarkings.ensure_staccatissimo();
    case classify::articulation::ArticulationMark::Type::Staccato: return mnxMarkings.ensure_staccato();
    case classify::articulation::ArticulationMark::Type::Stress: return mnxMarkings.ensure_stress();
    case classify::articulation::ArticulationMark::Type::StrongAccent: return setPointing(mnxMarkings.ensure_strongAccent());
    case classify::articulation::ArticulationMark::Type::Tenuto: return mnxMarkings.ensure_tenuto();
    case classify::articulation::ArticulationMark::Type::Unstress: return mnxMarkings.ensure_unstress();
    default: break;
    }
    return std::nullopt;
}

static std::optional<mnxdom::sequence::EventMarkingBase> createEventMarking(
    mnxdom::sequence::EventMarkings mnxMarkings, const classify::articulation::TechniqueMark& mark)
{
    switch (mark.type) {
    case classify::articulation::TechniqueMark::Type::DownBow: return mnxMarkings.ensure_bowDirection(mnxdom::MarkingUpDown::Down);
    case classify::articulation::TechniqueMark::Type::UpBow: return mnxMarkings.ensure_bowDirection(mnxdom::MarkingUpDown::Up);
    default: break;
    }
    return std::nullopt;
}

static void appendNoteSlide(mnxdom::sequence::Event& mnxEvent, const classify::articulation::NoteSlide& slide)
{
    const auto mnxNotes = mnxEvent.notes();
    if (!slide.note || !mnxNotes) {
        return;
    }
    const auto noteId = core::calcNoteId(slide.note);
    for (size_t x = 0; x < mnxNotes->size(); x++) {
        auto mnxNote = mnxNotes->at(x);
        if (mnxNote.id_or("") != noteId) {
            continue;
        }
        auto mnxMarkings = mnxNote.ensure_markings();
        switch (slide.type) {
        case classify::articulation::NoteSlide::Type::Scoop: mnxMarkings.ensure_slideIn(mnxdom::SlideIntoNoteType::Scoop); break;
        case classify::articulation::NoteSlide::Type::Plop: mnxMarkings.ensure_slideIn(mnxdom::SlideIntoNoteType::Plop); break;
        case classify::articulation::NoteSlide::Type::Falloff: mnxMarkings.ensure_slideOut(mnxdom::SlideOutOfNoteType::Falloff); break;
        case classify::articulation::NoteSlide::Type::Doit: mnxMarkings.ensure_slideOut(mnxdom::SlideOutOfNoteType::Doit); break;
        }
        return;
    }
}

/// Encloses the note, kit note, or rest of the event that the enclosure surrounds. Returns false when the event has
/// no such target.
static bool appendBracketEnclosure(mnxdom::sequence::Event& mnxEvent, const classify::articulation::BracketEnclosure& enclosure)
{
    const auto symbol = enumConvert<mnxdom::BracketEnclosureSymbol>(enclosure.type);
    if (!enclosure.note) {
        if (auto mnxRest = mnxEvent.rest()) {
            mnxRest->ensure_markings().ensure_enclosure(symbol);
            return true;
        }
        return false;
    }
    const auto noteId = core::calcNoteId(enclosure.note);
    const auto encloseIn = [&](auto mnxNotes) {
        if (mnxNotes) {
            for (size_t x = 0; x < mnxNotes->size(); x++) {
                if (auto mnxNote = mnxNotes->at(x); mnxNote.id_or("") == noteId) {
                    mnxNote.ensure_markings().ensure_enclosure(symbol);
                    return true;
                }
            }
        }
        return false;
    };
    // The enclosed note is either a regular note or a kit note, so it is looked for in each list.
    if (encloseIn(mnxEvent.notes())) {
        return true;
    }
    return encloseIn(mnxEvent.kitNotes());
}

/// Exports an articulation MNX has no marking for. A character is drawn as positioned text at the event, with a
/// partial gap for what text loses; anything else is a complete gap on the event. (See design-decisions.md.)
static void appendArticulationFallback(const MnxMusxMappingPtr& context, mnxdom::part::Measure& mnxMeasure, const EntryInfoPtr& entryInfo,
    const classify::ArticulationClassification& classification)
{
    auto* const gaps = gapCollectorFor(context);
    const auto& symbol = classification.symbol;
    if (!symbol || symbol->isShape || !symbol->font || !classification.assignment) {
        if (gaps) {
            gaps->add({core::calcEventId(entryInfo), std::nullopt, std::nullopt}, classification);
        }
        return;
    }
    classify::text::Run run;
    run.text = musx::util::EnigmaString::toU8(symbol->font->calcDrawnCharacter(symbol->character));
    run.font = symbol->font->resolve();
    if (classification.glyphName) {
        run.glyphNames.push_back(*classification.glyphName);
    }
    classify::FormattedText text;
    text.plainText = run.text;
    text.runs.push_back(std::move(run));

    const auto id = core::calcArticulationId(classification.assignment, entryInfo);
    auto positioned = mnxMeasure.ensure_text().append();
    context->mnxDocument->assignId(positioned, id);
    positioned.set_or_clear_type(mnxdom::TextType::General);
    const auto mnxStaffNumber = context->currPartStaves.size() > 1 ? context->mnxPartStaffFromStaff(entryInfo.getStaff()) : std::optional<int>{};
    // The mark belongs to its event, so it is limited to the event's voice.
    const auto voice = context->current.voice.empty() ? std::optional<std::string>{} : std::optional<std::string>{context->current.voice};
    setMultiStaffPosition(positioned, mnxStaffNumber, classification.placement, voice, MnxStaffPolicy::AlwaysInMultistaff);
    const auto elapsed = entryInfo.calcGlobalElapsedDuration();
    const auto graceIndex = calcEntryGraceIndex(entryInfo);
    if (elapsed != 0 || graceIndex) {
        auto position = positioned.ensure_position(mnxFractionFromFraction(elapsed));
        if (graceIndex) {
            position.set_graceIndex(*graceIndex);
        }
    }
    setFormattedText(positioned.text(), text, id, *context->mnxDocument, gaps);
    if (gaps) {
        gaps->add({id, std::nullopt, std::nullopt}, classification, classify::GapExtent::Partial);
    }
}

void processArticulations(const MnxMusxMappingPtr& context, mnxdom::sequence::Event& mnxEvent, const EntryInfoPtr& musxEntryInfo)
{
    auto mnxPartMeasure = mnxEvent.getEnclosingElement<mnxdom::part::Measure>();
    ASSERT_IF (!mnxPartMeasure) {
        context->logMessage(LogMsg() << "no part measure exists for " << mnxEvent.dump(4), MessageSeverity::Warning);
        return;
    }
    /// @todo Include hidden assignments if MNX provides visibility options.
    for (const auto& classification : classify::classifyArticulations(musxEntryInfo, {.includeHidden = false})) {
        if (classification) {
            std::visit(
                [&](const auto& classified) {
                    using Value = std::decay_t<decltype(classified)>;
                    if constexpr (std::is_same_v<Value, classify::articulation::Fermata>) {
                        if (auto mnxFermata = makeFermata(classified, classified.glyphStyle, classification.placement)) {
                            mnxEvent.set_fermata(mnxFermata.value());
                        } else {
                            appendArticulationFallback(context, mnxPartMeasure.value(), musxEntryInfo, classification);
                        }
                    } else if constexpr (std::is_same_v<Value, classify::articulation::BreathMark>) {
                        mnxEvent.ensure_markings().set_breath(makeBreathMark(classified, classification.placement));
                    } else if constexpr (std::is_same_v<Value, classify::articulation::Caesura>) {
                        mnxEvent.ensure_markings().set_caesura(makeCaesura(classified));
                    } else if constexpr (std::is_same_v<Value, classify::articulation::Arpeggio>) {
                        if (classified.candidate) {
                            appendArpeggioCandidate(context, mnxPartMeasure.value(), classified.candidate.value());
                        }
                    } else if constexpr (std::is_same_v<Value, classify::articulation::VerticalEntryBracket>) {
                        if (auto candidate = musx::util::calcNonArpeggioSpanForAssignment(musxEntryInfo, classification.assignment)) {
                            appendArpeggioCandidate(context, mnxPartMeasure.value(), candidate.value());
                        }
                    } else if constexpr (std::is_same_v<Value, classify::PseudoTie>) {
                        // Pseudo ties are processed by createTies at the note level.
                    } else if constexpr (std::is_same_v<Value, classify::articulation::Tremolo>) {
                        auto mnxMarkings = mnxEvent.ensure_markings();
                        auto mnxMarking = mnxMarkings.ensure_tremolo(classified.marks);
                        mnxMarking.set_or_clear_placement(enumConvert<mnxdom::Placement>(classification.placement));
                    } else if constexpr (std::is_same_v<Value, classify::articulation::ArticulationMarks>) {
                        for (const auto& mark : classified.marks) {
                            auto mnxMarkings = mnxEvent.ensure_markings();
                            if (auto mnxMarking = createEventMarking(mnxMarkings, mark)) {
                                mnxMarking->set_or_clear_placement(enumConvert<mnxdom::Placement>(classification.placement));
                            }
                        }
                    } else if constexpr (std::is_same_v<Value, classify::articulation::NoteSlide>) {
                        appendNoteSlide(mnxEvent, classified);
                    } else if constexpr (std::is_same_v<Value, classify::articulation::BracketEnclosure>) {
                        if (appendBracketEnclosure(mnxEvent, classified)) {
                            return;
                        }
                        if (auto* const gaps = gapCollectorFor(context)) {
                            const auto anchorId = classified.note ? core::calcNoteId(classified.note) : core::calcEventId(musxEntryInfo);
                            gaps->add({anchorId, std::nullopt, std::nullopt}, classification);
                        }
                    } else if constexpr (std::is_same_v<Value, classify::articulation::TechniqueMark>) {
                        auto mnxMarkings = mnxEvent.ensure_markings();
                        if (auto mnxMarking = createEventMarking(mnxMarkings, classified)) {
                            mnxMarking->set_or_clear_placement(enumConvert<mnxdom::Placement>(classification.placement));
                        } else {
                            appendArticulationFallback(context, mnxPartMeasure.value(), musxEntryInfo, classification);
                        }
                    } else if constexpr (std::is_same_v<Value, classify::articulation::HarmonMute>
                                         || std::is_same_v<Value, classify::articulation::PluckedDamp>
                                         || std::is_same_v<Value, classify::articulation::StringMute>
                                         || std::is_same_v<Value, classify::articulation::Ornament>
                                         || std::is_same_v<Value, classify::articulation::AccordionRegistration>
                                         || std::is_same_v<Value, classify::articulation::StrumArrow>
                                         || std::is_same_v<Value, classify::articulation::OtherMark>
                                         || std::is_same_v<Value, classify::articulation::UnrecognizedMark>) {
                        /// @todo Export each of these with its own marking as MNX gains one.
                        appendArticulationFallback(context, mnxPartMeasure.value(), musxEntryInfo, classification);
                    }
                },
                classification.value);
        }
    }
}

void processArticulations(
    [[maybe_unused]] const MnxMusxMappingPtr& context, mnxdom::sequence::FullMeasureRest& mnxFullMeasureRest, const EntryInfoPtr& musxEntryInfo)
{
    for (const auto& classification : classify::classifyArticulations(musxEntryInfo, {.includeHidden = false})) {
        if (classification) {
            std::visit(
                [&](const auto& classified) {
                    using Value = std::decay_t<decltype(classified)>;
                    if constexpr (std::is_same_v<Value, classify::articulation::Fermata>) {
                        if (const auto mnxFermata = makeFermata(classified, classified.glyphStyle, classification.placement)) {
                            mnxFullMeasureRest.set_fermata(mnxFermata.value());
                        }
                    } else if constexpr (std::is_same_v<Value, classify::articulation::BracketEnclosure>) {
                        mnxFullMeasureRest.ensure_markings().ensure_enclosure(enumConvert<mnxdom::BracketEnclosureSymbol>(classified.type));
                    }
                },
                classification.value);
        }
    }
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
