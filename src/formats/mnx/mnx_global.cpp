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
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/element_ids.h"
#include "core/playback.h"
#include "denigma/classify/barlines.h"
#include "denigma/classify/expressions.h"
#include "denigma/classify/gaps.h"
#include "mnx.h"
#include "mnx_expressions.h"
#include "utils/smufl_support.h"

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

static void assignBarline(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure,
    const MusxInstance<options::BarlineOptions>& musxBarlineOptions, bool isForFinalMeasure)
{
    // MNX global measures carry one barline for the whole stack.
    /// @todo Export per-staff barline lengths if MNX ever separates length from barline type.
    const auto classification = classify::classifyBarline(nullptr, musxMeasure, isForFinalMeasure, musxBarlineOptions);

    switch (classification.type) {
    case classify::barline::Type::Unsupported: break;
    case classify::barline::Type::Regular:
        if (classification.isShort) {
            mnxMeasure.ensure_barline(mnxdom::BarlineType::Short);
        } else if (isForFinalMeasure) {
            mnxMeasure.ensure_barline(mnxdom::BarlineType::Regular);
        }
        break;
    case classify::barline::Type::Final:
        if (!isForFinalMeasure) {
            mnxMeasure.ensure_barline(mnxdom::BarlineType::Final);
        }
        break;
    case classify::barline::Type::Dashed:
    case classify::barline::Type::Double:
    case classify::barline::Type::Heavy:
    case classify::barline::Type::NoBarline:
    case classify::barline::Type::Tick: mnxMeasure.ensure_barline(enumConvert<mnxdom::BarlineType>(classification.type)); break;
    }
}

static void createEnding(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    if (musxMeasure->hasEnding) {
        if (auto musxEnding = musxMeasure->getDocument()->getOthers()->get<others::RepeatEndingStart>(SCORE_PARTID, musxMeasure->getCmper())) {
            auto mnxEnding = mnxMeasure.ensure_ending(musxEnding->calcEndingLength());
            mnxEnding.set_open(musxEnding->calcIsOpen());
            if (auto musxNumbers = musxMeasure->getDocument()->getOthers()->get<others::RepeatPassList>(SCORE_PARTID, musxMeasure->getCmper())) {
                for (int value : musxNumbers->values) {
                    mnxEnding.ensure_numbers().push_back(value);
                }
            }
        }
    }
}

static musx::util::Fraction calcJumpLocation(
    const MusxInstance<others::TextRepeatAssign> repeatAssign, const MusxInstance<others::Measure>& musxMeasure)
{
    musx::util::Fraction result{};
    if (const auto def = musxMeasure->getDocument()->getOthers()->get<others::TextRepeatDef>(SCORE_PARTID, repeatAssign->textRepeatId)) {
        if (def->justification != AlignJustify::Left) {
            const auto timeSig = musxMeasure->createTimeSignature();
            result = timeSig->calcTotalDuration();
        }
    }
    return result;
}

enum class JumpClassificationSide {
    Visual,
    Playback
};

static std::optional<MusxInstance<others::TextRepeatAssign>> searchForJump(
    classify::jump::Jump jumpType, const MusxInstance<others::Measure>& musxMeasure, JumpClassificationSide side)
{
    if (musxMeasure->hasTextRepeat) {
        auto textRepeatAssigns = musxMeasure->getDocument()->getOthers()->getArray<others::TextRepeatAssign>(SCORE_PARTID, musxMeasure->getCmper());
        for (const auto& next : textRepeatAssigns) {
            const auto classification = classify::classifyJump(next);
            const auto candidate = (side == JumpClassificationSide::Visual) ? classification.visual : classification.playback;
            if (candidate == jumpType) {
                return next;
            }
        }
    }
    return std::nullopt;
}

static void createFine(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    if (auto repeatAssign = searchForJump(classify::jump::Jump::Fine, musxMeasure, JumpClassificationSide::Playback)) {
        auto location = calcJumpLocation(repeatAssign.value(), musxMeasure);
        mnxMeasure.ensure_fine(mnxFractionFromFraction(location));
    }
}

static void createJump(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    constexpr auto jumpMapping = std::to_array<std::pair<classify::jump::Jump, mnxdom::JumpType>>({
        {classify::jump::Jump::ToCoda, mnxdom::JumpType::ToCoda},
        {classify::jump::Jump::DaCapo, mnxdom::JumpType::Dc},
        {classify::jump::Jump::DCAlFine, mnxdom::JumpType::DcAlFine},
        {classify::jump::Jump::DCAlCoda, mnxdom::JumpType::DcAlCoda},
        {classify::jump::Jump::DalSegno, mnxdom::JumpType::Segno},
        {classify::jump::Jump::DsAlFine, mnxdom::JumpType::DsAlFine},
        {classify::jump::Jump::DsAlCoda, mnxdom::JumpType::DsAlCoda},
    });

    for (const auto& mapping : jumpMapping) {
        if (auto repeatAssign = searchForJump(mapping.first, musxMeasure, JumpClassificationSide::Playback)) {
            auto location = calcJumpLocation(repeatAssign.value(), musxMeasure);
            mnxMeasure.ensure_jump(mapping.second, mnxFractionFromFraction(location));
        }
    }
}

static void assignKey(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure, std::optional<int>& prevKeyFifths)
{
    auto keyFifths = musxMeasure->createKeySignature()->getAlteration(KeySignature::KeyContext::Concert);
    if (keyFifths != prevKeyFifths) {
        mnxMeasure.ensure_key(keyFifths);
        prevKeyFifths = keyFifths;
    }
}

static void assignDisplayNumber(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    if (const auto displayNumber = musxMeasure->calcDisplayNumber()) {
        if (displayNumber.value() != musxMeasure->getCmper()) {
            mnxMeasure.set_number(displayNumber.value());
        }
    }
}

static void assignRepeats(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    if (musxMeasure->forwardRepeatBar) {
        mnxMeasure.ensure_repeatStart();
    }
    if (musxMeasure->backwardsRepeatBar) {
        auto repeatEnd = mnxMeasure.ensure_repeatEnd();
        // MNX implies two passes, so only a longer count is written.
        constexpr int impliedPasses = 2;
        if (const auto repeatBack =
                musxMeasure->getDocument()->getOthers()->get<others::RepeatBack>(musxMeasure->getRequestedPartId(), musxMeasure->getCmper())) {
            if (repeatBack->trigger == others::RepeatTriggerType::UntilPass && repeatBack->passNumber > impliedPasses) {
                repeatEnd.set_times(repeatBack->passNumber);
            }
        }
    }
}

static std::optional<std::string> calcJumpGlyphName(
    const MusxInstance<others::TextRepeatAssign>& repeatAssign, const MusxInstance<others::Measure>& musxMeasure)
{
    const auto musxOthers = musxMeasure->getDocument()->getOthers();
    if (auto repeatText = musxOthers->get<others::TextRepeatText>(SCORE_PARTID, repeatAssign->textRepeatId)) {
        if (auto repeatDef = musxOthers->get<others::TextRepeatDef>(SCORE_PARTID, repeatAssign->textRepeatId)) {
            return utils::smuflGlyphNameForFont(repeatDef->font, repeatText->text);
        }
    }
    return std::nullopt;
}

static void createSegno(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    if (auto repeatAssign = searchForJump(classify::jump::Jump::Segno, musxMeasure, JumpClassificationSide::Visual)) {
        auto location = calcJumpLocation(repeatAssign.value(), musxMeasure);
        auto segno = mnxMeasure.ensure_segno(mnxFractionFromFraction(location));
        if (auto glyphName = calcJumpGlyphName(repeatAssign.value(), musxMeasure)) {
            segno.set_glyph(glyphName.value());
        }
    }
}

static void createCoda(mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    if (auto repeatAssign = searchForJump(classify::jump::Jump::Coda, musxMeasure, JumpClassificationSide::Visual)) {
        auto location = calcJumpLocation(repeatAssign.value(), musxMeasure);
        auto coda = mnxMeasure.ensure_coda(mnxFractionFromFraction(location));
        if (auto glyphName = calcJumpGlyphName(repeatAssign.value(), musxMeasure)) {
            coda.set_glyph(glyphName.value());
        }
    }
}

/// @brief Appends the Tempo Tool changes requested by the user, at positions no expression already claimed.
///
/// Must run after processGlobalExpressions, because an expression takes precedence over a Tempo Tool
/// change at the same position. The precedence and the playback-only gap are design decisions; see
/// design-decisions.md.
static void createTempoToolTempos(
    const MnxMusxMappingPtr& context, mnxdom::global::Measure& mnxMeasure, const MusxInstance<others::Measure>& musxMeasure)
{
    if (!context->denigmaContext->includeTempoTool) {
        return;
    }
    const auto tempoChanges = musxMeasure->getDocument()->getOthers()->getArray<others::TempoChange>(SCORE_PARTID, musxMeasure->getCmper());
    if (tempoChanges.empty()) {
        return;
    }
    std::vector<Fraction> expressionPositions;
    if (const auto tempos = mnxMeasure.tempos()) {
        for (const auto tempo : tempos.value()) {
            const auto location = tempo.location();
            expressionPositions.push_back(location ? fractionFromMnxFraction(location.value().fraction()) : Fraction{});
        }
    }
    std::set<Edu> toolPositions;
    const auto isPositionTaken = [&](Edu eduPosition) {
        // An expression's position is resolved to its entry, but a Tempo Tool change, which has no staff, keeps its stored
        // Edu. Two Tempo Tool changes are at the same position only when their Edus are equal.
        return toolPositions.contains(eduPosition) || std::ranges::any_of(expressionPositions, [&](const Fraction& position) {
            return position.isWithinOneEdu(Fraction::fromEdu(eduPosition));
        });
    };
    std::optional<NoteType> tempoUnit;
    for (const auto& tempoChange : tempoChanges) {
        if (tempoChange->isRelative) {
            continue;
        }
        if (isPositionTaken(tempoChange->eduPosition)) {
            continue; // the expression wins; see design-decisions.md
        }
        toolPositions.insert(tempoChange->eduPosition);
        const auto id = core::calcTempoDefId(musxMeasure->getCmper(), tempoChange->getInci().value_or(0));
        if (!tempoUnit) {
            auto [count, unit] = musxMeasure->createTimeSignature()->calcSimplified();
            tempoUnit = (std::min)(unit, NoteType::Quarter);
        }
        const auto noteType = tempoUnit.value_or(NoteType::Quarter);
        auto tempo = mnxMeasure.ensure_tempos().append(tempoChange->getAbsoluteTempo(noteType), mnxNoteValueFromEdu(Edu(noteType)));
        context->mnxDocument->assignId(tempo, id);
        if (tempoChange->eduPosition) {
            tempo.ensure_location(mnxFractionFromEdu(tempoChange->eduPosition));
        }
        /// @todo hide tempo tool changes if MNX ever adds visibility to the tempo object.
        if (auto* const gapCollector = context->denigmaContext->gapCollector) {
            gapCollector->add({id, std::nullopt, std::nullopt}, classify::PlaybackOnly{}, classify::GapExtent::Partial);
        }
    }
}

/// @brief Appends the document's starting tempo to the first measure if nothing else sets a tempo at its start.
///
/// Must run after everything else that appends tempos. See design-decisions.md.
static void createStartingTempo(const MnxMusxMappingPtr& context, mnxdom::global::Measure& mnxMeasure)
{
    if (const auto tempos = mnxMeasure.tempos()) {
        for (const auto tempo : tempos.value()) {
            const auto location = tempo.location();
            if (!location || fractionFromMnxFraction(location.value().fraction()).isWithinOneEdu(Fraction{})) {
                return;
            }
        }
    }
    if (core::startsWithShapeTempo(context->document, SCORE_PARTID)) {
        return;
    }
    const auto startingTempo = context->document->calcStartingTempo();
    if (!startingTempo) {
        return;
    }
    const auto mnxTempo = mnxTempoFromPlayback(startingTempo->beatsPerMinute, startingTempo->beatUnit);
    const auto id = core::calcStartingTempoId();
    auto tempo = mnxMeasure.ensure_tempos().append(mnxTempo.bpm, mnxTempo.noteValue);
    context->mnxDocument->assignId(tempo, id);
    /// @todo hide the starting tempo if MNX ever adds visibility to the tempo object.
    if (auto* const gapCollector = context->denigmaContext->gapCollector) {
        gapCollector->add({id, std::nullopt, std::nullopt}, classify::PlaybackOnly{}, classify::GapExtent::Partial);
    }
}

static void assignTimeSignature(const MnxMusxMappingPtr& context, mnxdom::global::Measure& mnxMeasure,
    const MusxInstance<others::Measure>& musxMeasure, MusxInstance<TimeSignature>& prevTimeSig,
    std::optional<mnxdom::TimeSignatureDisplay>& prevTimeSigDisplay)
{
    /// @todo if MNX adds per-staff time signatures, export Finale's independent time signatures here.
    /// A measure in MNX has exactly one time signature, shared by every part, so the score-level meter is
    /// the only one we can emit. Staves that carry their own meter still get their own entries, which then
    /// do not add up to the global measure duration and fail semantic validation.
    auto timeSig = musxMeasure->createTimeSignature();
    /// @todo if MNX adds a general display time signature, use the display time signature's count and unit here
    /// instead of only its abbreviated symbol. (Finale can display any meter in place of the actual meter.)
    auto timeSigDisplay = [&]() -> std::optional<mnxdom::TimeSignatureDisplay> {
        auto dispTimeSig = musxMeasure->createDisplayTimeSignature();
        // getAbbreviatedSymbol accounts for the measure's abbreviation setting and the document-wide
        // abbreviation options. It returns a value only for cut time or common time.
        if (!dispTimeSig->getAbbreviatedSymbol().has_value()) {
            return std::nullopt;
        }
        return dispTimeSig->isCutTime() ? mnxdom::TimeSignatureDisplay::Cut : mnxdom::TimeSignatureDisplay::Common;
    }();
    if (!prevTimeSig || !timeSig->isSame(*prevTimeSig.get()) || prevTimeSigDisplay != timeSigDisplay) {
        auto [count, noteType] = timeSig->calcSimplified();
        /// @todo if MNX adds fractional meter, support that here instead of error message or further reduction
        if (count.remainder()) {
            if ((Edu(noteType) % count.denominator()) == 0) {
                noteType = musx::dom::NoteType(Edu(noteType) / count.denominator());
                count *= count.denominator();
            } else {
                context->logMessage(
                    LogMsg() << "Time signature in measure " << musxMeasure->getCmper() << " has fractional portion that could not be reduced.",
                    MessageSeverity::Warning);
            }
        }
        auto mnxTimeSig = mnxMeasure.ensure_time(count.quotient(), enumConvert<mnxdom::TimeSignatureUnit>(noteType));
        if (timeSigDisplay.has_value()) {
            mnxTimeSig.set_display(timeSigDisplay.value());
        }
        prevTimeSig = timeSig;
        prevTimeSigDisplay = timeSigDisplay;
    }
}

static void createGlobalMeasures(const MnxMusxMappingPtr& context)
{
    auto& mnxDocument = context->mnxDocument;
    const auto& musxDocument = context->document;

    // Retrieve the linked parts in order.
    const auto musxMeasures = musxDocument->getOthers()->getArray<others::Measure>(SCORE_PARTID);
    const auto musxBarlineOptions = context->finaleOptions.barlineOptions;
    std::optional<int> prevKeyFifths;
    MusxInstance<TimeSignature> prevTimeSig;
    std::optional<mnxdom::TimeSignatureDisplay> prevTimeSigDisplay;
    for (const auto& musxMeasure : musxMeasures) {
        auto mnxMeasure = mnxDocument->global().measures().append();
        context->mnxDocument->assignId(mnxMeasure, core::calcGlobalMeasureId(musxMeasure->getCmper()));
        assignBarline(mnxMeasure, musxMeasure, musxBarlineOptions, musxMeasure->getCmper() == musxMeasures.size());
        createEnding(mnxMeasure, musxMeasure);
        createFine(mnxMeasure, musxMeasure);
        createJump(mnxMeasure, musxMeasure);
        assignKey(mnxMeasure, musxMeasure, prevKeyFifths);
        assignDisplayNumber(mnxMeasure, musxMeasure);
        assignRepeats(mnxMeasure, musxMeasure);
        createSegno(mnxMeasure, musxMeasure);
        createCoda(mnxMeasure, musxMeasure);
        processGlobalExpressions(context, mnxMeasure, musxMeasure);
        createTempoToolTempos(context, mnxMeasure, musxMeasure); // after the expressions, which take precedence
        if (musxMeasure->getCmper() == 1) {
            createStartingTempo(context, mnxMeasure);
        }
        assignTimeSignature(context, mnxMeasure, musxMeasure, prevTimeSig, prevTimeSigDisplay);
    }
}

static void createLyricsGlobal(const MnxMusxMappingPtr& context)
{
    auto& mnxDocument = context->mnxDocument;
    auto& musxDocument = context->document;

    std::vector<std::pair<std::string, std::string>> linesInTextOrder; // line ID and label
    auto addLyrics = [&](const auto& lyricsTexts) {
        using PtrType = typename std::decay_t<decltype(lyricsTexts)>::value_type;
        using T = typename PtrType::element_type;
        static_assert(std::is_base_of_v<texts::LyricsTextBase, T>, "lyricsTexts must be a subtype of LyricsTextBase");
        for (const auto& musxLyric : lyricsTexts) {
            if (musxLyric->syllables.empty()) {
                continue;
            }
            auto mnxLyrics = mnxDocument->global().ensure_lyrics();
            if (!mnxLyrics.lineMetadata().has_value()) {
                mnxLyrics.ensure_lineMetadata();
            }
            auto mnxLineMetadata = mnxLyrics.lineMetadata().value();
            std::string lineId = calcLyricLineId(std::string(T::XmlNodeName), musxLyric->getTextNumber());
            mnxdom::global::LyricLineMetadata metaData = mnxLineMetadata.append(lineId);
            std::string mnxLabel = std::string(T::XmlNodeName) + " " + std::to_string(musxLyric->getTextNumber());
            mnxLabel[0] = char(std::toupper(mnxLabel[0]));
            metaData.set_label(mnxLabel);
            if (context->lyricLineIds.emplace(lineId).second) {
                linesInTextOrder.emplace_back(lineId, mnxLabel);
            }
        }
    };
    addLyrics(musxDocument->getTexts()->getArray<texts::LyricsVerse>());
    addLyrics(musxDocument->getTexts()->getArray<texts::LyricsChorus>());
    addLyrics(musxDocument->getTexts()->getArray<texts::LyricsSection>());

    if (!mnxDocument->global().lyrics().has_value()) {
        return;
    }

    std::vector<std::pair<std::string, MusxInstance<details::Baseline>>> baselines;
    auto addBaselines = [&](const auto& lyricsBaselines) {
        using PtrType = typename std::decay_t<decltype(lyricsBaselines)>::value_type;
        using T = typename PtrType::element_type;
        static_assert(std::is_base_of_v<details::Baseline, T>, "lyricsBaselines must be a subtype of Baseline");
        for (const auto& baseline : lyricsBaselines) {
            std::string type = std::string(T::TextType::XmlNodeName);
            const auto it = context->lyricLineIds.find(calcLyricLineId(type, baseline->lyricNumber.value_or(0)));
            if (it != context->lyricLineIds.end()) { // only process baselines for lyrics that actually exist
                baselines.emplace_back(std::make_pair(type, baseline));
            }
        }
    };
    addBaselines(musxDocument->getDetails()->getArray<details::BaselineLyricsVerse>(SCORE_PARTID, 0, Cmper{0}));
    addBaselines(musxDocument->getDetails()->getArray<details::BaselineLyricsChorus>(SCORE_PARTID, 0, Cmper{0}));
    addBaselines(musxDocument->getDetails()->getArray<details::BaselineLyricsSection>(SCORE_PARTID, 0, Cmper{0}));
    std::sort(baselines.begin(), baselines.end(), [](const auto& a, const auto& b) {
        if (a.second->baselineDisplacement != b.second->baselineDisplacement) {
            return a.second->baselineDisplacement > b.second->baselineDisplacement;
        }

        auto rank = [](const std::string& s) -> int {
            if (s == texts::LyricsVerse::XmlNodeName) {
                return 0;
            }
            if (s == texts::LyricsChorus::XmlNodeName) {
                return 1;
            }
            if (s == texts::LyricsSection::XmlNodeName) {
                return 2;
            }
            return 3; // All others come after.
        };

        int rankA = rank(a.first);
        int rankB = rank(b.first);
        if (rankA != rankB) {
            return rankA < rankB;
        }

        return a.second->lyricNumber < b.second->lyricNumber;
    });

    auto mnxLineOrder = mnxDocument->global().lyrics().value().lineOrder();
    std::unordered_set<std::string> orderedLineIds;
    for (const auto& baseline : baselines) {
        std::string lineId = calcLyricLineId(baseline.first, baseline.second->lyricNumber.value_or(0));
        if (orderedLineIds.emplace(lineId).second) {
            mnxLineOrder.push_back(lineId);
        }
    }
    // MNX requires every lyric line in lineOrder. A line without a global baseline has no score-wide
    // vertical position to order it by, so it follows the lines that have one. Finale normally creates a
    // global baseline with each lyric text, so a line without one is unexpected.
    for (const auto& [lineId, label] : linesInTextOrder) {
        if (orderedLineIds.emplace(lineId).second) {
            mnxLineOrder.push_back(lineId);
            context->logMessage(
                LogMsg() << label << " has no global baseline. It is placed after the lyric lines that have one.", MessageSeverity::Info);
        }
    }
}

void createGlobal(const MnxMusxMappingPtr& context)
{
    createLyricsGlobal(context);
    createGlobalMeasures(context);
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
