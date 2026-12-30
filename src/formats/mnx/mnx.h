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
#pragma once

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <ostream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/cue_plan.h"
#include "core/denigma.h"
#include "core/finale_options.h"
#include "core/ottavas.h"
#include "mnxdom.h"
#include "musx/musx.h"

#include "denigma/classify/gaps.h"
#include "denigma/classify/jumps.h"
#include "denigma/classify/multimeasure_rests.h"
#include "denigma/classify/percussion.h"
#include "mnx_articulations.h"
#include "mnx_fwd.h"
#include "mnx_mapping.h"

using namespace musx::dom;
using namespace musx::util;

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

enum class EntryTargetKind {
    Event,
    FullMeasureRest
};

struct EntryTarget
{
    EntryTargetKind kind;
    mnxdom::json_pointer pointer;
};

// stoopid c++17 standard does not include a hash for tuple
struct SequenceHash
{
    std::size_t operator()(const std::tuple<StaffCmper, LayerIndex, int>& t) const
    {
        auto [x, y, z] = t;
        std::size_t h1 = std::hash<int>{}(x);
        std::size_t h2 = std::hash<int>{}(y);
        std::size_t h3 = std::hash<int>{}(z);
        return h1 ^ (h2 << 1) ^ (h3 << 2); // XOR-shift for better hash distribution
    }
};

using json = nlohmann::ordered_json;
//using json = nlohmann::json;

struct MnxMusxMapping
{
    MnxMusxMapping(const DenigmaContext& context, const DocumentPtr& doc)
        : denigmaContext(&context), document(doc), finaleOptions(loadFinaleOptions(doc, SCORE_PARTID)), mnxDocument(), musxParts(doc, SCORE_PARTID)
    {}

    const DenigmaContext* denigmaContext;
    musx::dom::DocumentPtr document;
    FormatId sourceFormat = FormatId::EnigmaXml;
    FinaleOptions finaleOptions;
    std::unique_ptr<mnxdom::Document> mnxDocument;
    MusxInstanceList<others::PartDefinition> musxParts;
    /// @brief The multimeasure rests of the score and each linked part, by linked part. Each is
    /// complete once #processExpressionsForScore has run for it.
    std::map<Cmper, classify::MultimeasureRestCollector> multimeasureRests;

    std::unordered_map<std::string, std::vector<StaffCmper>> part2Inst;
    /// @brief The first MNX part each Finale staff draws from. A staff whose instrument changes belongs to one part per
    /// instrument; see #staffPartTimeline for the part in effect at a given point.
    std::unordered_map<StaffCmper, std::string> inst2Part;
    /// @brief The MNX part each Finale staff draws from, keyed by the measure where each takes effect. Only measures
    /// where the part changes are kept, so the first key is always measure 1.
    std::unordered_map<StaffCmper, std::map<MeasCmper, std::string>> staffPartTimeline;
    /// @brief The id of the MNX performer each Finale staff that changes instruments belongs to. A staff that never
    /// changes instruments has no performer.
    std::unordered_map<StaffCmper, std::string> staffPerformerId;
    /// @brief What #createParts found about a Finale staff, or the staves of a multi-staff instrument, that change
    /// instruments, held for #createPerformers.
    struct PendingPerformer
    {
        StaffCmper topStaffId{};
        std::unordered_set<StaffCmper> staves; ///< The staff, or the staves of the multi-staff instrument.
        std::vector<std::string> parts; ///< One part per instrument, in the order the instruments first appear.
    };
    std::vector<PendingPerformer> pendingPerformers;
    std::unordered_set<std::string> lyricLineIds;

    // musx mappings
    std::unordered_map<EntryNumber, EntryTarget> entryTargetByNumber;

    struct DeferredJumpTie
    {
        std::string startNoteId;
        std::string endNoteId;
        mnxdom::SlurTieSide side{mnxdom::SlurTieSide::Auto};
    };

    std::vector<DeferredJumpTie> deferredJumpTies;
    std::unordered_set<std::string> deferredJumpTieKeys;
    std::vector<musx::util::ArpeggioSpanCandidate> deferredArpeggios;
    std::unordered_set<std::string> deferredArpeggioKeys;

    /// @brief An entry-attached smart shape MNX does not export, held until every entry has been
    /// exported so its end can be anchored to an exported event or, failing that, a measure.
    struct DeferredSmartShapeGap
    {
        MusxInstance<others::SmartShape> shape;
        classify::SmartShapeClassification classification;
        classify::GapAnchor start;
    };

    std::vector<DeferredSmartShapeGap> deferredSmartShapeGaps;

    /// @brief A tie, slur, or lyric extender written against an entry that may not be exported (a cue layer, for
    /// instance), held until every entry has been exported so the reference can be checked.
    struct DeferredEntryTarget
    {
        mnxdom::json_pointer pointer; ///< The tie, slur, or lyric extender in the MNX document.
        EntryNumber targetEntry; ///< The entry the target id names.
    };

    std::vector<DeferredEntryTarget> deferredTieTargets;
    std::vector<DeferredEntryTarget> deferredLyricExtenderTargets;

    /// @brief A slur, with the shape it came from so a slur whose end was never exported can be reported
    /// as a gap instead.
    struct DeferredSlurTarget
    {
        DeferredEntryTarget target;
        MusxInstance<others::SmartShape> shape;
        classify::SmartShapeClassification classification;
    };

    std::vector<DeferredSlurTarget> deferredSlurTargets;

    /// @brief The id of the MNX part being exported.
    std::string currPartId;
    std::vector<StaffCmper> currPartStaves;
    /// @brief The current part's tablature staves whose strings its string configs describe. Notes on
    /// other staves are exported without a string or fret.
    std::unordered_set<StaffCmper> currStringConfigStaves;
    std::unordered_set<EntryNumber> beamedEntries;
    size_t discardedCueFrames{};
    /// @brief Zero-length tuplets whose entries were omitted; see addEntryToContent.
    size_t discardedZeroLengthTuplets{};

    /// @brief The staves each of the current part's measure repeats applies to, keyed by the measure that declares the
    /// repeat and the number of measures it covers. Once the repeats are written, only those remain.
    std::map<std::pair<MeasCmper, int>, std::vector<StaffCmper>> measureRepeats;

    /// @brief A change to the staff settings that layouts report, and which of them changed.
    struct LayoutStaffStateChange
    {
        classify::StaffState state;
        std::vector<classify::StaffStateGap::Member> changed;
    };
    /// @brief The changes to each staff's layout settings, keyed by linked part and staff, then by where each takes
    /// effect in the staff's time. Filled by the staff-state walks only when a gap report is requested, and read
    /// where layout staves are built.
    std::map<std::pair<Cmper, StaffCmper>, std::map<MusicPoint, LayoutStaffStateChange>> layoutStaffStateChanges;

    struct CurrentMeasureStaff
    {
        MeasCmper meas{};
        StaffCmper staff{};
        std::string voice;
        std::optional<details::GFrameHoldContext> staffMeasureContext;
        std::map<LayerIndex, int> layerVoices;
        /// @brief Layers whose entries are not exported because Finale replaces them with alternate notation that the
        /// export shows: an exported repeat sign, or blank notation. Entries behind slashes or a repeat sign that is not
        /// exported are exported, so their layers are not included.
        std::unordered_set<LayerIndex> layersHiddenByAltNotation;
        CueStaffMeasurePlan cuePlan;
        OttavaShapeMap ottavasApplicableInMeasure;

        void clear()
        {
            meas = staff = 0;
            voice.clear();
            staffMeasureContext.reset();
            layerVoices.clear();
            layersHiddenByAltNotation.clear();
            cuePlan = {};
            ottavasApplicableInMeasure.clear();
        }
    };

    CurrentMeasureStaff current;

    std::optional<int> mnxPartStaffFromStaff(StaffCmper staff) const;

    /// @brief The MNX part @p staff draws from in @p measure.
    std::optional<std::string> partForStaffAt(StaffCmper staff, MeasCmper measure) const;
    /// @brief Whether the part being exported is the one @p staff draws from in @p measure.
    bool isCurrentPartAt(StaffCmper staff, MeasCmper measure) const { return partForStaffAt(staff, measure) == currPartId; }
    /// @brief Whether one of the current part's measure repeats covers @p measure on @p staff.
    bool isInMeasureRepeat(StaffCmper staff, MeasCmper measure) const
    {
        return std::ranges::any_of(measureRepeats, [&](const auto& measureRepeat) {
            const auto& [position, staves] = measureRepeat;
            const auto& [startMeasure, length] = position;
            return startMeasure <= measure && measure < startMeasure + length && std::ranges::find(staves, staff) != staves.end();
        });
    }

    void clearCounts()
    {
        currPartId.clear();
        currPartStaves.clear();
        currStringConfigStaves.clear();
        beamedEntries.clear();
        measureRepeats.clear();
        current.clear();
    }

    void setCurrentMeasureStaff(const MusxInstance<others::Measure>& musxMeasure, StaffCmper staffCmper);
    void logMessage(LogMsg&& msg, MessageSeverity severity = MessageSeverity::Info);
    void logDiscardedHeuristicCueStaffMeasure();
    void logDiscardedCueLayerFrame(LayerIndex layer);

private:
    /// @brief Set while #logMessage looks up the current staff for its prefix.
    bool m_resolvingLogStaffName{};
};

std::string mnxPartDisplayName(const MnxMusxMappingPtr& context, const std::string& partId);
std::string mnxPartDisplayName(const MnxMusxMappingPtr& context, const mnxdom::Part& part);
std::string mnxPartDisplayList(const MnxMusxMappingPtr& context, const std::vector<std::string>& partIds);

inline std::string calcSystemLayoutId(const MusxInstance<others::PartDefinition>& linkedPart, Cmper systemId)
{
    const Cmper partId = linkedPart->getCmper();
    if (linkedPart->getDocument()->isScrollViewCmper(partId, systemId)) {
        return "S" + std::to_string(partId) + "-ScrVw";
    }
    return "S" + std::to_string(partId) + "-Sys" + std::to_string(systemId);
}

/// @brief Returns the measure before which the MNX system made from @p system ends. An MNX system lasts until the next one
/// starts, so the last system of a score runs to the end of the piece, even past the measures Finale's system covers.
/// Must be called after #createGlobal.
inline MeasCmper calcMnxSystemEndMeas(const MnxMusxMappingPtr& context, const MusxInstance<others::StaffSystem>& system, bool isLastSystem)
{
    return isLastSystem ? MeasCmper(context->mnxDocument->global().measures().size() + 1) : system->endMeas;
}

/// @brief Computes the id of a layout's staff, from the layout's id and the staff's position in its Finale staff list, as
/// `<layout>.slot<n>`. The top staff is slot 1.
/// @param inci The inci of the staff's @ref others::StaffUsed record.
inline std::string calcLayoutStaffId(const std::string& layoutId, Inci inci)
{
    return layoutId + ".slot" + std::to_string(inci + 1);
}

/// @brief Computes the id of the performer of a Finale staff that changes instruments, from the top staff of its
/// staves, as `performer.s<staff>`.
inline std::string calcPerformerId(StaffCmper topStaffId)
{
    return "performer.s" + std::to_string(topStaffId);
}

inline std::string calcVoice(int partStaffNum, LayerIndex idx, int voice)
{
    std::string result = "s" + std::to_string(partStaffNum) + "layer" + std::to_string(idx + 1);
    if (voice > 1) {
        result += "v" + std::to_string(voice);
    }
    return result;
}

inline std::string calcLyricLineId(const std::string& type, Cmper textNumber)
{
    return type.substr(0, 1) + std::to_string(textNumber);
}

/// A percussion note's staff position and noteheads belong to its percussion map, so each map gets its own kit component.
inline std::string calcPercussionKitId(const classify::percussion::MapNoteIdentity& mapNote)
{
    return "ke" + std::to_string(mapNote.percussionMapId) + "-" + std::to_string(mapNote.noteTypeId);
}

inline std::string calcPercussionSoundId(const classify::percussion::SoundIdentity& sound)
{
    std::string result = "pn" + std::to_string(sound.baseNoteTypeId);
    if (sound.orderId) {
        result += "o" + std::to_string(sound.orderId + 1);
    }
    return result;
}

void createLayouts(const MnxMusxMappingPtr& context);
/// @brief Writes the staff changes of @p mnxSystem: one wherever a staff of @p system starts drawing from another
/// instrument's part after the system starts and before @p endMeas.
void createSystemStaffChanges(const MnxMusxMappingPtr& context, mnxdom::score::System& mnxSystem,
    const MusxInstance<others::PartDefinition>& linkedPart, const MusxInstance<others::StaffSystem>& system, MeasCmper endMeas);
void createGlobal(const MnxMusxMappingPtr& context);
void createParts(const MnxMusxMappingPtr& context);
/// @brief Writes a performer for each Finale staff, or multi-staff instrument, that #createParts found changes
/// instruments. Must be called after #createGlobal, because it reads the global measures.
void createPerformers(const MnxMusxMappingPtr& context);
void createSequences(const MnxMusxMappingPtr& context, mnxdom::part::Measure& mnxMeasure, std::optional<int> mnxStaffNumber,
    const MusxInstance<others::Measure>& musxMeasure);
void finalizeJumpTies(const MnxMusxMappingPtr& context);
/// @brief Resolves ties, slurs, and lyric extenders whose target entry was never exported: a tie becomes l.v.,
/// a slur is removed, and an extender loses its target. Must run after every entry has been exported and before any pass that reads the ties.
void finalizeEntryTargets(const MnxMusxMappingPtr& context);

/// @brief Whether the tuplet is a zero-length tuplet whose entries MNX omits.
///
/// A zero-length tuplet is a Finale workaround (a phantom note that extends a beam over a barline, for
/// instance) whose entries occupy no time. An MNX tuplet ratio must be positive, and an event outside
/// one always takes its written duration, so the entries have no representation. The singleton-beam
/// form is excluded: the interpreted iterator resolves it. (See EntryFrame::TupletInfo::calcCreatesSingleton.)
bool isOmittedZeroLengthTuplet(const EntryFrame::TupletInfo& tupletInfo);
/// @brief Whether the entry lies in a tuplet #isOmittedZeroLengthTuplet omits, so nothing may refer to it.
bool isInOmittedZeroLengthTuplet(const EntryInfoPtr& entryInfo);

void exportJson(const std::filesystem::path& outputPath, const CommandInputData& inputData, const DenigmaContext& denigmaContext);
void exportJson(std::ostream& output, const CommandInputData& inputData, const DenigmaContext& denigmaContext);
void exportMnx(const std::filesystem::path& outputPath, const CommandInputData& inputData, const DenigmaContext& denigmaContext);

template <typename ToEnum, typename FromEnum>
ToEnum enumConvert(FromEnum value);

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
