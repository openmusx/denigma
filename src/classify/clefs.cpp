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
#include "denigma/classify/clefs.h"

#include <string_view>
#include <tuple>
#include <unordered_map>

#include "classify.h"
#include "core/denigma.h"
#include "smufl_mapping.h"

namespace denigma::classify {

namespace {

/// What a letter-clef glyph draws, apart from which clef it is.
struct LetterClefGlyph
{
    int octave{};           ///< The octave the glyph displays, such as -1 for an 8 below. Zero when it displays none.
    bool isOrdinary{};      ///< True when the glyph is the ordinary form of its clef for #octave, not a stylistic variant.
};

using LetterClefGlyphTable = std::unordered_map<std::string_view, LetterClefGlyph>;

// The standard SMuFL glyphs of each letter clef. Finale's optional glyphs are listed only where they display an
// octave, because the octave is shown only for a glyph known to show it: gClef8Below, gClef8Above and gClef15Below.
static const LetterClefGlyphTable& gClefGlyphs()
{
    static const LetterClefGlyphTable table = {
        {"gClef", {0, true}},
        {"gClef8vb", {-1, true}},
        {"gClef8va", {1, true}},
        {"gClef15mb", {-2, true}},
        {"gClef15ma", {2, true}},
        {"gClef8vbOld", {-1, false}},
        {"gClef8vbCClef", {-1, false}},
        {"gClef8vbParens", {-1, false}},
        {"gClefLigatedNumberBelow", {0, false}},
        {"gClefLigatedNumberAbove", {0, false}},
        {"gClefArrowUp", {0, false}},
        {"gClefArrowDown", {0, false}},
        {"gClefReversed", {0, false}},
        {"gClefTurned", {0, false}},
        {"gClefChange", {0, false}},
        {"gClef8Below", {-1, false}},
        {"gClef8Above", {1, false}},
        {"gClef15Below", {-2, false}},
    };
    return table;
}

static const LetterClefGlyphTable& cClefGlyphs()
{
    static const LetterClefGlyphTable table = {
        {"cClef", {0, true}},
        {"cClef8vb", {-1, true}},
        {"cClefArrowUp", {0, false}},
        {"cClefArrowDown", {0, false}},
        {"cClefSquare", {0, false}},
        {"cClefCombining", {0, false}},
        {"cClefReversed", {0, false}},
        {"cClefChange", {0, false}},
    };
    return table;
}

static const LetterClefGlyphTable& fClefGlyphs()
{
    static const LetterClefGlyphTable table = {
        {"fClef", {0, true}},
        {"fClef8vb", {-1, true}},
        {"fClef8va", {1, true}},
        {"fClef15mb", {-2, true}},
        {"fClef15ma", {2, true}},
        {"fClefArrowUp", {0, false}},
        {"fClefArrowDown", {0, false}},
        {"fClefReversed", {0, false}},
        {"fClefTurned", {0, false}},
        {"fClefChange", {0, false}},
    };
    return table;
}

/// Returns what @p glyphName draws when it is one of the known glyphs of a @p type clef, or nullopt for any other glyph,
/// which is a custom glyph as far as @p type is concerned.
static std::optional<LetterClefGlyph> findLetterClefGlyph(music_theory::ClefType type, const std::optional<std::string>& glyphName)
{
    if (!glyphName) {
        return std::nullopt;
    }
    const LetterClefGlyphTable* table = nullptr;
    switch (type) {
    case music_theory::ClefType::G: table = &gClefGlyphs(); break;
    case music_theory::ClefType::C: table = &cClefGlyphs(); break;
    case music_theory::ClefType::F: table = &fClefGlyphs(); break;
    default: return std::nullopt;
    }
    if (const auto it = table->find(*glyphName); it != table->end()) {
        return it->second;
    }
    return std::nullopt;
}

} // namespace

ClefClassification classifyClef(
    const musx::dom::MusxInstance<musx::dom::options::ClefOptions::ClefDef>& clefDef, const musx::dom::MusxInstance<musx::dom::others::Staff>& staff)
{
    ASSERT_IF (!clefDef) {
        return {};
    }

    const bool isBlank = clefDef->isBlank();
    std::optional<std::string> glyphName;
    if (!isBlank) {
        auto clefFont = clefDef->calcFont();
        if (clefFont) {
            if (const auto* name = smufl_mapping::getGlyphNameForFont(clefFont->getName(), clefFont->calcDrawnCharacter(clefDef->clefChar),
                    clefFont->calcIsSMuFL(), smufl_mapping::SmuflGlyphSource::Finale)) {
                glyphName = std::string(*name);
            }
        }
    }

    ClefClassification result;
    std::tie(result.type, result.octave) = clefDef->calcInfo(staff);
    result.isBlank = isBlank;
    // Only a glyph known for the clef's own type says anything about it. The octave is shown only when that glyph
    // displays the clef's own octave. Finale's optional glyphs count, though only a standard glyph is reported.
    const auto knownGlyph = findLetterClefGlyph(result.type, glyphName);
    result.showOctave = result.octave != 0 && knownGlyph && knownGlyph->octave == result.octave;
    result.glyphIsOrdinary = knownGlyph && knownGlyph->isOrdinary && knownGlyph->octave == (result.showOctave ? result.octave : 0);
    result.glyphName = detail::reportedGlyphName(std::move(glyphName));
    return result;
}

} // namespace denigma::classify
