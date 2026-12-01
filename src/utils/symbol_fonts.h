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
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "musx/musx.h"

namespace utils {

/// @brief Returns the Unicode character that a standard symbol font draws for @p codepoint.
///
/// A standard symbol font is one whose encoding a published vendor table defines, such as Symbol.
/// Nothing is returned when @p font is not a symbol font, is SMuFL, is not a standard symbol font,
/// or when its table assigns @p codepoint no standard Unicode character.
std::optional<char32_t> standardSymbolFontCharacter(const musx::dom::FontInfo& font, char32_t codepoint);

/// @brief True when @p font is a symbol font whose encoding a published vendor table defines.
///
/// Text in such a font is exported as the Unicode text it draws (see #standardSymbolFontText), so it
/// does not need the font itself.
bool isStandardSymbolFont(const musx::dom::FontInfo& font);

/// @brief Returns @p text, set in @p font, as Unicode text when @p font is a standard symbol font.
///
/// Nothing is returned when @p font is not a standard symbol font. A character the font's table
/// assigns no standard Unicode character keeps its code, and #isUnmappedSymbolCharacter reports it.
/// Control characters such as line breaks pass through unchanged.
std::optional<std::string> standardSymbolFontText(const musx::dom::FontInfo& font, std::string_view text);

/// @brief Returns @p syllable's text with each chunk in a standard symbol font converted. (See #standardSymbolFontText.)
std::string standardSymbolFontSyllableText(const musx::dom::LyricsSyllableInfo& syllable);

/// @brief True when @p codepoint in @p font is a glyph code that no Unicode character stands for.
///
/// This is text in a symbol font that is neither SMuFL nor a legacy music font that smufl-mapping
/// describes, and that no standard symbol-font table resolves, so it displays as intended only where
/// the source font is installed. Spaces and control characters are never reported.
bool isUnmappedSymbolCharacter(const musx::dom::FontInfo& font, char32_t codepoint);

/// @brief True when any character of @p text is unmapped. (See #isUnmappedSymbolCharacter.)
bool hasUnmappedSymbolCharacters(const musx::dom::FontInfo& font, std::string_view text);

} // namespace utils
