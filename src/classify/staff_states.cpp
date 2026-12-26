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
#include "denigma/classify/staff_states.h"

#include <array>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>

#include "core/denigma.h"

namespace denigma {
namespace classify {

using namespace musx::dom;
using musx::util::Fraction;

namespace {

/// Evaluates staff state for one staff, caching what every point of a walk shares.
class StaffStateEvaluator
{
public:
    StaffStateEvaluator(const DocumentPtr& document, Cmper partId, StaffCmper staffId)
        : m_document(document), m_partId(partId), m_staffId(staffId)
    {
        const auto part = document->getOthers()->get<others::PartDefinition>(SCORE_PARTID, partId);
        if (part && part->isLayoutCalculated()) {
            m_systems = document->getOthers()->getArray<others::StaffSystem>(partId);
        }
        m_lastMeasure = static_cast<MeasCmper>(document->getOthers()->getArray<others::Measure>(partId).size());
    }

    /// Systems of the part, or std::nullopt when its layout is not calculated. An uncalculated
    /// layout leaves zero-valued system start measures that locate nothing.
    const std::optional<MusxInstanceList<others::StaffSystem>>& systems() const { return m_systems; }

    MeasCmper lastMeasure() const { return m_lastMeasure; }

    /// Fills @p state for @p point and returns the effective staff there.
    /// @p fallbackScaling stands in when a calculated layout has no system for the point.
    /// @throws std::invalid_argument if the part has no such staff.
    MusxInstance<others::StaffComposite> evaluate(const MusicPoint& point, const Fraction& fallbackScaling, StaffState& state) const
    {
        auto staff = others::StaffComposite::createCurrent(m_document, m_partId, m_staffId, point.measureId, point.position.calcEduDuration());
        // createCurrent fails only when the staff itself is missing, which no point of a walk can cause.
        ASSERT_IF (!staff) {
            throw std::invalid_argument("Staff " + std::to_string(m_staffId) + " does not exist in part " + std::to_string(m_partId) + ".");
        }
        state.numberOfLines = staff->calcNumberOfStafflines();
        state.omittedLinePositions = staff->calcOmittedLinePositions();
        state.hideStaffLines = staff->hideStaffLines;
        state.lineSpace = staff->lineSpace;
        const auto [displacement, alteration] = staff->calcTranspositionInterval();
        state.transposition = {displacement, alteration, std::nullopt};
        if (staff->transposition && staff->transposition->setToClef) {
            state.transposition.clef = staff->transposedClef;
        }
        state.fullNameTextId = staff->fullNameTextId;
        state.abbreviatedNameTextId = staff->abbrvNameTextId;
        state.showNames = staff->showNamesForPart(m_partId);
        state.tablature.reset();
        if (staff->notationStyle == others::Staff::NotationStyle::Tablature) {
            state.tablature = staff_state::Tablature{staff->getFretInstrument(), staff->capoPos, staff->useTabLetters};
        }
        state.alternateNotation = {};
        if (staff->altNotation != others::Staff::AlternateNotation::Normal) {
            state.alternateNotation = {staff->altNotation, staff->altLayer, staff->altHideOtherNotes, staff->altSlashDots};
        }
        state.visibility = staff->calcVisibility();
        state.staffScaling = Fraction{1};
        if (m_systems) {
            const auto system = m_document->calcSystemFromMeasure(m_partId, point.measureId);
            state.staffScaling = system ? system->calcStaffScaling(m_staffId) : fallbackScaling;
        }
        return staff;
    }

private:
    DocumentPtr m_document;
    Cmper m_partId{};
    StaffCmper m_staffId{};
    std::optional<MusxInstanceList<others::StaffSystem>> m_systems;
    MeasCmper m_lastMeasure{};
};

/// Returns the number of measures in the repeat sign @p notation draws, or 0 if it draws none.
int calcMeasureRepeatLength(const staff_state::AlternateNotation& notation)
{
    constexpr int oneBarRepeatLength = 1;
    constexpr int twoBarRepeatLength = 2;
    switch (notation.style) {
    case others::Staff::AlternateNotation::OneBarRepeat: return oneBarRepeatLength;
    case others::Staff::AlternateNotation::TwoBarRepeat: return twoBarRepeatLength;
    default: return 0;
    }
}

} // namespace

StaffState calcStaffState(const DocumentPtr& document, Cmper partId, StaffCmper staffId, const MusicPoint& point)
{
    const StaffStateEvaluator evaluator(document, partId, staffId);
    StaffState result;
    evaluator.evaluate(point, Fraction{1}, result);
    return result;
}

bool iterateStaffStateChanges(const DocumentPtr& document, Cmper partId, StaffCmper staffId, const StaffState& baseline,
    const std::function<bool(const StaffStateChange&)>& callback)
{
    const StaffStateEvaluator evaluator(document, partId, staffId);

    std::set<MusicPoint> points{MusicPoint{}};
    if (const auto rawStaff = document->getOthers()->get<others::Staff>(partId, staffId); rawStaff && rawStaff->hasStyles) {
        for (const auto& styleAssign : document->getOthers()->getArray<others::StaffStyleAssign>(partId, staffId)) {
            points.emplace(styleAssign->startMeas, Fraction::fromEdu(styleAssign->startEdu));
            if (const auto nextLocation = styleAssign->nextLocation(staffId)) {
                points.emplace(*nextLocation);
            }
        }
    }
    if (const auto& systems = evaluator.systems()) {
        for (const auto& system : *systems) {
            const auto systemStaves = document->getOthers()->getArray<others::StaffUsed>(partId, system->getCmper());
            if (systemStaves.getIndexForStaff(staffId).has_value()) {
                points.emplace(system->startMeas, Fraction{});
            }
        }
    }

    StaffState previous = baseline;
    for (const auto& point : points) {
        if (point.measureId <= 0 || point.measureId > evaluator.lastMeasure()) {
            continue;
        }
        StaffState current;
        const auto staff = evaluator.evaluate(point, previous.staffScaling, current);
        if (current == previous) {
            continue;
        }
        if (!callback(StaffStateChange{point, previous, current, staff})) {
            return false;
        }
        previous = current;
    }
    return true;
}

std::vector<music_theory::Pitch> staff_state::Tablature::calcStringPitches(bool includeCapo, bool preferFlats) const
{
    ASSERT_IF (!fretInstrument) {
        throw std::invalid_argument("Tablature::calcStringPitches requires a fret instrument.");
    }
    using music_theory::NoteName;
    struct PitchClassSpelling
    {
        NoteName sharpName;
        int sharpAlteration;
        NoteName flatName;
        int flatAlteration;
    };
    // clang-format off
    static constexpr std::array<PitchClassSpelling, music_theory::STANDARD_12EDO_STEPS> tablatureSpellings = {{
        {NoteName::C, 0, NoteName::C, 0},
        {NoteName::C, 1, NoteName::D, -1},
        {NoteName::D, 0, NoteName::D, 0},
        {NoteName::D, 1, NoteName::E, -1},
        {NoteName::E, 0, NoteName::E, 0},
        {NoteName::F, 0, NoteName::F, 0},
        {NoteName::F, 1, NoteName::G, -1},
        {NoteName::G, 0, NoteName::G, 0},
        {NoteName::G, 1, NoteName::A, -1},
        {NoteName::A, 0, NoteName::A, 0},
        {NoteName::A, 1, NoteName::B, -1},
        {NoteName::B, 0, NoteName::B, 0},
    }};
    // clang-format on
    const int capoOffset = includeCapo ? fretInstrument->calcPitchOffsetForFret(capoPosition) : 0;
    std::vector<music_theory::Pitch> result;
    result.reserve(fretInstrument->strings.size());
    for (const auto& stringInfo : fretInstrument->strings) {
        const int midiKey = (stringInfo ? stringInfo->pitch : 0) + capoOffset;
        int octavesAboveMidiZero{};
        const int halfstepsAboveC = music_theory::positiveModulus(midiKey, music_theory::STANDARD_12EDO_STEPS, &octavesAboveMidiZero);
        const int octave = octavesAboveMidiZero - 1; // MIDI key 0 is C-1.
        const auto& spelling = tablatureSpellings[size_t(halfstepsAboveC)];
        if (preferFlats) {
            result.emplace_back(spelling.flatName, octave, spelling.flatAlteration);
        } else {
            result.emplace_back(spelling.sharpName, octave, spelling.sharpAlteration);
        }
    }
    return result;
}

bool calcKeyPrefersFlats(const MusxInstance<others::Measure>& measure, StaffCmper staffId)
{
    const auto key = measure->createKeySignature(staffId);
    return key && key->isLinear() && key->getAlteration(KeySignature::KeyContext::Concert) < 0;
}

std::vector<staff_state::VisibleVoice> calcVisibleVoices(
    const DocumentPtr& document, Cmper partId, StaffCmper staffId, MeasCmper measureId, const staff_state::AlternateNotation& notation)
{
    std::vector<staff_state::VisibleVoice> result;
    if (notation.hideOtherNotes) {
        return result;
    }
    const details::GFrameHoldContext staffMeasureContext(document, partId, staffId, measureId);
    if (!staffMeasureContext) {
        return result;
    }
    for (const auto& [layer, numVoice2Entries] : staffMeasureContext.calcVoices()) {
        if (layer == notation.layer) {
            continue;
        }
        const auto entryFrame = staffMeasureContext.createEntryFrame(layer);
        if (!entryFrame) {
            continue;
        }
        const int maxVoice = numVoice2Entries ? 2 : 1;
        for (int voice = 1; voice <= maxVoice; ++voice) {
            for (auto entryIt = entryFrame->getFirstInterpretedIterator(voice); entryIt; entryIt = entryIt.getNext()) {
                if (!entryIt.getEntryInfo()->getEntry()->isHidden) {
                    result.push_back({layer, voice});
                    break;
                }
            }
        }
    }
    return result;
}

void appendMeasureRepeats(std::vector<MeasureRepeat>& repeats, const staff_state::AlternateNotation& notation, const MusicPoint& start,
    const MusicPoint& end, const DocumentPtr& document, Cmper partId, StaffCmper staffId)
{
    const int length = calcMeasureRepeatLength(notation);
    if (length == 0) {
        return;
    }

    const auto documentEnd = static_cast<MeasCmper>(document->getOthers()->getArray<others::Measure>(partId).size());
    int startMeasure = start.measureId;
    if (!repeats.empty() && repeats.back().startMeasure + repeats.back().length > startMeasure) {
        auto& overlapping = repeats.back();
        if (overlapping.length != length) {
            overlapping.conflictingLength = length;
        }
        startMeasure = overlapping.startMeasure + overlapping.length;
    }
    for (; startMeasure < end.measureId; startMeasure += length) {
        auto& repeat = repeats.emplace_back();
        repeat.startMeasure = static_cast<MeasCmper>(startMeasure);
        repeat.length = length;
        repeat.extendsPastEnd = startMeasure + length - 1 > documentEnd;
        for (int measureId = startMeasure; measureId < startMeasure + length && measureId <= documentEnd; ++measureId) {
            if (!calcVisibleVoices(document, partId, staffId, static_cast<MeasCmper>(measureId), notation).empty()) {
                repeat.showsOtherLayers = true;
            }
        }
    }
}

} // namespace classify
} // namespace denigma
