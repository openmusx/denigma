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

#include <map>

#include "denigma/classify/expressions.h"
#include "musx/musx.h"

namespace denigma {
namespace classify {

/// @struct MultimeasureRestSpan
/// @brief The measures that one multimeasure rest takes in, in the score or one linked part.
struct MultimeasureRestSpan
{
    /// The first measure of the rest.
    musx::dom::MeasCmper startMeasure{};
    /// The number of measures in the rest, at least 1.
    int length{};
    /// The stored rest, or null for a one-bar rest that an expression stands in for.
    musx::dom::MusxInstance<musx::dom::others::MultimeasureRest> record;
    /// Whether an expression shows the number of measures in the rest.
    bool hasNumberExpression{};

    /// @brief Returns true if the rest is drawn with rest symbols instead of an H-bar.
    ///
    /// A one-bar rest without a stored rest always is, because its measure shows an ordinary whole rest.
    [[nodiscard]] bool calcUsesSymbols() const { return !record || record->calcUsesSymbols(); }

    /// @brief Returns true if the rest shows its number, from Finale's own numbering or an expression.
    [[nodiscard]] bool calcIsNumberVisible() const { return hasNumberExpression || (record && record->calcIsNumberVisible()); }
};

/// @brief Returns true if an expression stands in for a one-bar multimeasure rest.
///
/// It does when it visibly shows the multimeasure rest number 1 and a multimeasure rest could take in its measure on every
/// staff of the system. A staff rules that out when:
/// - it has slashes on beats or a repeat sign anywhere in the measure, or
/// - it has entries there, entered rests included, and is not hidden or in blank notation with rests for the whole measure.
///
/// Without a calculated page layout, the staves are those of Scroll View. Whether a stored rest takes in the measure is
/// not considered; see #MultimeasureRestCollector.
/// @param assignment The assignment, as read for the score or linked part in question.
/// @param classification The classification of the assignment's expression.
bool isExpressionOneBarRest(
    const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment, const ExpressionClassification& classification);

/// @class MultimeasureRestCollector
/// @brief Collects the multimeasure rests that the score or one linked part shows.
///
/// It starts with the stored rests, except any that starts inside another, because Finale does not draw it. An exporter
/// offers it the expressions it scans, and reads #rests once it has scanned them all.
class MultimeasureRestCollector
{
public:
    /// @param document The source document.
    /// @param partId The linked part, or the score.
    MultimeasureRestCollector(const musx::dom::DocumentPtr& document, musx::dom::Cmper partId);

    /// @brief Takes in an expression if it numbers a multimeasure rest.
    ///
    /// It does when it is visible at the start of a collected rest and shows its number of measures, or when it stands in
    /// for a one-bar rest (#isExpressionOneBarRest), which is then collected. Offering an expression again has no effect.
    /// @param assignment The assignment, as read for the collector's score or linked part.
    /// @param classification The classification of the assignment's expression.
    /// @return True if the expression numbers a rest, and so is not text of its own.
    bool addExpression(
        const musx::dom::MusxInstance<musx::dom::others::MeasureExprAssign>& assignment, const ExpressionClassification& classification);

    /// @brief Returns true if a rest that starts in an earlier measure takes in @p measureId.
    ///
    /// The answer does not depend on which expressions have been offered.
    [[nodiscard]] bool isInsideRest(musx::dom::MeasCmper measureId) const;

    /// @brief The rests collected so far, by first measure. No two take in the same measure.
    [[nodiscard]] const std::map<musx::dom::MeasCmper, MultimeasureRestSpan>& rests() const noexcept { return m_rests; }

private:
    std::map<musx::dom::MeasCmper, MultimeasureRestSpan> m_rests;
};

} // namespace classify
} // namespace denigma
