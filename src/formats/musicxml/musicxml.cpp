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

#include "input/input.h"

#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "core/musx_reader.h"
#include "musicxml.h"
#include "utils/mathutils.h"

#include "mx/api/Diagnostics.h"
#include "mx/api/MusicXml.h"
#include "mx/api/ScoreData.h"

using namespace musx::dom;

namespace denigma {
namespace formats {
namespace musicxml {
namespace detail {

std::string mxResultMessage(std::string_view operation, const mx::api::ApiError& error)
{
    std::string result = "mx " + std::string(operation) + " failed with result code " + std::to_string(static_cast<int>(error.code));
    if (!error.message.empty()) {
        result += ": " + error.message;
    }
    if (!error.location.xmlPath.empty()) {
        result += " at " + error.location.xmlPath;
    }
    return result;
}

void createTiming(const MusicXmlMusxMapping& context, MusicXmlTimingPlan& timing)
{
    constexpr int MIN_DIVISIONS_PER_QUARTER = 8;
    int baseDivisions = MIN_DIVISIONS_PER_QUARTER;
    for (const auto& measure : context.document->getOthers()->getArray<others::Measure>(context.forPartId)) {
        const auto quarterDuration = measure->calcDuration() * 4;
        baseDivisions = utils::checkedLcm(baseDivisions, quarterDuration.denominator());
    }
    context.document->iterateEntries(context.forPartId, [&](const EntryInfoPtr& entryInfo) -> bool {
        auto quarterDuration = entryInfo.calcGlobalActualDuration() * 4;
        baseDivisions = utils::checkedLcm(baseDivisions, quarterDuration.denominator());
        return true;
    });
    timing.divisions = baseDivisions;
}

namespace {

mx::api::ScoreData createMusicXmlDocumentFromDocument(const musx::dom::DocumentPtr& document, const DenigmaContext& denigmaContext,
    const MusxInstance<others::PartDefinition>& part, FormatId sourceFormat)
{
    auto context = MusicXmlMusxMapping(denigmaContext, document, part ? part->getCmper() : SCORE_PARTID);
    context.sourceFormat = sourceFormat;
    context.musicXmlScore = std::make_unique<mx::api::ScoreData>();

    createTiming(context, context.timing);
    createMetaData(context);
    createDefaults(context);
    processPageTexts(context);
    createParts(context);
    createMeasures(context);

    if (context.fontFretboardChordCount > 0) {
        denigmaContext.logMessage(LogMsg() << "skipped " << context.fontFretboardChordCount
                                           << " fretboard(s) that Finale draws with the fretboard font: the font stores only a character,"
                                           << " so there is no string, fret, or barre data to export as a MusicXML frame.",
            MessageSeverity::Info);
    }

    for (const auto& [fontName, count] : context.unmappedSymbolTextCounts) {
        denigmaContext.logMessage(LogMsg() << "exported " << count << " text run(s) in symbol font \"" << fontName
                                           << "\" as the font's own character codes, which no Unicode character stands for;"
                                           << " they display as intended only where that font is installed.",
            MessageSeverity::Info);
    }

    context.musicXmlScore->sort();
    return *context.musicXmlScore;
}

void writeMusicXmlToCallback(const DenigmaContext& denigmaContext, const mx::api::ScoreData& score, const std::string& suggestedName,
    const MultiOutputCallback& outputCallback)
{
    // Denigma authors the whole ScoreData it hands to mx, so every diagnostic on this path reports
    // something mx changed or left out of what Denigma asked for, never something it read from
    // someone else's file. mx renames an id that two elements claim, and reports a reference that
    // names no matching id, then writes on; Denigma generates every id and reference it exports, so
    // either means one of them was generated wrong, and both are worth a warning. The rest are
    // recorded at Verbose until each has been triaged against the fixture corpus; see roadmap.md.
    auto diagnostics = mx::api::Diagnostics([&denigmaContext](const mx::api::Diagnostic& diagnostic) {
        const bool isIdIntegrity =
            diagnostic.code == mx::api::DiagnosticCode::duplicateId || diagnostic.code == mx::api::DiagnosticCode::danglingIdReference;
        denigmaContext.logMessage(
            LogMsg() << "MusicXML " << (isIdIntegrity ? "id integrity" : "diagnostic") << ": " << mx::api::formatDiagnostic(diagnostic),
            isIdIntegrity ? MessageSeverity::Warning : MessageSeverity::Verbose);
    });

    auto documentResult = mx::api::fromScore(score, diagnostics);
    if (!documentResult.ok()) {
        throw std::runtime_error(mxResultMessage("fromScore", documentResult.error()));
    }

    std::ostringstream output;
    const auto writeResult = documentResult.value().writeToStream(output, diagnostics);
    if (!writeResult.ok()) {
        throw std::runtime_error(mxResultMessage("writeToStream", writeResult.error()));
    }

    const auto data = output.str();
    outputCallback(suggestedName, std::as_bytes(std::span<const char>(data.data(), data.size())));
}

} // namespace

mx::api::ScoreData createMusicXmlDocument(
    const CommandInputData& inputData, const DenigmaContext& denigmaContext, const MusxInstance<others::PartDefinition>& part)
{
    auto document = denigma::createMusxDocument<MusxReader>(inputData, denigmaContext, musx::dom::PartVoicingPolicy::Apply);
    return createMusicXmlDocumentFromDocument(document, denigmaContext, part, inputData.sourceFormat);
}

void convert(const CommandInputData& inputData, const DenigmaContext& denigmaContext, const MultiOutputCallback& outputCallback)
{
    MusxLoggerScope musxLogger(makeMusxLogCallback(denigmaContext));
    auto document = denigma::createMusxDocument<MusxReader>(inputData, denigmaContext, musx::dom::PartVoicingPolicy::Apply);

    if (denigmaContext.allPartsAndScore || !denigmaContext.partName.has_value()) {
        const auto score = createMusicXmlDocumentFromDocument(document, denigmaContext, nullptr, inputData.sourceFormat);
        // The score file takes the document's own name, with no part suffix.
        writeMusicXmlToCallback(denigmaContext, score, std::string{}, outputCallback);
    }
    bool foundPart = false;
    if (denigmaContext.allPartsAndScore || denigmaContext.partName.has_value()) {
        auto parts = document->getOthers()->getArray<others::PartDefinition>(SCORE_PARTID);
        for (const auto& part : parts) {
            if (part->getCmper() != SCORE_PARTID) {
                if (denigmaContext.allPartsAndScore) {
                    const auto partScore = createMusicXmlDocumentFromDocument(document, denigmaContext, part, inputData.sourceFormat);
                    writeMusicXmlToCallback(denigmaContext, partScore, calcLinkedPartDisplayName(part), outputCallback);
                } else if (denigmaContext.partName->empty() || part->getName().rfind(denigmaContext.partName.value(), 0) == 0) {
                    const auto partScore = createMusicXmlDocumentFromDocument(document, denigmaContext, part, inputData.sourceFormat);
                    writeMusicXmlToCallback(denigmaContext, partScore, calcLinkedPartDisplayName(part), outputCallback);
                    foundPart = true;
                    break;
                }
            }
        }
    }
    if (!foundPart && denigmaContext.partName.has_value() && !denigmaContext.allPartsAndScore) {
        if (denigmaContext.partName->empty()) {
            denigmaContext.logMessage(LogMsg() << "No parts were found in document", MessageSeverity::Warning);
        } else {
            denigmaContext.logMessage(
                LogMsg() << "No part name starting with \"" << denigmaContext.partName.value() << "\" was found", MessageSeverity::Warning);
        }
    }
}

} // namespace detail
} // namespace musicxml
} // namespace formats
} // namespace denigma
