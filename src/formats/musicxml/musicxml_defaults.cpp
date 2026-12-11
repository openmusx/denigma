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

#include "musicxml.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "musx/util/Cue.h"
#include "utils/font_names.h"

using namespace musx::dom;

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

namespace {

constexpr double kMusicXmlDefaultTenthsPerStaff = 40.0;

void createPageLayoutData(const MusicXmlMusxMapping& context, const options::PageFormatOptions::PageFormat& pagePrefs, double combinedSystemScaling)
{
    auto& pageLayout = context.musicXmlScore->defaults.pageLayout;
    pageLayout.size = mx::api::SizeData{
        context.musicXmlTenthsFromEvpu(pagePrefs.pageHeight, combinedSystemScaling),
        context.musicXmlTenthsFromEvpu(pagePrefs.pageWidth, combinedSystemScaling),
    };

    bool holdMargins = true;
    if (const auto firstPage = context.document->getOthers()->get<others::Page>(context.forPartId, 1)) {
        holdMargins = firstPage->holdMargins;
    }
    const auto pageScaleBackout = holdMargins ? combinedSystemScaling : pagePrefs.calcSystemScaling().toDouble();
    const auto createPageMargins = [&](double leftEvpu, double rightEvpu, double topEvpu, double bottomEvpu) {
        return mx::api::MarginsData{
            context.musicXmlTenthsFromEvpu(leftEvpu, pageScaleBackout),
            context.musicXmlTenthsFromEvpu(rightEvpu, pageScaleBackout),
            context.musicXmlTenthsFromEvpu(topEvpu, pageScaleBackout),
            context.musicXmlTenthsFromEvpu(bottomEvpu, pageScaleBackout),
        };
    };
    const auto evenMargins =
        createPageMargins(pagePrefs.leftPageMarginLeft, -pagePrefs.leftPageMarginRight, -pagePrefs.leftPageMarginTop, pagePrefs.leftPageMarginBottom);
    pageLayout.margins.even = evenMargins;
    pageLayout.margins.odd = pagePrefs.facingPages ? createPageMargins(pagePrefs.rightPageMarginLeft, -pagePrefs.rightPageMarginRight,
                                                         -pagePrefs.rightPageMarginTop, pagePrefs.rightPageMarginBottom)
                                                   : evenMargins;
}

void createSystemLayoutData(const MusicXmlMusxMapping& context, const options::PageFormatOptions::PageFormat& pagePrefs)
{
    auto& systemLayout = context.musicXmlScore->defaults.systemLayout;
    const auto systemScaleBackout = pagePrefs.calcSystemScaling().toDouble();
    systemLayout.margins = mx::api::LeftRight{
        context.musicXmlTenthsFromEvpu(pagePrefs.sysMarginLeft, systemScaleBackout),
        context.musicXmlTenthsFromEvpu(-pagePrefs.sysMarginRight, systemScaleBackout),
    };
    const auto systemDistance = -pagePrefs.sysMarginTop - pagePrefs.sysDistanceBetween - (pagePrefs.sysMarginBottom + EVPU_PER_STANDARD_STAFF);
    systemLayout.systemDistance = context.musicXmlTenthsFromEvpu(systemDistance, systemScaleBackout);
    if (const auto firstSystem = context.document->getOthers()->get<others::StaffSystem>(context.forPartId, 1)) {
        const auto topSystemDistance = -firstSystem->top - firstSystem->distanceToPrev;
        systemLayout.topSystemDistance = context.musicXmlTenthsFromEvpu(topSystemDistance, systemScaleBackout);
    }
}

void createAppearance(const MusicXmlMusxMapping& context)
{
    auto& appearance = context.musicXmlScore->defaults.appearance;
    appearance.clear();
    const auto addAppearance = [&](mx::api::AppearanceType type, const std::string& subType, double value) {
        mx::api::AppearanceData data;
        data.appearanceType = type;
        data.appearanceSubType = subType;
        data.value = value;
        appearance.emplace_back(std::move(data));
    };
    const auto addLineWidth = [&](const std::string& subType, double efix) {
        addAppearance(mx::api::AppearanceType::LineWidth, subType, context.musicXmlTenthsFromEfix(efix));
    };
    const auto addDistance = [&](const std::string& subType, double evpu) {
        addAppearance(mx::api::AppearanceType::Distance, subType, context.musicXmlTenthsFromEvpu(evpu));
    };
    const auto addNoteSize = [&](const std::string& subType, double percent) { addAppearance(mx::api::AppearanceType::NoteSize, subType, percent); };

    const auto& options = context.finaleOptions;
    addLineWidth("stem", options.stemOptions->stemWidth);
    addLineWidth("beam", options.beamOptions->beamWidth);
    addLineWidth("staff", options.lineCurveOptions->staffLineWidth);
    addLineWidth("light barline", options.barlineOptions->barlineWidth);
    addLineWidth("heavy barline", options.barlineOptions->thickBarlineWidth);
    addLineWidth("leger", options.lineCurveOptions->legerLineWidth);
    addLineWidth("bracket", options.repeatOptions->bracketLineWidth);
    addLineWidth("ending", options.repeatOptions->bracketLineWidth);
    addLineWidth("dashes", options.smartShapeOptions->smartLineWidth);
    addLineWidth("extend", options.smartShapeOptions->smartLineWidth);
    addLineWidth("octave shift", options.smartShapeOptions->smartLineWidth);
    addLineWidth("pedal", options.smartShapeOptions->smartLineWidth);
    addLineWidth("wedge", options.smartShapeOptions->smartLineWidth);
    addLineWidth("enclosure", options.lineCurveOptions->enclosureWidth);
    addLineWidth("tuplet bracket", options.tupletOptions->tupLineWidth);
    addNoteSize("grace", options.graceOptions->gracePerc);
    int cuePercent = options.graceOptions->gracePerc;
    context.document->iterateEntries(context.forPartId, [&](const EntryInfoPtr& entryInfo) {
        const auto analysis = musx::util::Cue::calcEntryAnalysis(entryInfo);
        if (!analysis.isCue()) {
            return true;
        }
        cuePercent = analysis.entrySizePercent;
        return false;
    });
    addNoteSize("cue", cuePercent);
    addDistance("hyphen", options.lyricOptions->maxHyphenSeparation);
    addDistance("beam", options.beamOptions->beamSepar);
}

void createFontData(const MusicXmlMusxMapping& context)
{
    auto& defaults = context.musicXmlScore->defaults;
    const auto& defaultMusicFont = *context.finaleOptions.defaultMusicFont;
    const auto musicFontStyle = utils::musicFontStyleForFont(defaultMusicFont.getName());
    const auto musicFontFallback = musicFontStyle ? enumConvert<MusicXmlFontFamilyFallback>(*musicFontStyle) : MusicXmlFontFamilyFallback::Music;
    defaults.musicFont = context.musicXmlFontDataFromFontInfo(defaultMusicFont, musicFontFallback);

    if (const auto wordFont = context.finaleOptions.fontOptions->getFontInfo(options::FontOptions::FontType::Expression)) {
        defaults.wordFont = context.musicXmlFontDataFromFontInfo(*wordFont, MusicXmlFontFamilyFallback::Text);
    }

    const auto addFirstLyricFont = [&](const auto& lyricTexts) {
        for (const auto& lyricText : lyricTexts) {
            ASSERT_IF (!lyricText) {
                continue;
            }
            if (const auto fontInfo = lyricText->getRawTextCtx(lyricText, context.forPartId).parseFirstFontInfo()) {
                mx::api::LyricFontData lyricFont;
                lyricFont.font = context.musicXmlFontDataFromFontInfo(*fontInfo, MusicXmlFontFamilyFallback::Text);
                defaults.lyricFonts.emplace_back(std::move(lyricFont));
                return true;
            }
        }
        return false;
    };
    bool foundLyricFont = addFirstLyricFont(context.document->getTexts()->getArray<texts::LyricsVerse>());
    if (!foundLyricFont) {
        foundLyricFont = addFirstLyricFont(context.document->getTexts()->getArray<texts::LyricsChorus>());
    }
    if (!foundLyricFont) {
        addFirstLyricFont(context.document->getTexts()->getArray<texts::LyricsSection>());
    }
}

// The systems and pages the score lists, by measure index, before they become ScoreData::systems
// and ScoreData::pages.
struct SystemAndPageStarts
{
    std::set<mx::api::MeasureIndex> systems;
    std::set<mx::api::MeasureIndex> lockedSystems; ///< Systems that a Finale system lock keeps on one line.
    std::map<mx::api::MeasureIndex, std::optional<std::string>> pages; ///< Page starts and their page numbers.
};

std::optional<mx::api::MeasureIndex> findMeasureIndex(const MusxInstanceList<others::Measure>& measures, MeasCmper measureId)
{
    const auto it = std::find_if(measures.begin(), measures.end(), [&](const auto& measure) { return measure->getCmper() == measureId; });
    if (it == measures.end()) {
        return std::nullopt;
    }
    return static_cast<mx::api::MeasureIndex>(std::distance(measures.begin(), it));
}

void collectSystemStarts(const MusicXmlMusxMapping& context, const MusxInstanceList<others::Measure>& measures, SystemAndPageStarts& starts)
{
    // "Begin a New Staff System" is a saved per-measure setting that resolves nothing, so it stays
    // trustworthy even when the part's layout was never calculated.
    for (size_t index = 0; index < measures.size(); ++index) {
        if (measures[index]->beginNewSystem) {
            starts.systems.insert(static_cast<mx::api::MeasureIndex>(index));
        }
    }

    // System locks are not shared, so a part sees only its own. Their measure spans describe a layout
    // that was never resolved when partLayoutIsCalculated is false, so applying them would place
    // breaks that do not correspond to any system the part actually has.
    const auto locks = context.document->getOthers()->getArray<others::SystemLock>(context.forPartId);
    if (!context.partLayoutIsCalculated) {
        if (!locks.empty()) {
            context.logMessage(LogMsg() << "Part " << context.forPartId << " has an uncalculated page layout; dropping " << locks.size()
                                        << " system lock(s) rather than exporting system breaks that do not match its systems.");
        }
        return;
    }
    for (const auto& lock : locks) {
        // Both boundaries are needed when neighboring systems are unlocked.
        // MusicXML breaks are measure-scoped, so a Finale lock ending at a split measure cannot be preserved exactly.
        if (const auto index = findMeasureIndex(measures, lock->getCmper())) {
            starts.systems.insert(*index);
            starts.lockedSystems.insert(*index);
        }
        if (const auto index = findMeasureIndex(measures, lock->endMeas)) {
            starts.systems.insert(*index);
        }
    }
}

void collectPageStarts(const MusicXmlMusxMapping& context, const MusxInstanceList<others::Measure>& measures, SystemAndPageStarts& starts)
{
    for (size_t index = 1; index < measures.size(); ++index) {
        if (measures[index]->pageBreak) {
            starts.pages.try_emplace(static_cast<mx::api::MeasureIndex>(index));
        }
    }

    // Every page start of a calculated layout is exported, not only the authored ones. See
    // design-decisions.md: an importer given locked systems and only sparse page breaks may cram them.
    if (!context.partLayoutIsCalculated) {
        return;
    }
    for (const auto& page : context.document->getOthers()->getArray<others::Page>(context.forPartId)) {
        if (page->isBlank() || !page->firstMeasureId) {
            continue;
        }
        if (const auto index = findMeasureIndex(measures, *page->firstMeasureId)) {
            starts.pages[*index] = std::to_string(page->getCmper());
        }
    }
}

void createSystemsAndPages(const MusicXmlMusxMapping& context)
{
    const auto measures = context.document->getOthers()->getArray<others::Measure>(context.forPartId);
    SystemAndPageStarts starts;
    collectSystemStarts(context, measures, starts);
    collectPageStarts(context, measures, starts);
    if (starts.systems.empty() && starts.pages.empty()) {
        return;
    }

    // A page begins a line of music, so each page is also listed as a system. The first system is
    // listed too, so that each entry's index is its line's position in the score and a locked first
    // system has an entry to keep together.
    for (const auto& [index, pageNumber] : starts.pages) {
        starts.systems.insert(index);
    }
    starts.systems.insert(0);

    auto& score = *context.musicXmlScore;
    for (const auto index : starts.systems) {
        mx::api::SystemData system;
        system.firstMeasureIndex = index;
        system.keepTogether = starts.lockedSystems.contains(index);
        score.systems.emplace_back(std::move(system));
    }
    for (const auto& [index, pageNumber] : starts.pages) {
        mx::api::PageData page;
        page.firstMeasureIndex = index;
        page.pageNumber = pageNumber;
        score.pages.emplace_back(std::move(page));
    }
}

} // namespace

void createDefaults(const MusicXmlMusxMapping& context)
{
    auto& score = *context.musicXmlScore;
    const auto& pagePrefs = context.finaleOptions.effectivePageFormat;
    score.ticksPerQuarter = context.timing.divisions;
    // See design-decisions.md: a concert-pitch document is a concert score.
    score.concertScore = context.pitchMode == PitchMode::Concert || context.pitchMode == PitchMode::ConcertWithOctavePreference;

    constexpr auto kUnscaledMmPerStaff = EVPU_PER_STANDARD_STAFF / EVPU_PER_MM;
    const auto combinedSystemScaling = pagePrefs->calcCombinedSystemScaling().toDouble();
    score.defaults.scalingMillimeters = combinedSystemScaling * kUnscaledMmPerStaff;
    score.defaults.scalingTenths = kMusicXmlDefaultTenthsPerStaff; // standard value for many MusicXML exporters, including Finale

    createPageLayoutData(context, *pagePrefs, combinedSystemScaling);
    createSystemLayoutData(context, *pagePrefs);
    createSystemsAndPages(context);
    createAppearance(context);
    createFontData(context);
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
