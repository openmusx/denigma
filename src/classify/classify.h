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

#include "denigma/classify/articulations.h"
#include "denigma/classify/dynamics.h"
#include "denigma/classify/expressions.h"
#include "musx/musx.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace denigma::classify {

using ExpressionCategoryType = musx::dom::others::MarkingCategory::CategoryType;

inline ExpressionCategoryType categoryTypeFromId(musx::dom::Cmper categoryId)
{
    switch (static_cast<ExpressionCategoryType>(categoryId)) {
    case ExpressionCategoryType::Invalid:
    case ExpressionCategoryType::Dynamics:
    case ExpressionCategoryType::TempoMarks:
    case ExpressionCategoryType::TempoAlterations:
    case ExpressionCategoryType::ExpressiveText:
    case ExpressionCategoryType::TechniqueText:
    case ExpressionCategoryType::RehearsalMarks:
    case ExpressionCategoryType::Misc: return static_cast<ExpressionCategoryType>(categoryId);
    }
    return ExpressionCategoryType::Misc;
}

namespace detail {

struct DynamicSpan
{
    std::span<const char> sourceText;
    dynamics::Mark mark;
};

/// Finds the dynamics within a text run, under the same evidence rules as classifyDynamicRun.
std::vector<DynamicSpan> findDynamicSpans(const musx::util::EnigmaTextChunk& chunk, const dynamics::RunContext& context = {});

/// Returns the SMuFL glyph name for a codepoint in the given font, when resolvable.
/// SMuFL fonts resolve through the SMuFL glyph tables; legacy fonts resolve through
/// their font-specific mappings.
std::optional<std::string> glyphNameForFont(const std::shared_ptr<musx::dom::FontInfo>& font, char32_t codepoint);

/// Returns @p glyphName when it is a standard SMuFL glyph, and nullopt for a font's optional glyph, which a reader
/// cannot look up by name. A classifier recognizes optional glyphs by name but reports only standard ones.
std::optional<std::string> reportedGlyphName(std::optional<std::string> glyphName);

/// Recognizes visible expression text that is exactly one simple metronome equation, such as
/// "♩ = 120", across any number of font runs. Each character is resolved against its own font.
/// Returns the displayed equation with an empty #expression::MetronomeMark::tempo, which the
/// caller fills from playback data, or nullopt when the text is anything else.
std::optional<expression::MetronomeMark> recognizeMetronomeMark(const std::vector<musx::util::EnigmaTextChunk>& chunks);

} // namespace detail

} // namespace denigma::classify
