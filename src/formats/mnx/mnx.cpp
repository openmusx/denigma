/*
 * Copyright (C) 2024, Robert Patterson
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

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <ostream>
#include <unordered_map>

#include "core/element_ids.h"
#include "core/musx_reader.h"
#include "mnx.h"
#include "mnx_expressions.h"
#include "mnx_gaps.h"
#include "mnx_smartshapes.h"
#include "mnx_text_blocks.h"
#include "utils/stringutils.h"

using namespace musx::dom;

namespace denigma {
namespace formats {
namespace mnx {
namespace detail {

namespace {

musx::util::Logger::LogCallback makeMusxLogCallback(const MnxMusxMappingPtr& context)
{
    return [context](musx::util::Logger::LogLevel logLevel, const std::string& msg) {
        const MessageSeverity severity = [logLevel]() {
            switch (logLevel) {
            default:
            case musx::util::Logger::LogLevel::Info: return MessageSeverity::Info;
            case musx::util::Logger::LogLevel::Warning: return MessageSeverity::Warning;
            case musx::util::Logger::LogLevel::Error: return MessageSeverity::Error;
            case musx::util::Logger::LogLevel::Verbose: return MessageSeverity::Verbose;
            }
        }();
        context->logMessage(LogMsg() << msg, severity);
    };
}

} // namespace

void MnxMusxMapping::logMessage(LogMsg&& msg, MessageSeverity severity)
{
    std::string logEntry;
    if (current.staff > 0 && current.meas > 0) {
        std::string staffName = [&]() -> std::string {
            // The lookup can itself log (a dangling staff style assignment, for instance), and that message
            // must not look the staff up again.
            if (document && !m_resolvingLogStaffName) {
                struct ResolvingGuard
                {
                    bool& flag;
                    explicit ResolvingGuard(bool& f)
                        : flag(f)
                    {
                        flag = true;
                    }
                    ~ResolvingGuard() { flag = false; }
                } guard(m_resolvingLogStaffName);
                if (auto staff = others::StaffComposite::createCurrent(document, SCORE_PARTID, current.staff, current.meas, 0)) {
                    auto instName = staff->getFullInstrumentName();
                    if (!instName.empty()) {
                        return instName;
                    }
                }
            }
            return "Staff " + std::to_string(current.staff);
        }();

        std::string v;
        if (!current.voice.empty()) {
            v = " " + current.voice;
        }
        logEntry += "[" + staffName + " m" + std::to_string(current.meas) + v + "] ";
    }
    denigmaContext->logMessage(LogMsg() << logEntry << msg.str(), severity);
}

void MnxMusxMapping::logDiscardedCueLayerFrame(LayerIndex layer)
{
    discardedCueFrames++;
    logMessage(LogMsg() << "discarded cue material detected by --cue-layer in measure " << current.meas << ", staff " << current.staff << ", layer "
                        << (layer + 1) << "; MNX does not currently support cues.",
        MessageSeverity::Verbose);
}

void MnxMusxMapping::logDiscardedHeuristicCueStaffMeasure()
{
    discardedCueFrames++;
    logMessage(LogMsg() << "discarded cue material detected heuristically in measure " << current.meas << ", staff " << current.staff
                        << "; MNX does not currently support cues.",
        MessageSeverity::Verbose);
}

void MnxMusxMapping::setCurrentMeasureStaff(const MusxInstance<others::Measure>& musxMeasure, StaffCmper staffCmper)
{
    current.clear();
    current.meas = musxMeasure->getCmper();
    current.staff = staffCmper;
    current.staffMeasureContext.emplace(musxMeasure->getDocument(), musxMeasure->getRequestedPartId(), staffCmper, musxMeasure->getCmper());
    if (!*current.staffMeasureContext) {
        return;
    }

    current.layerVoices = current.staffMeasureContext->calcVoices();
    if (const auto musxStaff = others::StaffComposite::createCurrent(
            musxMeasure->getDocument(), musxMeasure->getRequestedPartId(), staffCmper, musxMeasure->getCmper(), 0)) {
        // Entries are left out only where the export shows what Finale shows in their place. Without an exported sign, or
        // where slashes replace them, only the entries show what is played.
        const bool isReplacementExported = [&]() {
            switch (musxStaff->altNotation) {
            case others::Staff::AlternateNotation::OneBarRepeat:
            case others::Staff::AlternateNotation::TwoBarRepeat: return isInMeasureRepeat(staffCmper, musxMeasure->getCmper());
            case others::Staff::AlternateNotation::Blank:
            case others::Staff::AlternateNotation::BlankWithRests: return true;
            case others::Staff::AlternateNotation::SlashBeats:
            case others::Staff::AlternateNotation::Rhythmic:
            case others::Staff::AlternateNotation::Normal: return false;
            }
            return false;
        }();
        for (const auto& [layer, numV2] : current.layerVoices) {
            static_cast<void>(numV2);
            if (isReplacementExported && musxStaff->calcAlternateNotationHidesEntries(layer)) {
                current.layersHiddenByAltNotation.insert(layer);
            }
        }
    }
    current.cuePlan = createCueStaffMeasurePlan(*current.staffMeasureContext, denigmaContext->cueLayer);
    if (!current.cuePlan.detectedCueLayers.empty()) {
        logDiscardedHeuristicCueStaffMeasure();
    }
    if (current.cuePlan.forcedCueLayer && !current.cuePlan.detectedCueLayers.contains(*current.cuePlan.forcedCueLayer)) {
        logDiscardedCueLayerFrame(*current.cuePlan.forcedCueLayer);
    }
}

std::optional<int> MnxMusxMapping::mnxPartStaffFromStaff(StaffCmper staff) const
{
    const auto it = std::find(currPartStaves.begin(), currPartStaves.end(), staff);
    if (it == currPartStaves.end()) {
        return std::nullopt;
    }
    return static_cast<int>(std::distance(currPartStaves.begin(), it) + 1);
}

std::optional<std::string> MnxMusxMapping::partForStaffAt(StaffCmper staff, MeasCmper measure) const
{
    const auto it = staffPartTimeline.find(staff);
    if (it == staffPartTimeline.end()) {
        return std::nullopt;
    }
    const auto next = it->second.upper_bound(measure);
    if (next == it->second.begin()) {
        return std::nullopt;
    }
    return std::prev(next)->second;
}

std::string mnxPartDisplayName(const MnxMusxMappingPtr&, const mnxdom::Part& part)
{
    const std::string partId = part.id_or(std::to_string(part.calcArrayIndex()));
    if (part.name() && !part.name().value().empty()) {
        return part.name().value() + " (" + partId + ")";
    }
    return "Part " + std::to_string(part.calcArrayIndex() + 1) + " (" + partId + ")";
}

std::string mnxPartDisplayName(const MnxMusxMappingPtr& context, const std::string& partId)
{
    auto parts = context->mnxDocument->parts();
    for (size_t partIndex = 0; partIndex < parts.size(); ++partIndex) {
        auto part = parts[partIndex];
        if (part.id() && part.id().value() == partId) {
            return mnxPartDisplayName(context, part);
        }
    }
    return partId;
}

std::string mnxPartDisplayList(const MnxMusxMappingPtr& context, const std::vector<std::string>& partIds)
{
    std::string result;
    for (size_t i = 0; i < partIds.size(); ++i) {
        if (i > 0) {
            result += ", ";
        }
        result += mnxPartDisplayName(context, partIds[i]);
    }
    return result;
}

static void createMnx(const MnxMusxMappingPtr& context)
{
    auto& mnxDocument = context->mnxDocument;
    auto mnx = mnxDocument->mnx();
    auto support = mnx.ensure_support();
    support.set_useBeams(true);
    support.set_useLyricExtenders(true);

    auto client = mnx.ensure_mnxdom().ensure_client();
    client.set_name(DENIGMA_NAME);
    client.set_version(DENIGMA_VERSION);
    client.set_commit(gitCommit());

    const auto inputFilePath =
        context->sourceFormat == FormatId::Mus ? context->denigmaContext->inputFilePath : unwrappedInputPath(context->denigmaContext->inputFilePath);
    auto source = mnx.ensure_mnxdom().ensure_source();
    const std::u8string sourceFormat = context->sourceFormat == FormatId::Mus ? u8"mus" : utils::normalizedPathExtension(inputFilePath);
    source.set_format(sourceFormat.empty() ? std::string("unknown") : utils::utf8ToString(sourceFormat));
    if (!inputFilePath.empty()) {
        source.set_filename(utils::pathToString(inputFilePath.filename()));
    }
}

static void createScores(const MnxMusxMappingPtr& context)
{
    auto& mnxDocument = context->mnxDocument;
    auto* const gapCollector = gapCollectorFor(context);
    std::vector<size_t> pageCounts;
    for (const auto& linkedPart : context->musxParts) {
        auto partGlobals = context->document->getOthers()->get<others::PartGlobals>(linkedPart->getCmper(), MUSX_GLOBALS_CMPER);
        // This name is written into the MNX file, so it keeps proper accidental glyphs and its own
        // fallback. calcLinkedPartDisplayName is deliberately not used here: that helper exists for
        // filenames and log messages, where ASCII is the rule.
        auto mnxScore = mnxDocument->ensure_scores().append(linkedPart->getName(EnigmaString::AccidentalStyle::Unicode));
        mnxDocument->assignId(mnxScore, core::calcScoreId(linkedPart->getCmper()));
        if (mnxScore.name().empty()) {
            mnxScore.set_name(linkedPart->isScore() ? std::string("Score") : std::string("Part ") + std::to_string(linkedPart->getCmper()));
        }
        mnxScore.set_layout(calcSystemLayoutId(linkedPart, linkedPart->calcScrollViewCmper()));
        processExpressionsForScore(context, linkedPart);
        for (const auto& [startMeasure, mmRest] : context->multimeasureRests.at(linkedPart->getCmper()).rests()) {
            auto mnxMmRest = mnxScore.ensure_multimeasureRests().append(core::calcGlobalMeasureId(startMeasure), mmRest.length);
            if (gapCollector && mmRest.usesSymbols) {
                const auto mmRestId = core::calcMultimeasureRestId(linkedPart->getCmper(), startMeasure);
                mnxDocument->assignId(mnxMmRest, mmRestId);
                gapCollector->add({mmRestId, std::nullopt, std::nullopt}, classify::MultimeasureRestSymbolsGap{}, classify::GapExtent::Partial);
            }
            if (mmRest.label) {
                mnxMmRest.set_label(*mmRest.label);
            } else if (!mmRest.hasVisibleNumber) {
                mnxMmRest.set_label("");
            }
        }
        // Pages describe which systems fall where, which an uncalculated layout never resolved.
        // createLayouts already reported this part and omitted its per-system layouts.
        auto pages = linkedPart->isLayoutCalculated() ? context->document->getOthers()->getArray<others::Page>(linkedPart->getCmper())
                                                      : MusxInstanceList<others::Page>(context->document, linkedPart->getCmper());
        std::optional<SystemCmper> lastSystemId;
        for (size_t x = pages.size(); x > 0 && !lastSystemId; x--) {
            if (!pages[x - 1]->isBlank()) {
                lastSystemId = pages[x - 1]->lastSystemId;
            }
        }
        for (size_t x = 0; x < pages.size(); x++) {
            auto mnxPage = mnxScore.ensure_pages().append();
            auto page = pages[x];
            const auto pageId = core::calcPageId(linkedPart->getCmper(), page->getCmper());
            mnxDocument->assignId(mnxPage, pageId);
            if (gapCollector) {
                gapCollector->add({pageId, std::nullopt, std::nullopt}, classify::PageFormatGap{page});
            }
            auto mnxSystems = mnxPage.systems();
            if (!page->isBlank() && page->lastSystemId.has_value()) {
                for (SystemCmper sysId = page->firstSystemId; sysId <= page->lastSystemId.value(); sysId++) {
                    auto system = context->document->getOthers()->get<others::StaffSystem>(linkedPart->getCmper(), sysId);
                    if (!system) {
                        throw std::logic_error("System " + std::to_string(sysId) + " on page " + std::to_string(page->getCmper()) + " in part "
                                               + linkedPart->getName() + " does not exist.");
                    }
                    auto mnxSystem = mnxSystems.append(core::calcGlobalMeasureId(system->startMeas));
                    const auto systemId = core::calcSystemId(linkedPart->getCmper(), sysId);
                    mnxDocument->assignId(mnxSystem, systemId);
                    if (gapCollector) {
                        gapCollector->add({systemId, std::nullopt, std::nullopt}, classify::SystemFormatGap{system});
                    }
                    mnxSystem.set_layout(calcSystemLayoutId(linkedPart, sysId));
                    createSystemStaffChanges(context, mnxSystem, linkedPart, system, calcMnxSystemEndMeas(context, system, sysId == lastSystemId));
                }
            }
        }
        pageCounts.push_back(pages.size());
        if (partGlobals && !partGlobals->showTransposed) {
            mnxScore.set_useWritten(true);
        }
    }
    processPageTexts(context, pageCounts);
}

static std::unique_ptr<mnxdom::Document> createMnxDocument(const CommandInputData& inputData, const DenigmaContext& denigmaContext)
{
    auto document = denigma::createMusxDocument<MusxReader>(inputData, denigmaContext);
    if (auto* const gapCollector = denigmaContext.gapCollector) {
        gapCollector->retainDocument(document);
    }
    auto context = std::make_shared<MnxMusxMapping>(denigmaContext, document);
    context->sourceFormat = inputData.sourceFormat;
    // Every id is assigned with Document::assignId, which maps it as it is set. Export can then look objects up
    // by id through getEntityMap, before validation rebuilds the mapping from the finished document.
    context->mnxDocument = std::make_unique<mnxdom::Document>();
    context->musxParts = others::PartDefinition::getInUserOrder(document);
    for (const auto& linkedPart : context->musxParts) {
        context->multimeasureRests.try_emplace(linkedPart->getCmper(), document, linkedPart->getCmper());
    }
    MusxLoggerScope mnxMusxLogger(makeMusxLogCallback(context));

    createMnx(context);
    createParts(context);
    createGlobal(context); // must come after createParts: global content refers to part ids
    createPerformers(context); // must come after createGlobal: it reads the global measures
    finalizeEntryTargets(context); // must precede finalizeJumpTies, which reads the ties
    finalizeArpeggios(context);
    finalizeJumpTies(context);
    finalizeSmartShapeGaps(context);
    createLayouts(context); // must come after createParts
    createScores(context); // must come after createLayouts
    if (context->discardedCueFrames > 0) {
        denigmaContext.logMessage(
            LogMsg() << "discarded " << context->discardedCueFrames << " cue frames because MNX does not currently support cues.",
            MessageSeverity::Verbose);
    }
    if (context->discardedZeroLengthTuplets > 0) {
        denigmaContext.logMessage(LogMsg() << "discarded the entries of " << context->discardedZeroLengthTuplets
                                           << " zero-length tuplets because MNX cannot represent them.",
            MessageSeverity::Warning);
    }
    return std::move(context->mnxDocument);
}

static void validateMnxDocument(const mnxdom::Document& mnxDocument, const DenigmaContext& denigmaContext)
{
    if (!denigmaContext.noValidate) {
        denigmaContext.logMessage(LogMsg() << "Validation starting.", MessageSeverity::Verbose);
        const auto validateResult = mnxdom::validation::schemaValidate(mnxDocument, {.collectIds = true, .jsonSchema = denigmaContext.mnxSchema});
        if (!validateResult) {
            denigmaContext.logMessage(LogMsg() << "Schema validation errors:", MessageSeverity::Warning);
            for (const auto& error : validateResult.errors) {
                denigmaContext.logMessage(LogMsg() << "    " << error.to_string(), MessageSeverity::Warning);
            }
        } else {
            denigmaContext.logMessage(LogMsg() << "Schema validation succeeded.");
            const auto semanticResult = mnxdom::validation::semanticValidate(mnxDocument, validateResult.ids.value());
            // Semantic findings are logged one level below their mnxdom severity.
            if (!semanticResult.warnings.empty()) {
                denigmaContext.logMessage(LogMsg() << "Semantic validation warnings:", MessageSeverity::Info);
                for (const auto& warning : semanticResult.warnings) {
                    denigmaContext.logMessage(LogMsg() << "    " << warning.to_string(4), MessageSeverity::Info);
                }
            }
            if (!semanticResult) {
                denigmaContext.logMessage(LogMsg() << "Semantic validation errors:", MessageSeverity::Warning);
                for (const auto& error : semanticResult.errors) {
                    denigmaContext.logMessage(LogMsg() << "    " << error.to_string(4), MessageSeverity::Warning);
                }
            } else {
                size_t layoutSize = mnxDocument.layouts() ? mnxDocument.layouts().value().size() : 0;
                denigmaContext.logMessage(LogMsg() << "Semantic validation complete (" << mnxDocument.global().measures().size() << " measures, "
                                                   << mnxDocument.parts().size() << " parts, " << layoutSize << " layouts).");
            }
        }
    }
}

static void writeMnxDocumentJson(std::ostream& output, const mnxdom::Document& mnxDocument, const DenigmaContext& denigmaContext)
{
    output << mnxDocument.root().dump(denigmaContext.indentSpaces.value_or(-1));
}

void exportJson(std::ostream& output, const CommandInputData& inputData, const DenigmaContext& denigmaContext)
{
    MusxLoggerScope musxLogger(makeMusxLogCallback(denigmaContext));
    auto mnxDocument = createMnxDocument(inputData, denigmaContext);
    validateMnxDocument(*mnxDocument, denigmaContext);
    writeMnxDocumentJson(output, *mnxDocument, denigmaContext);
}

void exportJson(const std::filesystem::path& outputPath, const CommandInputData& inputData, const DenigmaContext& denigmaContext)
{
    if (denigmaContext.forTestOutput()) {
        denigmaContext.logMessage(LogMsg() << "Converting to " << utils::asUtf8Bytes(outputPath));
        return;
    }
    if (!denigmaContext.validatePathsAndOptions(outputPath)) {
        return;
    }

    std::ofstream output;
    output.exceptions(std::ofstream::failbit | std::ofstream::badbit);
    output.open(outputPath, std::ios::out | std::ios::binary);
    exportJson(output, inputData, denigmaContext);
    output.close();
}

void exportMnx(const std::filesystem::path& outputPath, const CommandInputData& inputData, const DenigmaContext& denigmaContext)
{
    // for now mnx and json both export as JSON text files.
    // the final plan is that the Mnx export will export a zip archive, similar to mxl for musicxml
    exportJson(outputPath, inputData, denigmaContext);
}

} // namespace detail
} // namespace mnx
} // namespace formats
} // namespace denigma
