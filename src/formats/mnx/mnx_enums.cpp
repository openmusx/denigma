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
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unordered_map>

#include "denigma/classify/articulations.h"
#include "denigma/classify/barlines.h"
#include "denigma/classify/classifier_common.h"
#include "denigma/classify/dynamics.h"
#include "denigma/classify/expressions.h"
#include "denigma/classify/noteheads.h"
#include "formats/enum_conversion_macros.h"
#include "mnx.h"

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

DEFINE_ENUM_CONVERT_TEMPLATE

// clang-format off
using BarlineType = musx::dom::others::Measure::BarlineType;
BEGIN_ENUM_CONVERSION(BarlineType, mnxdom::BarlineType)
    case BarlineType::None: return mnxdom::BarlineType::NoBarline;
    case BarlineType::Normal: return mnxdom::BarlineType::Regular;
    case BarlineType::Double: return mnxdom::BarlineType::Double;
    case BarlineType::Final: return mnxdom::BarlineType::Final;
    case BarlineType::Solid: return mnxdom::BarlineType::Heavy;
    case BarlineType::Dashed: return mnxdom::BarlineType::Dashed;
    case BarlineType::Tick: return mnxdom::BarlineType::Tick;
    default: break; // causes a throw
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::barline::Type, mnxdom::BarlineType)
    case classify::barline::Type::NoBarline: return mnxdom::BarlineType::NoBarline;
    case classify::barline::Type::Regular: return mnxdom::BarlineType::Regular;
    case classify::barline::Type::Double: return mnxdom::BarlineType::Double;
    case classify::barline::Type::Final: return mnxdom::BarlineType::Final;
    case classify::barline::Type::Heavy: return mnxdom::BarlineType::Heavy;
    case classify::barline::Type::Dashed: return mnxdom::BarlineType::Dashed;
    case classify::barline::Type::Tick: return mnxdom::BarlineType::Tick;
    default: break; // causes a throw
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(details::Bracket::BracketStyle, mnxdom::LayoutSymbol)
    case details::Bracket::BracketStyle::None: return mnxdom::LayoutSymbol::NoSymbol;
    case details::Bracket::BracketStyle::PianoBrace: return mnxdom::LayoutSymbol::Brace;
    case details::Bracket::BracketStyle::DeskBracket: return mnxdom::LayoutSymbol::Square;
    case details::Bracket::BracketStyle::ThickLine: return mnxdom::LayoutSymbol::Bracket;
    case details::Bracket::BracketStyle::BracketStraightHooks: return mnxdom::LayoutSymbol::Bracket;
    case details::Bracket::BracketStyle::Unknown4: return mnxdom::LayoutSymbol::NoSymbol;
    case details::Bracket::BracketStyle::Unknown5: return mnxdom::LayoutSymbol::NoSymbol;
    case details::Bracket::BracketStyle::BracketCurvedHooks: return mnxdom::LayoutSymbol::Bracket;
    case details::Bracket::BracketStyle::Unknown7: return mnxdom::LayoutSymbol::NoSymbol;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::BracketEnclosure::Type, mnxdom::BracketEnclosureSymbol)
    case classify::articulation::BracketEnclosure::Type::Parentheses: return mnxdom::BracketEnclosureSymbol::Parentheses;
    case classify::articulation::BracketEnclosure::Type::Brackets: return mnxdom::BracketEnclosureSymbol::Brackets;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::BreathMark::Type, mnxdom::BreathMarkSymbol)
    case classify::articulation::BreathMark::Type::Unspecified: return mnxdom::BreathMarkSymbol::Auto;
    case classify::articulation::BreathMark::Type::Comma: return mnxdom::BreathMarkSymbol::Comma;
    case classify::articulation::BreathMark::Type::Tick: return mnxdom::BreathMarkSymbol::Tick;
    case classify::articulation::BreathMark::Type::Upbow: return mnxdom::BreathMarkSymbol::Upbow;
    case classify::articulation::BreathMark::Type::Salzedo: return mnxdom::BreathMarkSymbol::Salzedo;
END_ENUM_CONVERSION

// MNX has no chant caesura; its short single stroke is the nearest shape.
BEGIN_ENUM_CONVERSION(classify::articulation::Caesura::Type, mnxdom::CaesuraShape)
    case classify::articulation::Caesura::Type::Normal: return mnxdom::CaesuraShape::Normal;
    case classify::articulation::Caesura::Type::Curved: return mnxdom::CaesuraShape::Curved;
    case classify::articulation::Caesura::Type::Short: return mnxdom::CaesuraShape::Short;
    case classify::articulation::Caesura::Type::Thick: return mnxdom::CaesuraShape::Thick;
    case classify::articulation::Caesura::Type::Chant: return mnxdom::CaesuraShape::Short;
    case classify::articulation::Caesura::Type::SingleStroke: return mnxdom::CaesuraShape::Normal;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::ExpressionType, mnxdom::TextType)
    case classify::ExpressionType::GenericText: return mnxdom::TextType::General;
    case classify::ExpressionType::Dynamic: return mnxdom::TextType::Expression;
    case classify::ExpressionType::ExpressiveText: return mnxdom::TextType::Expression;
    case classify::ExpressionType::TechniqueText: return mnxdom::TextType::General;
    case classify::ExpressionType::StringMute: return mnxdom::TextType::General;
    case classify::ExpressionType::AccordionRegistration: return mnxdom::TextType::General;
    case classify::ExpressionType::HarpDiagram: return mnxdom::TextType::General;
    case classify::ExpressionType::KeyboardPedal: return mnxdom::TextType::General;
    case classify::ExpressionType::MeasureRepeatCount: return mnxdom::TextType::General;
    case classify::ExpressionType::MultimeasureRestNumber: return mnxdom::TextType::General;
    default: break;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::Fermata::Duration, mnxdom::FermataDuration)
    case classify::articulation::Fermata::Duration::Auto: return mnxdom::FermataDuration::Auto;
    case classify::articulation::Fermata::Duration::VeryShort: return mnxdom::FermataDuration::VeryShort;
    case classify::articulation::Fermata::Duration::Short: return mnxdom::FermataDuration::Short;
    case classify::articulation::Fermata::Duration::Long: return mnxdom::FermataDuration::Long;
    case classify::articulation::Fermata::Duration::VeryLong: return mnxdom::FermataDuration::VeryLong;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::Fermata::Shape, mnxdom::FermataSymbol)
    case classify::articulation::Fermata::Shape::Normal: return mnxdom::FermataSymbol::Normal;
    case classify::articulation::Fermata::Shape::Angled: return mnxdom::FermataSymbol::Angled;
    case classify::articulation::Fermata::Shape::DoubleAngled: return mnxdom::FermataSymbol::DoubleAngled;
    case classify::articulation::Fermata::Shape::Square: return mnxdom::FermataSymbol::Square;
    case classify::articulation::Fermata::Shape::DoubleSquare: return mnxdom::FermataSymbol::DoubleSquare;
    case classify::articulation::Fermata::Shape::HalfCurve: return mnxdom::FermataSymbol::HalfCurve;
    case classify::articulation::Fermata::Shape::DoubleDot: return mnxdom::FermataSymbol::DoubleDot;
    case classify::articulation::Fermata::Shape::Curlew: return mnxdom::FermataSymbol::Curlew;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::GlyphStyle::Placement, mnxdom::MarkingUpDownAuto)
    case classify::GlyphStyle::Placement::Automatic: return mnxdom::MarkingUpDownAuto::Auto;
    case classify::GlyphStyle::Placement::Above: return mnxdom::MarkingUpDownAuto::Up;
    case classify::GlyphStyle::Placement::Below: return mnxdom::MarkingUpDownAuto::Down;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::dynamics::Level, mnxdom::DynamicValue)
    case classify::dynamics::Level::pppppp: return mnxdom::DynamicValue::pppppp;
    case classify::dynamics::Level::ppppp: return mnxdom::DynamicValue::ppppp;
    case classify::dynamics::Level::pppp: return mnxdom::DynamicValue::pppp;
    case classify::dynamics::Level::ppp: return mnxdom::DynamicValue::ppp;
    case classify::dynamics::Level::pp: return mnxdom::DynamicValue::pp;
    case classify::dynamics::Level::p: return mnxdom::DynamicValue::p;
    case classify::dynamics::Level::mp: return mnxdom::DynamicValue::mp;
    case classify::dynamics::Level::mf: return mnxdom::DynamicValue::mf;
    case classify::dynamics::Level::f: return mnxdom::DynamicValue::f;
    case classify::dynamics::Level::ff: return mnxdom::DynamicValue::ff;
    case classify::dynamics::Level::fff: return mnxdom::DynamicValue::fff;
    case classify::dynamics::Level::ffff: return mnxdom::DynamicValue::ffff;
    case classify::dynamics::Level::fffff: return mnxdom::DynamicValue::fffff;
    case classify::dynamics::Level::ffffff: return mnxdom::DynamicValue::ffffff;
    case classify::dynamics::Level::n: return mnxdom::DynamicValue::n;
    case classify::dynamics::Level::None:
    case classify::dynamics::Level::Other:
        break; // causes a throw; MNX cannot name these, so callers must check first
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::notehead::Shape, mnxdom::NoteheadShape)
    case classify::notehead::Shape::Unclassified: break; // causes a throw; callers must not convert an unclassified shape
    case classify::notehead::Shape::BackSlashed: return mnxdom::NoteheadShape::BackSlashed;
    case classify::notehead::Shape::Circled: return mnxdom::NoteheadShape::Circled;
    case classify::notehead::Shape::CircleX: return mnxdom::NoteheadShape::CircleX;
    case classify::notehead::Shape::Diamond: return mnxdom::NoteheadShape::Diamond;
    case classify::notehead::Shape::LargeCircled: return mnxdom::NoteheadShape::Circled;
    case classify::notehead::Shape::LargeSlash: return mnxdom::NoteheadShape::Slash;
    case classify::notehead::Shape::Null: return mnxdom::NoteheadShape::Custom;
    case classify::notehead::Shape::Plus: return mnxdom::NoteheadShape::Plus;
    case classify::notehead::Shape::Regular: return mnxdom::NoteheadShape::Oval;
    case classify::notehead::Shape::Round: return mnxdom::NoteheadShape::Custom;
    case classify::notehead::Shape::Slashed: return mnxdom::NoteheadShape::Slashed;
    case classify::notehead::Shape::SmallSlash: return mnxdom::NoteheadShape::Slash;
    case classify::notehead::Shape::Square: return mnxdom::NoteheadShape::Square;
    case classify::notehead::Shape::Triangle: return mnxdom::NoteheadShape::Triangle;
    case classify::notehead::Shape::TriangleDown: return mnxdom::NoteheadShape::TriangleDown;
    case classify::notehead::Shape::X: return mnxdom::NoteheadShape::X;
    case classify::notehead::Shape::Other: return mnxdom::NoteheadShape::Custom;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(music_theory::NoteName, mnxdom::NoteStep)
    case music_theory::NoteName::C: return mnxdom::NoteStep::C;
    case music_theory::NoteName::D: return mnxdom::NoteStep::D;
    case music_theory::NoteName::E: return mnxdom::NoteStep::E;
    case music_theory::NoteName::F: return mnxdom::NoteStep::F;
    case music_theory::NoteName::G: return mnxdom::NoteStep::G;
    case music_theory::NoteName::A: return mnxdom::NoteStep::A;
    case music_theory::NoteName::B: return mnxdom::NoteStep::B;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(musx::dom::NoteType, mnxdom::NoteValueBase)
    case NoteType::Note4096th: return mnxdom::NoteValueBase::Note4096th;
    case NoteType::Note2048th: return mnxdom::NoteValueBase::Note2048th;
    case NoteType::Note1024th: return mnxdom::NoteValueBase::Note1024th;
    case NoteType::Note512th: return mnxdom::NoteValueBase::Note512th;
    case NoteType::Note256th: return mnxdom::NoteValueBase::Note256th;
    case NoteType::Note128th: return mnxdom::NoteValueBase::Note128th;
    case NoteType::Note64th: return mnxdom::NoteValueBase::Note64th;
    case NoteType::Note32nd: return mnxdom::NoteValueBase::Note32nd;
    case NoteType::Note16th: return mnxdom::NoteValueBase::Note16th;
    case NoteType::Eighth: return mnxdom::NoteValueBase::Eighth;
    case NoteType::Quarter: return mnxdom::NoteValueBase::Quarter;
    case NoteType::Half: return mnxdom::NoteValueBase::Half;
    case NoteType::Whole: return mnxdom::NoteValueBase::Whole;
    case NoteType::Breve: return mnxdom::NoteValueBase::Breve;
    case NoteType::Longa: return mnxdom::NoteValueBase::Longa;
    case NoteType::Maxima: return mnxdom::NoteValueBase::Maxima;
    default: break; // causes a throw
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(musx::dom::NoteType, mnxdom::TimeSignatureUnit)
    case NoteType::Note128th: return mnxdom::TimeSignatureUnit::Value128th;
    case NoteType::Note64th: return mnxdom::TimeSignatureUnit::Value64th;
    case NoteType::Note32nd: return mnxdom::TimeSignatureUnit::Value32nd;
    case NoteType::Note16th: return mnxdom::TimeSignatureUnit::Value16th;
    case NoteType::Eighth: return mnxdom::TimeSignatureUnit::Eighth;
    case NoteType::Quarter: return mnxdom::TimeSignatureUnit::Quarter;
    case NoteType::Half: return mnxdom::TimeSignatureUnit::Half;
    case NoteType::Whole: return mnxdom::TimeSignatureUnit::Whole;
    default: break; // causes a throw
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::dynamics::Reinforcement, mnxdom::DynamicPrefix)
    case classify::dynamics::Reinforcement::None: return mnxdom::DynamicPrefix::None;
    case classify::dynamics::Reinforcement::Sforzando: return mnxdom::DynamicPrefix::s;
    case classify::dynamics::Reinforcement::Rinforzando: return mnxdom::DynamicPrefix::r;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(VerticalPlacement, mnxdom::Placement)
    case VerticalPlacement::NotApplicable: return mnxdom::Placement::Auto;
    case VerticalPlacement::Float: return mnxdom::Placement::Auto;
    case VerticalPlacement::Above: return mnxdom::Placement::Above;
    case VerticalPlacement::Below: return mnxdom::Placement::Below;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(VerticalPlacement, mnxdom::MultiStaffPlacement)
    case VerticalPlacement::NotApplicable: return mnxdom::MultiStaffPlacement::Auto;
    case VerticalPlacement::Float: return mnxdom::MultiStaffPlacement::Auto;
    case VerticalPlacement::Above: return mnxdom::MultiStaffPlacement::Above;
    case VerticalPlacement::Below: return mnxdom::MultiStaffPlacement::Below;
END_ENUM_CONVERSION
// clang-format on

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
