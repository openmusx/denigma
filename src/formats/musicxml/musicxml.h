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
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/denigma.h"
#include "denigma/classify/entries.h"
#include "denigma/classify/expressions.h"
#include "denigma/classify/percussion.h"
#include "denigma/classify/staff_states.h"
#include "musicxml_mapping.h"
#include "mx/api/AccordionRegistrationData.h"
#include "mx/api/DirectionData.h"
#include "mx/api/ForPartData.h"
#include "mx/api/MarkData.h"
#include "mx/api/MeasureData.h"
#include "mx/api/NoteData.h"
#include "mx/api/SoundID.h"
#include "mx/api/StaffData.h"
#include "mx/api/TempoData.h"
#include "mx/api/TransposeData.h"

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

template <typename ToEnum, typename FromEnum>
ToEnum enumConvert(FromEnum);

inline std::string createPartId(int partNumber)
{
    return "P" + std::to_string(partNumber);
}

/// The id of the instrument a part's staff names, which plays every note that names no kit piece.
inline std::string createPartInstrumentId(const std::string& partId)
{
    return partId + "-I1";
}

/// The id of the kit piece instrument that plays @p sound in part @p partId. It is built from the
/// percussion note type and its copy number, so it leads back to the note type in the source document.
inline std::string createPercussionInstrumentId(const std::string& partId, const classify::percussion::SoundIdentity& sound)
{
    std::string result = partId + "-pn" + std::to_string(sound.baseNoteTypeId);
    if (sound.orderId) {
        // The first copy of a note type has no number, so later copies count from 2, as Finale names them.
        result += "o" + std::to_string(sound.orderId + 1);
    }
    return result;
}

/// The id of the instrument that plays MIDI key @p midiKey in part @p partId, for a percussion staff note
/// its percussion map does not assign. The key counts from 0, as Finale numbers it.
inline std::string createPercussionMidiKeyInstrumentId(const std::string& partId, int midiKey)
{
    return partId + "-M" + std::to_string(midiKey);
}

inline int musicXmlVoiceNumber(size_t staffIndex, musx::dom::LayerIndex layer, int v1v2)
{
    constexpr int v1v2StreamsPerLayer = 2;
    constexpr int finaleLayersPerStaff = 4;
    constexpr int voicesPerStaff = finaleLayersPerStaff * v1v2StreamsPerLayer;
    return (static_cast<int>(staffIndex) * voicesPerStaff) + (static_cast<int>(layer) * v1v2StreamsPerLayer) + v1v2;
}

/// Reserved per-staff voice for the hidden anchor rests that host floating (beat-attached)
/// curve endpoints with no coinciding entry. The base sits far above anything
/// musicXmlVoiceNumber can produce, and the distinctive number range marks the anchors
/// as synthetic in the emitted MusicXML.
inline int musicXmlFloatingAnchorVoiceNumber(size_t staffIndex)
{
    constexpr int floatingAnchorVoiceBase = 1000;
    return floatingAnchorVoiceBase + static_cast<int>(staffIndex) + 1;
}

struct MusicXmlInstrumentSound
{
    mx::api::SoundID soundId{};
    musx::dom::SoloOrEnsemble soloOrEnsemble{};
};

std::optional<MusicXmlInstrumentSound> musicXmlInstrumentSoundFromUuid(std::string_view instUuid);

/// Returns the id of the current part's instrument for the kit piece @p percussionNote plays, adding the
/// instrument to the part the first time a note plays it. A note its percussion map does not assign plays
/// an instrument for its MIDI key. Returns no value for a percussion note whose note type Finale does not
/// know, or that the note's playback device does not play; the part's own instrument stands for those.
std::optional<std::string> ensurePercussionInstrument(MusicXmlMusxMapping& context, const classify::PercussionNoteClassification& percussionNote);

/// Names the part's own instrument on every note of @p part that names no instrument, once the part has
/// kit pieces. MusicXML expects every note of a part with more than one instrument to name the ones that play it.
void assignPartInstrumentToUnassignedNotes(mx::api::PartData& part);

/// How a staff's transposition is exported: not at all, as a transposition of the file's own
/// notation, or, in a concert score, as the transposition of the part made from it.
using MusicXmlTransposition = std::variant<std::monostate, mx::api::TransposeData, mx::api::ForPartData>;

/// Classifies @p transposition for export. @p staff is the effective staff where it applies.
MusicXmlTransposition createMusicXmlTransposition(const MusicXmlMusxMapping& context, const classify::staff_state::Transposition& transposition,
    const musx::dom::MusxInstance<musx::dom::others::StaffComposite>& staff);

/// Instrument names as exported for a part whose top staff is @p staff.
struct MusicXmlPartNames
{
    std::string fullName;        ///< Trimmed full name, which may contain line breaks.
    std::string abbreviatedName; ///< Trimmed abbreviated name, which may contain line breaks.
    bool isVisible{};            ///< Whether the names are shown in the exported score or part.

    bool operator==(const MusicXmlPartNames&) const = default;
};

MusicXmlPartNames musicXmlPartNames(const MusicXmlMusxMapping& context, const musx::dom::MusxInstance<musx::dom::others::StaffComposite>& staff);
mx::api::MarkData musicXmlMark(mx::api::MarkType type, musx::dom::VerticalPlacement placement);
mx::api::MarkType musicXmlFermataType(const classify::articulation::Fermata& fermata);
mx::api::NoteData* noteDataAt(MusicXmlMusxMapping& context, const MusicXmlNoteLocation& location);
double musicXmlQuarterNotesPerMinute(double beatsPerMinute, musx::dom::Edu beatUnitEdu);
mx::api::HorizontalAlignment musicXmlHorizontalAlignmentForTextExpression(
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment);
mx::api::HorizontalAlignment musicXmlJustifyForTextExpression(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment);
mx::api::TempoData musicXmlMetronomeMark(const MusicXmlMusxMapping& context,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment, const classify::ExpressionClassification& classification);
/// Converts a classified Finale harp diagram to ordered MusicXML pedal tunings.
mx::api::HarpPedalsData musicXmlHarpPedals(const classify::expression::HarpDiagram& diagram);
/// Converts a classified Finale accordion registration when MusicXML can represent all its dots.
std::optional<mx::api::AccordionRegistrationData> musicXmlAccordionRegistration(const classify::articulation::AccordionRegistration& registration,
    musx::dom::VerticalPlacement placement = musx::dom::VerticalPlacement::NotApplicable);
mx::api::ScoreData createMusicXmlDocument(const CommandInputData& inputData, const DenigmaContext& denigmaContext,
    const musx::dom::MusxInstance<musx::dom::others::PartDefinition>& part = nullptr);

void createDefaults(const MusicXmlMusxMapping& context);
void createMeasures(MusicXmlMusxMapping& context);
void createMetaData(const MusicXmlMusxMapping& context);
void processPageTexts(const MusicXmlMusxMapping& context);
void createNotesForMeasureStaff(MusicXmlMusxMapping& context, mx::api::MeasureData& measure, mx::api::StaffData& staff,
    const musx::dom::MusxInstance<musx::dom::others::Measure>& musxMeasure, musx::dom::StaffCmper staffId, size_t measureIndex, size_t staffIndex);
int syntheticRestVoiceNumber(const mx::api::PartData& part, size_t staffIndex);
void finalizeEmptyMeasureRests(MusicXmlMusxMapping& context, mx::api::PartData& part, const std::vector<musx::dom::StaffCmper>& staffIds);
void createParts(MusicXmlMusxMapping& context);
/// True when the expression assignment uses Finale's floating TOP staff, which draws the expression
/// on the top staff of every system. MusicXML expresses that as `<direction system="only-top">`.
bool isTopStaffAssignment(const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment);
std::vector<mx::api::DirectionData> createDynamicExpressionDirections(MusicXmlMusxMapping& context, size_t staffIndex,
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment, const classify::ExpressionClassification& classification,
    musx::dom::VerticalPlacement placement, bool isStaffValueSpecified = true);
void processChords(MusicXmlMusxMapping& context, mx::api::StaffData& staff, const musx::dom::MusxInstance<musx::dom::others::Measure>& musxMeasure,
    musx::dom::StaffCmper staffId);
void processExpressions(MusicXmlMusxMapping& context, mx::api::MeasureData& measure, mx::api::StaffData& staff,
    const musx::dom::MusxInstance<musx::dom::others::Measure>& musxMeasure, musx::dom::StaffCmper staffId, size_t staffIndex);
void processJumps(MusicXmlMusxMapping& context, mx::api::StaffData& staff, const musx::dom::MusxInstance<musx::dom::others::Measure>& musxMeasure,
    musx::dom::StaffCmper staffId, size_t staffIndex);
/// @brief Exports the entry's articulations.
/// @param notes The entry's exported notes from lowest to highest, or its rest. Entry-level marks go on the first, and
/// note-level marks are distributed among them.
void processArticulations(MusicXmlMusxMapping& context, mx::api::StaffData& staff, std::span<mx::api::NoteData> notes,
    const musx::dom::EntryInfoPtr& entryInfo, bool isStaffValueSpecified);
void appendArpeggioCandidate(MusicXmlMusxMapping& context, const musx::util::ArpeggioSpanCandidate& candidate);
void finalizeArpeggioCandidates(MusicXmlMusxMapping& context);
void applyNoteheadData(mx::api::NoteData& note, const musx::dom::NoteInfoPtr& noteInfo, const classify::EntryNoteheadClassification& entryNoteheads);
/// Records an entry whose stand-in tie #finalizePseudoTies exports once every note of the part exists.
void deferPseudoTies(MusicXmlMusxMapping& context, const musx::dom::EntryInfoPtr& entryInfo, classify::PseudoTie::Type type);
void finalizePseudoTies(MusicXmlMusxMapping& context);
/// Turns each let-ring tie that a jump carries to its end into an outgoing partial tie. Call after #finalizePseudoTies.
void finalizeJumpTies(MusicXmlMusxMapping& context);
void processSmartShapes(MusicXmlMusxMapping& context, const musx::dom::MusxInstanceList<musx::dom::others::Measure>& musxMeasures,
    const std::vector<musx::dom::StaffCmper>& staves);

/// Converts to MusicXML and invokes outputCallback once per generated document: the score
/// (when denigmaContext.allPartsAndScore is true or denigmaContext.partName is unset), and/or
/// one document per matching linked part (when denigmaContext.allPartsAndScore or
/// denigmaContext.partName is set).
void convert(const CommandInputData& inputData, const DenigmaContext& denigmaContext, const MultiOutputCallback& outputCallback);

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
