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
#include "gap_report_json.h"

namespace denigma {
namespace gap_report {

using namespace musx::dom;

json pageFormatJson(const others::Page& page)
{
    const auto format = page.calcDrawnFormat();
    return {
        {"unit", "evpu"},
        {"width", format.width},
        {"height", format.height},
        {"margins", {{"top", format.marginTop}, {"left", format.marginLeft}, {"bottom", format.marginBottom}, {"right", format.marginRight}}},
        {"scaling", page.calcPageScaling().toDouble()},
    };
}

json systemFormatJson(const others::StaffSystem& system)
{
    json result = {{"unit", "evpu"}};
    if (const auto margins = system.calcDrawnHorizontalMargins()) {
        result["margins"] = {{"left", margins->left}, {"right", margins->right}};
    }
    const auto scaling = system.calcEffectiveScaling();
    result["scaling"] = scaling.toDouble();
    // Multiplying before dividing rounds the result only once.
    result["staffSpace"] = EVPU_PER_SPACE * scaling.numerator() / scaling.denominator();
    return result;
}

} // namespace gap_report
} // namespace denigma
