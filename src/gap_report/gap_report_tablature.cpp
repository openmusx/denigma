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

json tablatureJson(const classify::staff_state::Tablature& tablature)
{
    json result = json::object();
    if (const auto& fretInstrument = tablature.fretInstrument) {
        auto strings = json::array();
        for (const auto& stringInfo : fretInstrument->strings) {
            strings.push_back({{"midiPitch", stringInfo ? stringInfo->pitch : 0}});
        }
        json instrument{
            {"name", fretInstrument->name},
            {"frets", fretInstrument->numFrets},
            {"strings", std::move(strings)},
        };
        // Chromatic frets are what a reader assumes; other spacing is stated fret by fret.
        if (!fretInstrument->hasChromaticFrets()) {
            auto offsets = json::array();
            for (int fret = 1; fret <= fretInstrument->numFrets; ++fret) {
                offsets.push_back(fretInstrument->calcPitchOffsetForFret(fret));
            }
            instrument["fretPitchOffsets"] = std::move(offsets);
        }
        result["fretInstrument"] = std::move(instrument);
    }
    if (tablature.capoPosition != 0) {
        result["capo"] = tablature.capoPosition;
    }
    if (tablature.useLetters) {
        result["letters"] = true;
    }
    return result;
}

} // namespace gap_report
} // namespace denigma
