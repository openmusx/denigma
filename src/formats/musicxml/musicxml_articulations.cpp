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

#include "musicxml.h"

#include <algorithm>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <type_traits>

#include "core/element_ids.h"
#include "denigma/classify/articulations.h"
#include "musicxml_formatted_text.h"
#include "mx/api/LevelData.h"
#include "mx/api/MarkData.h"

using namespace musx::dom;

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

mx::api::MarkData musicXmlMark(mx::api::MarkType type, VerticalPlacement placement)
{
    return mx::api::MarkData(enumConvert<mx::api::Placement>(placement), type);
}

namespace {

constexpr int MIN_SUPPORTED_TREMOLO_MARKS = 1;
constexpr int MAX_SUPPORTED_TREMOLO_MARKS = 5;

mx::api::MarkType musicXmlArticulationType(const classify::articulation::ArticulationMark& mark)
{
    using Placement = classify::GlyphStyle::Placement;
    if (mark.type == classify::articulation::ArticulationMark::Type::StrongAccent) {
        switch (mark.glyphStyle.placement) {
        case Placement::Above: return mx::api::MarkType::strongAccentUp;
        case Placement::Below: return mx::api::MarkType::strongAccentDown;
        case Placement::Automatic: break;
        }
    }
    return enumConvert<mx::api::MarkType>(mark.type);
}

mx::api::MarkType musicXmlTechniqueType(const classify::articulation::TechniqueMark& mark)
{
    return enumConvert<mx::api::MarkType>(mark.type);
}

mx::api::MarkType musicXmlHarmonMuteType(const classify::articulation::HarmonMute&)
{
    return mx::api::MarkType::harmonMute;
}

mx::api::MarkData fallbackMarkData(
    mx::api::MarkType fallbackType, const classify::ArticulationClassification& classification, std::string_view fallbackName)
{
    auto markData = musicXmlMark(fallbackType, classification.placement);
    if (classification.glyphName && !classification.glyphName->empty()) {
        // A recognized glyph identifies the symbol exactly, so it belongs in the other-* `smufl`
        // attribute rather than in the element's display text.
        markData.choice = mx::api::OtherMarkData{classification.glyphName};
    } else {
        markData.name = std::string(fallbackName);
    }
    return markData;
}

mx::api::MarkData musicXmlStrumArrow(const classify::articulation::StrumArrow& arrow, const classify::ArticulationClassification& classification)
{
    auto markData = musicXmlMark(mx::api::MarkType::arrow, classification.placement);
    // The mark's name gives the arrow-direction, and the source glyph, when it has a SMuFL name, the exact symbol.
    switch (arrow.direction) {
    case classify::articulation::StrumArrow::Direction::Up: markData.name = "arrowOpenUp"; break;
    case classify::articulation::StrumArrow::Direction::Down: markData.name = "arrowOpenDown"; break;
    }
    auto arrowData = mx::api::ArrowMarkData{};
    arrowData.smufl = classification.glyphName;
    markData.choice = std::move(arrowData);
    return markData;
}

mx::api::MarkType musicXmlOtherMarkType(const classify::articulation::OtherMark& mark)
{
    switch (mark.category) {
    case classify::articulation::OtherMark::Category::PerformanceTechnique: return mx::api::MarkType::otherTechnical;
    case classify::articulation::OtherMark::Category::Articulation: return mx::api::MarkType::otherArticulation;
    }
    return mx::api::MarkType::otherArticulation;
}

mx::api::MarkType musicXmlTremoloType(int marks)
{
    marks = std::clamp(marks, MIN_SUPPORTED_TREMOLO_MARKS, MAX_SUPPORTED_TREMOLO_MARKS);
    switch (marks) {
    case 1: return mx::api::MarkType::tremoloSingleOne;
    case 2: return mx::api::MarkType::tremoloSingleTwo;
    case 3: return mx::api::MarkType::tremoloSingleThree;
    case 4: return mx::api::MarkType::tremoloSingleFour;
    case 5: return mx::api::MarkType::tremoloSingleFive;
    }
    return mx::api::MarkType::tremoloSingleThree;
}

} // namespace

mx::api::MarkType musicXmlFermataType(const classify::articulation::Fermata& fermata)
{
    using Placement = classify::GlyphStyle::Placement;
    switch (fermata.glyphStyle.placement) {
    case Placement::Above:
        switch (fermata.shape) {
        case classify::articulation::Fermata::Shape::Normal: return mx::api::MarkType::fermataNormalUpright;
        case classify::articulation::Fermata::Shape::Angled: return mx::api::MarkType::fermataAngledUpright;
        case classify::articulation::Fermata::Shape::Square: return mx::api::MarkType::fermataSquareUpright;
        case classify::articulation::Fermata::Shape::Curlew:
        case classify::articulation::Fermata::Shape::DoubleAngled:
        case classify::articulation::Fermata::Shape::DoubleDot:
        case classify::articulation::Fermata::Shape::DoubleSquare:
        case classify::articulation::Fermata::Shape::HalfCurve: break;
        }
        break;
    case Placement::Below:
        switch (fermata.shape) {
        case classify::articulation::Fermata::Shape::Normal: return mx::api::MarkType::fermataNormalInverted;
        case classify::articulation::Fermata::Shape::Angled: return mx::api::MarkType::fermataAngledInverted;
        case classify::articulation::Fermata::Shape::Square: return mx::api::MarkType::fermataSquareInverted;
        case classify::articulation::Fermata::Shape::Curlew:
        case classify::articulation::Fermata::Shape::DoubleAngled:
        case classify::articulation::Fermata::Shape::DoubleDot:
        case classify::articulation::Fermata::Shape::DoubleSquare:
        case classify::articulation::Fermata::Shape::HalfCurve: break;
        }
        break;
    case Placement::Automatic: break;
    }
    return enumConvert<mx::api::MarkType>(fermata.shape);
}

namespace {

/// The words that draw an articulation's character: a `<symbol>` when the classifier names its SMuFL glyph, and
/// otherwise the character in its own font. The classification's symbol must be a character.
std::vector<mx::api::WordsChoice> musicXmlArticulationWords(
    const MusicXmlMusxMapping& context, const classify::ArticulationClassification& classification)
{
    const auto& font = classification.symbol->font;
    mx::api::WordsData words;
    words.fontData = context.musicXmlFontDataFromFontInfo(*font, MusicXmlFontFamilyFallback::Music);
    words.text = context.musicXmlTextForFont(*font, musx::util::EnigmaString::toU8(font->calcDrawnCharacter(classification.symbol->character)));
    // A reader vouched to have every font gets the source character itself, as text does. (See design-decisions.md.)
    if (classification.glyphName && !context.denigmaContext->allFontsAvailable) {
        return {mx::api::WordsChoice(musicXmlSymbolFromWords(words, font, *classification.glyphName))};
    }
    return {mx::api::WordsChoice(std::move(words))};
}

void appendOrnament(mx::api::NoteData& note, const classify::articulation::Ornament& ornament, VerticalPlacement placement)
{
    auto mark = musicXmlMark(enumConvert<mx::api::MarkType>(ornament.type), placement);
    if (!ornament.accidentals.empty()) {
        mx::api::OrnamentMarkData data;
        for (const auto& accidental : ornament.accidentals) {
            auto& item = data.accidentals.emplace_back();
            item.accidental = enumConvert<mx::api::Accidental>(accidental.accidental);
            item.positionData.placement = enumConvert<mx::api::Placement>(accidental.placement);
        }
        mark.choice = std::move(data);
    }
    note.noteAttachmentData.marks.emplace_back(mark);
}

} // namespace

void processArticulations(MusicXmlMusxMapping& context, mx::api::StaffData& staff, std::span<mx::api::NoteData> notes, const EntryInfoPtr& entryInfo,
    bool isStaffValueSpecified)
{
    ASSERT_IF (notes.empty()) {
        throw std::logic_error("processArticulations requires at least one note.");
    }
    auto& note = notes.front();
    const auto entry = entryInfo->getEntry();
    const auto appendDirection = [&](VerticalPlacement placement, const auto& appendComponent) {
        auto direction = mx::api::DirectionData{};
        direction.tickTimePosition = note.tickTimePosition;
        direction.placement = enumConvert<mx::api::Placement>(placement);
        direction.voice = note.userRequestedVoiceNumber;
        direction.isStaffValueSpecified = isStaffValueSpecified;
        appendComponent(direction);
        staff.directions.emplace_back(std::move(direction));
    };
    for (const auto& classification : classify::classifyArticulations(entryInfo, {.includeHidden = false})) {
        if (!classification) {
            continue;
        }
        std::visit(
            [&](const auto& classified) {
                using Value = std::decay_t<decltype(classified)>;
                if constexpr (std::is_same_v<Value, classify::articulation::ArticulationMarks>) {
                    auto hasMark = [&](classify::articulation::ArticulationMark::Type type) {
                        return std::ranges::any_of(classified.marks, [type](const auto& mark) { return mark.type == type; });
                    };
                    if (classified.marks.size() == 2 && hasMark(classify::articulation::ArticulationMark::Type::Staccato)
                        && hasMark(classify::articulation::ArticulationMark::Type::Tenuto)) {
                        note.noteAttachmentData.marks.emplace_back(musicXmlMark(mx::api::MarkType::detachedLegato, classification.placement));
                        return;
                    }
                    for (const auto& mark : classified.marks) {
                        const auto markType = musicXmlArticulationType(mark);
                        if (markType != mx::api::MarkType::unspecified) {
                            note.noteAttachmentData.marks.emplace_back(musicXmlMark(markType, classification.placement));
                        } else {
                            note.noteAttachmentData.marks.emplace_back(
                                fallbackMarkData(mx::api::MarkType::otherArticulation, classification, "unmapped articulation"));
                        }
                    }
                } else if constexpr (std::is_same_v<Value, classify::articulation::NoteSlide>) {
                    if (classified.note) {
                        const mx::api::Id noteId{core::calcNoteId(classified.note)};
                        const auto target = std::ranges::find_if(notes, [&](const mx::api::NoteData& candidate) { return candidate.id == noteId; });
                        if (target != notes.end()) {
                            target->noteAttachmentData.marks.emplace_back(
                                musicXmlMark(enumConvert<mx::api::MarkType>(classified.type), classification.placement));
                        }
                    }
                } else if constexpr (std::is_same_v<Value, classify::articulation::BracketEnclosure>) {
                    // Parentheses around a note are notehead parentheses. MusicXML has no notehead brackets, and a rest
                    // has no notehead, so brackets, and any enclosure around a rest, are an editorial level, which draws
                    // either. An enclosure without a note encloses the whole entry, such as a rest. (See
                    // design-decisions.md.)
                    const bool isBrackets = classified.type == classify::articulation::BracketEnclosure::Type::Brackets;
                    const std::optional<mx::api::Id> enclosedId =
                        classified.note ? std::optional<mx::api::Id>{core::calcNoteId(classified.note)} : std::nullopt;
                    for (auto& target : notes) {
                        if (enclosedId && target.id != enclosedId) {
                            continue;
                        }
                        if (enclosedId && !isBrackets) {
                            target.noteheadParentheses = mx::api::Bool::yes;
                            continue;
                        }
                        mx::api::LevelData level;
                        if (isBrackets) {
                            level.bracket = mx::api::Bool::yes;
                        } else {
                            level.parentheses = mx::api::Bool::yes;
                        }
                        target.level = std::move(level);
                    }
                } else if constexpr (std::is_same_v<Value, classify::articulation::SpanningEnclosure>) {
                    // One end of an enclosure around several entries is an editorial level that starts or stops on
                    // the entry's first note. (See design-decisions.md.)
                    if (note.level) {
                        context.logMessage(
                            LogMsg() << "Entry " << entry->getEntryNumber()
                                     << " already has an editorial level, so one end of an enclosure around several entries is not written.",
                            MessageSeverity::Info);
                        return;
                    }
                    mx::api::LevelData level;
                    level.type = classified.side == classify::articulation::SpanningEnclosure::Side::Opening ? mx::api::LevelType::start
                                                                                                             : mx::api::LevelType::stop;
                    if (classified.type == classify::articulation::BracketEnclosure::Type::Brackets) {
                        level.bracket = mx::api::Bool::yes;
                    } else {
                        level.parentheses = mx::api::Bool::yes;
                    }
                    note.level = std::move(level);
                } else if constexpr (std::is_same_v<Value, classify::articulation::ParenthesizedAccidental>) {
                    // The glyph stands for the note's accidental, so the note carries this one only. (See design-decisions.md.)
                    if (classified.note) {
                        const mx::api::Id noteId{core::calcNoteId(classified.note)};
                        const auto target = std::ranges::find_if(notes, [&](const mx::api::NoteData& candidate) { return candidate.id == noteId; });
                        if (target != notes.end() && !target->isUnpitched) {
                            target->pitchData.showAccidental();
                            target->pitchData.isAccidentalParenthetical = true;
                            target->pitchData.isAccidentalCautionary = classified.isCourtesy;
                        }
                    }
                } else if constexpr (std::is_same_v<Value, classify::articulation::TechniqueMark>) {
                    const auto markType = musicXmlTechniqueType(classified);
                    if (markType != mx::api::MarkType::unspecified) {
                        note.noteAttachmentData.marks.emplace_back(musicXmlMark(markType, classification.placement));
                    } else {
                        note.noteAttachmentData.marks.emplace_back(
                            fallbackMarkData(mx::api::MarkType::otherTechnical, classification, "unmapped technique"));
                    }
                } else if constexpr (std::is_same_v<Value, classify::articulation::HarmonMute>) {
                    note.noteAttachmentData.marks.emplace_back(musicXmlMark(musicXmlHarmonMuteType(classified), classification.placement));
                } else if constexpr (std::is_same_v<Value, classify::articulation::PluckedDamp>) {
                    appendDirection(classification.placement, [&](mx::api::DirectionData& direction) {
                        if (classified.type == classify::articulation::PluckedDamp::Type::DampAll) {
                            direction.directionTypes.emplace_back(mx::api::DampAllData{});
                        } else {
                            direction.directionTypes.emplace_back(mx::api::DampData{});
                        }
                    });
                } else if constexpr (std::is_same_v<Value, classify::articulation::StringMute>) {
                    appendDirection(classification.placement, [&](mx::api::DirectionData& direction) {
                        auto stringMute = mx::api::StringMuteData{};
                        stringMute.type = enumConvert<mx::api::StringMuteType>(classified.type);
                        direction.directionTypes.emplace_back(std::move(stringMute));
                    });
                } else if constexpr (std::is_same_v<Value, classify::articulation::Fermata>) {
                    note.noteAttachmentData.marks.emplace_back(musicXmlMark(musicXmlFermataType(classified), classification.placement));
                } else if constexpr (std::is_same_v<Value, classify::articulation::BreathMark>) {
                    note.noteAttachmentData.marks.emplace_back(musicXmlMark(mx::api::MarkType::breathMark, classification.placement));
                } else if constexpr (std::is_same_v<Value, classify::articulation::Caesura>) {
                    note.noteAttachmentData.marks.emplace_back(
                        musicXmlMark(enumConvert<mx::api::MarkType>(classified.type), classification.placement));
                } else if constexpr (std::is_same_v<Value, classify::articulation::Arpeggio>) {
                    if (classified.candidate) {
                        appendArpeggioCandidate(context, classified.candidate.value());
                    }
                } else if constexpr (std::is_same_v<Value, classify::articulation::StrumArrow>) {
                    note.noteAttachmentData.marks.emplace_back(musicXmlStrumArrow(classified, classification));
                } else if constexpr (std::is_same_v<Value, classify::articulation::VerticalEntryBracket>) {
                    if (const auto candidate = musx::util::calcNonArpeggioSpanForAssignment(entryInfo, classification.assignment)) {
                        appendArpeggioCandidate(context, candidate.value());
                    }
                } else if constexpr (std::is_same_v<Value, classify::PseudoTie>) {
                    if (classified.type == classify::PseudoTie::Type::LaissezVibrer) {
                        deferPseudoLvTies(context, entryInfo);
                    }
                } else if constexpr (std::is_same_v<Value, classify::articulation::UnrecognizedMark>) {
                    // Words cannot draw a Shape Designer shape.
                    if (!context.denigmaContext->dropUnknownArticulations && classification.symbol && !classification.symbol->isShape
                        && classification.symbol->font) {
                        appendDirection(classification.placement, [&](mx::api::DirectionData& direction) {
                            appendMusicXmlWordsRun(direction, musicXmlArticulationWords(context, classification));
                        });
                    }
                } else if constexpr (std::is_same_v<Value, classify::articulation::OtherMark>) {
                    note.noteAttachmentData.marks.emplace_back(fallbackMarkData(musicXmlOtherMarkType(classified), classification, "unmapped mark"));
                } else if constexpr (std::is_same_v<Value, classify::articulation::Ornament>) {
                    appendOrnament(note, classified, classification.placement);
                } else if constexpr (std::is_same_v<Value, classify::articulation::Tremolo>) {
                    if (classified.style == classify::articulation::Tremolo::Style::Unmeasured) {
                        auto markData = musicXmlMark(mx::api::MarkType::tremoloUnmeasured, classification.placement);
                        if (classification.glyphName && !classification.glyphName->empty()) {
                        // The recognized glyph is the only thing that distinguishes a buzz roll from a
                        // Penderecki, Wieniawski, or Stockhausen tremolo, all of which write the same element.
                            auto tremoloData = mx::api::TremoloMarkData{};
                            tremoloData.smufl = classification.glyphName;
                            markData.choice = std::move(tremoloData);
                        }
                        note.noteAttachmentData.marks.emplace_back(std::move(markData));
                        return;
                    }
                    const int marks = std::clamp(classified.marks, MIN_SUPPORTED_TREMOLO_MARKS, MAX_SUPPORTED_TREMOLO_MARKS);
                    if (marks != classified.marks) {
                        context.logMessage(LogMsg() << "Measured single-note tremolo at entry " << entry->getEntryNumber() << " has "
                                                    << classified.marks << " marks. Clamping to mx::api's supported 1..5 range.",
                            MessageSeverity::Info);
                    }
                    note.noteAttachmentData.marks.emplace_back(musicXmlMark(musicXmlTremoloType(marks), classification.placement));
                }
            },
            classification.value);
    }
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
