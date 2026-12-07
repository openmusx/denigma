#include "musicxml.h"

#include "denigma/classify/articulations.h"
#include "denigma/classify/barlines.h"
#include "denigma/classify/chords.h"
#include "denigma/classify/noteheads.h"
#include "formats/enum_conversion_macros.h"
#include "utils/font_names.h"

#include "mx/api/ApiCommon.h"
#include "mx/api/BarlineData.h"
#include "mx/api/ChordData.h"
#include "mx/api/ClefData.h"
#include "mx/api/CurveData.h"
#include "mx/api/DurationData.h"
#include "mx/api/KeyData.h"
#include "mx/api/MarkData.h"
#include "mx/api/NoteData.h"
#include "mx/api/OttavaData.h"
#include "mx/api/PartData.h"
#include "mx/api/PartGroupData.h"
#include "mx/api/PitchData.h"
#include "mx/api/PositionData.h"

using namespace musx::dom;
using BarlineType = musx::dom::others::Measure::BarlineType;

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

DEFINE_ENUM_CONVERT_TEMPLATE

// clang-format off
BEGIN_ENUM_CONVERSION(options::AccidentalInsertSymbolType, mx::api::Accidental)
    case options::AccidentalInsertSymbolType::Sharp: return mx::api::Accidental::sharp;
    case options::AccidentalInsertSymbolType::Flat: return mx::api::Accidental::flat;
    case options::AccidentalInsertSymbolType::Natural: return mx::api::Accidental::natural;
    case options::AccidentalInsertSymbolType::DblSharp: return mx::api::Accidental::doubleSharp;
    case options::AccidentalInsertSymbolType::DblFlat: return mx::api::Accidental::flatFlat;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(AlignJustify, mx::api::HorizontalAlignment)
    case AlignJustify::Left: return mx::api::HorizontalAlignment::left;
    case AlignJustify::Right: return mx::api::HorizontalAlignment::right;
    case AlignJustify::Center: return mx::api::HorizontalAlignment::center;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(musx::util::ArpeggioArrow, mx::api::MarkType)
    case musx::util::ArpeggioArrow::Auto: return mx::api::MarkType::arpeggiate;
    case musx::util::ArpeggioArrow::None: return mx::api::MarkType::arpeggiate;
    case musx::util::ArpeggioArrow::Up: return mx::api::MarkType::arpeggiateUp;
    case musx::util::ArpeggioArrow::Down: return mx::api::MarkType::arpeggiateDown;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::ArticulationMark::Type, mx::api::MarkType)
    case classify::articulation::ArticulationMark::Type::Accent: return mx::api::MarkType::accent;
    case classify::articulation::ArticulationMark::Type::SoftAccent: return mx::api::MarkType::softAccent;
    case classify::articulation::ArticulationMark::Type::Spiccato: return mx::api::MarkType::spiccato;
    case classify::articulation::ArticulationMark::Type::Staccatissimo: return mx::api::MarkType::staccatissimo;
    case classify::articulation::ArticulationMark::Type::Staccato: return mx::api::MarkType::staccato;
    case classify::articulation::ArticulationMark::Type::Stress: return mx::api::MarkType::stress;
    case classify::articulation::ArticulationMark::Type::StrongAccent: return mx::api::MarkType::strongAccent;
    case classify::articulation::ArticulationMark::Type::Tenuto: return mx::api::MarkType::tenuto;
    case classify::articulation::ArticulationMark::Type::Unstress: return mx::api::MarkType::unstress;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(BarlineType, mx::api::BarlineType)
    case BarlineType::None: return mx::api::BarlineType::none;
    case BarlineType::OptionsDefault: return mx::api::BarlineType::unspecified;
    case BarlineType::Normal: return mx::api::BarlineType::normal;
    case BarlineType::Double: return mx::api::BarlineType::lightLight;
    case BarlineType::Final: return mx::api::BarlineType::lightHeavy;
    case BarlineType::Solid: return mx::api::BarlineType::heavy;
    case BarlineType::Dashed: return mx::api::BarlineType::dashed;
    case BarlineType::Tick: return mx::api::BarlineType::tick;
    case BarlineType::Custom: return mx::api::BarlineType::unsupported;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::chord::BassArrangement, mx::api::BassArrangement)
    case classify::chord::BassArrangement::Horizontal: return mx::api::BassArrangement::horizontal;
    case classify::chord::BassArrangement::Vertical: return mx::api::BassArrangement::vertical;
    case classify::chord::BassArrangement::Diagonal: return mx::api::BassArrangement::diagonal;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::Caesura::Type, mx::api::MarkType)
    case classify::articulation::Caesura::Type::Normal: return mx::api::MarkType::caesura;
    case classify::articulation::Caesura::Type::Curved: return mx::api::MarkType::caesuraCurved;
    case classify::articulation::Caesura::Type::Short: return mx::api::MarkType::caesuraShort;
    case classify::articulation::Caesura::Type::Thick: return mx::api::MarkType::caesuraThick;
    case classify::articulation::Caesura::Type::Chant: return mx::api::MarkType::caesura;
    case classify::articulation::Caesura::Type::SingleStroke: return mx::api::MarkType::caesuraSingle;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::barline::Type, mx::api::BarlineType)
    case classify::barline::Type::Unsupported: return mx::api::BarlineType::unsupported;
    case classify::barline::Type::NoBarline: return mx::api::BarlineType::none;
    case classify::barline::Type::Regular: return mx::api::BarlineType::normal;
    case classify::barline::Type::Double: return mx::api::BarlineType::lightLight;
    case classify::barline::Type::Final: return mx::api::BarlineType::lightHeavy;
    case classify::barline::Type::Heavy: return mx::api::BarlineType::heavy;
    case classify::barline::Type::Dashed: return mx::api::BarlineType::dashed;
    case classify::barline::Type::Tick: return mx::api::BarlineType::tick;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::chord::Degree::Type, mx::api::ExtensionType)
    case classify::chord::Degree::Type::Add: return mx::api::ExtensionType::add;
    case classify::chord::Degree::Type::Remove: return mx::api::ExtensionType::remove;
    case classify::chord::Degree::Type::Alter: return mx::api::ExtensionType::alter;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::chord::Quality, mx::api::ChordKind)
    case classify::chord::Quality::Major: return mx::api::ChordKind::major;
    case classify::chord::Quality::Minor: return mx::api::ChordKind::minor;
    case classify::chord::Quality::Augmented: return mx::api::ChordKind::augmented;
    case classify::chord::Quality::Diminished: return mx::api::ChordKind::diminished;
    case classify::chord::Quality::Dominant: return mx::api::ChordKind::dominant;
    case classify::chord::Quality::AugmentedSeventh: return mx::api::ChordKind::augmentedSeventh;
    case classify::chord::Quality::MajorSeventh: return mx::api::ChordKind::majorSeventh;
    case classify::chord::Quality::MinorSeventh: return mx::api::ChordKind::minorSeventh;
    case classify::chord::Quality::DiminishedSeventh: return mx::api::ChordKind::diminishedSeventh;
    case classify::chord::Quality::HalfDiminished: return mx::api::ChordKind::halfDiminished;
    case classify::chord::Quality::MajorMinor: return mx::api::ChordKind::majorMinor;
    case classify::chord::Quality::MajorSixth: return mx::api::ChordKind::majorSixth;
    case classify::chord::Quality::MinorSixth: return mx::api::ChordKind::minorSixth;
    case classify::chord::Quality::DominantNinth: return mx::api::ChordKind::dominantNinth;
    case classify::chord::Quality::MajorNinth: return mx::api::ChordKind::majorNinth;
    case classify::chord::Quality::MinorNinth: return mx::api::ChordKind::minorNinth;
    case classify::chord::Quality::DominantEleventh: return mx::api::ChordKind::dominant11Th;
    case classify::chord::Quality::MajorEleventh: return mx::api::ChordKind::major11Th;
    case classify::chord::Quality::MinorEleventh: return mx::api::ChordKind::minor11Th;
    case classify::chord::Quality::DominantThirteenth: return mx::api::ChordKind::dominant13Th;
    case classify::chord::Quality::MajorThirteenth: return mx::api::ChordKind::major13Th;
    case classify::chord::Quality::MinorThirteenth: return mx::api::ChordKind::minor13Th;
    case classify::chord::Quality::SuspendedSecond: return mx::api::ChordKind::suspendedSecond;
    case classify::chord::Quality::SuspendedFourth: return mx::api::ChordKind::suspendedFourth;
    case classify::chord::Quality::Pedal: return mx::api::ChordKind::pedal;
    case classify::chord::Quality::None: return mx::api::ChordKind::none;
    case classify::chord::Quality::Power: return mx::api::ChordKind::power;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(details::Bracket::BracketStyle, mx::api::BracketType)
    case details::Bracket::BracketStyle::None: return mx::api::BracketType::none;
    case details::Bracket::BracketStyle::ThickLine: return mx::api::BracketType::line;
    case details::Bracket::BracketStyle::BracketStraightHooks: return mx::api::BracketType::bracket;
    case details::Bracket::BracketStyle::PianoBrace: return mx::api::BracketType::brace;
    case details::Bracket::BracketStyle::Unknown4: return mx::api::BracketType::unspecified;
    case details::Bracket::BracketStyle::Unknown5: return mx::api::BracketType::unspecified;
    case details::Bracket::BracketStyle::BracketCurvedHooks: return mx::api::BracketType::bracket;
    case details::Bracket::BracketStyle::Unknown7: return mx::api::BracketType::unspecified;
    case details::Bracket::BracketStyle::DeskBracket: return mx::api::BracketType::square;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(music_theory::ClefType, mx::api::ClefSymbol)
    case music_theory::ClefType::Unknown: return mx::api::ClefSymbol::g;
    case music_theory::ClefType::G: return mx::api::ClefSymbol::g;
    case music_theory::ClefType::F: return mx::api::ClefSymbol::f;
    case music_theory::ClefType::C: return mx::api::ClefSymbol::c;
    case music_theory::ClefType::Percussion1: return mx::api::ClefSymbol::percussion;
    case music_theory::ClefType::Percussion2: return mx::api::ClefSymbol::percussion;
    case music_theory::ClefType::Tab: return mx::api::ClefSymbol::tab;
    case music_theory::ClefType::TabSerif: return mx::api::ClefSymbol::tab;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(CurveContourDirection, mx::api::CurveOrientation)
    case CurveContourDirection::Unspecified: return mx::api::CurveOrientation::unspecified;
    case CurveContourDirection::Up: return mx::api::CurveOrientation::overhand;
    case CurveContourDirection::Down: return mx::api::CurveOrientation::underhand;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(music_theory::DiatonicMode, mx::api::KeyMode)
    case music_theory::DiatonicMode::Ionian: return mx::api::KeyMode::ionian;
    case music_theory::DiatonicMode::Dorian: return mx::api::KeyMode::dorian;
    case music_theory::DiatonicMode::Phrygian: return mx::api::KeyMode::phrygian;
    case music_theory::DiatonicMode::Lydian: return mx::api::KeyMode::lydian;
    case music_theory::DiatonicMode::Mixolydian: return mx::api::KeyMode::mixolydian;
    case music_theory::DiatonicMode::Aeolian: return mx::api::KeyMode::aeolian;
    case music_theory::DiatonicMode::Locrian: return mx::api::KeyMode::locrian;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(others::Enclosure::Shape, mx::api::Enclosure)
    // NoEnclosure maps to an explicit `none`, not to `unspecified`. MusicXML's default when the
    // attribute is absent is per-element: none for <words>, but square for <rehearsal>. This table
    // feeds both, so omitting the attribute would box every unenclosed rehearsal mark.
    case others::Enclosure::Shape::NoEnclosure: return mx::api::Enclosure::none;
    case others::Enclosure::Shape::Rectangle: return mx::api::Enclosure::rectangle;
    case others::Enclosure::Shape::Ellipse: return mx::api::Enclosure::oval;
    case others::Enclosure::Shape::Triangle: return mx::api::Enclosure::triangle;
    case others::Enclosure::Shape::Diamond: return mx::api::Enclosure::diamond;
    case others::Enclosure::Shape::Pentagon: return mx::api::Enclosure::pentagon;
    case others::Enclosure::Shape::Hexagon: return mx::api::Enclosure::hexagon;
    case others::Enclosure::Shape::Heptagon: return mx::api::Enclosure::heptagon;
    case others::Enclosure::Shape::Octogon: return mx::api::Enclosure::octagon;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::Fermata::Shape, mx::api::MarkType)
    case classify::articulation::Fermata::Shape::Angled: return mx::api::MarkType::fermataAngled;
    case classify::articulation::Fermata::Shape::Curlew: return mx::api::MarkType::fermataCurlew;
    case classify::articulation::Fermata::Shape::DoubleAngled: return mx::api::MarkType::fermataDoubleAngled;
    case classify::articulation::Fermata::Shape::DoubleDot: return mx::api::MarkType::fermataDoubleDot;
    case classify::articulation::Fermata::Shape::DoubleSquare: return mx::api::MarkType::fermataDoubleSquare;
    case classify::articulation::Fermata::Shape::HalfCurve: return mx::api::MarkType::fermataHalfCurve;
    case classify::articulation::Fermata::Shape::Normal: return mx::api::MarkType::fermataNormal;
    case classify::articulation::Fermata::Shape::Square: return mx::api::MarkType::fermataSquare;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(smufl_mapping::MusicFontStyle, MusicXmlFontFamilyFallback)
    case smufl_mapping::MusicFontStyle::Engraved: return MusicXmlFontFamilyFallback::Engraved;
    case smufl_mapping::MusicFontStyle::Handwritten: return MusicXmlFontFamilyFallback::Handwritten;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(music_theory::NoteName, mx::api::Step)
    case music_theory::NoteName::A: return mx::api::Step::a;
    case music_theory::NoteName::B: return mx::api::Step::b;
    case music_theory::NoteName::C: return mx::api::Step::c;
    case music_theory::NoteName::D: return mx::api::Step::d;
    case music_theory::NoteName::E: return mx::api::Step::e;
    case music_theory::NoteName::F: return mx::api::Step::f;
    case music_theory::NoteName::G: return mx::api::Step::g;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::NoteSlide::Type, mx::api::MarkType)
    case classify::articulation::NoteSlide::Type::Scoop: return mx::api::MarkType::scoop;
    case classify::articulation::NoteSlide::Type::Plop: return mx::api::MarkType::plop;
    case classify::articulation::NoteSlide::Type::Falloff: return mx::api::MarkType::falloff;
    case classify::articulation::NoteSlide::Type::Doit: return mx::api::MarkType::doit;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(NoteType, mx::api::DurationName)
    case NoteType::Maxima: return mx::api::DurationName::maxima;
    case NoteType::Longa: return mx::api::DurationName::longa;
    case NoteType::Breve: return mx::api::DurationName::breve;
    case NoteType::Whole: return mx::api::DurationName::whole;
    case NoteType::Half: return mx::api::DurationName::half;
    case NoteType::Quarter: return mx::api::DurationName::quarter;
    case NoteType::Eighth: return mx::api::DurationName::eighth;
    case NoteType::Note16th: return mx::api::DurationName::dur16th;
    case NoteType::Note32nd: return mx::api::DurationName::dur32nd;
    case NoteType::Note64th: return mx::api::DurationName::dur64th;
    case NoteType::Note128th: return mx::api::DurationName::dur128th;
    case NoteType::Note256th: return mx::api::DurationName::dur256th;
    case NoteType::Note512th: return mx::api::DurationName::dur512th;
    case NoteType::Note1024th: return mx::api::DurationName::dur1024th;
    default: break; // causes a throw
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(SoloOrEnsemble, mx::api::SoloOrEnsemble)
    case SoloOrEnsemble::Unspecified: return mx::api::SoloOrEnsemble::unspecified;
    case SoloOrEnsemble::Solo: return mx::api::SoloOrEnsemble::solo;
    case SoloOrEnsemble::Ensemble: return mx::api::SoloOrEnsemble::ensemble;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::Ornament::Accidental, mx::api::Accidental)
    case classify::articulation::Ornament::Accidental::Unspecified: return mx::api::Accidental::none;
    case classify::articulation::Ornament::Accidental::Flat: return mx::api::Accidental::flat;
    case classify::articulation::Ornament::Accidental::Natural: return mx::api::Accidental::natural;
    case classify::articulation::Ornament::Accidental::Sharp: return mx::api::Accidental::sharp;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::Ornament::Type, mx::api::MarkType)
    case classify::articulation::Ornament::Type::InvertedMordent: return mx::api::MarkType::invertedMordent;
    case classify::articulation::Ornament::Type::InvertedTurn: return mx::api::MarkType::invertedTurn;
    case classify::articulation::Ornament::Type::Mordent: return mx::api::MarkType::mordent;
    case classify::articulation::Ornament::Type::Shake: return mx::api::MarkType::shake;
    case classify::articulation::Ornament::Type::Trill: return mx::api::MarkType::trillMark;
    case classify::articulation::Ornament::Type::Turn: return mx::api::MarkType::turn;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::notehead::Shape, mx::api::Notehead)
    case classify::notehead::Shape::Unclassified: break; // causes a throw; callers must not convert an unclassified shape
    case classify::notehead::Shape::BackSlashed: return mx::api::Notehead::backSlashed;
    case classify::notehead::Shape::Circled: return mx::api::Notehead::circled;
    case classify::notehead::Shape::CircleX: return mx::api::Notehead::circleX;
    case classify::notehead::Shape::Diamond: return mx::api::Notehead::diamond;
    case classify::notehead::Shape::LargeCircled: return mx::api::Notehead::circled;
    case classify::notehead::Shape::LargeSlash: return mx::api::Notehead::slash;
    case classify::notehead::Shape::Null: return mx::api::Notehead::none;
    case classify::notehead::Shape::Plus: return mx::api::Notehead::cross;
    case classify::notehead::Shape::Regular: return mx::api::Notehead::normal;
    case classify::notehead::Shape::Round: return mx::api::Notehead::other;
    case classify::notehead::Shape::Slashed: return mx::api::Notehead::slashed;
    case classify::notehead::Shape::SmallSlash: return mx::api::Notehead::slash;
    case classify::notehead::Shape::Square: return mx::api::Notehead::square;
    case classify::notehead::Shape::Triangle: return mx::api::Notehead::triangle;
    case classify::notehead::Shape::TriangleDown: return mx::api::Notehead::invertedTriangle;
    case classify::notehead::Shape::X: return mx::api::Notehead::x;
    case classify::notehead::Shape::Other: return mx::api::Notehead::other;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(PitchDisplayMode, PitchMode)
    case PitchDisplayMode::Preserve: return PitchMode::CurrentView;
    case PitchDisplayMode::Written: return PitchMode::Written;
    case PitchDisplayMode::Concert: return PitchMode::ConcertWithOctavePreference;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(options::RepeatOptions::WingStyle, mx::api::RepeatWinged)
    case options::RepeatOptions::WingStyle::None: return mx::api::RepeatWinged::none;
    case options::RepeatOptions::WingStyle::Curved: return mx::api::RepeatWinged::curved;
    case options::RepeatOptions::WingStyle::SingleLine: return mx::api::RepeatWinged::straight;
    case options::RepeatOptions::WingStyle::DoubleLine: return mx::api::RepeatWinged::doubleStraight;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(details::StaffGroup::DrawBarlineStyle, mx::api::GroupBarline)
    case details::StaffGroup::DrawBarlineStyle::OnlyOnStaves: return mx::api::GroupBarline::no;
    case details::StaffGroup::DrawBarlineStyle::ThroughStaves: return mx::api::GroupBarline::yes;
    case details::StaffGroup::DrawBarlineStyle::Mensurstriche: return mx::api::GroupBarline::mensurstrich;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::StringMute::Type, mx::api::StringMuteType)
    case classify::articulation::StringMute::Type::On: return mx::api::StringMuteType::on;
    case classify::articulation::StringMute::Type::Off: return mx::api::StringMuteType::off;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(classify::articulation::TechniqueMark::Type, mx::api::MarkType)
    case classify::articulation::TechniqueMark::Type::BrassBend: return mx::api::MarkType::brassBend;
    case classify::articulation::TechniqueMark::Type::BrassFlip: return mx::api::MarkType::flip;
    case classify::articulation::TechniqueMark::Type::BrassHalfMuted: return mx::api::MarkType::halfMuted;
    case classify::articulation::TechniqueMark::Type::BrassLift: return mx::api::MarkType::unspecified;
    case classify::articulation::TechniqueMark::Type::BrassOpen: return mx::api::MarkType::open;
    case classify::articulation::TechniqueMark::Type::BrassSmear: return mx::api::MarkType::smear;
    case classify::articulation::TechniqueMark::Type::BrassStopped: return mx::api::MarkType::stopped;
    case classify::articulation::TechniqueMark::Type::BuzzPizzicato: return mx::api::MarkType::unspecified;
    case classify::articulation::TechniqueMark::Type::Fingernails: return mx::api::MarkType::fingernails;
    case classify::articulation::TechniqueMark::Type::LeftHandPizzicato: return mx::api::MarkType::unspecified;
    case classify::articulation::TechniqueMark::Type::SnapPizzicato: return mx::api::MarkType::snapPizzicato;
    case classify::articulation::TechniqueMark::Type::ThumbPosition: return mx::api::MarkType::thumbPosition;
    case classify::articulation::TechniqueMark::Type::UpBow: return mx::api::MarkType::upBow;
    case classify::articulation::TechniqueMark::Type::DownBow: return mx::api::MarkType::downBow;
    case classify::articulation::TechniqueMark::Type::StringHarmonic: return mx::api::MarkType::harmonic;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(others::TextBlock::TextJustify, mx::api::HorizontalAlignment)
    case others::TextBlock::TextJustify::Left: return mx::api::HorizontalAlignment::left;
    case others::TextBlock::TextJustify::Center: return mx::api::HorizontalAlignment::center;
    case others::TextBlock::TextJustify::Right: return mx::api::HorizontalAlignment::right;
    case others::TextBlock::TextJustify::Full: return mx::api::HorizontalAlignment::unspecified;
    case others::TextBlock::TextJustify::ForcedFull: return mx::api::HorizontalAlignment::unspecified;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(options::TextOptions::VerticalAlignment, mx::api::VerticalAlignment)
    case options::TextOptions::VerticalAlignment::Top: return mx::api::VerticalAlignment::top;
    case options::TextOptions::VerticalAlignment::Center: return mx::api::VerticalAlignment::middle;
    case options::TextOptions::VerticalAlignment::Bottom: return mx::api::VerticalAlignment::bottom;
END_ENUM_CONVERSION

BEGIN_ENUM_CONVERSION(VerticalPlacement, mx::api::Placement)
    case VerticalPlacement::NotApplicable: return mx::api::Placement::unspecified;
    case VerticalPlacement::Float: return mx::api::Placement::unspecified;
    case VerticalPlacement::Above: return mx::api::Placement::above;
    case VerticalPlacement::Below: return mx::api::Placement::below;
END_ENUM_CONVERSION
// clang-format on

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
