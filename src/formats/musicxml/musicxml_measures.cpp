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
#include "musicxml_formatted_text.h"

#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "core/element_ids.h"
#include "core/playback.h"
#include "denigma/classify/barlines.h"
#include "denigma/classify/clefs.h"
#include "denigma/classify/staff_states.h"

#include "mx/api/BarlineData.h"
#include "mx/api/ClefData.h"
#include "mx/api/DirectionData.h"
#include "mx/api/ForPartData.h"
#include "mx/api/InstrumentChangeData.h"
#include "mx/api/KeyData.h"
#include "mx/api/MeasureData.h"
#include "mx/api/MeasureRepeatData.h"
#include "mx/api/PartData.h"
#include "mx/api/SlashNotation.h"
#include "mx/api/SoundData.h"
#include "mx/api/StaffData.h"

using namespace musx::dom;
using namespace musx::util;

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

namespace {

using BarlineType = others::Measure::BarlineType;

mx::api::BarlineData& ensureBarlineData(mx::api::MeasureData& measure, mx::api::HorizontalAlignment location)
{
    for (auto& barline : measure.barlines) {
        if (barline.location == location) {
            return barline;
        }
    }

    auto barline = mx::api::BarlineData{};
    barline.location = location;
    barline.barlineType = mx::api::BarlineType::unspecified;
    if (location == mx::api::HorizontalAlignment::right) {
        barline.tickTimePosition = mx::api::TICK_TIME_INFINITY;
    }
    if (location == mx::api::HorizontalAlignment::left) {
        const auto rightBarlineIt = std::find_if(measure.barlines.begin(), measure.barlines.end(),
            [](const auto& existingBarline) { return existingBarline.location == mx::api::HorizontalAlignment::right; });
        return *measure.barlines.insert(rightBarlineIt, barline);
    }
    measure.barlines.emplace_back(barline);
    return measure.barlines.back();
}

mx::api::BarlineData& setBarlineData(mx::api::MeasureData& measure, mx::api::BarlineType barlineType, mx::api::HorizontalAlignment location)
{
    auto& barline = ensureBarlineData(measure, location);
    barline.barlineType = barlineType;
    return barline;
}

void setBarline(
    const MusicXmlMusxMapping& context, mx::api::MeasureData& measure, classify::barline::Type barlineType, mx::api::HorizontalAlignment location)
{
    const auto musicXmlBarlineType = enumConvert<mx::api::BarlineType>(barlineType);
    if (musicXmlBarlineType == mx::api::BarlineType::unspecified || musicXmlBarlineType == mx::api::BarlineType::unsupported) {
        context.logMessage(LogMsg() << "Skipping unsupported MusicXML barline type " << int(barlineType) << ".", MessageSeverity::Info);
        return;
    }
    setBarlineData(measure, musicXmlBarlineType, location);
}

void setBarline(const MusicXmlMusxMapping& context, mx::api::MeasureData& measure, BarlineType barlineType, mx::api::HorizontalAlignment location)
{
    const auto musicXmlBarlineType = enumConvert<mx::api::BarlineType>(barlineType);
    if (musicXmlBarlineType == mx::api::BarlineType::unspecified || musicXmlBarlineType == mx::api::BarlineType::unsupported) {
        context.logMessage(LogMsg() << "Skipping unsupported MusicXML barline type " << int(barlineType) << ".", MessageSeverity::Info);
        return;
    }
    setBarlineData(measure, musicXmlBarlineType, location);
}

void assignBarlines(MusicXmlMusxMapping& context, mx::api::MeasureData& measure, const MusxInstance<others::Measure>& musxMeasure,
    bool isFinalMeasure, const MusxInstance<others::Staff>& staff)
{
    const auto barlineOptions = context.finaleOptions.barlineOptions;
    if (musxMeasure->leftBarlineType != BarlineType::OptionsDefault && musxMeasure->leftBarlineType != BarlineType::None) {
        setBarline(context, measure, musxMeasure->leftBarlineType, mx::api::HorizontalAlignment::left);
    }

    const auto classification = classify::classifyBarline(staff, musxMeasure, isFinalMeasure, barlineOptions);
    if (classification.type == classify::barline::Type::Unsupported) {
        context.logMessage(LogMsg() << "Skipping unsupported MusicXML barline type " << int(musxMeasure->barlineType) << ".", MessageSeverity::Info);
        return;
    }

    if (classification.type == classify::barline::Type::Regular) {
        if (classification.isShort) {
            setBarlineData(measure, mx::api::BarlineType::short_, mx::api::HorizontalAlignment::right);
        }
    } else {
        setBarline(context, measure, classification.type, mx::api::HorizontalAlignment::right);
    }

    const auto setRepeat = [&](mx::api::HorizontalAlignment location, mx::api::BarlineType repeatBarlineType,
                               mx::api::RepeatDirection repeatDirection) {
        auto& barline = ensureBarlineData(measure, location);
        if (barline.barlineType == mx::api::BarlineType::unspecified || barline.barlineType == mx::api::BarlineType::normal) {
            barline.barlineType = repeatBarlineType;
        }
        barline.repeat = true;
        barline.repeatDirection = repeatDirection;
        barline.repeatWinged = enumConvert<mx::api::RepeatWinged>(context.finaleOptions.repeatOptions->wingStyle);
        /// @todo It may be possible to derive repeatAfterJump from Finale repeat pass numbers.
        /// Wait for a real-world need before attempting that semantic mapping.
    };

    if (musxMeasure->forwardRepeatBar) {
        setRepeat(mx::api::HorizontalAlignment::left, mx::api::BarlineType::heavyLight, mx::api::RepeatDirection::forward);
    }
    if (musxMeasure->backwardsRepeatBar) {
        setRepeat(mx::api::HorizontalAlignment::right, mx::api::BarlineType::lightHeavy, mx::api::RepeatDirection::backward);
    }
}

void assignRepeatEndings(const MusicXmlMusxMapping& context, mx::api::PartData& part)
{
    const auto endingStarts = context.document->getOthers()->getArray<others::RepeatEndingStart>(context.forPartId);
    for (const auto& ending : endingStarts) {
        const auto measureIndex = static_cast<size_t>(ending->getCmper() - 1);
        ASSERT_IF (measureIndex >= part.measures.size()) {
            continue;
        }
        auto endingData = mx::api::EndingData{};
        endingData.type = mx::api::EndingType::start;
        // Only the ending's own Show setting hides it. Its staff list and Top Staff Only choose which
        // staves of a score display it; see the ending-visibility entry in design-decisions.md.
        if (ending->hidden) {
            endingData.printObject = mx::api::Bool::no;
        }
        if (const auto passList = context.document->getOthers()->get<others::RepeatPassList>(context.forPartId, ending->getCmper())) {
            endingData.numbers = passList->values;
        }

        // MusicXML displays the `number` attribute when `<ending>` carries no text of its own, so send
        // Finale's ending text only when it says something the numbers do not. That covers custom
        // ending text and the "Add Period" repeat option, which appends a period to the pass list.
        const auto numberText = [&endingData]() {
            std::string result;
            for (int pass : endingData.numbers) {
                if (!result.empty()) {
                    result += ", ";
                }
                result += std::to_string(pass);
            }
            return result;
        }();
        if (auto endingText = ending->createEndingText(); endingText != numberText) {
            endingData.text = std::move(endingText);
        }
        ensureBarlineData(part.measures[measureIndex], mx::api::HorizontalAlignment::left).ending = endingData;

        const auto endMeasureIndex = static_cast<size_t>(ending->getCmper() + ending->calcEndingLength() - 2);
        ASSERT_IF (endMeasureIndex >= part.measures.size()) {
            continue;
        }
        // The closing bracket repeats the numbers so that both barlines identify the same ending,
        // but not the text: MusicXML draws the label at every `<ending>` that carries one.
        endingData.type = ending->calcIsOpen() ? mx::api::EndingType::discontinue : mx::api::EndingType::stop;
        endingData.text.clear();
        ensureBarlineData(part.measures[endMeasureIndex], mx::api::HorizontalAlignment::right).ending = std::move(endingData);
    }
}

mx::api::KeyMode musicXmlKeyModeFromMusxKeySignature(const MusxInstance<KeySignature>& keySignature, bool staffHidesKeySignature)
{
    if (keySignature->keyless || keySignature->hideKeySigShowAccis || staffHidesKeySignature) {
        return mx::api::KeyMode::none;
    }
    if (keySignature->isMajor()) {
        return mx::api::KeyMode::major;
    }
    if (keySignature->isMinor()) {
        return mx::api::KeyMode::minor;
    }
    if (const auto mode = keySignature->calcDiatonicMode()) {
        return enumConvert<mx::api::KeyMode>(*mode);
    }
    return mx::api::KeyMode::unspecified;
}

mx::api::ComplexTimeSymbol musicXmlTimeSignatureSymbol(const MusxInstance<TimeSignature>& timeSignature)
{
    if (!timeSignature->getAbbreviatedSymbol()) {
        return mx::api::ComplexTimeSymbol::unspecified;
    }
    if (timeSignature->isCommonTime()) {
        return mx::api::ComplexTimeSymbol::common;
    }
    if (timeSignature->isCutTime()) {
        return mx::api::ComplexTimeSymbol::cut;
    }
    return mx::api::ComplexTimeSymbol::unspecified;
}

std::string musicXmlDecimalText(const Fraction& value)
{
    if (value.denominator() == 1) {
        return std::to_string(value.numerator());
    }

    constexpr int timeSignatureDecimalPlaces = 6;
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(timeSignatureDecimalPlaces)
           << static_cast<double>(value.numerator()) / static_cast<double>(value.denominator());
    auto result = stream.str();
    while (!result.empty() && result.back() == '0') {
        result.pop_back();
    }
    if (!result.empty() && result.back() == '.') {
        result.pop_back();
    }
    return result;
}

std::optional<mx::api::TimeFraction> musicXmlTimeFraction(const TimeSignature::TimeSigComponent& componentIn)
{
    if (componentIn.counts.empty() || componentIn.units.empty()) {
        return std::nullopt;
    }

    const auto join = [](const auto& values, const auto& formatter) {
        std::string result;
        for (const auto& value : values) {
            if (!result.empty()) {
                result += " + ";
            }
            result += formatter(value);
        }
        return result;
    };

    const auto componentNormalized = componentIn.normalizeCompound();
    const auto counts = componentNormalized.counts;
    const auto units = componentNormalized.units;

    auto beats = join(counts, [](const Fraction& count) { return musicXmlDecimalText(count); });
    auto beatType = join(units, [](Edu unit) {
        if (!unit) {
            return std::string{};
        }
        return musicXmlDecimalText(Fraction(EDU_PER_WHOLE_NOTE, unit));
    });
    if (beatType.empty()) {
        return std::nullopt;
    }
    return mx::api::TimeFraction{std::move(beats), std::move(beatType)};
}

void processTempoChanges(MusicXmlMusxMapping& context, mx::api::MeasureData& measure, const MusxInstance<others::Measure>& musxMeasure)
{
    if (!context.denigmaContext->includeTempoTool || measure.staves.empty()) {
        return;
    }

    std::optional<NoteType> tempoUnit;
    const auto tempoChanges = musxMeasure->getDocument()->getOthers()->getArray<others::TempoChange>(SCORE_PARTID, musxMeasure->getCmper());
    auto& directions = measure.staves.front().directions;
    for (const auto& tempoChange : tempoChanges) {
        if (tempoChange->isRelative) {
            continue;
        }
        if (!tempoUnit) {
            auto [count, unit] = musxMeasure->createTimeSignature()->calcSimplified();
            static_cast<void>(count);
            tempoUnit = (std::min)(unit, NoteType::Quarter);
        }
        const auto noteType = tempoUnit.value_or(NoteType::Quarter);
        const double quarterNotesPerMinute = musicXmlQuarterNotesPerMinute(tempoChange->getAbsoluteTempo(noteType), Edu(noteType));
        if (quarterNotesPerMinute < 0.0) {
            continue;
        }

        mx::api::DirectionData direction;
        direction.tickTimePosition = context.timing.calcNearestMusicXmlDivisions(Fraction::fromEdu(tempoChange->eduPosition));
        direction.isStaffValueSpecified = false;
        direction.soundData.tempo = quarterNotesPerMinute;
        direction.isSoundDataSpecified = direction.soundData.isSpecified();
        directions.emplace_back(std::move(direction));
    }
}

mx::api::TimeFraction musicXmlCumulativeTimeFraction(const MusxInstance<TimeSignature>& timeSignature)
{
    auto [count, noteType] = timeSignature->calcSimplified();
    if (count.remainder()) {
        if ((Edu(noteType) % count.denominator()) == 0) {
            noteType = NoteType(Edu(noteType) / count.denominator());
            count *= count.denominator();
        }
    }
    return {std::to_string(count.quotient()), std::to_string(EDU_PER_WHOLE_NOTE / Edu(noteType))};
}

mx::api::TimeChoice createTimeChoice(const MusxInstance<TimeSignature>& timeSignature)
{
    auto metered = mx::api::MeteredTimeSignature{};
    metered.fractions.clear();
    for (const auto& component : timeSignature->components) {
        auto fraction = musicXmlTimeFraction(component);
        if (!fraction) {
            metered.fractions.clear();
            break;
        }
        metered.fractions.emplace_back(std::move(*fraction));
    }
    if (metered.fractions.empty()) {
        metered.fractions.emplace_back(musicXmlCumulativeTimeFraction(timeSignature));
    }
    metered.symbol = musicXmlTimeSignatureSymbol(timeSignature);
    auto result = mx::api::TimeChoice{mx::api::ComplexTimeSignature{std::move(metered)}};
    result.isImplicit = false;
    return result;
}

int musicXmlKeyFifths(const MusicXmlMusxMapping& context, const MusxInstance<KeySignature>& keySignature, MeasCmper measureId,
    KeySignature::KeyContext keyContext, bool staffHidesKeySignature)
{
    if (keySignature->keyless || keySignature->hideKeySigShowAccis || staffHidesKeySignature) {
        return 0;
    }
    if (keySignature->calcEDODivisions() != music_theory::STANDARD_12EDO_STEPS) {
        context.logMessage(LogMsg() << "Skipping unsupported microtonal key signature in measure " << measureId << ".", MessageSeverity::Info);
        return 0;
    }
    if (!keySignature->isLinear()) {
        return 0;
    }
    return keySignature->getAlteration(keyContext);
}

mx::api::Accidental musicXmlAccidentalFor12EdoAlteration(int alteration)
{
    constexpr int kTripleFlat = -3;
    constexpr int kDoubleFlat = -2;
    constexpr int kFlat = -1;
    constexpr int kSharp = 1;
    constexpr int kDoubleSharp = 2;
    constexpr int kTripleSharp = 3;
    switch (alteration) {
    case kTripleFlat: return mx::api::Accidental::tripleFlat;
    case kDoubleFlat: return mx::api::Accidental::flatFlat;
    case kFlat: return mx::api::Accidental::flat;
    case kSharp: return mx::api::Accidental::sharp;
    case kDoubleSharp: return mx::api::Accidental::doubleSharp;
    case kTripleSharp: return mx::api::Accidental::tripleSharp;
    default: return mx::api::Accidental::none;
    }
}

void populateNonTraditional12EdoKey(
    const MusicXmlMusxMapping& context, const MusxInstance<KeySignature>& keySignature, MeasCmper measureId, mx::api::KeyData& key)
{
    const auto mode = keySignature->getKeyMode();
    const auto amounts = context.document->getOthers()->get<others::AcciAmountSharps>(SCORE_PARTID, mode);
    const auto order = context.document->getOthers()->get<others::AcciOrderSharps>(SCORE_PARTID, mode);
    if (!amounts || !order) {
        context.logMessage(
            LogMsg() << "Skipping incomplete non-linear key signature " << mode << " in measure " << measureId << ".", MessageSeverity::Info);
        return;
    }

    for (size_t index = 0; index < amounts->values.size() && index < order->values.size(); ++index) {
        const int alteration = amounts->values[index];
        if (alteration == 0) {
            break;
        }
        const auto noteNameIndex = order->values[index];
        if (noteNameIndex >= music_theory::STANDARD_DIATONIC_STEPS) {
            context.logMessage(LogMsg() << "Skipping invalid pitch index " << noteNameIndex << " in non-linear key signature " << mode
                                        << " in measure " << measureId << ".",
                MessageSeverity::Info);
            continue;
        }
        const auto noteName = static_cast<music_theory::NoteName>(noteNameIndex);
        key.nonTraditional.emplace_back(enumConvert<mx::api::Step>(noteName), alteration, 0.0, musicXmlAccidentalFor12EdoAlteration(alteration));
    }
}

mx::api::KeyData createKeyData(const MusicXmlMusxMapping& context, const MusxInstance<KeySignature>& keySignature, MeasCmper measureId,
    KeySignature::KeyContext keyContext, bool hideKeySignatureAndShowAccidentals, bool hideKeySignature)
{
    auto key = mx::api::KeyData{};
    if (hideKeySignature) {
        key.printObject = mx::api::Bool::no;
    }
    const bool keySignatureApplies = !(keySignature->keyless || keySignature->hideKeySigShowAccis || hideKeySignatureAndShowAccidentals);
    if (keySignatureApplies && keySignature->isNonLinear() && keySignature->calcEDODivisions() == music_theory::STANDARD_12EDO_STEPS) {
        populateNonTraditional12EdoKey(context, keySignature, measureId, key);
        return key;
    }
    key.fifths = musicXmlKeyFifths(context, keySignature, measureId, keyContext, hideKeySignatureAndShowAccidentals);
    key.mode = musicXmlKeyModeFromMusxKeySignature(keySignature, hideKeySignatureAndShowAccidentals);
    return key;
}

bool keyDataEqualIgnoringStaffIndex(const mx::api::KeyData& lhs, const mx::api::KeyData& rhs)
{
    auto normalizedLhs = lhs;
    auto normalizedRhs = rhs;
    normalizedLhs.staffIndex = -1;
    normalizedRhs.staffIndex = -1;
    return normalizedLhs == normalizedRhs;
}

bool keyDataChanged(const std::optional<mx::api::KeyData>& previous, const mx::api::KeyData& current)
{
    return !previous || !keyDataEqualIgnoringStaffIndex(*previous, current);
}

void assignKeySignatures(const MusicXmlMusxMapping& context, mx::api::MeasureData& measure, const MusxInstance<others::Measure>& musxMeasure,
    const std::vector<StaffCmper>& staves, std::vector<std::optional<mx::api::KeyData>>& prevKeyData)
{
    std::vector<mx::api::KeyData> currentKeyData;
    currentKeyData.reserve(staves.size());
    for (size_t staffIndex = 0; staffIndex < staves.size(); ++staffIndex) {
        const auto staff = others::StaffComposite::createCurrent(context.document, context.forPartId, staves[staffIndex], musxMeasure->getCmper(), 0);
        const auto keyContext =
            staff && staff->calcUsesWrittenPitch(context.pitchMode) ? KeySignature::KeyContext::Written : KeySignature::KeyContext::Concert;
        auto key = createKeyData(context, musxMeasure->createKeySignature(staves[staffIndex]), musxMeasure->getCmper(), keyContext,
            staff && staff->hideKeySigsShowAccis, staff && staff->hideKeySigs);
        key.staffIndex = static_cast<int>(staffIndex);
        currentKeyData.emplace_back(key);
    }

    const bool forceEmit = musxMeasure->showKey == others::Measure::ShowKeySigMode::Always;
    bool shouldEmit = forceEmit;
    /// @note MusicXML <cancel> is intentionally not exported yet. If we need Finale-style
    /// explicit cancellation naturals later, this previous/current key comparison is the
    /// place to decide whether to populate mx::api::KeyData::cancel.
    for (size_t index = 0; index < currentKeyData.size(); ++index) {
        shouldEmit = shouldEmit || keyDataChanged(prevKeyData[index], currentKeyData[index]);
    }
    bool allStavesShareKey = true;
    for (size_t index = 1; index < currentKeyData.size(); ++index) {
        if (!keyDataEqualIgnoringStaffIndex(currentKeyData.front(), currentKeyData[index])) {
            allStavesShareKey = false;
            break;
        }
    }

    if (shouldEmit && allStavesShareKey && !currentKeyData.empty()) {
        auto key = currentKeyData.front();
        key.staffIndex = -1;
        measure.keys.emplace_back(key);
    } else if (shouldEmit) {
        for (const auto& key : currentKeyData) {
            measure.keys.emplace_back(key);
        }
    }

    for (size_t index = 0; index < currentKeyData.size(); ++index) {
        prevKeyData[index] = currentKeyData[index];
    }
}

mx::api::ClefData musicXmlClefFromMusxClef(
    const MusxInstance<options::ClefOptions::ClefDef>& clefDef, const MusxInstance<others::StaffComposite>& staff)
{
    auto result = mx::api::ClefData{};
    const auto clef = classify::classifyClef(clefDef, staff);
    if (clef.type == music_theory::ClefType::Unknown) {
        result.setTreble();
        result.printObject = mx::api::Bool::no;
    } else {
        result.symbol = enumConvert<mx::api::ClefSymbol>(clef.type);
        if (isPercussionClef(clef.type)) {
            // MusicXML places notes under a percussion clef at treble positions whatever its line, and Finale
            // writes none.
            result.isLineSpecified = false;
        } else {
            result.line = musicXmlStaffPosition(staff, clefDef->staffPosition) / 2;
        }
        result.octaveChange = clef.octave;
        if (clef.isBlank) {
            result.printObject = mx::api::Bool::no;
        }
    }
    // mx::api defaults isOctaveChangeSpecified to true, so an ordinary clef would otherwise write a
    // meaningless <clef-octave-change>0</clef-octave-change>.
    result.isOctaveChangeSpecified = result.octaveChange != 0;
    return result;
}

void assignTimeSignature(const MusicXmlMusxMapping& context, mx::api::MeasureData& measure, const MusxInstance<others::Measure>& musxMeasure,
    const std::vector<StaffCmper>& staves, std::vector<std::optional<mx::api::TimeChoice>>& prevTimeSigs)
{
    ASSERT_IF (staves.empty()) {
        return;
    }

    // Staff-level hiding trumps the measure's show mode: a staff that hides time signatures
    // never shows one, even for ShowTimeSigMode::Always.
    const auto staffHidesTimeSignature = [&](StaffCmper staffId) {
        const auto staff = others::StaffComposite::createCurrent(context.document, context.forPartId, staffId, musxMeasure->getCmper(), 0);
        if (!staff) {
            return false;
        }
        return context.forPartId == SCORE_PARTID ? staff->hideTimeSigs : staff->hideTimeSigsInParts;
    };
    const bool measureNeverShows = musxMeasure->showTime == others::Measure::ShowTimeSigMode::Never;
    const bool measureAlwaysShows = musxMeasure->showTime == others::Measure::ShowTimeSigMode::Always;

    // The base choices carry only staff-level visibility and drive the measure-to-measure
    // carry-forward comparison. Measure-scoped visibility (Never/Always) is applied only to
    // the emitted copies, so it cannot trigger spurious restatements on following measures.
    std::vector<mx::api::TimeChoice> baseTimeSigs;
    std::vector<mx::api::TimeChoice> emitTimeSigs;
    std::vector<bool> staffForced(staves.size());
    baseTimeSigs.reserve(staves.size());
    emitTimeSigs.reserve(staves.size());
    for (size_t staffIndex = 0; staffIndex < staves.size(); ++staffIndex) {
        auto baseTimeSig = createTimeChoice(musxMeasure->createDisplayTimeSignature(staves[staffIndex]));
        const bool staffHides = staffHidesTimeSignature(staves[staffIndex]);
        if (staffHides) {
            baseTimeSig.display = mx::api::Bool::no;
        }
        auto emitTimeSig = baseTimeSig;
        if (measureNeverShows) {
            emitTimeSig.display = mx::api::Bool::no;
        } else if (measureAlwaysShows && !staffHides) {
            emitTimeSig.display = mx::api::Bool::yes;
            staffForced[staffIndex] = true;
        }
        baseTimeSigs.emplace_back(std::move(baseTimeSig));
        emitTimeSigs.emplace_back(std::move(emitTimeSig));
    }

    const bool allStavesSame =
        std::all_of(emitTimeSigs.begin(), emitTimeSigs.end(), [&](const auto& emitTimeSig) { return emitTimeSig == emitTimeSigs.front(); });
    const auto staffEmits = [&](size_t staffIndex) { return staffForced[staffIndex] || prevTimeSigs[staffIndex] != baseTimeSigs[staffIndex]; };

    if (allStavesSame) {
        // An unnumbered <time> applies to (and resets) every staff, so emit one part-wide
        // time signature as soon as any staff's effective signature changed (or is forced).
        bool anyStaffEmits = false;
        for (size_t staffIndex = 0; staffIndex < staves.size(); ++staffIndex) {
            anyStaffEmits = anyStaffEmits || staffEmits(staffIndex);
        }
        if (anyStaffEmits) {
            measure.timeSignature = emitTimeSigs.front();
        }
    } else {
        for (size_t staffIndex = 0; staffIndex < staves.size(); ++staffIndex) {
            if (staffEmits(staffIndex)) {
                measure.staffTimeSignatures[static_cast<int>(staffIndex)] = emitTimeSigs[staffIndex];
            }
        }
    }

    for (size_t staffIndex = 0; staffIndex < staves.size(); ++staffIndex) {
        prevTimeSigs[staffIndex] = std::move(baseTimeSigs[staffIndex]);
    }
}

void assignClefs(MusicXmlMusxMapping& context, mx::api::StaffData& staff, StaffCmper staffId, const MusxInstance<others::Measure>& musxMeasure,
    std::optional<ClefIndex>& prevClefIndex)
{
    const auto& musxDocument = musxMeasure->getDocument();
    const auto measureStartStaff = others::StaffComposite::createCurrent(musxDocument, context.forPartId, staffId, musxMeasure->getCmper(), 0);
    if (!measureStartStaff) {
        context.logMessage(LogMsg() << "No staff information found for staff " << staffId << ".", MessageSeverity::Warning);
        return;
    }

    auto addClef = [&](const others::Staff::ClefChange& clefChange) {
        const auto clefIndex = clefChange.clefIndex;
        const auto location = clefChange.position;
        // A clef that repeats the prevailing one is not a clef change, so MusicXML's normal
        // clef sequence would not display it. Finale's ShowClefMode::Always forces it to show,
        // and MusicXML expresses exactly that with clef@additional.
        const bool isRestatement = clefIndex == prevClefIndex;
        const bool isForcedRestatement = isRestatement && clefChange.showClefMode == ShowClefMode::Always;
        if (isRestatement && !isForcedRestatement) {
            return;
        }
        auto musxStaff = measureStartStaff;
        if (location && clefChange.showClefMode == ShowClefMode::WhenNeeded) {
            musxStaff =
                others::StaffComposite::createCurrent(musxDocument, context.forPartId, staffId, musxMeasure->getCmper(), location.calcEduDuration());
        }
        if (!musxStaff) {
            context.logMessage(LogMsg() << "No staff information found for staff " << staffId << ".", MessageSeverity::Warning);
            return;
        }

        auto clef = musicXmlClefFromMusxClef(context.finaleOptions.clefOptions->getClefDef(clefIndex), musxStaff);
        clef.tickTimePosition = context.timing.calcNearestMusicXmlDivisionsForStaff(musxMeasure, staffId, location);
        // MUSX only records "place clef after barline" for a measure-start clef, and MusicXML
        // ignores after-barline on mid-measure clefs. Finale's default placement (before the
        // barline) is also the notation default, so leave that case unspecified.
        if (location) {
            clef.location = mx::api::ClefLocation::midMeasure;
        } else if (clefChange.afterBarline) {
            clef.location = mx::api::ClefLocation::afterBarline;
        } else {
            clef.location = mx::api::ClefLocation::unspecified;
        }
        if (isForcedRestatement) {
            clef.additional = mx::api::Bool::yes;
        }
        if (clefChange.showClefMode == ShowClefMode::Never || (clefChange.showClefMode == ShowClefMode::WhenNeeded && musxStaff->hideClefs)) {
            clef.printObject = mx::api::Bool::no;
        }
        staff.clefs.emplace_back(clef);
        prevClefIndex = clefIndex;
    };

    std::map<Fraction, std::array<std::optional<others::Staff::ClefChange>, 2>> changes;
    for (const bool written : {false, true}) {
        measureStartStaff->iterateClefsAtMeasure(musxMeasure->getCmper(), written, [&](const others::Staff::ClefChange& change) {
            changes[change.position][written ? 1 : 0] = change;
            return true;
        });
    }
    for (const auto& [position, views] : changes) {
        const auto staffAtChange =
            others::StaffComposite::createCurrent(context.document, context.forPartId, staffId, musxMeasure->getCmper(), position.calcEduDuration());
        const bool written = staffAtChange->calcUsesWrittenPitch(context.pitchMode);
        if (const auto& selected = views[written ? 1 : 0]) {
            addClef(*selected);
        } else {
            others::Staff::ClefChange change;
            change.position = position;
            change.clefIndex = staffAtChange->calcClefIndex(written);
            change.showClefMode = ShowClefMode::WhenNeeded;
            addClef(change);
        }
    }
}

/// Writes each change of the part's instrument as a new sound for the part's one MusicXML instrument.
/// The part was made from musxdom's instrument for these staves, so its changes are the ones that
/// instrument reports, which musxdom has already checked for agreement among the staves.
void assignInstrumentChanges(MusicXmlMusxMapping& context, mx::api::PartData& part, const std::vector<StaffCmper>& staves)
{
    const auto* instrument = context.document->getInstruments().getInstrumentForStaff(staves.front());
    if (!instrument) {
        return;
    }
    std::optional<std::string> prevInstUuid;
    for (const auto& [point, change] : instrument->getChanges()) {
        const auto& instUuid = change.identity.instUuid;
        // The first change is the instrument the part starts with, which the part already states.
        const bool isStart = !prevInstUuid;
        const bool isSameInstrument = prevInstUuid == instUuid;
        prevInstUuid = instUuid;
        if (isStart || isSameInstrument || size_t(point.measureId) > part.measures.size()) {
            continue;
        }
        const auto sound = musicXmlInstrumentSoundFromUuid(instUuid);
        if (!sound) {
            continue;
        }
        mx::api::DirectionData direction;
        // musxdom locates an instrument change where its staff style assignment does, in the top staff's time.
        const auto musxMeasure = context.document->getOthers()->get<others::Measure>(context.forPartId, point.measureId);
        direction.tickTimePosition = context.timing.calcNearestMusicXmlDivisionsForStaff(musxMeasure, staves.front(), point.position);
        direction.isStaffValueSpecified = false;
        direction.soundData.instrumentChange = mx::api::InstrumentChangeData{};
        direction.soundData.instrumentChange->soundID = sound->soundId;
        direction.soundData.instrumentChange->soloOrEnsemble = enumConvert<mx::api::SoloOrEnsemble>(sound->soloOrEnsemble);
        direction.isSoundDataSpecified = true;
        part.measures[size_t(point.measureId - 1)].staves.front().directions.emplace_back(std::move(direction));
    }
}

/// Writes the transposition or for-part that a staff-state change exports as.
void assignTranspositionChange(const MusicXmlMusxMapping& context, mx::api::MeasureData& measure, const classify::StaffStateChange& change,
    std::optional<int> staffIndex, int tickTimePosition)
{
    // Only one of a transposition and a for-part is in effect, and each replaces the other, so a
    // change writes only the one it exports as. A return to concert pitch is a transposition with no
    // interval, whichever it ends.
    const auto& previous = change.previous.transposition;
    const auto& current = change.current.transposition;
    const bool intervalChanged = current.displacement != previous.displacement || current.alteration != previous.alteration;
    std::visit(
        [&](auto exported) {
            using Exported = decltype(exported);
            if constexpr (std::is_same_v<Exported, mx::api::TransposeData>) {
                if (!intervalChanged) {
                    return;
                }
                exported.staffIndex = staffIndex.value_or(mx::api::INDEX_UNSPECIFIED);
                exported.tickTimePosition = tickTimePosition;
                measure.transpositions.emplace_back(exported);
            } else if constexpr (std::is_same_v<Exported, mx::api::ForPartData>) {
                exported.staffIndex = staffIndex.value_or(mx::api::INDEX_UNSPECIFIED);
                exported.tickTimePosition = tickTimePosition;
                measure.forParts.emplace_back(exported);
            } else {
                // Only a staff that exported something has anything to end.
                const bool previousExported = intervalChanged || (context.musicXmlScore->concertScore && previous.clef);
                if (!previousExported) {
                    return;
                }
                mx::api::TransposeData transpose;
                transpose.staffIndex = staffIndex.value_or(mx::api::INDEX_UNSPECIFIED);
                transpose.tickTimePosition = tickTimePosition;
                measure.transpositions.emplace_back(transpose);
            }
        },
        createMusicXmlTransposition(context, current, change.staff));
}

/// Writes the full and abbreviated part-name displays for a staff-state change to the top staff's names or their visibility.
/// @param prevNames The names in effect before the change. Updated to those in effect after it.
void assignNameChange(
    const MusicXmlMusxMapping& context, mx::api::MeasureData& measure, const classify::StaffStateChange& change, MusicXmlPartNames& prevNames)
{
    const auto names = musicXmlPartNames(context, change.staff);
    // The two are written together, so a reader never pairs a new name with a stale abbreviation.
    if (names != prevNames) {
        measure.partNameDisplay = names.fullNameDisplay;
        measure.partAbbreviationDisplay = names.abbreviatedNameDisplay;
    }
    prevNames = names;
}

/// @brief Writes the tuning, capo and fret display of a tablature staff where they change.
///
/// The tuning is the open strings without the capo, which the capo then raises, so a fret counts from the capo as it
/// does in Finale. Finale's own export does the same.
static void assignTablatureStaffDetails(MusicXmlMusxMapping& context, mx::api::StaffDetailsData& staffDetails,
    const classify::staff_state::Tablature& tablature, const std::optional<classify::staff_state::Tablature>& written, int staffLines,
    const MusxInstance<others::Measure>& musxMeasure, StaffCmper staffId)
{
    if (!tablature.fretInstrument || tablature.fretInstrument->strings.empty()) {
        return;
    }
    const auto pitches = tablature.calcStringPitches(/*includeCapo*/ false, classify::calcKeyPrefersFlats(musxMeasure, staffId));
    // Finale draws string 1 on the top line, and MusicXML counts lines up from the bottom. The tunings are listed from
    // the bottom line up, as Finale's own export lists them.
    if (int(pitches.size()) > staffLines) {
        context.logMessage(LogMsg() << "Tablature staff " << staffId << " has " << pitches.size() << " strings but " << staffLines
                                    << " lines in measure " << musxMeasure->getCmper()
                                    << "; the tuning of the strings below the bottom line is not exported.",
            MessageSeverity::Info);
    }
    for (size_t index = pitches.size(); index-- > 0;) {
        const int line = staffLines - int(index);
        if (line < 1) {
            continue;
        }
        auto& tuning = staffDetails.staffTunings.emplace_back();
        tuning.line = line;
        tuning.tuningStep = enumConvert<mx::api::Step>(pitches[index].noteName);
        tuning.tuningAlter = pitches[index].alteration;
        tuning.tuningOctave = pitches[index].octave;
    }
    // A capo or letters stay in effect until stated otherwise, so their removal is stated too.
    const bool hadCapo = written && written->capoPosition != 0;
    if (tablature.capoPosition != 0 || hadCapo) {
        staffDetails.capo = tablature.capoPosition;
    }
    const bool hadLetters = written && written->useLetters;
    if (tablature.useLetters) {
        staffDetails.showFrets = mx::api::ShowFrets::letters;
    } else if (hadLetters) {
        staffDetails.showFrets = mx::api::ShowFrets::numbers;
    }
}

/// @brief Writes whether a staff is shown, and whether a hidden staff keeps its space, where its Force Hide Staff visibility changes.
///
/// A cutaway staff keeps its space and a hidden one gives it up. A hidden staff states `print-spacing="no"` rather than
/// leaving it to the reader's default.
static void assignStaffVisibility(mx::api::StaffDetailsData& staffDetails, StaffVisibility visibility)
{
    switch (visibility) {
    case StaffVisibility::Show:
        staffDetails.printObject = mx::api::Bool::yes;
        staffDetails.printSpacing = mx::api::Bool::unspecified;
        break;
    case StaffVisibility::Hide:
        staffDetails.printObject = mx::api::Bool::no;
        staffDetails.printSpacing = mx::api::Bool::no;
        break;
    case StaffVisibility::Cutaway:
        staffDetails.printObject = mx::api::Bool::no;
        staffDetails.printSpacing = mx::api::Bool::yes;
        break;
    }
}

/// @brief Returns the keys in @p staff's voices of those among @p visibleVoices that were exported.
///
/// A visible voice is not exported when it is a cue that the requested part does not show.
std::vector<int> musicXmlVoiceKeysForVisibleVoices(
    const mx::api::StaffData& staff, const std::vector<classify::staff_state::VisibleVoice>& visibleVoices, size_t staffIndex)
{
    std::vector<int> result;
    for (const auto& [layer, voice] : visibleVoices) {
        const int voiceKey = musicXmlVoiceNumber(staffIndex, layer, voice) - 1;
        const auto voiceIt = staff.voices.find(voiceKey);
        if (voiceIt != staff.voices.end() && !voiceIt->second.notes.empty()) {
            result.push_back(voiceKey);
        }
    }
    return result;
}

/// @brief Writes the one- and two-bar repeat signs of a staff, except where they would hide notes that Finale shows.
/// (See design-decisions.md.)
void assignMeasureRepeats(const MusicXmlMusxMapping& context, mx::api::PartData& part, const std::vector<classify::MeasureRepeat>& repeats,
    StaffCmper staffId, size_t staffIndex)
{
    const auto logRepeat = [&](MeasCmper measureId, int length, const std::string& outcome) {
        context.logMessage(LogMsg() << "Staff " << staffId << " has a " << length << "-bar repeat in measure " << measureId << " " << outcome,
            MessageSeverity::Info);
    };
    for (const auto& repeat : repeats) {
        if (repeat.reachesBeforeStart()) {
            logRepeat(repeat.startMeasure, repeat.length, "that would reach back before the first measure; it is not exported.");
        } else if (repeat.extendsPastEnd) {
            logRepeat(repeat.startMeasure, repeat.length, "that would extend past the last measure; it is not exported.");
        } else if (repeat.showsOtherLayers) {
            logRepeat(
                repeat.startMeasure, repeat.length, "that leaves the notes of other layers visible; its notes are exported without the repeat sign.");
        } else {
            for (int offset = 0; offset < repeat.length; ++offset) {
                auto& staff = part.measures[size_t(repeat.startMeasure - 1 + offset)].staves[staffIndex];
                staff.measureRepeat.emplace().measures = repeat.length;
                // A two-bar repeat sign can cover a measure that has slashes of its own.
                staff.slashNotation.clear();
            }
        }
        if (repeat.conflictingLength != 0) {
            logRepeat(MeasCmper(repeat.startMeasure + 1), repeat.conflictingLength,
                "that falls inside the " + std::to_string(repeat.length) + "-bar repeat beginning in measure " + std::to_string(repeat.startMeasure)
                    + "; it is not exported.");
        }
    }
}

/// @brief Writes a stretch of a staff's slashes or rhythmic notation as measure styles.
/// @param start Where @p notation takes effect.
/// @param end Where the staff's next notation takes effect, or the start of the measure after the last.
void assignSlashNotation(const MusicXmlMusxMapping& context, mx::api::PartData& part, const MusxInstanceList<others::Measure>& musxMeasures,
    const classify::staff_state::AlternateNotation& notation, const MusicPoint& start, const MusicPoint& end, StaffCmper staffId, size_t staffIndex)
{
    const bool isRhythmic = notation.style == others::Staff::AlternateNotation::Rhythmic;
    for (MusicPoint point = start; point < end; point = MusicPoint(MeasCmper(point.measureId + 1), Fraction{})) {
        const auto measureIndex = size_t(point.measureId - 1);
        auto& staff = part.measures[measureIndex].staves[staffIndex];
        const auto calcTick = [&](const Fraction& position) {
            return position ? context.timing.calcNearestMusicXmlDivisionsForStaff(musxMeasures[measureIndex], staffId, position) : 0;
        };
        mx::api::SlashData slash;
        slash.useStems = isRhythmic ? mx::api::Bool::yes : mx::api::Bool::no;
        mx::api::SlashNotationChoice choice{slash};
        choice.tickTimePosition = calcTick(point.position);
        if (point.measureId == end.measureId) {
            choice.stopTickTimePosition = calcTick(end.position);
            if (*choice.stopTickTimePosition <= choice.tickTimePosition) {
                continue;
            }
        }
        if (!isRhythmic && notation.slashDots) {
            choice.useDots = mx::api::Bool::yes;
        }
        choice.exceptVoices = musicXmlVoiceKeysForVisibleVoices(
            staff, classify::calcVisibleVoices(context.document, context.forPartId, staffId, point.measureId, notation), staffIndex);
        staff.slashNotation.push_back(std::move(choice));
    }
}

/// @brief Writes a stretch of a staff's alternate notation as measure styles, except for repeat signs.
/// @param measureRepeats Receives the repeat signs. assignMeasureRepeats writes them once all of the staff's are known.
/// @param start Where @p notation takes effect.
/// @param end Where the staff's next notation takes effect, or the start of the measure after the last.
void assignAlternateNotation(const MusicXmlMusxMapping& context, mx::api::PartData& part, const MusxInstanceList<others::Measure>& musxMeasures,
    std::vector<classify::MeasureRepeat>& measureRepeats, const classify::staff_state::AlternateNotation& notation, const MusicPoint& start,
    const MusicPoint& end, StaffCmper staffId, size_t staffIndex)
{
    switch (notation.style) {
    case others::Staff::AlternateNotation::SlashBeats:
    case others::Staff::AlternateNotation::Rhythmic:
        assignSlashNotation(context, part, musxMeasures, notation, start, end, staffId, staffIndex);
        break;
    case others::Staff::AlternateNotation::OneBarRepeat:
    case others::Staff::AlternateNotation::TwoBarRepeat:
        classify::appendMeasureRepeats(measureRepeats, notation, start, end, context.document, context.forPartId, staffId);
        break;
    case others::Staff::AlternateNotation::Normal:
    case others::Staff::AlternateNotation::Blank:
    case others::Staff::AlternateNotation::BlankWithRests:
        // MusicXML has no measure style for these.
        break;
    }
}

void assignStaffAttributes(MusicXmlMusxMapping& context, mx::api::PartData& part, const MusxInstanceList<others::Measure>& musxMeasures,
    const std::vector<StaffCmper>& staves)
{
    ASSERT_IF (part.measures.size() != musxMeasures.size() || musxMeasures.empty()) {
        context.logMessage(LogMsg() << "Cannot assign MusicXML staff attributes for part " << part.uniqueId
                                    << ": measure count mismatch or empty MUSX measure list (MusicXML measures=" << part.measures.size()
                                    << ", MUSX measures=" << musxMeasures.size() << ").",
            MessageSeverity::Warning);
        return;
    }

    const auto startingNamesIt = context.partIdToStartingNames.find(part.uniqueId);
    ASSERT_IF (startingNamesIt == context.partIdToStartingNames.end()) {
        context.logMessage(LogMsg() << "Cannot assign MusicXML staff attributes for part " << part.uniqueId << ": it has no starting names.",
            MessageSeverity::Warning);
        return;
    }

    for (size_t staffIndex = 0; staffIndex < staves.size(); ++staffIndex) {
        const auto staffId = staves[staffIndex];
        const auto staffMeasure = [&](const MusicPoint& point, const char* attributeKind) -> mx::api::MeasureData* {
            auto& measure = part.measures[size_t(point.measureId - 1)];
            ASSERT_IF (measure.staves.size() != staves.size()) {
                context.logMessage(LogMsg() << "Measure " << point.measureId << " in part " << part.uniqueId << " has " << measure.staves.size()
                                            << " staves, expected " << staves.size() << " while assigning MusicXML " << attributeKind
                                            << " attributes.",
                    MessageSeverity::Warning);
                return nullptr;
            }
            return &measure;
        };

        const std::optional<int> exportedStaffIndex = staves.size() > 1 ? std::optional<int>(static_cast<int>(staffIndex)) : std::nullopt;
        // The part already states the names it starts with.
        MusicXmlPartNames prevNames = startingNamesIt->second;

        const auto staffDetailsChanged = [](const classify::StaffState& previous, const classify::StaffState& current) {
            return previous.numberOfLines != current.numberOfLines || previous.omittedLinePositions != current.omittedLinePositions
                   || previous.hideStaffLines != current.hideStaffLines || previous.lineSpace != current.lineSpace
                   || previous.staffScaling != current.staffScaling || previous.tablature != current.tablature
                   || previous.visibility != current.visibility;
        };
        const auto calcTickTimePosition = [&](const classify::StaffStateChange& change) {
            return context.timing.calcNearestMusicXmlDivisionsForStaff(
                musxMeasures[size_t(change.point.measureId - 1)], staffId, change.point.position);
        };
        classify::StaffState written;
        MusicXmlStaffLines writtenLines;
        std::vector<classify::MeasureRepeat> measureRepeats;
        auto alternateNotation = written.alternateNotation;
        MusicPoint alternateNotationStart;
        const auto endAlternateNotation = [&](const MusicPoint& end) {
            assignAlternateNotation(context, part, musxMeasures, measureRepeats, alternateNotation, alternateNotationStart, end, staffId, staffIndex);
        };
        classify::iterateStaffStateChanges(context.document, context.forPartId, staffId, {}, [&](const classify::StaffStateChange& change) {
            if (change.current.alternateNotation != change.previous.alternateNotation) {
                endAlternateNotation(change.point);
                alternateNotation = change.current.alternateNotation;
                alternateNotationStart = change.point;
            }
            const bool transpositionChanged = change.current.transposition != change.previous.transposition;
            // The part's names are those of its top staff, and they apply to the whole part.
            const bool namesChanged = staffIndex == 0
                                      && (change.current.fullNameTextId != change.previous.fullNameTextId
                                          || change.current.abbreviatedNameTextId != change.previous.abbreviatedNameTextId
                                          || change.current.showNames != change.previous.showNames);
            if (transpositionChanged || namesChanged) {
                auto* measure = staffMeasure(change.point, "transposition and name");
                if (!measure) {
                    return false;
                }
                if (transpositionChanged) {
                    assignTranspositionChange(context, *measure, change, exportedStaffIndex, calcTickTimePosition(change));
                }
                if (namesChanged) {
                    assignNameChange(context, *measure, change, prevNames);
                }
            }

            if (!staffDetailsChanged(change.previous, change.current)) {
                return true;
            }
            const auto& state = change.current;
            const auto lines = musicXmlStaffLines(change.staff);
            const bool linesChanged = lines != writtenLines;
            const bool sizeChanged = state.lineSpace != written.lineSpace || state.staffScaling != written.staffScaling;
            const bool tablatureChanged = state.tablature != written.tablature;
            const bool visibilityChanged = state.visibility != written.visibility;
            if (!linesChanged && !sizeChanged && !tablatureChanged && !visibilityChanged) {
                return true;
            }
            auto* measure = staffMeasure(change.point, "staff-details");
            if (!measure) {
                return false;
            }
            const auto& musxMeasure = musxMeasures[size_t(change.point.measureId - 1)];
            auto& staffDetailsList = measure->staves[staffIndex].staffDetails;
            // Two changes can round to the same tick. mx::api takes one entry per tick, so the later change adds to it.
            const int tickTimePosition = change.point.position ? calcTickTimePosition(change) : 0;
            if (staffDetailsList.empty() || staffDetailsList.back().tickTimePosition != tickTimePosition) {
                staffDetailsList.emplace_back().tickTimePosition = tickTimePosition;
            }
            auto& staffDetails = staffDetailsList.back();
            if (linesChanged) {
                staffDetails.staffLines = lines.count;
                staffDetails.lineDetails.clear();
                for (const int hiddenLine : lines.hiddenLines) {
                    auto& lineDetail = staffDetails.lineDetails.emplace_back();
                    lineDetail.line = hiddenLine;
                    lineDetail.printObject = mx::api::Bool::no;
                }
            }
            if (sizeChanged) {
                const Fraction lineSpaceFactor{state.lineSpace, Evpu(EVPU_PER_SPACE)};
                context.layout.setStaffSize(staffDetails, staffId, lineSpaceFactor * state.staffScaling, state.staffScaling);
            }
            if (tablatureChanged && state.tablature) {
                staffDetails.staffTunings.clear();
                assignTablatureStaffDetails(context, staffDetails, *state.tablature, written.tablature, lines.count, musxMeasure, staffId);
            }
            if (visibilityChanged) {
                assignStaffVisibility(staffDetails, state.visibility);
            }
            written = state;
            writtenLines = lines;
            return true;
        });
        endAlternateNotation(MusicPoint(MeasCmper(musxMeasures.size() + 1), Fraction{}));
        assignMeasureRepeats(context, part, measureRepeats, staffId, staffIndex);
    }
}

void processMeasureTexts(
    MusicXmlMusxMapping& context, mx::api::StaffData& staff, const MusxInstance<others::Measure>& musxMeasure, StaffCmper staffId)
{
    if (!musxMeasure->hasTextBlock) {
        return;
    }
    const auto textAssignments =
        context.document->getDetails()->getArray<details::MeasureTextAssign>(musxMeasure->getRequestedPartId(), staffId, musxMeasure->getCmper());
    for (const auto& assignment : textAssignments) {
        if (assignment->hidden) {
            continue;
        }
        const auto currentStaff =
            others::StaffComposite::createCurrent(context.document, context.forPartId, staffId, musxMeasure->getCmper(), assignment->xDispEdu);
        if (!currentStaff) {
            continue;
        }

        auto rawText = assignment->getRawTextCtx(context.forPartId);
        if (!rawText) {
            continue;
        }

        auto direction = mx::api::DirectionData{};
        direction.tickTimePosition =
            context.timing.calcNearestMusicXmlDivisionsForStaff(musxMeasure, staffId, Fraction::fromEdu((std::max)(Edu{}, assignment->xDispEdu)));
        auto words = musicXmlWordsFromEnigmaText(context, rawText);
        if (words.empty()) {
            continue;
        }

        const auto textBlock = assignment->getTextBlock();
        // TextBlock::justify controls the alignment of lines within the text block.
        const auto justify = textBlock ? enumConvert<mx::api::HorizontalAlignment>(textBlock->justify) : mx::api::HorizontalAlignment::unspecified;
        const bool useStandardFrameEnclosure = textBlock && textBlock->shapeId == 0 && textBlock->stdLineThickness > 0;
        const Evpu resolvedYEvpu = assignment->yDisp + (textBlock ? textBlock->yAdd : Evpu{});
        const Evpu defaultXEvpu = (textBlock ? textBlock->xAdd : Evpu{}) + (assignment->xDispEdu == 0 ? assignment->xDispEvpu : Evpu{});
        const Evpu defaultYEvpu = resolvedYEvpu - currentStaff->calcTopLineEvpu();
        const bool hasDefaultX = defaultXEvpu != 0;
        const bool hasDefaultY = defaultYEvpu != 0;
        if (resolvedYEvpu > currentStaff->calcTopLineEvpu()) {
            direction.placement = mx::api::Placement::above;
        } else if (resolvedYEvpu < currentStaff->calcBottomLineEvpu()) {
            direction.placement = mx::api::Placement::below;
        }
        forEachMusicXmlWordsRunItem(
            words, [&](mx::api::PositionData& positionData, mx::api::Enclosure& enclosure, mx::api::HorizontalAlignment& itemJustify) {
                if (hasDefaultX) {
                    positionData.defaultX = context.musicXmlTenthsFromEvpu(defaultXEvpu);
                    positionData.isDefaultXSpecified = true;
                }
                if (hasDefaultY) {
                    positionData.defaultY = context.musicXmlTenthsFromEvpu(defaultYEvpu);
                    positionData.isDefaultYSpecified = true;
                }
            // Measure text is always anchored by its left edge, independently of its justification.
                positionData.horizontalAlignment = mx::api::HorizontalAlignment::left;
                itemJustify = justify;
                if (useStandardFrameEnclosure) {
                    enclosure = mx::api::Enclosure::rectangle;
                }
            });

        appendMusicXmlWordsRun(direction, std::move(words));
        staff.directions.emplace_back(std::move(direction));
    }
}

void addMeasureNumber(MusicXmlMusxMapping& context, mx::api::MeasureData& measure, const MusxInstance<others::Measure>& musxMeasure,
    const std::vector<StaffCmper>& staves, const std::vector<StaffCmper>& scoreStaves)
{
    const MeasCmper measureId = musxMeasure->getCmper();
    measure.number = std::to_string(measureId);
    const auto musxMeasureNumberRegion = musxMeasure->findMeasureNumberRegion();
    if (!musxMeasureNumberRegion || musxMeasure->noMeasNum) {
        measure.implicit = mx::api::Bool::yes;
    }
    if (musxMeasureNumberRegion) {
        const auto& scorePartData = context.forPartId == SCORE_PARTID ? musxMeasureNumberRegion->scoreData : musxMeasureNumberRegion->partData;
        if (measureId == musxMeasureNumberRegion->startMeas) {
            if (scorePartData->hideFirstMeasure) {
                measure.implicit = mx::api::Bool::yes;
            }
        }
        if (measureId == musxMeasureNumberRegion->calcFirstDisplayedMeasureId()) {
            // The topmost staff of the part that shows measure numbers. MusicXML positions the
            // part's measure number against this staff, so it doubles as the display flag.
            const auto displayingStaffIndex = [&]() -> std::optional<size_t> {
                for (size_t staffIndex = 0; staffIndex < staves.size(); staffIndex++) {
                    const StaffCmper staffId = staves[staffIndex];
                    const auto staff = others::StaffComposite::createCurrent(context.document, context.forPartId, staffId, measureId, 0);
                    if (!staff) {
                        context.logMessage(
                            LogMsg() << "Cannot determine measure-number visibility for staff " << staffId << " in measure " << measureId << ".",
                            MessageSeverity::Warning);
                        continue;
                    }
                    if (!staff->hideMeasNums) {
                        return staffIndex;
                    }
                }
                return std::nullopt;
            }();
            const bool partDisplaysMeasureNumbers = displayingStaffIndex.has_value();

            const bool partIsTopSystemStaff = !scoreStaves.empty() && std::ranges::find(staves, scoreStaves.front()) != staves.end();
            const bool partIsBottomSystemStaff = !scoreStaves.empty() && std::ranges::find(staves, scoreStaves.back()) != staves.end();

            const auto systemRelation = [&]() {
                const bool onlyTop = scorePartData->showOnTop && !scorePartData->showOnBottom;
                const bool onlyBottom = !scorePartData->showOnTop && scorePartData->showOnBottom;
                if (partDisplaysMeasureNumbers) {
                    if (onlyTop) {
                        return mx::api::SystemRelation::alsoTop;
                    }
                    if (onlyBottom) {
                        return mx::api::SystemRelation::alsoBottom;
                    }
                    return mx::api::SystemRelation::unspecified;
                }
                if (onlyTop && partIsTopSystemStaff) {
                    return mx::api::SystemRelation::onlyTop;
                }
                if (onlyBottom && partIsBottomSystemStaff) {
                    return mx::api::SystemRelation::onlyBottom;
                }
                return mx::api::SystemRelation::unspecified;
            }();

            if (partDisplaysMeasureNumbers || systemRelation != mx::api::SystemRelation::unspecified) {
                if (scorePartData->showOnEvery && scorePartData->incidence <= 1) {
                    // Every measure, the common case. Finale's UI cannot produce an increment below
                    // 1, so a zero here is unset data and means the same thing.
                    measure.measureNumbering = mx::api::MeasureNumbering::measure;
                } else if (scorePartData->showOnStart) {
                    measure.measureNumbering = mx::api::MeasureNumbering::system;
                } else if (!scorePartData->showOnEvery) {
                    // Neither "Show On Start of Staff System" nor "Show on Every": the region numbers
                    // no measure of this part, which is not the same as having nothing to say.
                    measure.measureNumbering = mx::api::MeasureNumbering::none;
                } else {
                    // Mid-system numbers every nth measure. MusicXML offers only "every measure" and
                    // "start of system", so leave it unstated rather than overstate or erase it.
                    context.logMessage(LogMsg() << "Measure numbers shown on every " << scorePartData->incidence
                                                << " measures have no MusicXML equivalent; leaving measure numbering unspecified.",
                        MessageSeverity::Verbose);
                }
            } else {
                measure.measureNumbering = mx::api::MeasureNumbering::none;
            }
            if (measure.measureNumbering != mx::api::MeasureNumbering::unspecified && measure.measureNumbering != mx::api::MeasureNumbering::none) {
                measure.measureNumberingMultipleRestAlways = scorePartData->showOnMmRest ? mx::api::Bool::yes : mx::api::Bool::no;
                measure.measureNumberingMultipleRestRange = scorePartData->showMmRange ? mx::api::Bool::yes : mx::api::Bool::no;
                measure.measureNumberingSystemRelation = systemRelation;
                // An absent staff index means the top staff, which is what index 0 would say anyway.
                if (displayingStaffIndex.value_or(0) > 0) {
                    measure.measureNumberingStaffIndex = static_cast<int>(*displayingStaffIndex);
                }
            }
        }
        // Absent for a measure excluded from numbering, which is already marked implicit above.
        // An implicit measure prints no number at all, so an override would be dead weight.
        auto [displayNumIt, isFirstLookup] = context.measureDisplayNumbers.try_emplace(measureId);
        if (isFirstLookup) {
            displayNumIt->second = musxMeasureNumberRegion->calcDisplayNumberTextFor(measureId);
        }
        if (const auto& displayNum = displayNumIt->second; displayNum && measure.implicit != mx::api::Bool::yes) {
            // MusicXML infers the printed number from the measure's own number, so the override is
            // only needed when Finale's numbering scheme prints something else.
            if (*displayNum != measure.number) {
                measure.displayedNumber = *displayNum;
            }
        }
    }
}

void createMeasuresForPart(MusicXmlMusxMapping& context, mx::api::PartData& part)
{
    context.clearCurrent();
    context.currentPart = &part;

    const auto stavesIt = context.partIdToStaves.find(part.uniqueId);
    if (stavesIt == context.partIdToStaves.end() || stavesIt->second.empty()) {
        context.logMessage(LogMsg() << "MusicXML part " << part.uniqueId << " is not mapped to any Finale staves.", MessageSeverity::Warning);
        return;
    }

    const auto musxMeasures = context.document->getOthers()->getArray<others::Measure>(context.forPartId);
    auto scoreStaves = std::vector<StaffCmper>{};
    for (const auto& item : context.document->calcUniqueScrollViewStaves(context.forPartId)) {
        scoreStaves.emplace_back(item->staffId);
    }
    part.measures.reserve(musxMeasures.size());
    std::vector<std::optional<mx::api::KeyData>> prevKeyData(stavesIt->second.size());
    std::vector<std::optional<ClefIndex>> prevClefIndices(stavesIt->second.size());
    std::vector<std::optional<mx::api::TimeChoice>> prevTimeSigs(stavesIt->second.size());
    const auto partSymbolIt = context.partIdToPartSymbol.find(part.uniqueId);
    for (size_t measureIndex = 0; measureIndex < musxMeasures.size(); ++measureIndex) {
        const auto& musxMeasure = musxMeasures[measureIndex];
        const bool isFinalMeasure = measureIndex + 1 == musxMeasures.size();
        auto& measure = part.measures.emplace_back(mx::api::MeasureData{});
        measure.id = mx::api::Id{core::calcPartMeasureId(part.uniqueId, musxMeasure->getCmper())};
        addMeasureNumber(context, measure, musxMeasure, stavesIt->second, scoreStaves);
        assignKeySignatures(context, measure, musxMeasure, stavesIt->second, prevKeyData);
        assignTimeSignature(context, measure, musxMeasure, stavesIt->second, prevTimeSigs);
        // The brace or bracket belongs to the part, not to each of its measures. MusicXML carries it
        // in the first measure's <attributes>, where it stays in effect for the rest of the part.
        if (measureIndex == 0 && partSymbolIt != context.partIdToPartSymbol.end()) {
            measure.partSymbol = partSymbolIt->second;
        }

        measure.staves.resize(stavesIt->second.size());
        for (size_t staffIndex = 0; staffIndex < stavesIt->second.size(); ++staffIndex) {
            const StaffCmper staffId = stavesIt->second[staffIndex];
            auto& staff = measure.staves[staffIndex];
            assignClefs(context, staff, staffId, musxMeasure, prevClefIndices[staffIndex]);
            const auto musxStaffAtEnd = others::StaffComposite::createCurrent(
                context.document, context.forPartId, staffId, musxMeasure->getCmper(), musxMeasure->calcDuration(staffId).calcEduDuration());
            assignBarlines(context, measure, musxMeasure, isFinalMeasure, musxStaffAtEnd);
            createNotesForMeasureStaff(context, measure, staff, musxMeasure, staffId, measureIndex, staffIndex);
        }
    }

    finalizeEmptyMeasureRests(context, part, stavesIt->second);
    assignRepeatEndings(context, part);
    processSmartShapes(context, musxMeasures, stavesIt->second);

    for (size_t measureIndex = 0; measureIndex < musxMeasures.size(); ++measureIndex) {
        const auto& musxMeasure = musxMeasures[measureIndex];
        auto& measure = part.measures[measureIndex];
        processTempoChanges(context, measure, musxMeasure);
        for (size_t staffIndex = 0; staffIndex < stavesIt->second.size(); ++staffIndex) {
            const StaffCmper staffId = stavesIt->second[staffIndex];
            auto& staff = measure.staves[staffIndex];
            processChords(context, staff, musxMeasure, staffId);
            processMeasureTexts(context, staff, musxMeasure, staffId);
            processJumps(context, staff, musxMeasure, staffId, staffIndex);
            processExpressions(context, measure, staff, musxMeasure, staffId, staffIndex);
        }
    }

    finalizePseudoTies(context);
    finalizeJumpTies(context);
    finalizeArpeggioCandidates(context);

    assignStaffAttributes(context, part, musxMeasures, stavesIt->second);
    assignInstrumentChanges(context, part, stavesIt->second);
    assignPartInstrumentToUnassignedNotes(part);
}

/// Starts every part with a tempo and a swing, each only if nothing in the score sets one there.
/// Call once #processExpressions has run for every part.
void createStartingPlayback(const MusicXmlMusxMapping& context, std::vector<mx::api::PartData>& parts)
{
    mx::api::DirectionData starting;
    starting.isStaffValueSpecified = false;
    const bool isTempoUnknown = core::startsWithShapeTempo(context.document, context.forPartId);
    if (const auto startingTempo = context.document->calcStartingTempo(); startingTempo && !isTempoUnknown) {
        starting.soundData.tempo = musicXmlQuarterNotesPerMinute(startingTempo->beatsPerMinute, startingTempo->beatUnit);
    }
    starting.soundData.swing = musicXmlSwing(context.finaleOptions.playbackOptions->swingValue);
    for (const auto& part : parts) {
        if (part.measures.empty()) {
            continue;
        }
        for (const auto& staff : part.measures.front().staves) {
            for (const auto& direction : staff.directions) {
                if (direction.tickTimePosition != 0) {
                    continue;
                }
                if (direction.soundData.tempo >= 0.0) {
                    starting.soundData.tempo = mx::api::DOUBLE_UNSPECIFIED;
                }
                if (direction.soundData.swing) {
                    starting.soundData.swing.reset();
                }
            }
        }
    }
    starting.isSoundDataSpecified = starting.soundData.isSpecified();
    if (!starting.isSoundDataSpecified) {
        return;
    }
    for (auto& part : parts) {
        if (part.measures.empty() || part.measures.front().staves.empty()) {
            continue;
        }
        auto& staff = part.measures.front().staves.front();
        // Grace notes at the start of the measure would otherwise come before the direction.
        const auto firstVoice = std::ranges::find_if(staff.voices, [](const auto& voice) { return !voice.second.notes.empty(); });
        const bool startsWithGrace = firstVoice != staff.voices.end() && firstVoice->second.notes.front().isGrace;
        starting.graceNotePosition = startsWithGrace ? std::make_optional(mx::api::GraceNotePosition{firstVoice->first, 0}) : std::nullopt;
        staff.directions.insert(staff.directions.begin(), starting);
    }
}

/// Writes the multimeasure rests of every part. Call once #processExpressions has run for all of them, because an
/// expression on a staff of one part can stand for a rest that all of them take part in.
void createMultimeasureRests(MusicXmlMusxMapping& context, std::vector<mx::api::PartData>& parts)
{
    for (const auto& [startMeasure, span] : context.multimeasureRests.rests()) {
        const auto measureIndex = static_cast<size_t>(startMeasure - 1);
        for (auto& part : parts) {
            if (measureIndex >= part.measures.size()) {
                continue;
            }
            auto& rest = part.measures[measureIndex].multiMeasureRest.emplace();
            rest.measures = span.length;
            if (span.usesSymbols) {
                rest.useSymbols = mx::api::Bool::yes;
            }
        }
    }
}

} // namespace

MusicXmlTransposition createMusicXmlTransposition(
    const MusicXmlMusxMapping& context, const classify::staff_state::Transposition& transposition, const MusxInstance<others::StaffComposite>& staff)
{
    const int displacement = transposition.displacement;
    const int alteration = transposition.alteration;
    const bool hasInterval = displacement || alteration;
    const int chromatic = -music_theory::calc12EdoHalfstepsInInterval(displacement, alteration);
    const int diatonic = -displacement;

    // A transposed document shows written pitch, as does a concert-pitch document for an octave
    // transposition Finale keeps written. Every other interval is the part's, not the score's.
    if (staff->calcUsesWrittenPitch(context.pitchMode)) {
        if (hasInterval) {
            return mx::api::TransposeData(chromatic, diatonic);
        }
        return std::monostate{};
    }
    if (!hasInterval && !transposition.clef) {
        return std::monostate{};
    }

    mx::api::ForPartData forPart;
    forPart.chromatic = chromatic;
    forPart.diatonic = diatonic;
    // The forced clef replaces every clef change in the part, so it is stated even when it matches
    // the score's clef at this point.
    if (transposition.clef) {
        const auto clef = musicXmlClefFromMusxClef(context.finaleOptions.clefOptions->getClefDef(*transposition.clef), staff);
        forPart.partClef = mx::api::PartClefData{clef.symbol, clef.line, clef.octaveChange};
    }
    return forPart;
}

void createMeasures(MusicXmlMusxMapping& context)
{
    for (auto& part : context.musicXmlScore->parts) {
        createMeasuresForPart(context, part);
    }
    createStartingPlayback(context, context.musicXmlScore->parts);
    createMultimeasureRests(context, context.musicXmlScore->parts);
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
