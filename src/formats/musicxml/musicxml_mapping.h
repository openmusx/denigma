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
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/cue_plan.h"
#include "core/denigma.h"
#include "core/finale_options.h"
#include "core/ottavas.h"
#include "denigma/classify/classifier_common.h"
#include "denigma/classify/multimeasure_rests.h"
#include "denigma/classify/percussion.h"
#include "musx/musx.h"
#include "musx/util/Arpeggio.h"
#include "mx/api/CurveData.h"
#include "mx/api/FontData.h"
#include "mx/api/LyricData.h"
#include "mx/api/NameDisplayData.h"
#include "mx/api/PartData.h"
#include "mx/api/PartSymbolData.h"
#include "mx/api/ScoreData.h"
#include "mx/api/StaffData.h"

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

enum class MusicXmlFontFamilyFallback {
    None,
    Music,
    Engraved,
    Handwritten,
    Text,
    Serif,
    SansSerif,
    Cursive,
    Fantasy,
    Monospace
};

/// @brief Which of Finale's scaling factors reduces a font's nominal point size.
///
/// MusicXML font sizes are physical points, so a font must be scaled by whatever Finale scales the
/// thing it sits on. Text living in staff space shrinks with both the page and the systems, while
/// page-attached text sits on the page and is unaffected by system or staff scaling.
enum class MusicXmlFontScaling {
    StaffSpace,
    Page
};

/// @brief Chooses a score's divisions from the lengths it contains. (See design-decisions.md.)
class MusicXmlDivisionsSelector
{
public:
    /// @brief The largest divisions value MusicXML recommends.
    static constexpr int MAX_DIVISIONS = 16383;
    /// @brief The divisions for a score that needs more than the maximum: 128th notes, also in tuplets of 3, 5, 7 and 9.
    static constexpr int TUPLET_FALLBACK_DIVISIONS = 10080;
    /// @brief The same when a length is not a whole number of 128th notes: every Edu, also in tuplets of 3 and 5.
    static constexpr int EDU_FALLBACK_DIVISIONS = 15360;

    /// @brief Takes in a length of time that the divisions should express exactly.
    /// @param actualLength The time the length takes, as a fraction of a whole note.
    /// @param notatedLength The length as written, before any tuplet, as a fraction of a whole note.
    void addLength(const musx::util::Fraction& actualLength, const musx::util::Fraction& notatedLength);

    /// @brief Returns the least divisions that express every length exactly, or a fallback if that exceeds the maximum.
    int calcDivisions() const;

private:
    static constexpr int MIN_DIVISIONS = 8;

    int m_exactDivisions{MIN_DIVISIONS};
    bool m_exceedsMaximum{};
    bool m_hasLengthFinerThan128th{};
};

struct MusicXmlTimingPlan
{
    int divisions{};

    /// @brief Returns the tick nearest to a position or length, given as a fraction of a whole note.
    int calcNearestMusicXmlDivisions(const musx::util::Fraction& wholeNoteFraction) const;

    /// @brief Returns the ticks from the one nearest to the start of an entry to the one nearest to its end, so that
    /// consecutive entries leave no gap when their positions are rounded.
    /// @param start The position the entry starts at, as a fraction of a whole note.
    /// @param duration The entry's duration, as a fraction of a whole note.
    int calcMusicXmlDurationAt(const musx::util::Fraction& start, const musx::util::Fraction& duration) const;

    /// @brief Converts a position in a staff's own time to the nearest tick in the measure's time.
    ///
    /// A staff with an independent time signature counts its measure in its own time, and every tick counts the
    /// measure's time. A position within one Edu of an entry on the instrument's staves becomes that entry's exact
    /// position before it is rounded to a tick. (See design-decisions.md.) Do not use this for a duration.
    /// @param measure The measure the position is in.
    /// @param staffId The staff whose time the position is in.
    /// @param staffPosition The position, as a fraction of a whole note in the staff's time.
    /// @throws std::logic_error if @p measure is null.
    int calcNearestMusicXmlDivisionsForStaff(const musx::dom::MusxInstance<musx::dom::others::Measure>& measure, musx::dom::StaffCmper staffId,
        const musx::util::Fraction& staffPosition) const;
};

struct MusicXmlCurrentLocation
{
    musx::dom::MeasCmper measure{};
    musx::dom::StaffCmper staff{};
    musx::dom::LayerIndex layer{};
    int voice{};
    musx::util::Fraction positionInMeasure;
    OttavaShapeMap ottavasApplicableInMeasure;

    void clear()
    {
        measure = 0;
        staff = 0;
        layer = 0;
        voice = 0;
        positionInMeasure = {};
        ottavasApplicableInMeasure.clear();
    }
};

struct MusicXmlStaffLayoutState
{
    musx::util::Fraction staffSize{1};
    musx::util::Fraction staffScaling{1};
};

struct MusicXmlLayoutState
{
    std::unordered_map<musx::dom::StaffCmper, MusicXmlStaffLayoutState> staffLayout;

    void clear() { staffLayout.clear(); }

    void setStaffSize(mx::api::StaffDetailsData& staffDetails, musx::dom::StaffCmper staffId, const musx::util::Fraction& staffSize,
        const musx::util::Fraction& staffScaling);
};

struct MusicXmlNoteLocation
{
    size_t measureIndex{};
    size_t staffIndex{};
    int userVoiceNumber{};
    size_t noteIndex{};
};

inline std::uint64_t musicXmlNoteKey(musx::dom::EntryNumber entryNumber, musx::dom::NoteNumber noteId)
{
    return (std::uint64_t(entryNumber) << 32) | std::uint64_t(noteId);
}

inline std::uint64_t musicXmlMeasureStaffKey(musx::dom::MeasCmper measure, musx::dom::StaffCmper staff)
{
    return (std::uint64_t(measure) << 32) | std::uint64_t(static_cast<std::uint32_t>(staff));
}

/// Converts a Finale staff position on @p staff to a MusicXML staff position.
///
/// A MusicXML staff position counts steps, a line or a space each, upward on MusicXML's line numbering, which
/// starts at 1 for the bottom line the staff has. Position 2n is the staff-line-position n, so the bottom line is
/// position 2 and position 0 is the first ledger line below the staff. A Finale staff position also counts steps
/// upward, but from the staff's reference line. A staff with no lines counts as a standard five-line staff.
int musicXmlStaffPosition(const musx::dom::MusxInstance<musx::dom::others::Staff>& staff, int musxStaffPosition);

/// Returns true if @p clefType is a percussion clef, under which MusicXML places notes at treble positions.
inline bool isPercussionClef(music_theory::ClefType clefType)
{
    return clefType == music_theory::ClefType::Percussion1 || clefType == music_theory::ClefType::Percussion2;
}

/// The lines of a staff as MusicXML describes them: their count, from the bottom line to the top line, and the
/// numbers of the lines among them that the staff does not draw.
struct MusicXmlStaffLines
{
    int count{music_theory::STANDARD_NUMBER_OF_STAFFLINES};
    std::vector<int> hiddenLines;

    bool operator==(const MusicXmlStaffLines&) const = default;
};

/// Describes the lines of @p staff in MusicXML terms. A staff whose lines are contiguous gets their count and no
/// hidden lines. A custom staff that leaves lines out between its top and bottom lines counts them as well and
/// lists them as hidden, because MusicXML's line numbering includes hidden lines. A staff that hides its lines
/// lists every line as hidden.
MusicXmlStaffLines musicXmlStaffLines(const musx::dom::MusxInstance<musx::dom::others::Staff>& staff);

/// Instrument names as exported for a part whose top staff is a given staff.
struct MusicXmlPartNames
{
    std::string fullName;        ///< Trimmed full name with Unicode accidentals, which may contain line breaks.
    std::string abbreviatedName; ///< Trimmed abbreviated name with Unicode accidentals, which may contain line breaks.
    bool isVisible{};            ///< Whether the names are shown in the exported score or part.
    mx::api::NameDisplayData fullNameDisplay;        ///< #fullName as display segments, with print-object "no" when the names are hidden.
    mx::api::NameDisplayData abbreviatedNameDisplay; ///< #abbreviatedName as display segments, with print-object "no" when the names are hidden.

    /// Names compare as text and visibility, because two text blocks can hold one name.
    bool operator==(const MusicXmlPartNames& other) const
    {
        return fullName == other.fullName && abbreviatedName == other.abbreviatedName && isVisible == other.isVisible;
    }
};

struct MusicXmlMusxMapping
{
    MusicXmlMusxMapping(const DenigmaContext& context, const musx::dom::DocumentPtr& doc, musx::dom::Cmper partId);

    const DenigmaContext* denigmaContext;
    musx::dom::DocumentPtr document;
    FormatId sourceFormat = FormatId::EnigmaXml;
    FinaleOptions finaleOptions;
    std::unique_ptr<mx::api::ScoreData> musicXmlScore;
    musx::dom::Cmper forPartId;
    musx::dom::PitchMode pitchMode;
    classify::MultimeasureRestCollector multimeasureRests; ///< Complete once #processExpressions has run for every part.
    mx::api::PartData* currentPart{};

    /// True when Finale calculated this part's page layout. System-lock export requires a calculated
    /// layout; system lookup by positive start measures is independent of this state.
    bool partLayoutIsCalculated{};

    /// Chord assignments in this document asking for a fretboard drawn with the fretboard font,
    /// which carries no fret positions and so cannot become a MusicXML frame. Document-scoped, so
    /// #clearCurrent leaves it alone.
    int fontFretboardChordCount{};

    /// The displayed text of each measure number looked up so far, or std::nullopt for a measure that is not
    /// numbered. Every MusicXML part repeats the same numbers. Document-scoped, so #clearCurrent leaves it alone.
    std::unordered_map<musx::dom::MeasCmper, std::optional<std::string>> measureDisplayNumbers;

    /// Text chunks exported as symbol-font glyph codes that no Unicode character stands for, by font
    /// name, for the export log. Document-scoped, so #clearCurrent leaves it alone. Mutable because
    /// text is exported through const references to the mapping.
    mutable std::map<std::string, int> unmappedSymbolTextCounts;

    MusicXmlTimingPlan timing;
    MusicXmlCurrentLocation current;
    MusicXmlLayoutState layout;

    std::unordered_map<musx::dom::StaffCmper, std::string> staffToPartId;
    std::unordered_map<std::string, std::vector<musx::dom::StaffCmper>> partIdToStaves;
    std::unordered_map<std::string, mx::api::PartSymbolData> partIdToPartSymbol;
    /// The names each part starts with, which later name changes are compared with.
    std::unordered_map<std::string, MusicXmlPartNames> partIdToStartingNames;
    std::unordered_map<musx::dom::EntryNumber, MusicXmlNoteLocation> entryNumberToFirstNote;
    std::unordered_map<std::uint64_t, MusicXmlNoteLocation> noteLocations;
    std::unordered_map<musx::dom::EntryNumber, std::vector<mx::api::LyricData>> pendingLyricStops;
    std::unordered_map<std::uint64_t, CueStaffMeasurePlan> cuePlansByMeasureStaff;
    std::unordered_set<musx::dom::EntryNumber> beamedEntries;
    std::unordered_set<std::uint64_t> pendingTieStopKeys;
    /// Notes, by #musicXmlNoteKey, whose tie a repeat or other jump carries to a note that does not follow them.
    std::vector<std::uint64_t> jumpTieStartKeys;
    /// Whether a repeat or other jump leads into each measure looked up so far.
    std::unordered_map<musx::dom::MeasCmper, bool> measuresReachedByJump;
    /// Entries carrying a stand-in tie, with the kind of tie, in the order they were found.
    std::vector<std::pair<musx::dom::EntryInfoPtr, classify::PseudoTie::Type>> deferredPseudoTies;
    std::set<std::pair<musx::dom::EntryNumber, classify::PseudoTie::Type>> deferredPseudoTieKeys;
    std::vector<musx::util::ArpeggioSpanCandidate> deferredArpeggioCandidates;
    std::unordered_set<std::string> deferredArpeggioCandidateKeys;
    /// The percussion sounds the current part has declared a kit piece for.
    std::set<classify::percussion::SoundIdentity> percussionSounds;
    /// The MIDI keys the current part has declared an instrument for, for percussion notes no map assigns.
    std::set<int> percussionMidiKeys;

    void clearCurrent()
    {
        currentPart = nullptr;
        current.clear();
        layout.clear();
        entryNumberToFirstNote.clear();
        noteLocations.clear();
        pendingLyricStops.clear();
        cuePlansByMeasureStaff.clear();
        pendingTieStopKeys.clear();
        jumpTieStartKeys.clear();
        measuresReachedByJump.clear();
        deferredPseudoTies.clear();
        deferredPseudoTieKeys.clear();
        deferredArpeggioCandidates.clear();
        deferredArpeggioCandidateKeys.clear();
        percussionSounds.clear();
        percussionMidiKeys.clear();
    }

    double musicXmlTenthsFromEvpu(double evpu, double backoutScaling = 1.0) const;
    double musicXmlTenthsFromEfix(double efix, double backoutScaling = 1.0) const;
    mx::api::FontData musicXmlFontDataFromFontInfo(const musx::dom::FontInfo& fontInfo,
        MusicXmlFontFamilyFallback fallback = MusicXmlFontFamilyFallback::None,
        MusicXmlFontScaling fontScaling = MusicXmlFontScaling::StaffSpace) const;

    /// Returns @p text, set in @p fontInfo, as it is exported. Text in a standard symbol font becomes the
    /// Unicode text it draws, matching #musicXmlFontDataFromFontInfo, which names no family for that font.
    /// Text with symbol-font glyph codes no Unicode character stands for is counted in #unmappedSymbolTextCounts.
    std::string musicXmlTextForFont(const musx::dom::FontInfo& fontInfo, std::string text) const;

    void logMessage(LogMsg&& msg, MessageSeverity severity = MessageSeverity::Info) const { denigmaContext->logMessage(std::move(msg), severity); }
};

/// Returns the place among the grace notes of its voice of a direction that belongs to the first note written for
/// @p entryInfo, which puts the direction just before that note.
/// @param staff The staff that holds the direction.
/// @return The position, or std::nullopt when the entry is not a grace note that this export writes on @p staff.
std::optional<mx::api::GraceNotePosition> musicXmlGraceNotePosition(
    const MusicXmlMusxMapping& context, const mx::api::StaffData& staff, const musx::dom::EntryInfoPtr& entryInfo);

/// Returns the position that puts a direction at @p tick before any grace notes there.
/// @param staff The staff that holds the direction.
/// @return The position, or std::nullopt when the first voice with a note at @p tick has no grace notes there.
std::optional<mx::api::GraceNotePosition> musicXmlPositionBeforeGraceNotes(const mx::api::StaffData& staff, int tick);

using MusicXmlMusxMappingPtr = std::shared_ptr<MusicXmlMusxMapping>;

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
