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
#include "mnx.h"

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

mnxdom::NoteValue::Required mnxNoteValueFromEdu(Edu duration)
{
    auto [base, dots] = calcDurationInfoFromEdu(duration);
    return mnxdom::NoteValue::make(enumConvert<mnxdom::NoteValueBase>(base), dots);
}

std::optional<mnxdom::NoteValue::Required> mnxExactNoteValueFromEdu(Edu duration)
{
    if (duration < Edu(NoteType::Note4096th) || duration > Edu(NoteType::Maxima)) {
        return std::nullopt;
    }
    // calcDurationInfoFromEdu answers with the closest base and dot count for any duration in
    // range rather than refusing, so its answer is spelled back out and compared against the
    // duration before it can be trusted to be a note value.
    const auto [base, dots] = calcDurationInfoFromEdu(duration);
    Edu spelledOut = Edu(base);
    Edu dotValue = Edu(base);
    for (unsigned dot = 0; dot < dots; dot++) {
        dotValue /= 2;
        spelledOut += dotValue;
    }
    if (spelledOut != duration) {
        return std::nullopt;
    }
    return mnxdom::NoteValue::make(enumConvert<mnxdom::NoteValueBase>(base), dots);
}

mnxdom::global::Tempo::Required mnxTempoFromPlayback(int beatsPerMinute, Edu beatUnitEdu)
{
    if (const auto beatUnit = mnxExactNoteValueFromEdu(beatUnitEdu)) {
        return mnxdom::global::Tempo::make(beatsPerMinute, beatUnit.value());
    }
    // A beat unit MNX cannot spell is restated as a count of quarter notes, which loses nothing.
    // See design-decisions.md.
    constexpr double eduPerQuarterNote = double(Edu(NoteType::Quarter));
    const double quarterNotesPerMinute = double(beatsPerMinute) * double(beatUnitEdu) / eduPerQuarterNote;
    return mnxdom::global::Tempo::make(quarterNotesPerMinute, mnxNoteValueFromEdu(Edu(NoteType::Quarter)));
}

mnxdom::global::Tempo::Required mnxTempoFromMetronomeMark(const classify::expression::MetronomeMark& metronomeMark)
{
    return mnxdom::global::Tempo::make(metronomeMark.displayedBeatsPerMinute,
        mnxdom::NoteValue::make(enumConvert<mnxdom::NoteValueBase>(metronomeMark.noteType), static_cast<unsigned>(metronomeMark.augmentationDots)));
}

mnxdom::NoteValueQuantity::Required mnxNoteValueQuantityFromFraction(const MnxMusxMappingPtr& context, musx::util::Fraction duration)
{
    if (duration <= 0 || (duration.denominator() & (duration.denominator() - 1)) != 0) {
        auto newValue = musx::util::Fraction(duration.calcEduDuration(), Edu(musx::dom::NoteType::Whole));
        context->logMessage(LogMsg() << "Value " << duration
                                     << " cannot be exactly converted to a note value quantity. Using closest approximation. (" << newValue << ")",
            MessageSeverity::Warning);
        duration = newValue;
    }

    return mnxdom::NoteValueQuantity::make(
        static_cast<unsigned>(duration.numerator()), mnxNoteValueFromEdu(musx::util::Fraction(1, duration.denominator()).calcEduDuration()));
}

musx::util::Fraction fractionFromMnxFraction(const mnxdom::FractionValue& mnxFraction)
{
    return musx::util::Fraction(mnxFraction.numerator(), mnxFraction.denominator());
}

mnxdom::FractionValue mnxFractionFromFraction(const musx::util::Fraction& fraction)
{
    return mnxdom::FractionValue(fraction.numerator(), fraction.denominator());
}

mnxdom::FractionValue mnxFractionFromEdu(Edu eduValue)
{
    return mnxFractionFromFraction(musx::util::Fraction::fromEdu(eduValue));
}

mnxdom::FractionValue mnxFractionFromSmartShapeEndPoint(const MusxInstance<smartshape::EndPoint>& endPoint)
{
    // findExact true needed for ottavas. revisit as we add other items.
    if (auto entryInfo = endPoint->calcAssociatedEntry(/*findExact*/ true)) {
        return mnxFractionFromFraction(entryInfo.calcGlobalElapsedDuration());
    }
    return mnxFractionFromFraction(endPoint->calcGlobalPosition());
}

mnxdom::FractionValue mnxFractionFromStaffPosition(
    const MusxInstance<others::Measure>& measure, StaffCmper staffId, const musx::util::Fraction& staffPosition)
{
    ASSERT_IF (!measure) {
        throw std::logic_error("A position in staff " + std::to_string(staffId) + "'s time needs its measure to convert to MNX.");
    }
    return mnxFractionFromFraction(staffPosition * measure->calcTimeStretch(staffId));
}

musx::util::Fraction calcExpressionMeasurePosition(const MusxInstance<others::MeasureExprAssign>& assignment)
{
    const auto measure = assignment->getDocument()->getOthers()->get<others::Measure>(assignment->getRequestedPartId(), assignment->getCmper());
    ASSERT_IF (!measure) {
        throw std::logic_error("Expression assignment in measure " + std::to_string(assignment->getCmper()) + " has no measure.");
    }
    return musx::util::Fraction::fromEdu(assignment->eduPosition) * measure->calcTimeStretch(assignment->calcAssignedStaffId(false));
}

int mnxStaffPosition(const MusxInstance<others::Staff>& staff, int musxStaffPosition)
{
    return musxStaffPosition - staff->calcMiddleStaffPosition();
}

mnxdom::LyricLineType mnxLineTypeFromLyric(const MusxInstance<LyricsSyllableInfo>& syl)
{
    if (syl->hasHyphenBefore && syl->hasHyphenAfter) {
        return mnxdom::LyricLineType::Middle;
    } else if (syl->hasHyphenBefore && !syl->hasHyphenAfter) {
        return mnxdom::LyricLineType::End;
    } else if (!syl->hasHyphenBefore && syl->hasHyphenAfter) {
        return mnxdom::LyricLineType::Start;
    }
    return mnxdom::LyricLineType::Whole;
}

mnxdom::MultiStaffPlacement mnxMultiStaffPlacementFromVerticalPlacement(const std::optional<int>& mnxStaffNumber, VerticalPlacement placement)
{
    auto result = enumConvert<mnxdom::MultiStaffPlacement>(placement);
    if (mnxStaffNumber.has_value()) {
        if (mnxStaffNumber == 1) {
            if (placement == VerticalPlacement::Below) {
                result = mnxdom::MultiStaffPlacement::Between;
            }
        } else {
            if (placement == VerticalPlacement::Above) {
                result = mnxdom::MultiStaffPlacement::Between;
            }
        }
    }
    return result;
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
