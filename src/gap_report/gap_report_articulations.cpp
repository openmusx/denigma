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
#include "gap_report_json.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "musx/util/SvgConvert.h"

namespace denigma {
namespace gap_report {

namespace {

using namespace classify;
using namespace classify::articulation;

// Reporting names of the classifier enums this serializer writes.

std::string_view glyphPlacementName(GlyphStyle::Placement value)
{
    switch (value) {
    case GlyphStyle::Placement::Automatic: return "automatic";
    case GlyphStyle::Placement::Above: return "above";
    case GlyphStyle::Placement::Below: return "below";
    }
    return "automatic";
}

std::string_view placementName(musx::dom::VerticalPlacement value)
{
    using Enum = musx::dom::VerticalPlacement;
    switch (value) {
    case Enum::NotApplicable: return "not-applicable";
    case Enum::Float: return "float";
    case Enum::Below: return "below";
    case Enum::Above: return "above";
    }
    return "not-applicable";
}

std::string_view articulationMarkTypeName(ArticulationMark::Type value)
{
    using Enum = ArticulationMark::Type;
    switch (value) {
    case Enum::Accent: return "accent";
    case Enum::SoftAccent: return "soft-accent";
    case Enum::Spiccato: return "spiccato";
    case Enum::Staccatissimo: return "staccatissimo";
    case Enum::Staccato: return "staccato";
    case Enum::Stress: return "stress";
    case Enum::StrongAccent: return "strong-accent";
    case Enum::Tenuto: return "tenuto";
    case Enum::Unstress: return "unstress";
    }
    return "unknown";
}

std::string_view techniqueTypeName(TechniqueMark::Type value)
{
    using Enum = TechniqueMark::Type;
    switch (value) {
    case Enum::BrassBend: return "brass-bend";
    case Enum::BrassFlip: return "brass-flip";
    case Enum::BrassHalfMuted: return "brass-half-muted";
    case Enum::BrassLift: return "brass-lift";
    case Enum::BrassOpen: return "brass-open";
    case Enum::BrassSmear: return "brass-smear";
    case Enum::BrassStopped: return "brass-stopped";
    case Enum::BuzzPizzicato: return "buzz-pizzicato";
    case Enum::Fingernails: return "fingernails";
    case Enum::LeftHandPizzicato: return "left-hand-pizzicato";
    case Enum::SnapPizzicato: return "snap-pizzicato";
    case Enum::ThumbPosition: return "thumb-position";
    case Enum::UpBow: return "up-bow";
    case Enum::DownBow: return "down-bow";
    case Enum::StringHarmonic: return "string-harmonic";
    }
    return "unknown";
}

std::string_view harmonMuteQualifierName(HarmonMute::Qualifier value)
{
    using Enum = HarmonMute::Qualifier;
    switch (value) {
    case Enum::Closed: return "closed";
    case Enum::HalfLeft: return "half-left";
    case Enum::HalfRight: return "half-right";
    case Enum::Open: return "open";
    }
    return "unknown";
}

std::string_view pluckedDampTypeName(PluckedDamp::Type value)
{
    switch (value) {
    case PluckedDamp::Type::Damp: return "damp";
    case PluckedDamp::Type::DampAll: return "damp-all";
    }
    return "unknown";
}

std::string_view stringMuteTypeName(StringMute::Type value)
{
    switch (value) {
    case StringMute::Type::On: return "on";
    case StringMute::Type::Off: return "off";
    }
    return "unknown";
}

std::string_view accordionHandName(AccordionRegistration::Hand value)
{
    using Enum = AccordionRegistration::Hand;
    switch (value) {
    case Enum::Other: return "other";
    case Enum::Right: return "right";
    case Enum::Left: return "left";
    }
    return "other";
}

std::string_view accordionRankCountName(AccordionRegistration::RankCount value)
{
    using Enum = AccordionRegistration::RankCount;
    switch (value) {
    case Enum::Other: return "other";
    case Enum::Two: return "two";
    case Enum::Three: return "three";
    case Enum::Four: return "four";
    }
    return "other";
}

std::string_view accordionInstrumentTypeName(AccordionRegistration::InstrumentType value)
{
    using Enum = AccordionRegistration::InstrumentType;
    switch (value) {
    case Enum::Other: return "other";
    case Enum::Piccolo: return "piccolo";
    case Enum::Clarinet: return "clarinet";
    case Enum::Bassoon: return "bassoon";
    case Enum::Oboe: return "oboe";
    case Enum::Violin: return "violin";
    case Enum::ImitationMusette: return "imitation-musette";
    case Enum::AuthenticMusette: return "authentic-musette";
    case Enum::Organ: return "organ";
    case Enum::Harmonium: return "harmonium";
    case Enum::Bandoneon: return "bandoneon";
    case Enum::Accordion: return "accordion";
    }
    return "other";
}

std::string_view accordionDotPositionName(AccordionRegistration::DotPosition value)
{
    using Enum = AccordionRegistration::DotPosition;
    switch (value) {
    case Enum::Other: return "other";
    case Enum::Top: return "top";
    case Enum::UpperMiddle: return "upper-middle";
    case Enum::Middle: return "middle";
    case Enum::LowerMiddle: return "lower-middle";
    case Enum::Bottom: return "bottom";
    }
    return "other";
}

std::string_view tremoloStyleName(Tremolo::Style value)
{
    switch (value) {
    case Tremolo::Style::Measured: return "measured";
    case Tremolo::Style::Unmeasured: return "unmeasured";
    }
    return "unknown";
}

std::string_view fermataShapeName(Fermata::Shape value)
{
    using Enum = Fermata::Shape;
    switch (value) {
    case Enum::Normal: return "normal";
    case Enum::Angled: return "angled";
    case Enum::DoubleAngled: return "double-angled";
    case Enum::Square: return "square";
    case Enum::DoubleSquare: return "double-square";
    case Enum::HalfCurve: return "half-curve";
    case Enum::DoubleDot: return "double-dot";
    case Enum::Curlew: return "curlew";
    }
    return "unknown";
}

std::string_view fermataDurationName(Fermata::Duration value)
{
    using Enum = Fermata::Duration;
    switch (value) {
    case Enum::Auto: return "auto";
    case Enum::VeryShort: return "very-short";
    case Enum::Short: return "short";
    case Enum::Long: return "long";
    case Enum::VeryLong: return "very-long";
    }
    return "unknown";
}

std::string_view breathMarkTypeName(BreathMark::Type value)
{
    using Enum = BreathMark::Type;
    switch (value) {
    case Enum::Unspecified: return "unspecified";
    case Enum::Comma: return "comma";
    case Enum::Tick: return "tick";
    case Enum::Upbow: return "upbow";
    case Enum::Salzedo: return "salzedo";
    }
    return "unknown";
}

std::string_view caesuraTypeName(Caesura::Type value)
{
    using Enum = Caesura::Type;
    switch (value) {
    case Enum::Normal: return "normal";
    case Enum::Curved: return "curved";
    case Enum::Short: return "short";
    case Enum::Thick: return "thick";
    case Enum::Chant: return "chant";
    case Enum::SingleStroke: return "single-stroke";
    }
    return "unknown";
}

std::string_view arpeggioTypeName(Arpeggio::Type value)
{
    using Enum = Arpeggio::Type;
    switch (value) {
    case Enum::VerticalSegment: return "vertical-segment";
    case Enum::Normal: return "normal";
    case Enum::Up: return "up";
    case Enum::Down: return "down";
    }
    return "unknown";
}

std::string_view strumDirectionName(StrumArrow::Direction value)
{
    switch (value) {
    case StrumArrow::Direction::Up: return "up";
    case StrumArrow::Direction::Down: return "down";
    }
    return "unknown";
}

std::string_view ornamentTypeName(Ornament::Type value)
{
    using Enum = Ornament::Type;
    switch (value) {
    case Enum::InvertedMordent: return "inverted-mordent";
    case Enum::InvertedTurn: return "inverted-turn";
    case Enum::Mordent: return "mordent";
    case Enum::Shake: return "shake";
    case Enum::Trill: return "trill";
    case Enum::Turn: return "turn";
    }
    return "unknown";
}

std::string_view ornamentAccidentalName(Ornament::Accidental value)
{
    using Enum = Ornament::Accidental;
    switch (value) {
    case Enum::Unspecified: return "unspecified";
    case Enum::Flat: return "flat";
    case Enum::Natural: return "natural";
    case Enum::Sharp: return "sharp";
    }
    return "unspecified";
}

std::string_view noteSlideTypeName(NoteSlide::Type value)
{
    using Enum = NoteSlide::Type;
    switch (value) {
    case Enum::Scoop: return "scoop";
    case Enum::Plop: return "plop";
    case Enum::Falloff: return "falloff";
    case Enum::Doit: return "doit";
    }
    return "unknown";
}

std::string_view enclosureTypeName(BracketEnclosure::Type value)
{
    switch (value) {
    case BracketEnclosure::Type::Parentheses: return "parentheses";
    case BracketEnclosure::Type::Brackets: return "brackets";
    }
    return "unknown";
}

std::string_view enclosureSideName(SpanningEnclosure::Side value)
{
    switch (value) {
    case SpanningEnclosure::Side::Opening: return "opening";
    case SpanningEnclosure::Side::Closing: return "closing";
    }
    return "unknown";
}

std::string_view parenthesizedAccidentalName(ParenthesizedAccidental::Accidental value)
{
    using Enum = ParenthesizedAccidental::Accidental;
    switch (value) {
    case Enum::DoubleFlat: return "double-flat";
    case Enum::Flat: return "flat";
    case Enum::Natural: return "natural";
    case Enum::Sharp: return "sharp";
    case Enum::DoubleSharp: return "double-sharp";
    }
    return "unknown";
}

std::string_view pseudoTieTypeName(PseudoTie::Type value)
{
    switch (value) {
    case PseudoTie::Type::LaissezVibrer: return "laissez-vibrer";
    case PseudoTie::Type::TieEnd: return "tie-end";
    }
    return "unknown";
}

std::string_view contourName(musx::dom::CurveContourDirection value)
{
    using Enum = musx::dom::CurveContourDirection;
    switch (value) {
    case Enum::Unspecified: return "unspecified";
    case Enum::Down: return "down";
    case Enum::Up: return "up";
    }
    return "unspecified";
}

std::string_view otherMarkCategoryName(OtherMark::Category value)
{
    switch (value) {
    case OtherMark::Category::Articulation: return "articulation";
    case OtherMark::Category::PerformanceTechnique: return "performance-technique";
    }
    return "unknown";
}

void setGlyphStyle(json& result, const GlyphStyle& glyphStyle)
{
    if (glyphStyle.placement != GlyphStyle::Placement::Automatic) {
        result["glyphPlacement"] = glyphPlacementName(glyphStyle.placement);
    }
}

/// Writes the fields of one articulation payload, as its classification type declares them. Target-dependent
/// fields, such as the note an enclosure surrounds or the entries an arpeggio spans, belong to the gap's anchor.
void setPayloadFields(json& result, const ArticulationValue& value)
{
    std::visit(
        [&](const auto& payload) {
            using Payload = std::decay_t<decltype(payload)>;
            if constexpr (std::is_same_v<Payload, std::monostate>) {
                result["kind"] = "none";
            } else if constexpr (std::is_same_v<Payload, ArticulationMarks>) {
                result["kind"] = "articulation-marks";
                auto marks = json::array();
                for (const auto& mark : payload.marks) {
                    json item{{"type", articulationMarkTypeName(mark.type)}};
                    setGlyphStyle(item, mark.glyphStyle);
                    marks.push_back(std::move(item));
                }
                result["marks"] = std::move(marks);
            } else if constexpr (std::is_same_v<Payload, TechniqueMark>) {
                result["kind"] = "technique";
                result["type"] = techniqueTypeName(payload.type);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, HarmonMute>) {
                result["kind"] = "harmon-mute";
                result["qualifier"] = harmonMuteQualifierName(payload.qualifier);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, PluckedDamp>) {
                result["kind"] = "plucked-damp";
                result["type"] = pluckedDampTypeName(payload.type);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, StringMute>) {
                result["kind"] = "string-mute";
                result["type"] = stringMuteTypeName(payload.type);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, Tremolo>) {
                result["kind"] = "tremolo";
                result["style"] = tremoloStyleName(payload.style);
                result["marks"] = payload.marks;
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, Fermata>) {
                result["kind"] = "fermata";
                result["shape"] = fermataShapeName(payload.shape);
                result["duration"] = fermataDurationName(payload.duration);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, BreathMark>) {
                result["kind"] = "breath-mark";
                result["type"] = breathMarkTypeName(payload.type);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, Caesura>) {
                result["kind"] = "caesura";
                result["type"] = caesuraTypeName(payload.type);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, Arpeggio>) {
                result["kind"] = "arpeggio";
                result["type"] = arpeggioTypeName(payload.type);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, StrumArrow>) {
                result["kind"] = "strum-arrow";
                result["direction"] = strumDirectionName(payload.direction);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, Ornament>) {
                result["kind"] = "ornament";
                result["type"] = ornamentTypeName(payload.type);
                setGlyphStyle(result, payload.glyphStyle);
                if (!payload.accidentals.empty()) {
                    auto accidentals = json::array();
                    for (const auto& accidental : payload.accidentals) {
                        accidentals.push_back({
                            {"accidental", ornamentAccidentalName(accidental.accidental)},
                            {"placement", placementName(accidental.placement)},
                        });
                    }
                    result["accidentals"] = std::move(accidentals);
                }
            } else if constexpr (std::is_same_v<Payload, AccordionRegistration>) {
                result["kind"] = "accordion-registration";
                result["hand"] = accordionHandName(payload.hand);
                result["rankCount"] = accordionRankCountName(payload.rankCount);
                result["instrumentType"] = accordionInstrumentTypeName(payload.instrumentType);
                auto dots = json::array();
                for (const auto& dot : payload.dots) {
                    dots.push_back(accordionDotPositionName(dot.position));
                }
                result["dots"] = std::move(dots);
            } else if constexpr (std::is_same_v<Payload, VerticalEntryBracket>) {
                result["kind"] = "vertical-entry-bracket";
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, NoteSlide>) {
                result["kind"] = "note-slide";
                result["type"] = noteSlideTypeName(payload.type);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, BracketEnclosure>) {
                result["kind"] = "bracket-enclosure";
                result["type"] = enclosureTypeName(payload.type);
            } else if constexpr (std::is_same_v<Payload, SpanningEnclosure>) {
                result["kind"] = "spanning-enclosure";
                result["type"] = enclosureTypeName(payload.type);
                result["side"] = enclosureSideName(payload.side);
            } else if constexpr (std::is_same_v<Payload, ParenthesizedAccidental>) {
                result["kind"] = "parenthesized-accidental";
                result["accidental"] = parenthesizedAccidentalName(payload.accidental);
                result["courtesy"] = payload.isCourtesy;
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, PseudoTie>) {
                result["kind"] = "pseudo-tie";
                result["type"] = pseudoTieTypeName(payload.type);
                result["contour"] = contourName(payload.contour);
            } else if constexpr (std::is_same_v<Payload, OtherMark>) {
                result["kind"] = "other-mark";
                result["category"] = otherMarkCategoryName(payload.category);
                setGlyphStyle(result, payload.glyphStyle);
            } else if constexpr (std::is_same_v<Payload, UnrecognizedMark>) {
                result["kind"] = "unrecognized";
                setGlyphStyle(result, payload.glyphStyle);
            } else {
                static_assert(!sizeof(Payload), "unhandled articulation payload");
            }
        },
        value);
}

} // namespace

std::string ShapeTable::reference(const musx::dom::MusxInstance<musx::dom::others::ShapeDef>& shape)
{
    using musx::util::SvgConvert;
    if (!shape) {
        return {};
    }
    // Coordinates in staff spaces at 100% staff size, as arrowheads are; see design-decisions.md.
    constexpr double scaling = 1.0 / musx::dom::EVPU_PER_SPACE;
    const auto key = "shape-" + std::to_string(shape->getCmper());
    auto found = m_svgByReference.find(key);
    if (found == m_svgByReference.end()) {
        // A shape that renders nothing is remembered too, so it is not rendered again.
        found = m_svgByReference.emplace(key, SvgConvert::toSvg(*shape, scaling, SvgConvert::SvgUnit::None, m_glyphMetrics)).first;
    }
    return found->second.empty() ? std::string() : key;
}

json ShapeTable::toJson() const
{
    json result = json::object();
    for (const auto& [key, svg] : m_svgByReference) {
        if (svg.empty()) {
            continue;
        }
        result[key] = {
            {"unit", "staff-space"},
            {"origin", "handle"},
            {"svg", svg},
        };
    }
    return result;
}

json articulationJson(const classify::ArticulationClassification& articulation, ReportTables& tables)
{
    json result = json::object();
    setPayloadFields(result, articulation.value);
    if (articulation.placement != musx::dom::VerticalPlacement::NotApplicable) {
        result["placement"] = placementName(articulation.placement);
    }
    if (articulation.glyphName) {
        result["glyph"] = *articulation.glyphName;
    }
    if (const auto& symbol = articulation.symbol) {
        if (symbol->isShape) {
            const auto document = articulation.assignment ? articulation.assignment->getDocument() : nullptr;
            const auto shape =
                document ? document->getOthers()->get<musx::dom::others::ShapeDef>(articulation.assignment->getRequestedPartId(), symbol->shapeId)
                         : nullptr;
            if (auto key = tables.shapes.reference(shape); !key.empty()) {
                result["shape"] = std::move(key);
            }
        } else if (symbol->font) {
            // The source character identifies the symbol even when no glyph name does.
            result["codePoint"] = static_cast<std::uint32_t>(symbol->font->calcDrawnCharacter(symbol->character));
            result["font"] = tables.fonts.reference(symbol->font->resolve());
        }
    }
    return result;
}

} // namespace gap_report
} // namespace denigma
