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
#include <string_view>

#include "gap_report_json.h"

namespace denigma {
namespace gap_report {

namespace {

std::string_view gapClefTypeName(music_theory::ClefType type)
{
    switch (type) {
    case music_theory::ClefType::G: return "g";
    case music_theory::ClefType::C: return "c";
    case music_theory::ClefType::F: return "f";
    case music_theory::ClefType::Percussion1: return "percussion-1";
    case music_theory::ClefType::Percussion2: return "percussion-2";
    case music_theory::ClefType::Tab: return "tab";
    case music_theory::ClefType::TabSerif: return "tab-serif";
    case music_theory::ClefType::Unknown: break;
    }
    return "unknown";
}

} // namespace

json clefJson(const classify::ClefClassification& clef)
{
    json result{{"type", gapClefTypeName(clef.type)}};
    if (clef.octave != 0) {
        result["octave"] = clef.octave;
        if (!clef.showOctave) {
            result["showOctave"] = false;
        }
    }
    if (clef.glyphName) {
        result["glyph"] = *clef.glyphName;
    }
    return result;
}

} // namespace gap_report
} // namespace denigma
