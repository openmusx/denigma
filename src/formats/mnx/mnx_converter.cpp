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
#include "denigma/formats/mnx.h"

#include <filesystem>
#include <memory>
#include <vector>

#include "formats/enigmaxml/enigmaxml.h"
#include "input/input.h"
#include "mnx.h"
#include "utils/stringutils.h"

namespace denigma {
namespace formats {
namespace mnx {

namespace {

DenigmaContext makeMnxContext(const Options& options, const std::filesystem::path& defaultSourceName)
{
    DenigmaContext context(DENIGMA_NAME);
    context.inputFilePath = options.common.sourceName.empty() ? defaultSourceName : utils::utf8ToPath(options.common.sourceName);
    context.musResources = options.common.musResources;
    context.noValidate = !options.common.validate;
    context.verbose = options.common.verbose;
    context.quiet = options.common.quiet;
    context.dropUnknownArticulations = options.common.dropUnknownArticulations;
    context.indentSpaces = options.indentSpaces;
    context.cueLayer = options.cueLayer;
    context.mnxSchema = options.schema;
    context.includeTempoTool = options.includeTempoTool;
    context.mnxSplitInstruments = options.splitInstruments;
    context.gapCollector = options.common.gapCollector;
    return context;
}

ConversionResult convertDocumentInput(std::span<const std::byte> input, std::ostream& output, const Options& options, FormatId sourceFormat)
{
    ConversionResult result;
    Buffer buffer;
    buffer.reserve(input.size());
    for (const std::byte value : input) {
        buffer.push_back(static_cast<char>(value));
    }

    auto context = makeMnxContext(options, (sourceFormat == FormatId::Mus ? "input.mus" : "input.enigmaxml"));
    context.logCallback = options.common.logCallback;
    context.conversionResult = &result;
    MusxLoggerScope musxLogger(makeMusxLogCallback(context));

    try {
        const CommandInputData inputData{std::move(buffer), std::nullopt, {}, sourceFormat};
        detail::exportJson(output, inputData, context);
    } catch (const std::exception& ex) {
        context.logMessage(LogMsg() << "unable to convert Finale input to MNX JSON", MessageSeverity::Error);
        context.logMessage(LogMsg() << " (exception: " << ex.what() << ")", MessageSeverity::Error);
    }
    return result;
}

} // namespace

ConversionResult EnigmaXmlToMnxJsonConverter::convert(std::span<const std::byte> input, std::ostream& output, const Options& options) const
{
    return convertDocumentInput(input, output, options, FormatId::EnigmaXml);
}

ConversionResult EnigmaXmlToMnxJsonConverter::convert(std::span<const std::byte> input, std::ostream& output, const ConversionRequest& request) const
{
    return convert(input, output, optionsFromRequest<Options>(request, "EnigmaXmlToMnxJsonConverter"));
}

ConversionResult MusxToMnxJsonConverter::convert(const IRandomAccessReader& input, std::ostream& output, const Options& options) const
{
    ConversionResult result;
    auto context = makeMnxContext(options, "input.musx");
    context.logCallback = options.common.logCallback;
    context.conversionResult = &result;
    MusxLoggerScope musxLogger(makeMusxLogCallback(context));

    try {
        const auto inputData = formats::enigmaxml::detail::extractMusxInputData(input, context);
        detail::exportJson(output, inputData, context);
    } catch (const std::exception& ex) {
        context.logMessage(LogMsg() << "unable to convert MUSX to MNX JSON", MessageSeverity::Error);
        context.logMessage(LogMsg() << " (exception: " << ex.what() << ")", MessageSeverity::Error);
    }
    return result;
}

ConversionResult MusxToMnxJsonConverter::convert(const IRandomAccessReader& input, std::ostream& output, const ConversionRequest& request) const
{
    return convert(input, output, optionsFromRequest<Options>(request, "MusxToMnxJsonConverter"));
}

ConversionResult MusToMnxJsonConverter::convert(std::span<const std::byte> input, std::ostream& output, const Options& options) const
{
    return convertDocumentInput(input, output, options, FormatId::Mus);
}

ConversionResult MusToMnxJsonConverter::convert(std::span<const std::byte> input, std::ostream& output, const ConversionRequest& request) const
{
    return convert(input, output, optionsFromRequest<Options>(request, "MusToMnxJsonConverter"));
}

void registerConverters(ConverterRegistry& registry)
{
    registry.add(std::make_unique<EnigmaXmlToMnxJsonConverter>());
    registry.add(std::make_unique<MusToMnxJsonConverter>());
    registry.add(std::make_unique<MusxToMnxJsonConverter>());
}

int schemaVersion()
{
    return mnxdom::getMnxSchemaVersion();
}

} // namespace mnx
} // namespace formats
} // namespace denigma
