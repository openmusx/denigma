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
#include <filesystem>
#include <string>

#include "core/denigma.h"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace denigma;

TEST(Options, IncorrectOptions)
{
    {
        ArgList args = {};
        checkStderr("argv[0] is unavailable", [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "No arguments returns error"; });
    }
    {
        ArgList args = {DENIGMA_NAME};
        checkStderr("", [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "1 argument returns help page but no message"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "export"};
        checkStderr("Not enough arguments passed", [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "2 arguments return error"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "not-a-command", "input"};
        checkStderr("Input path input does not exist or is not a file or directory",
            [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "default command"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--bogus"};
        checkStderr("Unknown or misplaced option: --bogus",
            [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "unknown option before input should fail"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "--mss", "input.musx"};
        checkStderr("Unknown or misplaced option: --mss",
            [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "misplaced output option should fail"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input", "--xxx"};
        checkStderr("Unsupported format: ", [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid input format (none)"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input.yyy", "--xxx"};
        checkStderr("Unsupported format: yyy", [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid input format"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input.enigmaxml", "--xxx"};
        checkStderr("Unsupported format: xxx", [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid output format"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input.musx.zip", "--mnx"};
        checkStderr("Unsupported format: musx.zip",
            [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "zip wrapper is only supported around enigmaxml"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input.zip", "--mnx"};
        checkStderr(
            "Unsupported format: zip", [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "a bare zip is not an input format"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input.musx", "--svg", "--svg-unit", "yards"};
        checkStderr("Invalid value for --svg-unit: yards", [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid svg unit"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input.musx", "--svg", "--svg-scale", "0"};
        checkStderr("Invalid value for --svg-scale: 0 (must be > 0)",
            [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid svg scale"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input.musx", "--svg", "--svg-page-scale", "--svg-scale", "1.25"};
        checkStderr("Cannot combine --svg-scale with page-format scaling. Use --no-svg-page-scale with --svg-scale.",
            [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "svg scale conflicts with page scale"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--testing", "export", "input.musx", "--cue-layer", "5", "--mnx"};
        checkStderr("Invalid value for --cue-layer: 5 (must be 1..4)",
            [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid cue layer"; });
    }
}

TEST(Options, ParseOptions)
{
    {
        ArgList args = {DENIGMA_NAME, "export", "input.musx", "--mnx", "--gap-report"};
        DenigmaContext ctx(DENIGMA_NAME);
        ctx.parseOptions(args.argc(), args.argv());
        EXPECT_TRUE(ctx.writeGapReport);
    }
    {
        ArgList args = {DENIGMA_NAME, "--help"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 0);
        EXPECT_TRUE(ctx.showHelp);
        EXPECT_FALSE(ctx.logFilePath.has_value());
        checkStdout(std::string("Usage: ") + ctx.programName + " [<command>] <input-pattern> [--options]",
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "show help"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--about"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 0);
        EXPECT_TRUE(ctx.showAbout);
        EXPECT_FALSE(ctx.logFilePath.has_value());
        checkStdout({"MIT License", "mx MusicXML library", "Matthew James Briggs"},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "show help"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--version"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 0);
        EXPECT_TRUE(ctx.showVersion);
        EXPECT_FALSE(ctx.logFilePath.has_value());
        checkStdout(std::string(ctx.programName) + " " + DENIGMA_VERSION,
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "show version"; });
    }
    {
        ArgList args = {DENIGMA_NAME, "--force", "export", "notAscii-其れ.musx"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[0])), "export");
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), "notAscii-其れ.musx");
        EXPECT_TRUE(ctx.overwriteExisting);
    }
    {
        static const std::string fileName = "notAscii-其れ.invalid";
        ArgList args = {DENIGMA_NAME, "export", fileName};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName) << "utf-8 encoding check";
        EXPECT_FALSE(ctx.logFilePath.has_value());
        checkStderr("Input path " + fileName + " does not exist",
            [&]() { EXPECT_NE(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid input format"; });
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName + ".musx") << "utf-8 encoding check";
        EXPECT_FALSE(ctx.logFilePath.has_value());
        checkStderr({"Extracting " + fileName + ".musx", "Writing", fileName + ".enigmaxml"},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid input format"; });
    }
    {
        static const std::string fileName = "notAscii-其れ";
        static const std::string subDir = "-exports";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--enigmaxml", subDir};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 4);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName + ".musx") << "utf-8 encoding check";
        EXPECT_FALSE(ctx.logFilePath.has_value());
        checkStderr({"Extracting " + fileName + ".musx", "Writing", subDir + DIRECTORY_SEP + fileName + ".enigmaxml"},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid input format"; });
    }
    {
        static const std::string fileName = "notAscii-其れ";
        static const std::string subDir = "-exports";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--mss", subDir};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 4);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName + ".musx") << "utf-8 encoding check";
        EXPECT_FALSE(ctx.logFilePath.has_value());
        checkStderr({"Extracting " + fileName + ".musx", "Converting", subDir + DIRECTORY_SEP + fileName + ".mss"},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "invalid input format"; });
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".enigmaxml"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName + ".enigmaxml") << "utf-8 encoding check";
        EXPECT_FALSE(ctx.logFilePath.has_value());
        checkStderr({"Reading " + fileName + ".enigmaxml", "Writing", fileName + ".musx"},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "default enigmaxml output format"; });
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".enigmaxml.zip"};
        // the zip wrapper resolves to enigmaxml, so the default output is musx under the unwrapped name
        checkStderr({"Reading " + fileName + ".enigmaxml.zip", "Writing", fileName + ".musx", "!" + fileName + ".enigmaxml.musx"},
            [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "default zipped enigmaxml output format"; });
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--svg", "--svg-scale", "1.25"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 3);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName + ".musx");
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[2])), "--svg");
        EXPECT_FALSE(ctx.svgUsePageScale);
        EXPECT_DOUBLE_EQ(ctx.svgScale, 1.25);
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--mnx", "--cue-layer", "4"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 3);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName + ".musx");
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[2])), "--mnx");
        ASSERT_TRUE(ctx.cueLayer.has_value());
        EXPECT_EQ(ctx.cueLayer.value(), 4);
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--musicxml", "--all-fonts-available"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 3);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName + ".musx");
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[2])), "--musicxml");
        EXPECT_TRUE(ctx.allFontsAvailable);
        EXPECT_FALSE(ctx.dropUnknownArticulations);
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--mnx", "--drop-unknown-artics"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 3);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[2])), "--mnx");
        EXPECT_TRUE(ctx.dropUnknownArticulations);
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--musicxml", "--smufl-rest-position"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 3);
        EXPECT_FALSE(ctx.useFinaleRestPosition);
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--musicxml", "--finale-rest-position"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 3);
        EXPECT_TRUE(ctx.useFinaleRestPosition);
    }
    {
        static const std::string fileName = "notAscii-其れ";
        ArgList args = {DENIGMA_NAME, "--testing", "export", fileName + ".musx", "--svg", "--shape-def", "3,5", "--shape-def", "5,7", "--svg-unit",
            "px", "--no-svg-page-scale", "--svg-scale", "1.25"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 3);
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[1])), fileName + ".musx");
        EXPECT_EQ(pathString(std::filesystem::path(newArgs[2])), "--svg");
        ASSERT_EQ(ctx.svgShapeDefs.size(), 3u);
        EXPECT_EQ(ctx.svgShapeDefs[0], 3);
        EXPECT_EQ(ctx.svgShapeDefs[1], 5);
        EXPECT_EQ(ctx.svgShapeDefs[2], 7);
        EXPECT_EQ(ctx.svgUnit, musx::util::SvgConvert::SvgUnit::Pixels);
        EXPECT_FALSE(ctx.svgUsePageScale);
        EXPECT_DOUBLE_EQ(ctx.svgScale, 1.25);
    }
}

TEST(Options, MassageOptions)
{
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--target", "MuseScore"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_TRUE(ctx.extendOttavasLeft);
        EXPECT_TRUE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_TRUE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--target", "doRico"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_TRUE(ctx.extendOttavasLeft);
        EXPECT_TRUE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_TRUE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--target", "lilypond"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_TRUE(ctx.extendOttavasLeft);
        EXPECT_FALSE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_TRUE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--target", "lilypond", "--no-refloat-rests"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_TRUE(ctx.extendOttavasLeft);
        EXPECT_FALSE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_FALSE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--no-refloat-rests"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_TRUE(ctx.extendOttavasLeft);
        EXPECT_TRUE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_FALSE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--no-extend-ottavas-left"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_FALSE(ctx.extendOttavasLeft);
        EXPECT_TRUE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_TRUE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--no-extend-ottavas-right"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_TRUE(ctx.extendOttavasLeft);
        EXPECT_FALSE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_TRUE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--no-refloat-rests"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_TRUE(ctx.extendOttavasLeft);
        EXPECT_TRUE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_FALSE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--no-extend-ottavas-left", "--no-extend-ottavas-right",
            "--no-fermata-whole-rests", "--no-refloat-rests", "--extend-ottavas-left"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_TRUE(ctx.extendOttavasLeft);
        EXPECT_FALSE(ctx.extendOttavasRight);
        EXPECT_FALSE(ctx.fermataWholeRests);
        EXPECT_FALSE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--no-extend-ottavas-left", "--no-extend-ottavas-right",
            "--no-fermata-whole-rests", "--no-refloat-rests", "--extend-ottavas-right"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_FALSE(ctx.extendOttavasLeft);
        EXPECT_TRUE(ctx.extendOttavasRight);
        EXPECT_FALSE(ctx.fermataWholeRests);
        EXPECT_FALSE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--no-extend-ottavas-left", "--no-extend-ottavas-right",
            "--no-fermata-whole-rests", "--no-refloat-rests", "--fermata-whole-rests"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_FALSE(ctx.extendOttavasLeft);
        EXPECT_FALSE(ctx.extendOttavasRight);
        EXPECT_TRUE(ctx.fermataWholeRests);
        EXPECT_FALSE(ctx.refloatRests);
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--no-extend-ottavas-left", "--no-extend-ottavas-right",
            "--no-fermata-whole-rests", "--no-refloat-rests", "--refloat-rests"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_FALSE(ctx.extendOttavasLeft);
        EXPECT_FALSE(ctx.extendOttavasRight);
        EXPECT_FALSE(ctx.fermataWholeRests);
        EXPECT_TRUE(ctx.refloatRests);
        EXPECT_FALSE(ctx.finaleFilePath.has_value());
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--finale-file"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        EXPECT_FALSE(ctx.finaleFilePath.has_value());
    }
    {
        static const std::string fileName = "notAscii-其れ.mxl";
        ArgList args = {DENIGMA_NAME, "--testing", "massage", fileName, "--finale-file", "parentƒ"};
        DenigmaContext ctx(DENIGMA_NAME);
        auto newArgs = ctx.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(newArgs.size(), 2);
        ASSERT_TRUE(ctx.finaleFilePath.has_value());
        EXPECT_EQ(pathString(ctx.finaleFilePath.value()), "parentƒ");
    }
}

TEST(Options, ForceOptionBeforeInputPattern)
{
    setupTestDataPaths();
    std::string inputFile = "notAscii-其れ";
    std::filesystem::path inputPath;
    copyInputToOutput(inputFile + ".musx", inputPath);

    {
        ArgList createArgs = {DENIGMA_NAME, "export", pathString(inputPath)};
        EXPECT_EQ(denigmaTestMain(createArgs.argc(), createArgs.argv()), 0) << "initial export for " << pathString(inputPath);
    }

    {
        ArgList forceArgs = {DENIGMA_NAME, "--force", "export", pathString(inputPath)};
        checkStderr({"Overwriting", inputFile + ".enigmaxml"},
            [&]() { EXPECT_EQ(denigmaTestMain(forceArgs.argc(), forceArgs.argv()), 0) << "force option before input pattern should overwrite"; });
    }
}

TEST(Options, PitchDisplay)
{
    using Mode = denigma::PitchDisplayMode;
    for (const auto& [value, expected] :
        std::vector<std::pair<std::string, Mode>>{{"preserve", Mode::Preserve}, {"written", Mode::Written}, {"concert", Mode::Concert}}) {
        ArgList args = {DENIGMA_NAME, "--pitch-display", value};
        DenigmaContext context(DENIGMA_NAME);
        context.parseOptions(args.argc(), args.argv());
        EXPECT_EQ(context.pitchDisplayMode, expected);
    }
    for (const auto* value : {"invalid", ""}) {
        ArgList args = {DENIGMA_NAME, "--pitch-display", value};
        DenigmaContext context(DENIGMA_NAME);
        EXPECT_THROW(context.parseOptions(args.argc(), args.argv()), std::invalid_argument);
    }
}

TEST(Options, MusicXmlPitchIgnoredForOtherOutputs)
{
    setupTestDataPaths();
    for (const auto* mode : {"preserve", "written", "concert"}) {
        for (const auto* output : {"--mnx", "--mss", "--enigmaxml"}) {
            ArgList args = {DENIGMA_NAME, "--testing", "export", "notAscii-其れ.musx", output, "--pitch-display", mode};
            checkStderr("!requires MusicXML", [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0); });
        }
        ArgList defaultArgs = {DENIGMA_NAME, "--testing", "export", "notAscii-其れ.musx", "--pitch-display", mode};
        checkStderr("!requires MusicXML", [&]() { EXPECT_EQ(denigmaTestMain(defaultArgs.argc(), defaultArgs.argv()), 0); });
        ArgList mixedArgs = {DENIGMA_NAME, "--testing", "export", "notAscii-其れ.musx", "--mnx", "--musicxml", "--pitch-display", mode};
        checkStderr("!requires MusicXML", [&]() { EXPECT_EQ(denigmaTestMain(mixedArgs.argc(), mixedArgs.argv()), 0); });
    }
}
