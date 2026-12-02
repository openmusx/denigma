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
#include "symbol_fonts.h"

#include <array>
#include <string>
#include <unordered_map>

#include "smufl_mapping.h"
#include "utils/utf8_iterator.h"

namespace utils {

namespace {

// The tables below are derived from Adobe's "Symbol Encoding to Unicode" and "Zapf Dingbats
// Encoding to Unicode" mapping files (table version 1.0, 2011-07-12), published by the Unicode
// Consortium at https://unicode.org/Public/MAPPINGS/VENDORS/ADOBE/, under this notice:
//
//   Copyright (c) 1991-2011 Unicode, Inc. All Rights reserved.
//
//   This file is provided as-is by Unicode, Inc. (The Unicode Consortium). No
//   claims are made as to fitness for any particular purpose. No warranties of
//   any kind are expressed or implied. The recipient agrees to determine
//   applicability of information provided. If this file has been provided on
//   magnetic media by Unicode, Inc., the sole remedy for any claim will be
//   exchange of defective media within 90 days of receipt.
//
//   Unicode, Inc. hereby grants the right to freely use the information
//   supplied in this file in the creation of products supporting the
//   Unicode Standard, and to make copies of this file in any form for
//   internal or external distribution as long as this notice remains
//   attached.
//
// Each table is indexed by character code minus 0x20; zero marks a code with no standard Unicode
// character. Adobe assigns some codes Corporate Use code points, which name no character a reader
// can display, so those codes are zero here. Where Adobe gives a code two Unicode values, the one
// kept is the letter or the character that the other decomposes to: U+0394 for Delta, U+03A9 for
// Omega, U+03BC for mu, U+2044 for fraction, and U+0020 for space.

constexpr char32_t kSymbolFontFirstCode = 0x20;
constexpr char32_t kSymbolFontLastCode = 0xFF;
using SymbolFontTable = std::array<char16_t, kSymbolFontLastCode - kSymbolFontFirstCode + 1>;

constexpr SymbolFontTable kSymbolFontAdobeSymbol = {
    0x0020, 0x0021, 0x2200, 0x0023, 0x2203, 0x0025, 0x0026, 0x220B, // 0x20
    0x0028, 0x0029, 0x2217, 0x002B, 0x002C, 0x2212, 0x002E, 0x002F, // 0x28
    0x0030, 0x0031, 0x0032, 0x0033, 0x0034, 0x0035, 0x0036, 0x0037, // 0x30
    0x0038, 0x0039, 0x003A, 0x003B, 0x003C, 0x003D, 0x003E, 0x003F, // 0x38
    0x2245, 0x0391, 0x0392, 0x03A7, 0x0394, 0x0395, 0x03A6, 0x0393, // 0x40
    0x0397, 0x0399, 0x03D1, 0x039A, 0x039B, 0x039C, 0x039D, 0x039F, // 0x48
    0x03A0, 0x0398, 0x03A1, 0x03A3, 0x03A4, 0x03A5, 0x03C2, 0x03A9, // 0x50
    0x039E, 0x03A8, 0x0396, 0x005B, 0x2234, 0x005D, 0x22A5, 0x005F, // 0x58
    0x0000, 0x03B1, 0x03B2, 0x03C7, 0x03B4, 0x03B5, 0x03C6, 0x03B3, // 0x60
    0x03B7, 0x03B9, 0x03D5, 0x03BA, 0x03BB, 0x03BC, 0x03BD, 0x03BF, // 0x68
    0x03C0, 0x03B8, 0x03C1, 0x03C3, 0x03C4, 0x03C5, 0x03D6, 0x03C9, // 0x70
    0x03BE, 0x03C8, 0x03B6, 0x007B, 0x007C, 0x007D, 0x223C, 0x0000, // 0x78
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0x80
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0x88
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0x90
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0x98
    0x20AC, 0x03D2, 0x2032, 0x2264, 0x2044, 0x221E, 0x0192, 0x2663, // 0xA0
    0x2666, 0x2665, 0x2660, 0x2194, 0x2190, 0x2191, 0x2192, 0x2193, // 0xA8
    0x00B0, 0x00B1, 0x2033, 0x2265, 0x00D7, 0x221D, 0x2202, 0x2022, // 0xB0
    0x00F7, 0x2260, 0x2261, 0x2248, 0x2026, 0x0000, 0x0000, 0x21B5, // 0xB8
    0x2135, 0x2111, 0x211C, 0x2118, 0x2297, 0x2295, 0x2205, 0x2229, // 0xC0
    0x222A, 0x2283, 0x2287, 0x2284, 0x2282, 0x2286, 0x2208, 0x2209, // 0xC8
    0x2220, 0x2207, 0x0000, 0x0000, 0x0000, 0x220F, 0x221A, 0x22C5, // 0xD0
    0x00AC, 0x2227, 0x2228, 0x21D4, 0x21D0, 0x21D1, 0x21D2, 0x21D3, // 0xD8
    0x25CA, 0x2329, 0x0000, 0x0000, 0x0000, 0x2211, 0x0000, 0x0000, // 0xE0
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0xE8
    0x0000, 0x232A, 0x222B, 0x2320, 0x0000, 0x2321, 0x0000, 0x0000, // 0xF0
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0xF8
};

constexpr SymbolFontTable kSymbolFontAdobeZapfDingbats = {
    0x0020, 0x2701, 0x2702, 0x2703, 0x2704, 0x260E, 0x2706, 0x2707, // 0x20
    0x2708, 0x2709, 0x261B, 0x261E, 0x270C, 0x270D, 0x270E, 0x270F, // 0x28
    0x2710, 0x2711, 0x2712, 0x2713, 0x2714, 0x2715, 0x2716, 0x2717, // 0x30
    0x2718, 0x2719, 0x271A, 0x271B, 0x271C, 0x271D, 0x271E, 0x271F, // 0x38
    0x2720, 0x2721, 0x2722, 0x2723, 0x2724, 0x2725, 0x2726, 0x2727, // 0x40
    0x2605, 0x2729, 0x272A, 0x272B, 0x272C, 0x272D, 0x272E, 0x272F, // 0x48
    0x2730, 0x2731, 0x2732, 0x2733, 0x2734, 0x2735, 0x2736, 0x2737, // 0x50
    0x2738, 0x2739, 0x273A, 0x273B, 0x273C, 0x273D, 0x273E, 0x273F, // 0x58
    0x2740, 0x2741, 0x2742, 0x2743, 0x2744, 0x2745, 0x2746, 0x2747, // 0x60
    0x2748, 0x2749, 0x274A, 0x274B, 0x25CF, 0x274D, 0x25A0, 0x274F, // 0x68
    0x2750, 0x2751, 0x2752, 0x25B2, 0x25BC, 0x25C6, 0x2756, 0x25D7, // 0x70
    0x2758, 0x2759, 0x275A, 0x275B, 0x275C, 0x275D, 0x275E, 0x0000, // 0x78
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0x80
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0x88
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0x90
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, // 0x98
    0x0000, 0x2761, 0x2762, 0x2763, 0x2764, 0x2765, 0x2766, 0x2767, // 0xA0
    0x2663, 0x2666, 0x2665, 0x2660, 0x2460, 0x2461, 0x2462, 0x2463, // 0xA8
    0x2464, 0x2465, 0x2466, 0x2467, 0x2468, 0x2469, 0x2776, 0x2777, // 0xB0
    0x2778, 0x2779, 0x277A, 0x277B, 0x277C, 0x277D, 0x277E, 0x277F, // 0xB8
    0x2780, 0x2781, 0x2782, 0x2783, 0x2784, 0x2785, 0x2786, 0x2787, // 0xC0
    0x2788, 0x2789, 0x278A, 0x278B, 0x278C, 0x278D, 0x278E, 0x278F, // 0xC8
    0x2790, 0x2791, 0x2792, 0x2793, 0x2794, 0x2192, 0x2194, 0x2195, // 0xD0
    0x2798, 0x2799, 0x279A, 0x279B, 0x279C, 0x279D, 0x279E, 0x279F, // 0xD8
    0x27A0, 0x27A1, 0x27A2, 0x27A3, 0x27A4, 0x27A5, 0x27A6, 0x27A7, // 0xE0
    0x27A8, 0x27A9, 0x27AA, 0x27AB, 0x27AC, 0x27AD, 0x27AE, 0x27AF, // 0xE8
    0x0000, 0x27B1, 0x27B2, 0x27B3, 0x27B4, 0x27B5, 0x27B6, 0x27B7, // 0xF0
    0x27B8, 0x27B9, 0x27BA, 0x27BB, 0x27BC, 0x27BD, 0x27BE, 0x0000, // 0xF8
};

const SymbolFontTable* symbolFontTableFor(const musx::dom::FontInfo& font)
{
    static const std::unordered_map<std::string, const SymbolFontTable*> tables = {
        {"symbol", &kSymbolFontAdobeSymbol},
        {"zapfdingbats", &kSymbolFontAdobeZapfDingbats},
        {"itczapfdingbats", &kSymbolFontAdobeZapfDingbats},
    };
    if (!font.calcIsSymbolFont() || font.calcIsSMuFL()) {
        return nullptr;
    }
    const auto found = tables.find(musx::dom::normalizeFontName(font.getName()));
    return found != tables.end() ? found->second : nullptr;
}

std::optional<char32_t> symbolFontTableLookup(const SymbolFontTable& table, char32_t drawn)
{
    if (drawn < kSymbolFontFirstCode || drawn > kSymbolFontLastCode) {
        return std::nullopt;
    }
    if (const char32_t result = table[drawn - kSymbolFontFirstCode]) {
        return result;
    }
    return std::nullopt;
}

bool isSymbolFontPassThrough(char32_t codepoint)
{
    return codepoint < kSymbolFontFirstCode || codepoint == U' ';
}

/// The font facts every per-character test needs, resolved once per text.
///
/// A legacy music font that smufl-mapping describes is fully accounted for: its table names its music
/// glyphs, and the characters it does not name are the ordinary text such a font also draws, as in
/// Finale's text companions to its music fonts. Only a symbol font that nothing describes, or a code a
/// standard table leaves without a character, is reported as unmapped.
struct SymbolFontFacts
{
    bool mayBeUnmapped{};
    const SymbolFontTable* table{};

    explicit SymbolFontFacts(const musx::dom::FontInfo& font)
    {
        if (!font.calcIsSymbolFont() || font.calcIsSMuFL()) {
            return;
        }
        table = symbolFontTableFor(font);
        mayBeUnmapped = table || !smufl_mapping::getLegacyFontInfo(font.getName());
    }

    bool isUnmapped(const musx::dom::FontInfo& font, char32_t codepoint) const
    {
        if (!mayBeUnmapped || isSymbolFontPassThrough(codepoint)) {
            return false;
        }
        const char32_t drawn = font.calcDrawnCharacter(codepoint);
        if (isSymbolFontPassThrough(drawn)) {
            return false;
        }
        return !table || !symbolFontTableLookup(*table, drawn);
    }
};

} // namespace

bool isStandardSymbolFont(const musx::dom::FontInfo& font)
{
    return symbolFontTableFor(font) != nullptr;
}

std::optional<char32_t> standardSymbolFontCharacter(const musx::dom::FontInfo& font, char32_t codepoint)
{
    if (const auto* table = symbolFontTableFor(font)) {
        return symbolFontTableLookup(*table, font.calcDrawnCharacter(codepoint));
    }
    return std::nullopt;
}

std::optional<std::string> standardSymbolFontText(const musx::dom::FontInfo& font, std::string_view text)
{
    const auto* table = symbolFontTableFor(font);
    if (!table) {
        return std::nullopt;
    }
    std::string result;
    result.reserve(text.size() * 2);
    for (Utf8Iterator iter(text); !iter.atEnd(); iter.next()) {
        const char32_t drawn = font.calcDrawnCharacter(iter->codepoint);
        if (drawn < kSymbolFontFirstCode) {
            result.append(text.substr(iter.offset(), iter->byteCount));
            continue;
        }
        result += musx::util::EnigmaString::toU8(symbolFontTableLookup(*table, drawn).value_or(drawn));
    }
    return result;
}

std::string standardSymbolFontSyllableText(const musx::dom::LyricsSyllableInfo& syllable)
{
    bool converted = false;
    std::string result;
    syllable.iterateStyles([&](const std::string& chunk, const musx::util::EnigmaStyles& styles) -> bool {
        auto text = styles.font ? standardSymbolFontText(*styles.font, chunk) : std::nullopt;
        converted = converted || text.has_value();
        result += text ? *text : chunk;
        return true;
    });
    // The style chunks are consulted only when one of them converts, so a syllable in ordinary fonts
    // is its own text whatever the chunks cover.
    return converted ? result : syllable.syllable;
}

bool isUnmappedSymbolCharacter(const musx::dom::FontInfo& font, char32_t codepoint)
{
    return SymbolFontFacts(font).isUnmapped(font, codepoint);
}

bool hasUnmappedSymbolCharacters(const musx::dom::FontInfo& font, std::string_view text)
{
    const SymbolFontFacts facts(font);
    if (!facts.mayBeUnmapped) {
        return false;
    }
    for (Utf8Iterator iter(text); !iter.atEnd(); iter.next()) {
        if (facts.isUnmapped(font, iter->codepoint)) {
            return true;
        }
    }
    return false;
}

} // namespace utils
