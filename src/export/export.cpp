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
#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "denigma/formats/mnx.h"
#include "denigma/formats/mss.h"
#include "denigma/formats/musicxml.h"
#include "denigma/formats/svg.h"
#include "denigma/gap_report.h"
#include "export/export.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "input/input.h"
#include "utils/stringutils.h"
#include "utils/textmetrics.h"

namespace denigma {

namespace {

CommonOptions makeCommonOptions(const DenigmaContext& denigmaContext)
{
    CommonOptions options;
    options.sourceName = utils::pathToString(denigmaContext.inputFilePath);
    options.musResources = denigmaContext.musResources;
    options.validate = !denigmaContext.noValidate;
    options.verbose = denigmaContext.verbose;
    options.quiet = denigmaContext.quiet;
    options.allFontsAvailable = denigmaContext.allFontsAvailable;
    options.dropUnknownArticulations = denigmaContext.dropUnknownArticulations;
    options.logCallback = [&denigmaContext](
                              MessageSeverity severity, std::string_view message) { denigmaContext.logMessage(LogMsg() << message, severity); };
    return options;
}

formats::mnx::Options makeMnxOptions(const DenigmaContext& denigmaContext)
{
    formats::mnx::Options options;
    options.common = makeCommonOptions(denigmaContext);
    options.indentSpaces = denigmaContext.indentSpaces;
    options.cueLayer = denigmaContext.cueLayer;
    options.schema = denigmaContext.mnxSchema;
    options.includeTempoTool = denigmaContext.includeTempoTool;
    options.splitInstruments = denigmaContext.mnxSplitInstruments;
    return options;
}

formats::musicxml::Options makeMusicXmlOptions(const DenigmaContext& denigmaContext)
{
    formats::musicxml::Options options;
    options.common = makeCommonOptions(denigmaContext);
    options.includeTempoTool = denigmaContext.includeTempoTool;
    options.useFinaleRestPosition = denigmaContext.useFinaleRestPosition;
    options.pitchDisplayMode = denigmaContext.pitchDisplayMode;
    options.cueLayer = denigmaContext.cueLayer;
    options.allPartsAndScore = denigmaContext.allPartsAndScore;
    options.partName = denigmaContext.partName;
    return options;
}

formats::mss::Options makeMssOptions(const DenigmaContext& denigmaContext)
{
    formats::mss::Options options;
    options.common = makeCommonOptions(denigmaContext);
    options.allPartsAndScore = denigmaContext.allPartsAndScore;
    options.partName = denigmaContext.partName;
    return options;
}

formats::svg::Options makeSvgOptions(const DenigmaContext& denigmaContext)
{
    formats::svg::Options options;
    options.common = makeCommonOptions(denigmaContext);
    switch (denigmaContext.svgUnit) {
    case musx::util::SvgConvert::SvgUnit::None: options.unit = formats::svg::Unit::None; break;
    case musx::util::SvgConvert::SvgUnit::Pixels: options.unit = formats::svg::Unit::Pixels; break;
    case musx::util::SvgConvert::SvgUnit::Points: options.unit = formats::svg::Unit::Points; break;
    case musx::util::SvgConvert::SvgUnit::Picas: options.unit = formats::svg::Unit::Picas; break;
    case musx::util::SvgConvert::SvgUnit::Centimeters: options.unit = formats::svg::Unit::Centimeters; break;
    case musx::util::SvgConvert::SvgUnit::Millimeters: options.unit = formats::svg::Unit::Millimeters; break;
    case musx::util::SvgConvert::SvgUnit::Inches: options.unit = formats::svg::Unit::Inches; break;
    }
    options.scale = denigmaContext.svgScale;
    options.usePageScale = denigmaContext.svgUsePageScale;
    options.shapeDefs.reserve(denigmaContext.svgShapeDefs.size());
    for (const auto shapeDef : denigmaContext.svgShapeDefs) {
        options.shapeDefs.push_back(static_cast<int>(shapeDef));
    }
    return options;
}

std::span<const std::byte> preparedInputBytes(const CommandInputData& inputData)
{
    return std::as_bytes(std::span(inputData.primaryBuffer.data(), inputData.primaryBuffer.size()));
}

void exportMnxJsonWithAdapter(const std::filesystem::path& outputPath, const CommandInputData& inputData, const DenigmaContext& denigmaContext)
{
#ifdef DENIGMA_TEST
    if (denigmaContext.forTestOutput()) {
        denigmaContext.logMessage(LogMsg() << "Converting to " << utils::asUtf8Bytes(outputPath));
        return;
    }
#endif
    if (!denigmaContext.validatePathsAndOptions(outputPath)) {
        return;
    }

    ConverterRegistry registry;
    formats::mnx::registerConverters(registry);
    const auto* converter = registry.find(inputData.sourceFormat, FormatId::MnxJson);
    if (!converter) {
        throw std::logic_error("MNX JSON converter is not registered.");
    }

    std::ofstream output;
    output.exceptions(std::ofstream::failbit | std::ofstream::badbit);
    output.open(outputPath, std::ios::out | std::ios::binary);

    auto options = makeMnxOptions(denigmaContext);
    classify::GapCollector gapCollector;
    if (denigmaContext.writeGapReport) {
        options.common.gapCollector = &gapCollector;
    }
    converter->convert(preparedInputBytes(inputData), output, ConversionRequest{&options});
    output.close();

    if (denigmaContext.writeGapReport) {
        const bool written = withGapReport(gapCollector, [&]<typename Writer>(const Writer& writer) {
            auto gapReportPath = outputPath;
            gapReportPath += ".gaps.json";
            if (denigmaContext.validatePathsAndOptions(gapReportPath)) {
                std::ofstream gapReport;
                gapReport.exceptions(std::ofstream::failbit | std::ofstream::badbit);
                gapReport.open(gapReportPath, std::ios::out | std::ios::binary);
                gapReport << writer.serialize(
                    {{DENIGMA_NAME, DENIGMA_VERSION, gitCommit()}, textmetrics::makeSvgGlyphMetricsCallback(denigmaContext)});
            }
        });
        if (!written) {
            denigmaContext.logMessage(
                LogMsg() << "This build of " << DENIGMA_NAME << " does not include gap report support; --gap-report is ignored.",
                MessageSeverity::Warning);
        }
    }
}

void exportMusicXmlWithAdapter(const std::filesystem::path& outputPath, const CommandInputData& inputData, const DenigmaContext& denigmaContext)
{
#ifdef DENIGMA_TEST
    if (denigmaContext.forTestOutput()) {
        denigmaContext.logMessage(LogMsg() << "Converting to " << utils::asUtf8Bytes(outputPath));
        return;
    }
#endif

    ConverterRegistry registry;
    formats::musicxml::registerConverters(registry);
    const auto* converter = registry.findMultiOutput(inputData.sourceFormat, FormatId::MusicXml);
    if (!converter) {
        throw std::logic_error("MusicXML converter is not registered.");
    }

    size_t generatedCount = 0;
    const auto options = makeMusicXmlOptions(denigmaContext);
    converter->convert(
        preparedInputBytes(inputData),
        [&](std::string_view suggestedName, std::span<const std::byte> musicXmlData) {
            std::filesystem::path qualifiedOutputPath = outputPath;
            if (!suggestedName.empty()) {
                auto currExtension = qualifiedOutputPath.extension();
                qualifiedOutputPath.replace_extension(utils::stringToUtf8(suggestedName) + currExtension.u8string());
            }
            if (!denigmaContext.validatePathsAndOptions(qualifiedOutputPath)) {
                return;
            }
            std::ofstream output;
            output.exceptions(std::ofstream::failbit | std::ofstream::badbit);
            output.open(qualifiedOutputPath, std::ios::out | std::ios::binary);
            output.write(reinterpret_cast<const char*>(musicXmlData.data()), static_cast<std::streamsize>(musicXmlData.size()));
            output.close();
            ++generatedCount;
        },
        ConversionRequest{&options});

    if (generatedCount == 0) {
        denigmaContext.logMessage(LogMsg() << "No MusicXML files were written.", MessageSeverity::Warning);
    }
}

void exportMssWithAdapter(const std::filesystem::path& outputPath, const CommandInputData& inputData, const DenigmaContext& denigmaContext)
{
#ifdef DENIGMA_TEST
    if (denigmaContext.forTestOutput()) {
        denigmaContext.logMessage(LogMsg() << "Converting to " << utils::asUtf8Bytes(outputPath));
        return;
    }
#endif

    ConverterRegistry registry;
    formats::mss::registerConverters(registry);
    const auto* converter = registry.findMultiOutput(inputData.sourceFormat, FormatId::MssXml);
    if (!converter) {
        throw std::logic_error("MSS converter is not registered.");
    }

    size_t generatedCount = 0;
    const auto options = makeMssOptions(denigmaContext);
    converter->convert(
        preparedInputBytes(inputData),
        [&](std::string_view suggestedName, std::span<const std::byte> mssData) {
            std::filesystem::path qualifiedOutputPath = outputPath;
            if (!suggestedName.empty()) {
                auto currExtension = qualifiedOutputPath.extension();
                qualifiedOutputPath.replace_extension(utils::stringToUtf8(suggestedName) + currExtension.u8string());
            }
            if (!denigmaContext.validatePathsAndOptions(qualifiedOutputPath)) {
                return;
            }
            std::ofstream output;
            output.exceptions(std::ofstream::failbit | std::ofstream::badbit);
            output.open(qualifiedOutputPath, std::ios::out | std::ios::binary);
            output.write(reinterpret_cast<const char*>(mssData.data()), static_cast<std::streamsize>(mssData.size()));
            output.close();
            ++generatedCount;
        },
        ConversionRequest{&options});

    if (generatedCount == 0) {
        denigmaContext.logMessage(LogMsg() << "No MSS files were written.", MessageSeverity::Warning);
    }
}

std::filesystem::path appendSvgShapeSuffix(const std::filesystem::path& outputPath, int shapeCmper)
{
    std::filesystem::path result = outputPath;
    auto extension = outputPath.extension().u8string();
    if (extension.empty()) {
        extension.push_back(u8'.');
        extension.append(SVG_EXTENSION);
    }
    const auto stem = outputPath.stem().u8string();
    result.replace_filename(std::filesystem::path(stem + utils::stringToUtf8(".shape-" + std::to_string(shapeCmper)) + extension));
    return result;
}

std::filesystem::path resolveSvgOutputPath(const std::filesystem::path& outputPath, int shapeCmper, bool outputIsFilename, bool multipleShapes)
{
    if (!outputIsFilename || multipleShapes) {
        return appendSvgShapeSuffix(outputPath, shapeCmper);
    }
    return outputPath;
}

int shapeCmperFromSuggestedSvgName(std::string_view suggestedName)
{
    const std::string suggestedNameString(suggestedName);
    constexpr std::string_view prefix = "shape-";
    constexpr std::string_view suffix = ".svg";
    if (suggestedNameString.rfind(prefix, 0) != 0 || suggestedNameString.size() <= prefix.size() + suffix.size()
        || !suggestedNameString.ends_with(suffix)) {
        return 0;
    }
    return std::stoi(suggestedNameString.substr(prefix.size(), suggestedNameString.size() - prefix.size() - suffix.size()));
}

void exportSvgWithAdapter(const std::filesystem::path& outputPath, const CommandInputData& inputData, const DenigmaContext& denigmaContext)
{
#ifdef DENIGMA_TEST
    if (denigmaContext.forTestOutput()) {
        denigmaContext.logMessage(LogMsg() << "Converting to " << utils::asUtf8Bytes(outputPath));
        return;
    }
#endif

    ConverterRegistry registry;
    formats::svg::registerConverters(registry);
    const auto* converter = registry.findMultiOutput(inputData.sourceFormat, FormatId::Svg);
    if (!converter) {
        throw std::logic_error("SVG converter is not registered.");
    }

    struct PendingSvg
    {
        int shapeCmper{};
        std::string data;
    };

    std::vector<PendingSvg> pendingSvgs;
    const auto options = makeSvgOptions(denigmaContext);
    converter->convert(
        preparedInputBytes(inputData),
        [&](std::string_view suggestedName, std::span<const std::byte> svgData) {
            std::string data;
            data.resize(svgData.size());
            std::memcpy(data.data(), svgData.data(), svgData.size());
            pendingSvgs.push_back(PendingSvg{shapeCmperFromSuggestedSvgName(suggestedName), std::move(data)});
        },
        ConversionRequest{&options});

    const bool multipleShapes = pendingSvgs.size() > 1;
    size_t generatedCount = 0;
    for (const auto& pendingSvg : pendingSvgs) {
        const auto resolvedOutputPath = resolveSvgOutputPath(outputPath, pendingSvg.shapeCmper, denigmaContext.outputIsFilename, multipleShapes);
        if (!denigmaContext.validatePathsAndOptions(resolvedOutputPath)) {
            continue;
        }
        std::ofstream output;
        output.exceptions(std::ofstream::failbit | std::ofstream::badbit);
        output.open(resolvedOutputPath, std::ios::out | std::ios::binary);
        output.write(pendingSvg.data.data(), static_cast<std::streamsize>(pendingSvg.data.size()));
        output.close();
        ++generatedCount;
    }

    if (generatedCount == 0) {
        denigmaContext.logMessage(LogMsg() << "No SVG files were written.", MessageSeverity::Warning);
    }
}

} // namespace

// Input format processors
constexpr auto inputProcessors = []() {
    struct InputProcessor
    {
        std::u8string_view extension;
        CommandInputData (*processor)(const std::filesystem::path&, const DenigmaContext&);
    };

    return std::to_array<InputProcessor>({
        {MUSX_EXTENSION, formats::enigmaxml::detail::extractMusxInputData},
        {ENIGMAXML_EXTENSION, formats::enigmaxml::detail::readEnigmaXmlInputData},
        {ENIGMAXML_ZIP_EXTENSION, formats::enigmaxml::detail::readZippedEnigmaXmlInputData},
    });
}();

// Output format processors
constexpr auto outputProcessors = []() {
    struct OutputProcessor
    {
        std::u8string_view extension;
        void (*processor)(const std::filesystem::path&, const CommandInputData&, const DenigmaContext&);
    };

    return std::to_array<OutputProcessor>({
        {MUSX_EXTENSION, formats::enigmaxml::detail::writeMusxForCli},
        {ENIGMAXML_EXTENSION, formats::enigmaxml::detail::writeEnigmaXml},
        {MSS_EXTENSION, exportMssWithAdapter},
        {SVG_EXTENSION, exportSvgWithAdapter},
        {MNX_EXTENSION, exportMnxJsonWithAdapter},
        {JSON_EXTENSION, exportMnxJsonWithAdapter},
        {MUSICXML_EXTENSION, exportMusicXmlWithAdapter},
    });
}();

int ExportCommand::showHelpPage(const std::string_view& programName, const std::string& indentSpaces) const
{
    std::string fullCommand = std::string(programName) + " " + std::string(commandName());
    // Print usage
    std::cout << indentSpaces << "Exports other formats from Finale files. This is the default command." << std::endl;
    std::cout << indentSpaces << "Currently it can export" << std::endl;
    std::cout << indentSpaces << "  musx:       Finale-readable musx file from enigmaxml" << std::endl;
    std::cout << indentSpaces << "  enigmaxml:  the internal xml representation of musx" << std::endl;
    std::cout << indentSpaces << "  mss:        the Styles format for MuseScore" << std::endl;
    std::cout << indentSpaces << "  svg:        Shape Designer shapes as SVG files" << std::endl;
    std::cout << indentSpaces << "  mnx:        MNX open standard files (currently in development)" << std::endl;
    std::cout << indentSpaces << "  musicxml:   MusicXML files (currently in development)" << std::endl;
    std::cout << indentSpaces << "Note: reverse export to musx is intended for small test cases" << std::endl;
    std::cout << indentSpaces << "      and does not restore ancillary files (for example embedded graphics or audio)." << std::endl;
    std::cout << std::endl;
    std::cout << indentSpaces << "Usage: " << fullCommand << " <input-pattern> [--output options]" << std::endl;
    std::cout << std::endl;
    std::cout << indentSpaces << "Specific options:" << std::endl;
    std::cout << indentSpaces << "  --all-fonts-available          Tells " << DENIGMA_NAME
              << " that every source font will be available when the output is read." << std::endl;
    std::cout << indentSpaces << "  --drop-unknown-artics          Leave out articulations whose symbol is not recognized." << std::endl;
    std::cout << indentSpaces << "  --smufl-rest-position          Shift non-floating whole rests to the SMuFL glyph-origin position (default)."
              << std::endl;
    std::cout << indentSpaces << "  --finale-rest-position         Preserve Finale's nominal position for non-floating whole rests." << std::endl;
    std::cout << indentSpaces << "  --pitch-display <preserve|written|concert>  Override pitch display (currently only applicable to MusicXML)."
              << std::endl;
    std::cout << indentSpaces << "  --cue-layer <1..4>              Treat entries in this Finale layer as cue material." << std::endl;
    std::cout << indentSpaces << "  --mnx-schema [file-path]        Validate against this json schema file rather than the embedded one."
              << std::endl;
    if (GAP_REPORT_AVAILABLE) {
        std::cout << indentSpaces << "  --gap-report                    Write an MNX gap report beside the output as <output>.gaps.json."
                  << std::endl;
    }
    std::cout << indentSpaces << "  --include-tempo-tool            Include tempo changes created with the Tempo Tool." << std::endl;
    std::cout << indentSpaces << "  --no-include-tempo-tool         Exclude tempo changes created with the Tempo Tool (default: exclude)."
              << std::endl;
    std::cout << indentSpaces << "  --pretty-print [indent-spaces]  Print human readable format (default: on, " << JSON_INDENT_SPACES
              << " indent spaces)." << std::endl;
    std::cout << indentSpaces << "  --no-pretty-print               Print compact json with no indentions or new lines." << std::endl;
    std::cout << indentSpaces << "  --shape-def <id[,id...]>        Export only specific ShapeDef cmper IDs (repeatable)." << std::endl;
    std::cout << indentSpaces << "  --svg-unit <none|px|pt|pc|cm|mm|in>  Unit suffix for SVG width/height (default: pt)." << std::endl;
    std::cout << indentSpaces << "  --svg-page-scale                Use page-format scaling for SVG output (default: off)." << std::endl;
    std::cout << indentSpaces << "  --no-svg-page-scale             Disable page-format scaling for SVG output (default)." << std::endl;
    std::cout << indentSpaces << "  --svg-scale <positive-float>    Extra SVG scaling multiplier (default: 1.0)." << std::endl;

    // Supported input formats
    std::cout << indentSpaces << "Supported input formats:" << std::endl;
    std::cout << indentSpaces << "  Legacy MUS scores (recognized by content, any filename; default output: MusicXML)" << std::endl;
    for (const auto& input : inputProcessors) {
        std::cout << indentSpaces << "  *." << utils::utf8ToString(input.extension);
        std::cout << describeDefaultInputFormat(defaultInputFormats(), input.extension);
        std::cout << std::endl;
    }
    std::cout << indentSpaces << std::endl;

    // Supported output formats
    std::cout << indentSpaces << "Supported output options:" << std::endl;
    CommandInputData defaultInput;
    defaultInput.originalFormat = InputFormat::Musx;
    for (const auto& output : outputProcessors) {
        std::cout << indentSpaces << "  --" << utils::utf8ToString(output.extension) << " [optional filepath, relative to current directory]";
        if (output.extension == defaultOutputFormat({}, defaultInput)) {
            std::cout << " (default output format)";
        }
        std::cout << std::endl;
    }
    std::cout << std::endl;

    // Example usage
    std::cout << indentSpaces << "Examples:" << std::endl;
    std::cout << indentSpaces << "  " << fullCommand << " input.musx" << std::endl;
    std::cout << indentSpaces << "  " << fullCommand << " input.musx --enigmaxml output.enigmaxml -mss" << std::endl;
    std::cout << indentSpaces << "  " << fullCommand << " input.enigmaxml --mss --part" << std::endl;
    std::cout << indentSpaces << "  " << fullCommand << " myfolder --mss exports/mss --all-parts --recursive" << std::endl;
    std::cout << indentSpaces << "  " << fullCommand << " input.enigmaxml.zip --mnx exports" << std::endl;
    std::cout << indentSpaces << "  " << fullCommand << " input.enigmaxml --mnx --mss" << std::endl;
    std::cout << indentSpaces << "  " << fullCommand << " input.enigmaxml --musicxml" << std::endl;
    std::cout << indentSpaces << "  " << fullCommand << " input.musx --svg --shape-def 3,7 --svg-unit px" << std::endl;

    return 1;
}

bool ExportCommand::canProcess(const std::filesystem::path& inputPath, const DenigmaContext& context) const
{
    try {
        const auto buffer = readInputBytes(inputPath);
        const auto bytes = std::as_bytes(std::span(buffer));
        if (recognizeMus(bytes) == finale_mus_reader::MusRecognition::Damaged) {
            context.logMessage(LogMsg() << "Skipping damaged legacy Finale file: " << utils::asUtf8Bytes(inputPath), MessageSeverity::Warning);
            return false;
        }
        resolveInputFormat(bytes, inputPath);
        return true;
    } catch (const std::ios_base::failure& error) {
        context.logMessage(LogMsg() << "Unable to examine " << utils::asUtf8Bytes(inputPath) << ": " << error.what(), MessageSeverity::Warning);
    } catch (const std::invalid_argument&) {
        context.logMessage(LogMsg() << "Skipping unsupported input: " << utils::asUtf8Bytes(inputPath), MessageSeverity::Verbose);
    }
    return false;
}

CommandInputData ExportCommand::processInput(const std::filesystem::path& inputPath, const DenigmaContext& denigmaContext) const
{
    MusxLoggerScope musxLogger(makeMusxLogCallback(denigmaContext));
#ifdef DENIGMA_TEST
    if (denigmaContext.forTestOutput()) {
        const auto key = inputFormatKey(inputPath);
        auto input = findProcessor(inputProcessors, key)(inputPath, denigmaContext);
        input.originalFormat = key == MUSX_EXTENSION            ? InputFormat::Musx
                               : key == ENIGMAXML_ZIP_EXTENSION ? InputFormat::ZippedEnigmaXml
                                                                : InputFormat::EnigmaXml;
        return input;
    }
#endif
    return prepareInput(inputPath, denigmaContext);
}

void ExportCommand::processOutput(const CommandInputData& inputData, const std::filesystem::path& outputPath, const std::filesystem::path&,
    const DenigmaContext& denigmaContext) const
{
    MusxLoggerScope musxLogger(makeMusxLogCallback(denigmaContext));
    if (inputData.sourceFormat == FormatId::Mus
        && (utils::pathExtensionEquals(outputPath, ENIGMAXML_EXTENSION) || utils::pathExtensionEquals(outputPath, MUSX_EXTENSION))) {
        throw std::invalid_argument("Legacy MUS input cannot be exported as EnigmaXML or MUSX.");
    }
    auto outputProcessor = findProcessor(outputProcessors, outputPath.extension().u8string());
    outputProcessor(outputPath, inputData, denigmaContext);
}

} // namespace denigma
