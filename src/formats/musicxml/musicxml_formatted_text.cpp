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

#include "musicxml_formatted_text.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "utils/font_names.h"
#include "utils/symbol_fonts.h"

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

namespace {

std::string_view musicXmlFontFamilyFallbackName(MusicXmlFontFamilyFallback fallback)
{
    switch (fallback) {
    case MusicXmlFontFamilyFallback::None: return {};
    case MusicXmlFontFamilyFallback::Music: return "music";
    case MusicXmlFontFamilyFallback::Engraved: return "engraved";
    case MusicXmlFontFamilyFallback::Handwritten: return "handwritten";
    case MusicXmlFontFamilyFallback::Text: return "text";
    case MusicXmlFontFamilyFallback::Serif: return "serif";
    case MusicXmlFontFamilyFallback::SansSerif: return "sans-serif";
    case MusicXmlFontFamilyFallback::Cursive: return "cursive";
    case MusicXmlFontFamilyFallback::Fantasy: return "fantasy";
    case MusicXmlFontFamilyFallback::Monospace: return "monospace";
    }
    throw std::invalid_argument("Unknown MusicXML font-family fallback.");
}

/// True when @p name is one of MusicXML's generic font families rather than an installed face.
bool isGenericFontFamily(std::string_view name)
{
    static constexpr MusicXmlFontFamilyFallback kGenerics[] = {
        MusicXmlFontFamilyFallback::Music,
        MusicXmlFontFamilyFallback::Engraved,
        MusicXmlFontFamilyFallback::Handwritten,
        MusicXmlFontFamilyFallback::Text,
        MusicXmlFontFamilyFallback::Serif,
        MusicXmlFontFamilyFallback::SansSerif,
        MusicXmlFontFamilyFallback::Cursive,
        MusicXmlFontFamilyFallback::Fantasy,
        MusicXmlFontFamilyFallback::Monospace,
    };
    return std::any_of(std::begin(kGenerics), std::end(kGenerics),
        [name](MusicXmlFontFamilyFallback fallback) { return name == musicXmlFontFamilyFallbackName(fallback); });
}

} // namespace

mx::api::FontData MusicXmlMusxMapping::musicXmlFontDataFromFontInfo(
    const musx::dom::FontInfo& fontInfo, MusicXmlFontFamilyFallback fallback, MusicXmlFontScaling fontScaling) const
{
    mx::api::FontData result;
    // A standard symbol font's text is exported as the Unicode it draws (see #musicXmlTextForFont), so
    // naming the font would only ask a reader that has it to draw that Unicode in a symbol encoding.
    const auto fontName = fontInfo.getName();
    if (!fontName.empty() && !utils::isStandardSymbolFont(fontInfo)) {
        result.fontFamily.emplace_back(fontName);
    }
    if (const auto fallbackName = musicXmlFontFamilyFallbackName(fallback); !fallbackName.empty()) {
        result.fontFamily.emplace_back(fallbackName);
    }

    if (!fontInfo.getSizeIsPercent() && fontInfo.fontSize > 0) {
        constexpr auto kUnscaledMmPerStaff = musx::dom::EVPU_PER_STANDARD_STAFF / musx::dom::EVPU_PER_MM;
        auto scaling = 1.0;
        if (!fontInfo.absolute) {
            if (fontScaling == MusicXmlFontScaling::Page) {
                // Page-attached text sits on the page, so only the page scaling reduces it. Using the
                // combined factor here would shrink it again by the system scaling, which never
                // applies to it. effectivePageFormat is the single-target source: it takes its page
                // percent from the first real page rather than from the page format options alone.
                scaling = finaleOptions.effectivePageFormat->calcPageScaling().toDouble();
            } else {
                const bool hasInitializedScaling = musicXmlScore && musicXmlScore->defaults.scalingMillimeters > 0.0;
                ASSERT_IF (!hasInitializedScaling) {
                    throw std::logic_error("MusicXML font conversion requires initialized score scaling for non-absolute font sizes.");
                }
                scaling = musicXmlScore->defaults.scalingMillimeters / kUnscaledMmPerStaff;
            }
        }
        result.sizeType = mx::api::FontSizeType::point;
        result.sizePoint = static_cast<double>(fontInfo.fontSize) * scaling;
    }

    // Finale font styles are explicit: unset bold/italic means normal, not unspecified.
    // Emit normal so MusicXML importers do not inherit style from surrounding context.
    result.style = fontInfo.italic ? mx::api::FontStyle::italic : mx::api::FontStyle::normal;
    result.weight = fontInfo.bold ? mx::api::FontWeight::bold : mx::api::FontWeight::normal;
    result.underline = fontInfo.underline ? 1 : 0;
    result.lineThrough = fontInfo.strikeout ? 1 : 0;
    return result;
}

std::string MusicXmlMusxMapping::musicXmlTextForFont(const musx::dom::FontInfo& fontInfo, std::string text) const
{
    if (utils::hasUnmappedSymbolCharacters(fontInfo, text)) {
        ++unmappedSymbolTextCounts[fontInfo.getName()];
    }
    if (auto converted = utils::standardSymbolFontText(fontInfo, text)) {
        return std::move(*converted);
    }
    return text;
}

void parseMusicXmlFormattedText(
    const MusicXmlMusxMapping& context, const musx::util::EnigmaParsingContext& text, const MusicXmlFormattedTextOptions& options)
{
    const musx::util::EnigmaString::EnigmaParsingOptions parsingOptions(options.accidentalStyle);
    text.parseEnigmaText(
        [&](const std::string& chunk, const musx::util::EnigmaStyles& styles) -> bool {
            ASSERT_IF (!styles.font) {
                throw std::logic_error("MusicXML formatted text chunk has no font data.");
            }
            if (options.onChunk) {
                options.onChunk(
                    context.musicXmlFontDataFromFontInfo(*styles.font, options.fallback), context.musicXmlTextForFont(*styles.font, chunk));
            }
            return true;
        },
        parsingOptions);
}

std::optional<mx::api::WordsData> musicXmlWordsFromEnigmaTextChunk(
    const MusicXmlMusxMapping& context, const musx::util::EnigmaTextChunk& chunk, const MusicXmlFormattedTextOptions& options)
{
    ASSERT_IF (!chunk.styles.font) {
        throw std::logic_error("MusicXML formatted text chunk has no font data.");
    }
    if (chunk.styles.font->hidden) {
        return std::nullopt;
    }
    mx::api::WordsData result;
    result.fontData = context.musicXmlFontDataFromFontInfo(*chunk.styles.font, options.fallback);
    result.text = context.musicXmlTextForFont(*chunk.styles.font, chunk.text);
    return result;
}

namespace {

// A run's hasHyphenBefore/hasHyphenAfter (see musx::dom::LyricsSyllableInfo::calcElisionRuns)
// map directly onto MusicXML's syllabic values.
mx::api::LyricSyllabic lyricSyllabicForRun(bool hasHyphenBefore, bool hasHyphenAfter)
{
    if (hasHyphenBefore && hasHyphenAfter) {
        return mx::api::LyricSyllabic::middle;
    } else if (hasHyphenBefore) {
        return mx::api::LyricSyllabic::end;
    } else if (hasHyphenAfter) {
        return mx::api::LyricSyllabic::begin;
    }
    return mx::api::LyricSyllabic::single;
}

} // namespace

mx::api::LyricData musicXmlLyricFromSyllable(const MusicXmlMusxMapping& context, const musx::dom::texts::LyricsTextBase& lyricText,
    size_t syllableIndex, const MusicXmlFormattedTextOptions& options)
{
    ASSERT_IF (syllableIndex >= lyricText.syllables.size()) {
        throw std::out_of_range("MusicXML lyric syllable index is out of range.");
    }

    const auto& syllable = lyricText.syllables[syllableIndex];
    mx::api::LyricData result;

    const auto matchesDefaultLyricFont = [&](const mx::api::FontData& candidate) {
        if (!context.musicXmlScore) {
            return false;
        }
        for (const auto& lyricFont : context.musicXmlScore->defaults.lyricFonts) {
            if (lyricFont.number.empty() && lyricFont.name.empty() && candidate == lyricFont.font) {
                return true;
            }
        }
        return false;
    };

    const auto runs = syllable->calcElisionRuns();
    ASSERT_IF (runs.empty()) {
        throw std::logic_error("MusicXML lyric syllable produced no elision runs.");
    }

    const auto exportedText = [&context](const musx::dom::LyricsSyllableInfo::ElisionRun& run) {
        std::string text;
        run.iterateStyles([&](const std::string& chunk, const musx::util::EnigmaStyles& styles) -> bool {
            text += styles.font ? context.musicXmlTextForFont(*styles.font, chunk) : chunk;
            return true;
        });
        return text;
    };

    result.text = exportedText(runs.front());
    result.syllabic = lyricSyllabicForRun(runs.front().hasHyphenBefore, runs.front().hasHyphenAfter);

    // mx::api::LyricData carries one font for the whole lyric (continuations have no font field
    // of their own), so only the first run's own first style chunk is consulted here.
    runs.front().iterateStyles([&](const std::string&, const musx::util::EnigmaStyles& styles) -> bool {
        ASSERT_IF (!styles.font) {
            throw std::logic_error("MusicXML lyric syllable chunk has no font data.");
        }
        const auto fontData = context.musicXmlFontDataFromFontInfo(*styles.font, options.fallback);
        if (!matchesDefaultLyricFont(fontData)) {
            result.printData.fontData = fontData;
        }
        return false;
    });

    if (options.onChunk) {
        options.onChunk(result.printData.fontData, result.text);
    }

    for (size_t i = 1; i < runs.size(); ++i) {
        mx::api::LyricTextSegment segment;
        segment.text = exportedText(runs[i]);
        segment.syllabic = lyricSyllabicForRun(runs[i].hasHyphenBefore, runs[i].hasHyphenAfter);
        if (runs[i].joinMarker) {
            segment.elisionText = musx::util::EnigmaString::toU8(*runs[i].joinMarker);
        }
        result.continuations.emplace_back(std::move(segment));
    }

    return result;
}

/// The source font family is deliberately not carried over. A symbol names a glyph rather than a
/// character, and it exists only because Denigma declined to rely on the source font being present;
/// naming that font would ask the reader to resolve a SMuFL glyph name out of it, which a legacy
/// font cannot do at all. Style and weight are dropped for the same reason, since a glyph is neither
/// bold nor italic. A reader who does want the original font is served by not converting at all; see
/// the font-availability assertion in roadmap.md.
///
/// A SMuFL source keeps its whole font data, family included. That face really does contain the
/// glyph under this name, so naming it gives a reader who has it the source's own design, and the
/// family list degrades to the generic for a reader who does not, which is what such a list is for.
/// Its generic is replaced with an engraving one, since the fallback appended for running prose
/// would send a reader to a text font that cannot draw the glyph at all. Style comes across for the
/// same reason. Size comes across only for an engraving face; text-face point sizes describe how a
/// glyph sits alongside text rather than its size as freestanding music.
///
/// A legacy source keeps neither its family nor its bold or italic. The name means nothing in that
/// face, so there is nothing to point a reader at, and a synthesized slant on a glyph that has none
/// is not wanted. No generic is added either, `<symbol>` already saying that a glyph is wanted.
///
/// Its size comes across, converted, only when the source is an engraving font. A legacy engraving
/// font's point size is meaningful only against its own em, so it can be restated in SMuFL terms
/// wherever the registry records how many staff spaces that em spans. A text font's size instead
/// describes how its glyph fits a text run; carrying that value onto a freestanding `<symbol>` can
/// make a metronome note much too small, so it is left unstated. Unknown fonts and fonts with no
/// staff-relative size likewise state no size.
///
/// Style and weight are nonetheless always stated, because `mx::api::FontData` leaves them
/// unspecified by default and an unspecified style inherits from whatever ran before. A legacy
/// source therefore gets an explicit normal rather than nothing, for the same reason
/// #musicXmlFontDataFromFontInfo states normal on ordinary words.
mx::api::SymbolData musicXmlSymbolFromWords(
    const mx::api::WordsData& sourceWords, const musx::dom::MusxInstance<musx::dom::FontInfo>& font, std::string glyphName)
{
    mx::api::SymbolData result;
    result.smufl = std::move(glyphName);
    result.positionData = sourceWords.positionData;
    const auto sourceFontType = font ? utils::musicFontTypeForFont(font->getName()) : std::nullopt;
    if (font && font->calcIsSMuFL()) {
        result.fontData = sourceWords.fontData;
        auto& families = result.fontData.fontFamily;
        families.erase(
            std::remove_if(families.begin(), families.end(), [](const std::string& family) { return isGenericFontFamily(family); }), families.end());
        families.emplace_back(musicXmlFontFamilyFallbackName(MusicXmlFontFamilyFallback::Engraved));
        if (sourceFontType != smufl_mapping::MusicFontType::Engraving) {
            result.fontData.sizeType = mx::api::FontSizeType::unspecified;
            result.fontData.sizePoint = mx::api::DOUBLE_UNSPECIFIED;
            result.fontData.sizeCss = mx::api::CssSize::unspecified;
        }
    } else {
        if (sourceFontType == smufl_mapping::MusicFontType::Engraving && sourceWords.fontData.sizeType == mx::api::FontSizeType::point) {
            if (const auto sizeRatio = utils::legacySmuflSizeRatioForFont(font->getName())) {
                result.fontData.sizeType = mx::api::FontSizeType::point;
                result.fontData.sizePoint = sourceWords.fontData.sizePoint * (*sizeRatio);
            }
        }
        result.fontData.style = mx::api::FontStyle::normal;
        result.fontData.weight = mx::api::FontWeight::normal;
    }
    if (sourceWords.isColorSpecified) {
        result.color = sourceWords.colorData;
    }
    result.enclosure = sourceWords.enclosure;
    result.justify = sourceWords.justify;
    return result;
}

namespace {

/// Expands one source chunk into run items, converting music-font characters per @p policy.
void appendChunkToWordsRun(std::vector<mx::api::WordsChoice>& run, const mx::api::WordsData& sourceWords,
    const musx::dom::MusxInstance<musx::dom::FontInfo>& font, utils::SmuflSymbolPolicy policy)
{
    // Adjacent words with identical formatting become one item. The parser delivers an insert's
    // substitution as its own chunk, and MusicXML has no use for that boundary.
    const auto appendWords = [&](std::string text) {
        auto words = sourceWords;
        words.text = std::move(text);
        if (!run.empty() && run.back().isWords()) {
            auto previous = run.back().words();
            auto comparable = previous;
            comparable.text = words.text;
            if (comparable == words) {
                previous.text += words.text;
                run.back() = mx::api::WordsChoice(std::move(previous));
                return;
            }
        }
        run.emplace_back(std::move(words));
    };

    if (policy == utils::SmuflSymbolPolicy::PreserveText) {
        appendWords(sourceWords.text);
        return;
    }

    if (policy == utils::SmuflSymbolPolicy::PreferSmufl) {
        auto glyphs = utils::smuflGlyphNamesForText(font, sourceWords.text);
        if (glyphs.empty()) {
            appendWords(sourceWords.text);
            return;
        }
        for (auto& glyphName : glyphs) {
            run.emplace_back(musicXmlSymbolFromWords(sourceWords, font, std::move(glyphName)));
        }
        return;
    }

    for (const auto& glyphRun : utils::smuflSplitRunsByGlyphMapping(font, sourceWords.text)) {
        if (!glyphRun.isSmufl) {
            appendWords(glyphRun.text);
            continue;
        }
        for (const auto& glyphName : glyphRun.glyphs) {
            run.emplace_back(musicXmlSymbolFromWords(sourceWords, font, glyphName));
        }
    }
}

} // namespace

std::vector<mx::api::WordsChoice> musicXmlWordsFromEnigmaText(
    const MusicXmlMusxMapping& context, const musx::util::EnigmaParsingContext& text, const MusicXmlFormattedTextOptions& options)
{
    std::vector<mx::api::WordsChoice> result;
    const auto symbolPolicy = context.denigmaContext->allFontsAvailable ? utils::SmuflSymbolPolicy::PreserveText : options.symbolPolicy;
    text.parseEnigmaText(
        [&](const std::string& chunkText, const musx::util::EnigmaStyles& styles) -> bool {
            musx::util::EnigmaTextChunk chunk{chunkText, styles, std::nullopt};
            auto words = musicXmlWordsFromEnigmaTextChunk(context, chunk, options);
            if (!words) {
                return true;
            }
            if (options.onChunk) {
                options.onChunk(words->fontData, words->text);
            }
            appendChunkToWordsRun(result, *words, styles.font, symbolPolicy);
            return true;
        },
        musx::util::EnigmaString::EnigmaParsingOptions(options.accidentalStyle));
    return result;
}

namespace {

/// Marks words whose text begins or ends with a space character so that an importer keeps it.
/// Finale splits text at every font change, so the space between two runs is often the last
/// character of one. Edge line breaks are not a reason to preserve: they are trailing returns
/// in the source text, which an importer is better left free to trim.
void preserveEdgeSpaces(mx::api::WordsData& words)
{
    if (!words.text.empty() && (words.text.front() == ' ' || words.text.back() == ' ')) {
        words.xmlSpace = mx::api::XmlSpace::preserve;
    }
}

} // namespace

void appendMusicXmlWordsRun(mx::api::DirectionData& direction, std::vector<mx::api::WordsChoice> run)
{
    if (run.empty()) {
        return;
    }
    for (auto& item : run) {
        if (item.isWords()) {
            auto words = item.words();
            preserveEdgeSpaces(words);
            item = mx::api::WordsChoice(std::move(words));
        }
    }
    direction.directionTypes.emplace_back(std::move(run));
}

void appendMusicXmlWordsRun(mx::api::DirectionData& direction, std::vector<mx::api::WordsData> words)
{
    if (words.empty()) {
        return;
    }
    std::vector<mx::api::WordsChoice> run;
    run.reserve(words.size());
    for (auto& item : words) {
        preserveEdgeSpaces(item);
        run.emplace_back(std::move(item));
    }
    direction.directionTypes.emplace_back(std::move(run));
}

std::optional<MusicXmlPageTextContent> musicXmlPageTextContentFromEnigmaText(
    const MusicXmlMusxMapping& context, const musx::util::EnigmaParsingContext& text, const MusicXmlFormattedTextOptions& options)
{
    MusicXmlPageTextContent result;
    const auto addCreditType = [&](std::string_view type) {
        if (std::find(result.creditTypes.begin(), result.creditTypes.end(), type) == result.creditTypes.end()) {
            result.creditTypes.emplace_back(type);
        }
    };
    const auto creditTypeForInsert = [](std::string_view command) -> std::string_view {
        if (command == "title") {
            return "title";
        }
        if (command == "subtitle") {
            return "subtitle";
        }
        if (command == "composer") {
            return "composer";
        }
        if (command == "lyricist") {
            return "lyricist";
        }
        if (command == "arranger") {
            return "arranger";
        }
        if (command == "copyright") {
            return "rights";
        }
        if (command == "partname") {
            return "part name";
        }
        if (command == "page") {
            return "page number";
        }
        return {};
    };

    text.parseEnigmaText(
        [&](const std::string& sourceChunk, const musx::util::EnigmaStyles& styles) -> bool {
            ASSERT_IF (!styles.font) {
                throw std::logic_error("MusicXML page text chunk has no font data.");
            }
            if (styles.font->hidden) {
                return true;
            }
            const auto fontData = context.musicXmlFontDataFromFontInfo(*styles.font, options.fallback, MusicXmlFontScaling::Page);
            const auto chunk = context.musicXmlTextForFont(*styles.font, sourceChunk);
            if (!chunk.empty()) {
                if (!result.segments.empty() && result.segments.back().fontData == fontData) {
                    result.segments.back().text += chunk;
                } else {
                    auto& segment = result.segments.emplace_back();
                    segment.text = chunk;
                    segment.fontData = fontData;
                }
            }
            if (options.onChunk) {
                options.onChunk(fontData, chunk);
            }
            return true;
        },
        [&](const std::vector<std::string>& components) -> std::optional<std::string> {
            if (!components.empty()) {
                if (const auto type = creditTypeForInsert(components.front()); !type.empty()) {
                    addCreditType(type);
                }
            }
            return std::nullopt;
        },
        musx::util::EnigmaString::EnigmaParsingOptions(options.accidentalStyle));

    if (result.segments.empty()) {
        return std::nullopt;
    }
    return result;
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
