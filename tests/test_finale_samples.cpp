// Copyright (c) 2026 Robert G. Patterson
// SPDX-License-Identifier: MIT
#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "core/musx_reader.h"
#include "denigma/classify/jumps.h"
#include "denigma/classify/noteheads.h"
#include "formats/enigmaxml/enigmaxml.h"
#include "input/input.h"
#include "mnxdom.h"
#include "musicxml/musicxml_test.h"
#include "musx/musx.h"
#include "test_utils.h"
#include "gtest/gtest.h"

using namespace musx::dom;

// These tests read the tutorials and sample files distributed with Finale 27 from DENIGMA_FINALE_MUSIC_FILES_DIR,
// which tests/CMakeLists.txt sets. They skip when those files are not installed.

#define SKIP_UNLESS_FINALE_MUSIC_FILES(root)                                                                                                      \
    if ((root).empty() || !std::filesystem::is_directory(root)) {                                                                                 \
        GTEST_SKIP() << "Finale 27 Music Files not found at \"" << (root).string() << "\". Set DENIGMA_FINALE_MUSIC_FILES_DIR to run this test."; \
    }

namespace {

using denigma::classify::jump::Jump;

std::filesystem::path finaleMusicFilesDir()
{
    return std::filesystem::path(DENIGMA_FINALE_MUSIC_FILES_DIR);
}

// Text repeats in the installed files. Only these files have any, and none uses D.C., D.C. al Coda, D.S. al Fine
// or D.S. al Coda.
constexpr std::string_view braham = "Worksheets & Repertoire/Repertoire/Jazz/Braham Limehouse Blues.musx";
constexpr std::string_view matchingMix3 = "Worksheets & Repertoire/Worksheets/(5000) Terminology/5014 Matching mix 3.musx";
constexpr std::string_view matchingRepeats = "Worksheets & Repertoire/Worksheets/(5000) Terminology/5008 Matching repeats.musx";
constexpr std::string_view mozart = "Worksheets & Repertoire/Repertoire/Classical/Piano Keyboard/Mozart German Dance.musx";
constexpr std::string_view individualSymbols =
    "Worksheets & Repertoire/Worksheets/(6000) Games, Flash Cards, Fingerings/6400 Individual Flash Cards/6401 Individual Symbols.musx";
constexpr std::string_view threeBlindMice = "Worksheets & Repertoire/Repertoire/Rounds/Three Blind Mice.musx";

// Noteheads in the installed files. The hoedown's drum part uses an X notehead that a half note draws circled; the
// blues has notes whose notehead override is the regular notehead.
constexpr std::string_view housetopHoedown = "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Large Ensembles/Housetop Hoedown.musx";
constexpr std::string_view memphisBlues = "Worksheets & Repertoire/Repertoire/Jazz/Handy The Memphis Blues.musx";

// Drum kits in the installed files. These have the most percussion notes and note types.
constexpr std::string_view jingleBellsEnsemble = "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Large Ensembles/Jingle Bells.musx";
constexpr std::string_view tutorial10 = "Tutorials/Tutorial 10.musx";
// Kits whose playback devices give keys other than General MIDI, or do not list every note type.
constexpr std::string_view allenGenMixup = "Worksheets & Repertoire/Repertoire/Large Ensembles/Allen Gen Mixup USA.musx";
constexpr std::string_view heyTheresAMouse = "Worksheets & Repertoire/Repertoire/Large Ensembles/Rasmussen Hey Theres a Mouse.musx";

// Arpeggios in the installed files. Carol of the Bells rolls four chords with the Engraver Text T arpeggio arrows.
constexpr std::string_view carolOfTheBells = "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Guitar-Ukulele/Carol of the Bells.musx";

// Tablature in the installed files. These are the only ones with notes on a tablature staff: a guitar in standard
// tuning, and a ukulele with its re-entrant tuning, whose fourth string is above its third. The lute template shows
// its frets as letters.
constexpr std::string_view bachPreludeTab = "Worksheets & Repertoire/Repertoire/Classical/Instrumental/Bach Prelude in C (Guitar-TAB).musx";
constexpr std::string_view ukuleleSongbook = "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Guitar-Ukulele/Easy Holiday Ukulele Songbook.musx";
constexpr std::string_view luteTemplate = "Templates/Guitar Templates/Lute-French-English.musx";

DocumentPtr loadSample(const std::filesystem::path& path)
{
    denigma::DenigmaContext denigmaContext(DENIGMA_NAME);
    denigmaContext.inputFilePath = path;
    const denigma::MusxLoggerScope loggerScope(denigma::makeMusxLogCallback(denigmaContext));
    const auto inputData = denigma::formats::enigmaxml::detail::extractMusxInputData(path, denigmaContext);
    return denigma::createMusxDocument<denigma::MusxReader>(inputData, denigmaContext);
}

/// Finale's stored shape for a syllable's word extension, found from the shape's start rather than through the
/// entry assignment, which Finale does not always save.
MusxInstance<others::SmartShape> findWordExtensionShape(const DocumentPtr& document, const details::LyricAssign& assignment)
{
    for (const auto& shape : document->getOthers()->getAllSources<others::SmartShape>()) {
        if (shape->shapeType == others::SmartShape::ShapeType::WordExtension && shape->startLyricType == assignment.getLyricTextType()
            && shape->startLyricNum == assignment.lyricNumber && shape->startTermSeg->endPoint->entryNumber == assignment.getEntryNumber()) {
            return shape;
        }
    }
    return nullptr;
}

/// Whether Finale's automatic update of word extensions leaves the shape as it is, so that it need not be the
/// endpoint Finale's rule produces.
bool isWordExtensionShapeFrozen(const others::SmartShape& shape)
{
    constexpr Cmper frozenMarker = static_cast<Cmper>(-1);
    const auto& endAdjustment = shape.endTermSeg->endPointAdj;
    return shape.endLyricNum == frozenMarker || (endAdjustment && endAdjustment->active);
}

/// Copies an installed sample into the test output directory and exports it to MNX and MusicXML there, returning
/// the copy's path.
std::filesystem::path exportSample(const std::filesystem::path& root, std::string_view sample)
{
    const auto sourcePath = root / std::filesystem::path(sample);
    auto inputPath = getOutputPath() / "finale_samples" / sourcePath.filename();
    std::filesystem::create_directories(inputPath.parent_path());
    std::filesystem::copy(sourcePath, inputPath, std::filesystem::copy_options::overwrite_existing);
    ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--mnx", "--musicxml"};
    checkStderr({"Processing", pathString(inputPath.filename())},
        [&]() { EXPECT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << "export: " << pathString(inputPath); });
    return inputPath;
}

/// Calls @p visit with each note in @p mnx and the event that contains it.
template <typename Visitor>
void forEachMnxNote(const nlohmann::json& mnx, std::string_view notesKey, Visitor&& visit)
{
    for (const auto& part : mnx["parts"]) {
        for (const auto& measure : part["measures"]) {
            for (const auto& sequence : measure["sequences"]) {
                for (const auto& event : sequence["content"]) {
                    for (const auto& note : event.value(notesKey, nlohmann::json::array())) {
                        visit(event, note);
                    }
                }
            }
        }
    }
}

/// The MIDI key of a pitch from its step (0 for C to 6 for B), alteration and octave.
int midiKey(int step, int alter, int octave)
{
    constexpr int stepSemitones[] = {0, 2, 4, 5, 7, 9, 11};
    return 12 * (octave + 1) + stepSemitones[step] + alter;
}

/// The MIDI key of an MNX pitch object.
int mnxMidiKey(const nlohmann::json& pitch)
{
    const std::string step = pitch["step"];
    return midiKey(int(std::string_view("CDEFGAB").find(step[0])), pitch.value("alter", 0), pitch["octave"]);
}

/// One tablature note as string and fret.
using StringAndFret = std::pair<int, int>;

/// Adds to @p result the tablature notes of the first MusicXML part with a staff tuning, checking that each one's
/// open string, capo and fret sound its pitch.
void collectMusicXmlTablature(const mx::api::ScoreData& score, std::string_view sample, std::multiset<StringAndFret>& result)
{
    for (const auto& part : score.parts) {
        if (part.measures.empty() || part.measures.front().staves.empty()
            || denigma::test::musicxml::staffDetailsAtMeasureEnd(part.measures.front().staves.front()).staffTunings.empty()) {
            continue;
        }
        const int transposition = part.transposition ? part.transposition->chromatic : 0;
        std::map<int, int> lineKeys;
        int staffLines = 5;
        int capo = 0;
        for (size_t measureIndex = 0; measureIndex < part.measures.size(); ++measureIndex) {
            const auto& staff = part.measures[measureIndex].staves.front();
            const auto staffDetails = denigma::test::musicxml::staffDetailsAtMeasureEnd(staff);
            if (staffDetails.staffLines.value_or(0) > 0) {
                staffLines = *staffDetails.staffLines;
            }
            for (const auto& tuning : staffDetails.staffTunings) {
                lineKeys[tuning.line] = midiKey(int(tuning.tuningStep), tuning.tuningAlter, tuning.tuningOctave);
            }
            if (staffDetails.capo) {
                capo = *staffDetails.capo;
            }
            for (const auto& [voiceNumber, voice] : staff.voices) {
                for (const auto& note : voice.notes) {
                    if (note.isRest) {
                        continue;
                    }
                    std::optional<int> string;
                    std::optional<int> fret;
                    for (const auto& mark : note.noteAttachmentData.marks) {
                        if (mark.markType == mx::api::MarkType::string_) {
                            string = std::stoi(mark.name);
                        } else if (mark.markType == mx::api::MarkType::fret) {
                            fret = std::stoi(mark.name);
                        }
                    }
                    ASSERT_TRUE(string && fret) << sample << " m" << (measureIndex + 1) << ": a tablature note has no string or fret";
                    const int line = staffLines - *string + 1;
                    ASSERT_TRUE(lineKeys.contains(line)) << sample << " m" << (measureIndex + 1) << ": no tuning for string " << *string;
                    const auto& pitch = note.pitchData;
                    EXPECT_EQ(lineKeys[line] + capo + *fret, midiKey(int(pitch.step), pitch.alter, pitch.octave) + transposition)
                        << sample << " m" << (measureIndex + 1) << ": string " << *string << ", fret " << *fret;
                    result.emplace(*string, *fret);
                }
            }
        }
        return;
    }
}

/// Adds to @p result the tablature notes of the first MNX part with string configs, each with the fret its pitch
/// implies on its string. Every note of that part must have a string, and none a fret, because its frets are
/// chromatic.
void collectMnxTablature(const nlohmann::json& mnx, std::string_view sample, std::multiset<StringAndFret>& result)
{
    for (const auto& part : mnx["parts"]) {
        const auto& measures = part["measures"];
        if (measures.empty() || !measures[0].contains("stringConfigs")) {
            continue;
        }
        std::vector<int> stringKeys;
        for (size_t measureIndex = 0; measureIndex < measures.size(); ++measureIndex) {
            const auto& measure = measures[measureIndex];
            for (const auto& stringConfig : measure.value("stringConfigs", nlohmann::json::array())) {
                stringKeys.clear();
                for (const auto& string : stringConfig["config"]["strings"]) {
                    stringKeys.push_back(mnxMidiKey(string["pitch"]));
                }
            }
            for (const auto& sequence : measure["sequences"]) {
                for (const auto& event : sequence["content"]) {
                    for (const auto& note : event.value("notes", nlohmann::json::array())) {
                        const std::string id = note.value("id", "");
                        ASSERT_TRUE(note.contains("tab")) << sample << " m" << (measureIndex + 1) << ": note " << id << " has no tab";
                        const auto& tab = note["tab"];
                        EXPECT_FALSE(tab.contains("fret")) << sample << " m" << (measureIndex + 1) << ": note " << id;
                        const int string = tab["string"];
                        ASSERT_TRUE(string >= 1 && size_t(string) <= stringKeys.size()) << sample << " m" << (measureIndex + 1) << ": note " << id;
                        const int fret = mnxMidiKey(note["pitch"]) - stringKeys[size_t(string - 1)];
                        EXPECT_GE(fret, 0) << sample << " m" << (measureIndex + 1) << ": note " << id;
                        result.emplace(string, fret);
                    }
                }
            }
        }
        return;
    }
}

} // namespace

TEST(FinaleSamples, InferredWordExtensionEndpointsMatchFinale)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    // Files whose smart word extensions exercise LyricAssign::calcInferredWordExtensionEndpoint. Every shape Finale
    // recomputes must end where the inference does.
    constexpr std::string_view samples[] = {
        "Tutorials/EntryExercises.musx", // barlines that end word extensions
        "Tutorials/Tutorial 9.musx", // a melisma over another verse's syllables
        "Worksheets & Repertoire/Repertoire/Classical/Vocal/Schubert Ave Maria.musx", // a grace note within an extension
        "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Leadsheets/God Rest Ye Merry Gentlemen.musx", // frozen shapes, hard spaces
        "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Leadsheets/O Holy Night.musx", // many extensions across barlines
        "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Leadsheets/Silent Night.musx", // an extension in voice 2
        "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Leadsheets/What Child Final.musx", // frozen shapes
        "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Vocal/Christmas Caroling Collection/Caroling Letter Format/Angels We Have "
        "Heard.musx", // frozen shapes over a refrain
        "Worksheets & Repertoire/Repertoire/Holiday Patriotic/Vocal/Christmas Caroling Collection/Caroling Letter Format/Hark! the "
        "Herald.musx", // manually positioned ends
        "Worksheets & Repertoire/Repertoire/Rounds/Three Blind Mice.musx", // shapes without an entry assignment
    };

    size_t loaded = 0;
    size_t compared = 0;
    for (const auto sample : samples) {
        const auto path = root / std::filesystem::path(sample);
        if (!std::filesystem::exists(path)) {
            ADD_FAILURE() << "missing sample: " << sample;
            continue;
        }
        const auto document = loadSample(path);
        ASSERT_TRUE(document) << sample;
        loaded++;
        const auto compare = [&](auto tag) {
            using Assignment = typename decltype(tag)::type;
            for (const auto& assignment : document->getDetails()->getAllSources<Assignment>()) {
                if (!assignment->wext) {
                    continue;
                }
                const auto shape = findWordExtensionShape(document, *assignment);
                if (!shape || isWordExtensionShapeFrozen(*shape)) {
                    continue;
                }
                compared++;
                const auto expected = shape->endTermSeg->endPoint->entryNumber;
                const auto describe = [&]() {
                    std::ostringstream description;
                    description << sample << ": " << Assignment::XmlNodeName << " " << assignment->lyricNumber << " on entry "
                                << assignment->getEntryNumber();
                    return description.str();
                };
                const auto inferred = assignment->calcInferredWordExtensionEndpoint();
                ASSERT_TRUE(inferred) << describe();
                EXPECT_EQ(inferred->getEntry()->getEntryNumber(), expected) << describe();
                // Whether or not the shape is reachable through its entry assignment.
                const auto endpoint = assignment->calcWordExtensionEndpoint();
                ASSERT_TRUE(endpoint) << describe();
                EXPECT_EQ(endpoint->getEntry()->getEntryNumber(), expected) << describe();
            }
        };
        compare(std::type_identity<details::LyricAssignVerse>{});
        compare(std::type_identity<details::LyricAssignChorus>{});
        compare(std::type_identity<details::LyricAssignSection>{});
    }
    EXPECT_EQ(loaded, std::size(samples));
    EXPECT_GT(compared, 0u);
}

TEST(FinaleSamples, JumpClassificationMatchesFinale)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    struct ExpectedJump
    {
        MeasCmper measure;
        Jump visual;
        Jump playback;
    };
    struct Sample
    {
        std::string_view path;
        std::vector<ExpectedJump> jumps;
    };
    const Sample samples[] = {
        // Plain "D.S." with an absolute jump to a measure that has no segno.
        {braham, {{77, Jump::DalSegno, Jump::DalSegno}}},
        // A "Fine" with no playback action, then a segno that plays as one.
        {matchingMix3, {{6, Jump::Fine, Jump::None}, {7, Jump::Segno, Jump::Segno}}},
        // A segno glyph set to jump, so it plays as D.S.
        {matchingRepeats, {{6, Jump::Segno, Jump::DalSegno}, {7, Jump::Fine, Jump::Fine}}},
        {mozart, {{16, Jump::Fine, Jump::Fine}, {32, Jump::DCAlFine, Jump::DCAlFine}}},
        // Maestro coda and segno glyphs, all set to jump.
        {individualSymbols,
            {{40, Jump::Coda, Jump::ToCoda}, {41, Jump::Segno, Jump::DalSegno}, {44, Jump::Segno, Jump::DalSegno}, {45, Jump::Coda, Jump::ToCoda}}},
        // Printed but given no playback action.
        {threeBlindMice, {{2, Jump::Fine, Jump::None}, {14, Jump::DCAlFine, Jump::None}}},
    };

    for (const auto& sample : samples) {
        const auto document = loadSample(root / std::filesystem::path(sample.path));
        ASSERT_TRUE(document) << sample.path;
        const auto assignments = document->getOthers()->getAllSources<others::TextRepeatAssign>();
        ASSERT_EQ(assignments.size(), sample.jumps.size()) << sample.path;
        for (size_t i = 0; i < assignments.size(); i++) {
            const auto& expected = sample.jumps[i];
            const auto jump = denigma::classify::classifyJump(assignments[i]);
            EXPECT_EQ(assignments[i]->getCmper(), expected.measure) << sample.path;
            EXPECT_EQ(jump.visual, expected.visual) << sample.path << " m" << expected.measure;
            EXPECT_EQ(jump.playback, expected.playback) << sample.path << " m" << expected.measure;
        }
    }
}

TEST(FinaleSamples, JumpsExportToMnx)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    struct ExpectedMeasure
    {
        size_t measure;
        std::optional<mnx::JumpType> jump;
        bool segno;
        bool coda;
        bool fine;
    };
    struct Sample
    {
        std::string_view path;
        std::vector<ExpectedMeasure> measures;
    };
    // Every measure with a jump, segno, coda or fine. A jump that Finale does not play is not exported.
    const Sample samples[] = {
        {braham, {{77, mnx::JumpType::Segno, false, false, false}}},
        {matchingMix3, {{7, std::nullopt, true, false, false}}},
        {matchingRepeats, {{6, mnx::JumpType::Segno, true, false, false}, {7, std::nullopt, false, false, true}}},
        {mozart, {{16, std::nullopt, false, false, true}, {32, mnx::JumpType::DcAlFine, false, false, false}}},
        {individualSymbols, {{40, mnx::JumpType::ToCoda, false, true, false}, {41, mnx::JumpType::Segno, true, false, false},
                                {44, mnx::JumpType::Segno, true, false, false}, {45, mnx::JumpType::ToCoda, false, true, false}}},
        {threeBlindMice, {}},
    };

    for (const auto& sample : samples) {
        auto mnxPath = exportSample(root, sample.path);
        mnxPath.replace_extension(".mnx");
        const auto doc = mnx::Document::create(mnxPath);
        const auto measures = doc.global().measures();
        size_t next = 0;
        for (size_t i = 0; i < measures.size(); i++) {
            const auto measure = measures[i];
            if (!measure.jump() && !measure.segno() && !measure.coda() && !measure.fine()) {
                continue;
            }
            ASSERT_LT(next, sample.measures.size()) << sample.path << " unexpected jump in m" << (i + 1);
            const auto& expected = sample.measures[next++];
            ASSERT_EQ(i + 1, expected.measure) << sample.path;
            EXPECT_EQ(measure.jump() ? std::optional(measure.jump()->type()) : std::nullopt, expected.jump) << sample.path << " m" << (i + 1);
            EXPECT_EQ(measure.segno().has_value(), expected.segno) << sample.path << " m" << (i + 1);
            EXPECT_EQ(measure.coda().has_value(), expected.coda) << sample.path << " m" << (i + 1);
            EXPECT_EQ(measure.fine().has_value(), expected.fine) << sample.path << " m" << (i + 1);
        }
        EXPECT_EQ(next, sample.measures.size()) << sample.path;
    }
}

TEST(FinaleSamples, JumpsExportToMusicXml)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    struct ExpectedDirection
    {
        size_t measure;
        std::string_view text; ///< the words, or "segno" or "coda" for a glyph
        std::string_view sound; ///< the jump attributes of the sound element, or empty for none
    };
    struct Sample
    {
        std::string_view path;
        std::vector<ExpectedDirection> directions;
    };
    // The first part's jump directions, one per staff that shows them. A jump that Finale does not play keeps
    // its words and has no sound.
    const Sample samples[] = {
        {braham, {{77, "D.S.", "dalsegno=9"}, {77, "D.S.", "dalsegno=9"}}},
        {matchingMix3, {{6, "Fine", ""}, {7, "segno", "segno=7"}}},
        // The segno jumps absolutely with no target measure, so there is no dalsegno destination to write.
        {matchingRepeats, {{6, "segno", ""}, {7, "Fine", "fine=7"}}},
        {mozart, {{16, "Fine", "fine=16"}, {16, "Fine", "fine=16"}, {32, "D.C. al Fine", "dacapo"}, {32, "D.C. al Fine", "dacapo"}}},
        {threeBlindMice, {{2, "Fine", ""}, {14, "D.C. al Fine", ""}}},
    };

    const auto describeSound = [](const mx::api::SoundData& sound) {
        std::string result;
        const auto append = [&](std::string_view name, const std::string& value) {
            if (!value.empty()) {
                result += (result.empty() ? "" : " ") + std::string(name) + "=" + value;
            }
        };
        if (sound.dacapo == mx::api::Bool::yes) {
            result = "dacapo";
        }
        append("segno", sound.segno);
        append("dalsegno", sound.dalsegno);
        append("coda", sound.coda);
        append("tocoda", sound.tocoda);
        append("fine", sound.fine);
        return result;
    };

    for (const auto& sample : samples) {
        auto musicXmlPath = exportSample(root, sample.path);
        musicXmlPath.replace_extension(".musicxml");
        const auto score = denigma::test::musicxml::loadScoreData(musicXmlPath);
        ASSERT_TRUE(score) << sample.path;
        ASSERT_FALSE(score->parts.empty()) << sample.path;
        size_t next = 0;
        const auto& measures = score->parts.front().measures;
        for (size_t i = 0; i < measures.size(); i++) {
            for (const auto& staff : measures[i].staves) {
                for (const auto& direction : staff.directions) {
                    const auto sound = describeSound(direction.soundData);
                    std::string text;
                    for (const auto& choice : direction.directionTypes) {
                        if (choice.isSegno()) {
                            text = "segno";
                        } else if (choice.isCoda()) {
                            text = "coda";
                        }
                    }
                    for (const auto& words : denigma::test::musicxml::directionWords(direction)) {
                        text += words.text;
                    }
                    const bool isJump = !sound.empty() || text == "segno" || text == "coda" || text == "Fine" || text.starts_with("D.");
                    if (!isJump) {
                        continue;
                    }
                    ASSERT_LT(next, sample.directions.size()) << sample.path << " unexpected jump in m" << (i + 1) << ": " << text;
                    const auto& expected = sample.directions[next++];
                    EXPECT_EQ(i + 1, expected.measure) << sample.path << ": " << text;
                    EXPECT_EQ(text, expected.text) << sample.path << " m" << (i + 1);
                    EXPECT_EQ(sound, expected.sound) << sample.path << " m" << (i + 1);
                }
            }
        }
        EXPECT_EQ(next, sample.directions.size()) << sample.path;
    }
}

TEST(FinaleSamples, KitNoteheadsExportToMnx)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    auto mnxPath = exportSample(root, housetopHoedown);
    mnxPath.replace_extension(".mnx");
    nlohmann::json mnx;
    openJson(mnxPath, mnx);

    // The kit component carries the X family of its quarter notehead, which its quarter notes inherit. Only the
    // half notes, which the percussion map draws with a circled X, carry a notehead of their own.
    constexpr std::string_view componentId = "ke27-74";
    bool foundComponent = false;
    for (const auto& part : mnx["parts"]) {
        if (part.contains("kit") && part["kit"].contains(componentId)) {
            foundComponent = true;
            EXPECT_EQ(part["kit"][componentId].value("notehead", nlohmann::json()), nlohmann::json({{"shape", "x"}}));
        }
    }
    EXPECT_TRUE(foundComponent);
    size_t inheritedCount = 0;
    size_t circledCount = 0;
    forEachMnxNote(mnx, "kitNotes", [&](const nlohmann::json& event, const nlohmann::json& note) {
        if (note.value("kitComponent", "") != componentId) {
            return;
        }
        const auto base = event["duration"].value("base", "");
        if (note.contains("notehead")) {
            ++circledCount;
            EXPECT_EQ(base, "half") << note.dump();
            EXPECT_EQ(note["notehead"], nlohmann::json({{"shape", "circleX"}}));
        } else {
            ++inheritedCount;
            EXPECT_EQ(base, "quarter") << note.dump();
        }
    });
    EXPECT_GT(inheritedCount, 0u);
    EXPECT_GT(circledCount, 0u);
}

TEST(FinaleSamples, NoteheadOverridesMatchingTheDefaultExportToMnx)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    // Count the notes whose Finale notehead override is the notehead their duration draws anyway.
    const auto document = loadSample(root / std::filesystem::path(memphisBlues));
    ASSERT_TRUE(document);
    size_t matchingOverrideCount = 0;
    document->iterateEntries(SCORE_PARTID, [&](const EntryInfoPtr& entryInfo) -> bool {
        const auto noteType = std::get<0>(entryInfo->getEntry()->calcDurationInfo());
        for (size_t x = 0; x < entryInfo->getEntry()->notes.size(); x++) {
            const auto classification = denigma::classify::classifyNotehead(NoteInfoPtr(entryInfo, x));
            if (classification.noteheadInfo.source == NoteInfoPtr::NoteheadInfo::Source::NoteAlteration
                && !classification.calcDiffersFromFamily(denigma::classify::notehead::Shape::Regular, noteType)) {
                ++matchingOverrideCount;
            }
        }
        return true;
    });
    ASSERT_GT(matchingOverrideCount, 0u);

    // Each is still written, since the override is the author's choice for that note.
    auto mnxPath = exportSample(root, memphisBlues);
    mnxPath.replace_extension(".mnx");
    nlohmann::json mnx;
    openJson(mnxPath, mnx);
    size_t ovalCount = 0;
    forEachMnxNote(mnx, "notes", [&](const nlohmann::json&, const nlohmann::json& note) {
        if (note.value("notehead", nlohmann::json()) == nlohmann::json({{"shape", "oval"}})) {
            ++ovalCount;
        }
    });
    EXPECT_EQ(ovalCount, matchingOverrideCount);
}

TEST(FinaleSamples, KitPiecesExportToMusicXml)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    struct Sample
    {
        std::string_view path;
        std::map<std::string, size_t> kitPiecesByPart; ///< the parts with kit pieces, and how many each has
        /// The `<midi-unpitched>` of pieces with no General MIDI key of their own, which play a parent instrument's
        /// if one has a key.
        std::map<std::string, int> keysWithoutOwnGeneralMidi;
    };
    const Sample samples[] = {
        // Rhythm Cues has no parent instrument to take a key from.
        {jingleBellsEnsemble, {{"P17", 13}}, {{"P17-pn235", mx::api::VALUE_UNSPECIFIED}}},
        {tutorial10, {{"P5", 9}}, {}},
        // The sustained police whistle plays as the long whistle, and the ratchet as the long guiro.
        {housetopHoedown, {{"P16", 6}, {"P17", 2}, {"P18", 2}}, {{"P16-pn226", 73}, {"P18-pn71", 75}}},
        // The rim shot plays as the snare drum.
        {heyTheresAMouse, {{"P17", 6}}, {{"P17-pn251", 39}}},
    };

    for (const auto& sample : samples) {
        auto musicXmlPath = exportSample(root, sample.path);
        musicXmlPath.replace_extension(".musicxml");
        const auto score = denigma::test::musicxml::loadScoreData(musicXmlPath);
        ASSERT_TRUE(score) << sample.path;
        std::map<std::string, size_t> kitPiecesByPart;
        std::map<std::string, int> keysByInstrument;
        for (const auto& part : score->parts) {
            std::set<std::string> declared;
            for (const auto& instrument : part.additionalInstruments) {
                declared.emplace(instrument.uniqueId);
                keysByInstrument.emplace(instrument.uniqueId, instrument.midiData.unpitched);
            }
            if (!declared.empty()) {
                kitPiecesByPart.emplace(part.uniqueId, declared.size());
            }
            // In a part with kit pieces, every note names one instrument: a kit piece, or the part's own
            // instrument. Every kit piece is played. A part without kit pieces names no instruments.
            std::set<std::string> played;
            for (const auto& measure : part.measures) {
                for (const auto& staff : measure.staves) {
                    for (const auto& [voiceNumber, voice] : staff.voices) {
                        for (const auto& note : voice.notes) {
                            if (note.isRest || declared.empty()) {
                                EXPECT_TRUE(note.instruments.empty()) << sample.path << " " << part.uniqueId;
                                continue;
                            }
                            ASSERT_EQ(note.instruments.size(), 1u) << sample.path << " " << part.uniqueId;
                            const auto& instrumentId = note.instruments.front();
                            if (instrumentId == part.instrumentData.uniqueId) {
                                continue;
                            }
                            EXPECT_TRUE(note.isUnpitched) << sample.path << " " << instrumentId;
                            EXPECT_TRUE(declared.contains(instrumentId)) << sample.path << " " << instrumentId;
                            played.emplace(instrumentId);
                        }
                    }
                }
            }
            EXPECT_EQ(played, declared) << sample.path << " " << part.uniqueId;
        }
        EXPECT_EQ(kitPiecesByPart, sample.kitPiecesByPart) << sample.path;
        for (const auto& [instrumentId, key] : sample.keysWithoutOwnGeneralMidi) {
            ASSERT_TRUE(keysByInstrument.contains(instrumentId)) << sample.path << " " << instrumentId;
            EXPECT_EQ(keysByInstrument.at(instrumentId), key) << sample.path << " " << instrumentId;
        }
    }
}

TEST(FinaleSamples, KitPiecesPlayGeneralMidiKeysWhateverTheDevice)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);
    // The installation's playback resources sit beside its music files.
    const auto installation = root.parent_path();
    const auto soundmap = installation / "Data" / "GIFF.soundmap";
    const auto deviceFolder = installation / "MIDI Device Annotation";
    if (!std::filesystem::is_regular_file(soundmap) || !std::filesystem::is_directory(deviceFolder)) {
        GTEST_SKIP() << "Finale playback resources not found in \"" << installation.string() << "\".";
    }
    const auto addResourceArgs = [&](ArgList& args) {
        args.add(_ARG("--mus-soundmap"));
        args.add(pathString(soundmap));
        for (const auto& entry : std::filesystem::directory_iterator(deviceFolder)) {
            if (entry.path().extension() == ".xml") {
                args.add(_ARG("--mus-percussion-map"));
                args.add(pathString(entry.path()));
            }
        }
    };

    // Instrument name and its <midi-unpitched> by part.
    struct Expected
    {
        std::string partId;
        std::string instrumentName;
        int midiUnpitched{};
    };
    struct Sample
    {
        std::string_view path;
        std::vector<Expected> expected;
    };
    const Sample samples[] = {
        // Garritan's Basic Orchestral Percussion plays the snare and bass drums on its own keys, and has no woodblock.
        {allenGenMixup, {{"P20", "Snare Drum", 39}, {"P20", "Bass Drum", 36}, {"P21", "High Woodblock", 77}}},
        // The rim shot has no General MIDI key, and takes that of its parent instrument, the snare drum.
        {heyTheresAMouse, {{"P17", "Snare Rim Shot", 39}, {"P17", "Snare Drum", 39}}},
        // The sustained police whistle takes the key of its parent, the long whistle.
        {housetopHoedown, {{"P16", "Police Whistle Sustained", 73}}},
    };
    for (const auto& sample : samples) {
        const auto sourcePath = root / std::filesystem::path(sample.path);
        auto inputPath = getOutputPath() / "finale_samples_playback" / sourcePath.filename();
        std::filesystem::create_directories(inputPath.parent_path());
        std::filesystem::copy(sourcePath, inputPath, std::filesystem::copy_options::overwrite_existing);
        ArgList args = {DENIGMA_NAME, "export", pathString(inputPath), "--musicxml", "--force", "--no-log"};
        addResourceArgs(args);
        ASSERT_EQ(denigmaTestMain(args.argc(), args.argv()), 0) << sample.path;
        auto musicXmlPath = inputPath;
        musicXmlPath.replace_extension(".musicxml");
        const auto score = denigma::test::musicxml::loadScoreData(musicXmlPath);
        ASSERT_TRUE(score) << sample.path;
        for (const auto& expected : sample.expected) {
            const auto part = std::find_if(score->parts.begin(), score->parts.end(), [&](const auto& p) { return p.uniqueId == expected.partId; });
            ASSERT_NE(part, score->parts.end()) << sample.path << " " << expected.partId;
            const auto instrument = std::find_if(part->additionalInstruments.begin(), part->additionalInstruments.end(),
                [&](const auto& i) { return i.name == expected.instrumentName; });
            ASSERT_NE(instrument, part->additionalInstruments.end()) << sample.path << " " << expected.instrumentName;
            EXPECT_EQ(instrument->midiData.unpitched, expected.midiUnpitched) << sample.path << " " << expected.instrumentName;
        }
    }
}

TEST(FinaleSamples, ArpeggioArrowGlyphsExportToMnx)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    auto mnxPath = exportSample(root, carolOfTheBells);
    mnxPath.replace_extension(".mnx");
    nlohmann::json mnx;
    openJson(mnxPath, mnx);

    // Each arrow rolls up through its own chord, from the bottom note to the top note.
    const std::map<size_t, std::pair<std::string, std::string>> expectedSpans = {
        {21, {"ev276n1", "ev276n5"}},
        {22, {"ev282n1", "ev282n4"}},
        {23, {"ev288n1", "ev288n3"}},
        {24, {"ev293n1", "ev293n3"}},
    };
    std::map<size_t, std::pair<std::string, std::string>> spans;
    const auto& measures = mnx["parts"][0]["measures"];
    for (size_t index = 0; index < measures.size(); ++index) {
        const size_t measureNumber = index + 1;
        if (!expectedSpans.contains(measureNumber)) {
            continue;
        }
        const auto& arpeggios = measures[index].value("arpeggios", nlohmann::json::array());
        ASSERT_EQ(arpeggios.size(), 1u) << "measure " << measureNumber;
        const auto& arpeggio = arpeggios[0];
        EXPECT_EQ(arpeggio.value("direction", ""), "up") << "measure " << measureNumber;
        EXPECT_TRUE(arpeggio.value("arrow", false)) << "measure " << measureNumber;
        spans.emplace(measureNumber, std::pair{arpeggio["span"].value("start", ""), arpeggio["span"].value("end", "")});
    }
    EXPECT_EQ(spans, expectedSpans);
}

// Each tablature note is exported on the string Finale shows, and its fret, written in MusicXML and implied by the
// string config in MNX, sounds its pitch. The two formats agree note for note.
TEST(FinaleSamples, TablatureExportsStringsAndFrets)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    struct Sample
    {
        std::string_view path;
        std::vector<std::string> openStrings; ///< MNX string pitches, from string 1
        size_t noteCount;
    };
    const Sample samples[] = {
        {bachPreludeTab, {"E4", "B3", "G3", "D3", "A2", "E2"}, 271},
        {ukuleleSongbook, {"A4", "E4", "C4", "G4"}, 658},
    };
    for (const auto& sample : samples) {
        const auto inputPath = exportSample(root, sample.path);

        auto musicXmlPath = inputPath;
        musicXmlPath.replace_extension(".musicxml");
        const auto score = denigma::test::musicxml::loadScoreData(musicXmlPath);
        ASSERT_TRUE(score) << sample.path;
        std::multiset<StringAndFret> musicXmlTablature;
        collectMusicXmlTablature(*score, sample.path, musicXmlTablature);
        EXPECT_EQ(musicXmlTablature.size(), sample.noteCount) << sample.path;

        auto mnxPath = inputPath;
        mnxPath.replace_extension(".mnx");
        nlohmann::json mnx;
        openJson(mnxPath, mnx);
        std::vector<std::string> openStrings;
        for (const auto& part : mnx["parts"]) {
            if (part["measures"][0].contains("stringConfigs")) {
                for (const auto& string : part["measures"][0]["stringConfigs"][0]["config"]["strings"]) {
                    openStrings.push_back(string["pitch"].value("step", "") + std::to_string(string["pitch"].value("octave", 0)));
                }
                break;
            }
        }
        EXPECT_EQ(openStrings, sample.openStrings) << sample.path;
        std::multiset<StringAndFret> mnxTablature;
        collectMnxTablature(mnx, sample.path, mnxTablature);
        EXPECT_EQ(mnxTablature, musicXmlTablature) << sample.path;
    }
}

// A lute that shows its frets as letters says so in MusicXML.
TEST(FinaleSamples, TablatureLettersExportToMusicXml)
{
    const auto root = finaleMusicFilesDir();
    SKIP_UNLESS_FINALE_MUSIC_FILES(root);

    auto musicXmlPath = exportSample(root, luteTemplate);
    musicXmlPath.replace_extension(".musicxml");
    const auto score = denigma::test::musicxml::loadScoreData(musicXmlPath);
    ASSERT_TRUE(score);
    ASSERT_FALSE(score->parts.empty());
    ASSERT_FALSE(score->parts.front().measures.empty());
    const auto& staff = score->parts.front().measures.front().staves.front();
    ASSERT_FALSE(staff.clefs.empty());
    EXPECT_EQ(staff.clefs.front().symbol, mx::api::ClefSymbol::tab);
    const auto staffDetails = denigma::test::musicxml::staffDetailsAtMeasureEnd(staff);
    EXPECT_EQ(staffDetails.staffTunings.size(), 6u);
    EXPECT_EQ(staffDetails.showFrets, mx::api::ShowFrets::letters);
}
