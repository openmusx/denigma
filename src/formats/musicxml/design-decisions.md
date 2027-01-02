# MusicXML Design Decisions

Deliberate choices the MusicXML exporter makes, and why. These are settled positions, not open work: an entry here exists so that a later reader who compares Denigma's output against Finale's own MusicXML export can tell a decision from a defect.

Deferred features belong in the [MusicXML feature roadmap](roadmap.md), and concrete `mx::api` limitations belong in [mx-api-gaps.md](mx-api-gaps.md). If a decision recorded here is ever reversed, delete the entry rather than leaving it to contradict the code.

## First principle: Denigma has no layout engine

Denigma reads a stored Finale document and converts it. It does not engrave music, and it will not acquire a layout engine in order to fill in MusicXML fields that describe an engraved result.

This matters most when comparing against Finale's own MusicXML export, which is the obvious reference and a misleading one. Finale exports from a score it has already laid out, so it emits a large body of information that is engraver output rather than anything the author entered: where each note sits horizontally, how wide each measure is, how far apart the systems are, which accidentals its heuristics chose to draw. Denigma has the document, not the rendering. Reproducing those values would mean reimplementing Finale's spacing, collision avoidance, accidental logic, and system breaking, and the result would be a body of brittle heuristics that is wrong in exactly the cases that matter.

The operating rule is therefore: **export what the document stores; do not synthesize what an engraver computes.** The dividing line is stored authorial content against computed layout result, not positional data against non-positional data. Finale stores absolute page coordinates for page text blocks, so those are exported; it computes a note's horizontal position during layout, so that is not.

Two corollaries are worth stating outright, because both have been mistaken for defects:

Attributes that encode notation rather than layout are still exported, when the source determines them. `placement`, above and below on a direction, and stem direction are notational facts a reader would name aloud, and they come from Finale data. Dropping one that a classifier did resolve is a defect, not an application of this principle.

The converse holds just as firmly, and is easy to get backwards. When a classifier cannot resolve such a value, the value is not emitted. A hairpin drawn between two staves is the standard case: `calcVerticalPlacementForBeatAttached` returns no placement, and the right output is a `<direction>` with no `placement` attribute. Supplying the conventional guess instead, on the reasoning that hairpins are usually below, would be synthesizing a fact the document does not contain, which is the same error as inventing geometry. An importer that has to decide for itself is better served by silence than by a plausible fabrication it cannot distinguish from real data.

The omissions below are not gaps to be closed. They should not be filed as roadmap items, and an importer's inability to re-derive one of them is not by itself a reason to revisit the principle. Every importer Denigma targets re-engraves the music on import, and approximate values are worse than absent ones, because an importer that trusts a bad number produces a worse result than one left to its own engraver.

## Consequences of having no layout engine

### No engraving geometry

A note's `default-x`, a `<measure>`'s `width`, a slur's `bezier-x` and `bezier-y`, a wedge's `spread`, and the per-system `<system-distance>`, `<top-system-distance>`, and `<staff-distance>` inside `<print>` are all layout results. None of them is exported.

Denigma does export position for anchors Finale stores directly. Page text blocks carry absolute page coordinates in the document, so `<credit-words>` receives real `default-x` and `default-y` values derived from the page margins and the text block's assignment. That is stored authorial placement, and it is the clearest illustration of where the line falls.

### System breaks come from authored sources only; page breaks follow Finale's pages

`collectSystemStarts` lists a system in `ScoreData::systems` at each measure with the "Begin a New Staff System" flag and at both ends of each `others::SystemLock`. mx writes each one as `<print new-system="yes">`. It does not read the resolved `others::StaffSystem` list. A locked system also sets `keepTogether`, which mx writes as `new-system="no"` on the system's later measures: a lock asks Finale to keep those measures on one line, and the end breaks alone would still let an importer split them. Every page start is listed as a system too, because a new page begins a new line, and mx writes `new-page` without `new-system` there. The first system is always listed, so that each entry's index is its line's position and a locked first system can keep together.

A system boundary that exists only because Finale's engraver happened to fill a line there is layout, and re-emitting it freezes one particular rendering into a file the importer is about to re-flow. A lock or an explicit break flag is something the author asked for, and it survives the round trip. The same holds for a staff that an optimized system leaves out because it is empty there. Which staves a resolved system contains is layout, so such a staff is not exported as hidden, where Finale's own export writes `<staff-details print-object="no">` and then `print-object="yes"` where the staff returns.

The two sources also differ in trustworthiness. A part whose page layout Finale never calculated leaves zero-valued placeholders in `others::StaffSystem` and `others::Page`, so the resolved layout may describe systems the part does not have. The per-measure flag resolves nothing and stays valid; locks are dropped for such a part rather than exported against a layout that was never computed.

`collectPageStarts` is the exception to the authored-only rule. It lists a page in `ScoreData::pages`, which mx writes as `<print new-page="yes">`, at each measure with the page-break flag and also, when the part's layout is calculated, at the first measure of every nonblank `others::Page`. Each page from `others::Page` carries its cmper as its `pageNumber`, including the first page, whose `<print>` has no `new-page`. A part with an uncalculated layout gets only the flagged breaks.

Exporting only the authored page breaks is the more faithful encoding, but Dorico does not handle it acceptably. Given locked systems throughout and only a few page breaks, such as one at each movement start, it crams every system after a page break onto one or two pages instead of casting them off. Exporting Finale's full pagination keeps both the authored page breaks and a usable layout, at the cost of freezing one rendering's page boundaries. Pagination is the one resolved-layout result exported for that reason; system distances and staff distances still are not.

### Accidentals and stems are encoded as overrides only

`<encoding>` declares `<supports element="accidental" type="no"/>` and `<supports element="stem" type="no"/>`, and the exporter then writes only the cases an importer's own heuristics cannot derive: an accidental that Finale froze or parenthesized, and a stem direction that overrides the default.

Whether an accidental would be displayed by ordinary engraving heuristics is not something Denigma can determine, but whether the user forced one on is recorded in the document and is worth preserving. Declaring `type="no"` and writing only the overrides encodes exactly what Denigma knows and nothing it does not.

This is the correct use of `<supports>`, not a workaround. `type="no"` declares that the encoding does not include *all instances* of the element, so the absence of one is uninformative and the importer should apply its own heuristics. It does not forbid the element or instruct importers to ignore it: an `<accidental>` that is present is still honored. That reading was confirmed by Michael Good in [MusicXML issue #664](https://github.com/w3c-cg/musicxml/issues/664), which was opened against this exporter's behavior and resolved into a request to make the specification's wording explicit rather than a request for new vocabulary.

### A courtesy accidental is cautionary

An exported accidental, whether Finale's own or one drawn as an articulation, carries `cautionary="yes"` exactly when musxdom's accidental calculation says it restates the alteration already in force (`AccidentalStatus::isCourtesy`), not because Finale froze it. A frozen accidental can be the one a note needs, as when an author hid the automatic accidental and forced it back, and a courtesy accidental can be parenthesized without being frozen. Finale's automatic rules never display a courtesy accidental, so every courtesy accidental is one the exporter already writes as an override. A reader such as MuseScore drops a redundant parenthesized accidental that is not marked cautionary.

### A parenthesized accidental drawn as an articulation is the note's accidental

Older files draw a parenthesized accidental as an articulation, because Finale could not then choose an accidental symbol per note. The classifier gives such a glyph to the note it stands beside whose alteration it matches (`classify::articulation::ParenthesizedAccidental` documents the rule), whether the accidental is a reminder of one in force or a needed accidental that the glyph replaces. The note need not have its own accidental hidden: a legacy file can store a needed accidental as unfrozen and not shown, which Finale would draw again once the measure is updated, and the author's intent is still the glyph. The exporter writes it as the note's `<accidental parentheses="yes">`, cautionary when it is a courtesy, so the note carries one accidental. Finale's own export writes `<accidental-mark parentheses="yes">` under `<notations>`, but the mark is the note's accidental, not a notation, and importers such as MuseScore do not show an accidental mark there.

One limitation is accepted rather than solved. MusicXML can force an accidental to display but cannot force one to be absent, since absence is itself how "no accidental" is spelled. A Finale accidental hidden by the user is therefore lost, and `print-object` on `<accidental>` is not a usable substitute, because software predating the attribute would read the element as meaning the opposite. Importer behavior also varies and is outside Denigma's control: Finale honors this encoding as intended, MuseScore reaches the same result while ignoring `<supports>` entirely, and Dorico ignores both the declaration and the element and applies its own courtesy-accidental logic.

## Other encoding choices

These do not follow from the first principle. Most are cases where Finale's own export takes a lossy or malformed shortcut and Denigma does not follow it; the rest are encoding choices MusicXML leaves open.

### Hidden entries keep their rests

An entry hidden in the requested context exports as `<rest print-object="no">` with its real `<type>`, not as `<forward>`.

Finale's own export collapses hidden rests into `<forward>`, which advances the musical position and discards the fact that a rest is there at all. A `print-object="no"` rest keeps the entry addressable, so directions, lyrics, and spanner endpoints attached to it still have something to attach to, and an importer that later chooses to reveal hidden material has the rest's duration type rather than a bare duration.

### Synthetic measure rests use a real staff voice

After the exporter has created every source entry in a part, a staff with no notes in a measure receives a synthetic complete-measure rest. The rest uses the lowest-numbered voice that contains real notes anywhere on that staff. Only a staff with no real notes at all falls back to its Layer 1/V1 voice.

A synthetic rest must not invent a source voice. If a staff contains only Finale Layer 4, assigning its empty measures to Layer 1 makes MusicXML describe two voices even though the source has one. Importers may then apply multi-voice engraving rules to the Layer 4 passage. Deferring the rests until the real voices are known keeps empty measures in an existing voice without renumbering any source entry.

### A full-measure rest floats when its cue is not exported

A full-measure rest entered beside a cue is moved vertically to clear it. Where the cue is hidden, as it usually is in the score, the export leaves out the cue, and the rest is written without `<display-step>` and `<display-octave>` so that it takes its default position. Where the cue shows, the rest keeps its position. The rest is otherwise exported as entered, including its voice and visibility.

### Text inside a multimeasure rest is exported

The expressions and measure-attached text in the later measures of a multimeasure rest are written in their own measures, words and playback both, as they would be without the rest. The document stores the text and does not mark it hidden, and only the consolidated layout covers it. A reader that expands the rest needs the words, and one that does not can choose not to draw them.

A multimeasure rest number in a later measure of a rest is the exception. It labels a layout that is not there, so it is left out.

### Voice numbers run through the part, not through each staff

A voice's MusicXML number is `staffIndex * 8 + layer * 2 + v1v2` (`musicXmlVoiceNumber` in [musicxml.h](musicxml.h)), so the second staff of a part numbers its voices from 9 rather than starting over at 1. Eight numbers per staff cover Finale's four layers, each of which can carry a V1 and a V2 stream. The hidden anchor rests that host floating spanner endpoints take a reserved number far above that range, which also marks them as synthetic in the output.

MusicXML scopes `<voice>` to the part, so two staves that both number from 1 describe one voice appearing on both staves rather than two independent ones. Numbering straight through the part keeps each stream its own voice, and a cross-staff layer keeps its number as it moves.

`mx::api` keys `StaffData::voices` by index and writes each voice's index plus one, so the map key is the number Denigma wants and the gaps left by unused layers cost nothing. `VoiceData::label`, which MX added for sources whose voice names are not their numbers, is therefore not needed here.

### A staff with its own time signature is written in the measure's time

A staff with an independent time signature is drawn in its own meter, but Finale plays it in the measure's time: a 6/8 staff in a 2/4 measure plays its six eighths in the time of two quarters, and its barlines line up with the other staves'. Denigma writes every staff in the measure's time. Each note keeps its notated `<type>`, and its `<duration>` is the time it actually takes, so the 6/8 staff's eighths are written as eighths with a duration of a third of a quarter, and every part's measure lasts the same time. Anything placed within the measure is placed in that same time. musxdom gives most positions on a staff in the staff's own time: clef changes, staff style assignments (and with them staff-details and instrument changes), expressions and dynamics, chord symbols, and measure text. `MusicXmlTimingPlan::calcNearestMusicXmlDivisionsForStaff` converts each of them with `others::Measure::calcSnappedGlobalPosition` before it becomes a tick. Finale places an instrument change only at the start of a measure, where the two times agree, but it is converted like the staff style assignment it comes from. A smart shape's end comes from `smartshape::EndPoint::calcSnappedGlobalPosition`, which is already in the measure's time, and a Tempo tool change belongs to the measure rather than to a staff.

MusicXML allows this, because it keeps the two apart: `<type>` is what is drawn, and `<duration>` is the intended duration that moves the musical position. mx::api says the same of `DurationData` (type is graphical, duration is sound). The encoding keeps what Finale plays and keeps the barlines together, so a position means the same moment in every part.

Finale's own export writes each staff in its own time instead. The 6/8 staff's eighths last half a quarter each, so its measure lasts three quarters while the 2/4 staff's lasts two. That is also valid MusicXML, but the file does not say that the barlines meet or that the staff is played faster, and a reader that takes the durations literally plays the staff slower than Finale does.

Denigma's encoding has a cost. An eighth whose duration is not half a quarter usually means a tuplet, so a reader that rebuilds note values from durations, or checks `<type>` against `<duration>`, may draw or report a tuplet that Finale does not show. Denigma writes no `<time-modification>` for these notes, because one would be drawn as a tuplet bracket that Finale does not draw.

Within one file, either encoding works only if everything in a measure uses the same time. Whichever time the notes are counted in, a clef or other change placed in the other time lands between the wrong notes.

### A position on an entry is the entry's exact position

A position within one Edu of an entry on the staff, or failing that on another staff of the same instrument, is taken to be the entry's exact position before it becomes a tick (`others::Measure::calcSnappedGlobalPosition`), because Finale stores a marking on a tuplet entry at the nearest whole Edu. This includes a smart shape's end. Rounding to a tick usually hides the difference, but not in a score whose divisions are finer than an Edu or close to it. The MNX exporter follows the same rule; its [design decisions](../mnx/design-decisions.md) give the reasons.

### Divisions stay within MusicXML's recommended maximum

MusicXML recommends that `<divisions>` not exceed 16383, for compatibility with Standard MIDI files. Denigma writes the least value that expresses every length in the score exactly, as long as it is within that maximum. A few unusual tuplets, such as 11, 13 and 23 in one score, can need millions. Such a score gets a fixed value instead:

- 10080 expresses 128th notes exactly, also in tuplets of 3, 5, 7 and 9.
- 15360 expresses every Edu exactly, also in tuplets of 3 and 5. It is used when a measure, or an entry other than a grace note, has a notated length that is not a whole number of 128th notes. The positions of markings are not considered, because one on a tuplet entry is stored at the nearest Edu and says nothing about how fine the music is.

Whatever the value does not express is rounded. An entry's start and end are each rounded to the nearest tick, and its `<duration>` is the difference. Rounding the duration by itself would let the errors add up, so that a voice no longer filled its measure. `<time-modification>` always carries the exact ratio.

### A hidden ottava is written only when it covers notes the export writes

MusicXML cannot hide an `<octave-shift>`, so a hidden ottava is drawn. It is written anyway when it covers notes this export writes, because it displaces their pitch: a hidden ottava commonly carries the octave shift for a stand-in drawn some other way, such as a text expression. A hidden ottava that covers no such notes has nothing to displace and is omitted. That includes one over rests only, and one over cue notes that do not show in the score or part being exported, which are left out of it; a hidden ottava often exists only to show a cue in another octave. Hidden notes and cue notes that show are written, so an ottava over them is kept. A visible ottava is always written, whatever it covers, and so is a hidden one whose visible custom line stands in for it.

### An octave shift wider than MusicXML's widest ottava loses its line, not its pitch

MusicXML's `<octave-shift>` names one of six lines, 8va through 22mb, so the widest displacement it can draw is three octaves. Finale imposes no such limit, since a custom line's transposition is an arbitrary interval. A carrier ottava displacing more than three octaves is therefore written as no direction at all, with a warning, while the notes under it keep the full displacement in their sounding pitch.

Narrowing the line to 22ma instead would draw a shift the music does not have. MusicXML's `<pitch>` is the sounding pitch, so a reader that recovers written pitch by undoing the line would place the passage an octave or more from where Finale had it. Losing the line loses appearance only, and the warning names the shape so the loss is visible.

MX takes the opposite choice on the reading side, narrowing an incoming size above 22 to the widest line it has (MX PR [#423](https://github.com/webern/mx/pull/423)). That is right for a reader, which has to make something of a file it did not write and has no other record of the displacement. An exporter holding the pitch does not face that trade.

### A floating rest keeps floating

`<display-step>` and `<display-octave>` are written for a rest that Finale positions explicitly, and omitted for one Finale floats.

Floating is itself the authorial choice, and preserving it matters more than reproducing any particular vertical position. Finale, Dorico, MuseScore, and almost certainly Sibelius each offer a rich set of preferences governing where rests sit when voices share a staff: whether to displace them at all, by how much, how to treat paired voices, how whole rests differ from the rest. A rest the author left floating is a rest whose placement those settings are meant to govern. Writing a display pitch overrides every one of them and pins the rest where one application would have put it, permanently, in every program that later opens the file.

This reasoning does not depend on Denigma having no layout engine, and the entry is filed here rather than above for that reason. Whether a floated rest's position could be derived is beside the point, because it should not be written even if it could.

An explicitly positioned rest is the opposite case. There the author overrode the application's placement, and the override is exactly what should survive.

Finale's own export writes a resolved position for every rest, floating or not, which discards the distinction entirely.

The exporter defaults to the SMuFL glyph-origin convention for non-floating whole rests, which shifts the display pitch upward by one staff space. The `--finale-rest-position` option preserves Finale's nominal position for compatibility.

### A lyric line is identified by its name and its number together

`<lyric number>` carries the Finale lyric block's own number and `<lyric name>` carries the block's type, so Verse 1 is `number="1" name="verse"` and Chorus 1 is `number="1" name="chorus"`. Finale keeps three independent lyric blocks, each numbered from 1, and a note can carry a syllable from more than one at once, so the number alone does not identify a line. The pair does.

This is what MusicXML intends. The reference describes `number` as specifying "the lyric line when multiple lines are present" and `name` as indicating "the name of the lyric type", giving verse and chorus as its examples, and both `<lyric-font>` and `<lyric-language>` are keyed by "a particular name and number of lyric". Neither attribute is required to be unique on its own. It is also what Finale writes: in `verse_chorus_section.musx` it emits `number` 1 and 2 within each of `verse`, `chorus`, and `section`, placing both numbers at the same `default-y` regardless of type.

Denigma previously encoded the pair in `number` alone, as `v1`, `c1`, `s1`. That is valid, since `number` is an NMTOKEN and nothing requires it to be numeric, but it fails in practice. Dorico stacks two verses on one line because it reads `number` as the line position and cannot parse the value; MuseScore assigns a new line per distinct value. Every importer tested misread it, which is a poor trade for information the format has a dedicated attribute for.

`name` is emitted always, including for a verse-only document, where Finale omits it. Emitting it costs a few bytes, avoids pre-scanning a document to decide whether the type is needed, and makes a file easier to analyze when one arrives for diagnosis. The consequence is that a verse-only export does not match Finale's byte for byte.

### A word extension needs a span, not just a flag

`details::LyricAssign::wext` marks a syllable as having a word extension, but it does not say how far the extension reaches. With smart word extensions on, Finale stores most of these shapes with both termination segments on the syllable's own entry and resolves the length at layout time, so the end `classify::classifyLyricWordExtension` reports is frequently the entry it started from. Denigma emits a start/stop `<extend>` pair only when that end is a different entry.

With smart word extensions off, `wext` is only a drawn length in EVPU. `LyricAssign::calcWordExtensionEndpoint` infers the end from the music the way Finale builds smart word extensions, and an extension that reaches another entry becomes a start/stop pair like a smart one. One that does not stays a bare `<extend/>`: Finale exports every legacy extension that way, the same element it writes for a syllable that types its extension as underscores, and a drawn line with no span to give it is still a line. `lyric_legacy_wext.musx` has two legacy extensions that span and one, followed by a rest, that does not; Finale's reference writes all three bare. The underscores themselves stay in the syllable text in that mode, as they do in Finale's export.

Both halves of the rule are visible in the fixtures. `zwei_gesange.musx` has two assignments carrying `wext` and exactly two `wordExt` shapes that reach another entry, and Finale exports two extension pairs. `for_health_and_strength.musx` has one assignment carrying `wext` and not one of its 27 shapes spans, and Finale exports none: the syllable at the end of the first ending continues into the second, so no extension is wanted.

Trusting the flag alone produced an `<extend type="start">` and its `<extend type="stop">` on the same note, which says nothing. MuseScore and Dorico both drew an extension there; Finale, reading its own file, did not. Other importer behavior around lyrics is recorded in [implementation_notes.md](implementation_notes.md).

### The Finale title becomes work-title, not movement-title

`setFileInfoText` maps Finale's Title to `mx::api::ScoreData::workTitle`, so the document's title appears as `<work><work-title>`. Finale's own export writes `<movement-title>` instead.

The Finale field is called Title and holds the name of the work, and `<work-title>` is the element for the name of a work, so the mapping is the direct one. MusicXML's split between a containing work and a movement within it is the awkward part: it serves a multi-movement collection well and has no good answer for the ordinary single-piece file, where either element can be argued for and importers disagree about which they read. Given a defective choice, matching the field's own meaning is the defensible reading, and the title is in any case also carried visibly by its `<credit>`.

This is held provisionally, subject to real-world importer behavior rather than to further argument from the specification. If it turns out that the importers Denigma targets consistently do the wrong thing with `<work-title>`, delete this entry and change the mapping.

### The subtitle becomes a miscellaneous field, not a creator

Finale's Subtitle file-info field is written as `<identification><miscellaneous><miscellaneous-field name="subtitle">`. It is also emitted as a `<credit>` with credit-type `subtitle` wherever a page text block inserts it, but that is the page text path's doing and depends on the subtitle actually being placed on a page.

MusicXML has no subtitle element and no way to add one. `<work>` offers only `<work-title>` and `<work-number>`, and the `identification` complexType is a closed `xs:sequence` with no `xs:any`, so a `<subtitle>` child would make the document schema-invalid rather than merely unread.

What is available is a non-standard `type` value. `creator`, `rights`, and `relation` are all `typed-text`, whose `type` is an unconstrained `xs:token`, and the specification says other type values may be used. `<creator type="subtitle">` therefore validates. It is rejected anyway, because `<creator>` is Dublin Core creator and the attribute is open for creative roles: writing the subtitle there asserts that the subtitle is a person who made the score. An importer that handles unknown creator types generically, and several list them, would print the subtitle in the composer block. Wrong metadata is a worse outcome than absent metadata, since a reader cannot tell it is wrong.

`<miscellaneous-field>` makes no such claim. Its own documentation describes it as the place for metadata not yet supported in the MusicXML format, which is this case exactly, and `mx::api` routes `EncodingData::miscellaneousFields` into `<identification><miscellaneous>` despite the field hanging off the encoding model.

`<movement-title>` is genuinely free, since Finale's Title goes to `<work-title>` per the entry above, and it is a standard element importers do read. It is not used for the subtitle because MuseScore and Dorico both surface `movement-title` as the piece's main title, so the subtitle would compete with the real one.

### Unresolved ties become let-ring ties

A tie whose start has no reachable end, either because Finale recorded no tie end or because the target entry is hidden, exports as `<tied type="let-ring">` rather than an unterminated `<tie type="start">`.

`<tied type="let-ring">` is MusicXML's element for exactly this: a tie that is drawn and sounds but has no destination note. An unterminated `<tie type="start">` is malformed, and importers that honor it leave the note sounding indefinitely. Finale's export writes the malformed form; Denigma does not follow it there.

A tie whose end is reached only through a repeat or other jump, such as one from the end of a first ending back to the start of the repeat, does have a destination, so it is not a let-ring tie. It exports as an outgoing partial tie: `<tie type="start">` with `<tied type="start">` followed by `<tied type="stop">`.

### A tie that arrives through a jump is drawn into its note

A note that a tie reaches through a repeat or other jump, such as the first note of a second ending held from before the first ending, exports as an incoming partial tie: `<tie type="stop">` with `<tied type="start">` followed by `<tied type="stop">`, the MusicXML spelling of a tie drawn into the note from the left. Finale's own export writes only the `<tie type="stop">` and `<tied type="stop">`, which leaves a reader without a start to pair them with. A stand-in tie-end shape exports the same way, whether or not a jump leads to its note, because the shape is drawn in either case. No incoming tie is written on a hidden note, and a jump does not produce one where the note it comes from is hidden. A note that the tie from the note before it already reaches gets no second tie.

### Music-font characters become symbols, splitting the run around them

A character that resolves to a canonical SMuFL name is exported as `<symbol>` rather than as text in its source font, and a chunk mixing mappable and unmappable characters is split so the glyph converts and the rest stays words. `utils::SmuflSymbolPolicy` models the alternatives, and `SplitSmufl` is the default. The `--all-fonts-available` assertion selects `PreserveText` instead, keeping every character in its source font.

Splitting and not splitting differ only for a mixed run, which is what a legacy metronome font produces when a note glyph and its number are typed together. Compare how each degrades on a system without that font. Splitting yields a portable glyph followed by digits and punctuation that any fallback font renders correctly. Not splitting keeps the whole run as text in a font the reader does not have, so the glyph renders as whatever character occupies that codepoint elsewhere. Denigma's own corpus shows the failure: `tempo_varied_staves.musx` carries "Tempo (♩=120)" in the legacy font Patmm, which Denigma used to export as a raw character that reads as "Tempo (∞=120)" anywhere Patmm is missing. It now exports `metNoteQuarterUp`.

The cost is real, and it is not recovered elsewhere. A reader who does have the font receives an unsplit run completely intact, kerning and all, because the font travels on the `<words>` element and the importer applies it. Some legacy metronome fonts kern a note against its number deliberately, and splitting discards that. So this policy knowingly degrades output for readers who would otherwise have had none.

It is chosen anyway because the two failures are not comparable. A reader with the font loses spacing: visible, minor, and obviously a layout matter. A reader without it sees the glyph replaced by whatever character occupies that codepoint, which reads as data corruption, gives no hint of the original, and cannot be repaired from the file. Preferring a small certain loss over an occasional unrecoverable one is the trade being made, and it is a judgement about which readers to favor rather than a case where one policy dominates.

What a `<symbol>` carries about its font follows from whether that font can draw the glyph. A SMuFL source keeps its whole font data, family included: the face really does contain the glyph under this name, so naming it gives a reader who has it the source's own design, while the family list degrades to its generic for a reader who does not, which is exactly what such a list is for. The generic is swapped for an engraving one, since the fallback appended for running prose would send a reader to a text font that cannot draw a glyph at all. A legacy source keeps neither its family nor its bold or italic, because the name means nothing in that face and there is nothing to point a reader at, and because a synthesized slant on a glyph that has none is not wanted.

Size is carried across only from an engraving font. A SMuFL engraving font sets one em to four staff spaces, which makes a point size portable from one such font to another and keeps a glyph deliberately smaller than staff size. Legacy engraving fonts promise nothing of the kind, so `smufl_mapping` records per font how many staff spaces one em actually spans, and the exporter multiplies by the resulting ratio rather than assuming it.

A text music font uses its point size to describe how a glyph sits alongside running text, not how large freestanding notation should be. Carrying that size onto `<symbol>` can therefore make a metronome note much too small after the legacy family has been dropped; a Windows-created file using Engraver Text T at 18 points produced a 7.38-point quarter note this way. Symbols converted from text fonts leave size unspecified and let the reader choose its music-symbol size. Unknown fonts do the same because their intended use cannot be established. An engraving font whose em is not staff-relative also states no size because no conversion can be derived.

Style and weight are always stated, since `mx::api::FontData` leaves them unspecified by default and an unspecified style inherits from whatever ran before; a legacy source gets an explicit normal rather than nothing, exactly as ordinary words do.

The scope of the trade is narrower than it looks. The policies diverge only for a run mixing mappable and unmappable characters in one font. A SMuFL font run is ordinarily a single glyph, which both policies convert identically, so the divergence is confined to legacy symbol fonts.

The default assumes the worst about the reader's fonts because Denigma has no way to know better. The user does, and `--all-fonts-available` is how they say so. Once the fonts are known to be present the faithful setting is `PreserveText`, which substitutes nothing at all: converting even a wholly-mappable run would replace the source glyph design with the reader's music font, which is the substitution such a user is declining.

This is also why MusicXML does not need to parse metronome markings out of expression text. Finale splits its own chunks at font changes, so "Adagio espressivo ♩ = 84" arrives as three chunks and exports as words, symbol, words: faithful text plus a portable glyph, with `<sound tempo>` carrying the playback.

### Typed letters become a dynamic only with corroboration

The dynamic classifier errs toward words. Characters that resolve to dynamic glyphs in a music font are a dynamic wherever they appear. Typed text is held to more than its spelling, because the letters of a dynamic also spell rehearsal letters, key names, labels, and the characters of symbol fonts. A boxed rehearsal letter "F" and a fthora sign typed as `F` in a Byzantine chant font were both being exported as `<f/>`.

Typed text never counts as a dynamic in any of these cases:
- in a symbol or SMuFL font, where a character the glyph lookup did not resolve is a glyph index rather than a letter;
- in an enclosed expression;
- in a group-assigned expression, meaning one filed under a tempo category, given a rehearsal-mark style, assigned to the top or bottom staff, or assigned through a staff list.

Otherwise the spelling decides what corroboration it needs:
- Letter spellings, from `pppppp` to `ffffff` and including `mf`, `sfz`, `fp` and `n`, must be filed under the Dynamics category, in which case capitals are accepted as well. Length makes no difference, so `f` and `ff` always classify alike.
- Written-out terms such as "forte", "sforzando" and "niente" name nothing else and need no category. The exception is "piano", which is also an instrument name.

The category never makes other text a dynamic, so "dolce espr." filed under Dynamics stays words.

The cost is that typed letter dynamics are lost where no category exists, as in legacy MUS files and in Misc. Those files keep their glyph dynamics and their written-out terms. Text exported as words still prints the same letters, whereas a false `<dynamics>` changes playback and misrepresents the score.

### A displayed metronome number keeps its fractional digits

A metronome equation whose number is written with a decimal point, such as "♩ = 132.5", is classified as a metronome mark and exported with those digits intact. `<per-minute>` is a string in MusicXML, so it carries the printed number as printed. Rounding it would misreport what the page says while gaining nothing.

The digits are assembled from integer conversions rather than from a floating-point conversion. Denigma calls `setlocale(LC_ALL, "")` at startup, so the stream and printf conversions for floating point emit the user's decimal separator, and a European locale would write `132,5` into a file every reader parses as a number. `std::to_chars` for floating point would answer this, but it is unavailable at the minimum macOS deployment target the project builds against.

Only the printed number is fractional. Finale's playback tempo, which is what reaches `<sound tempo>`, is an integer in the document, and the Tempo tool's own values are rounded to an integer inside musxdom before Denigma sees them.

### An expression's key velocity becomes its sound dynamics

An expression that plays as a key velocity writes `<sound dynamics>`, whatever kind of marking it is. MusicXML states the value as a percentage of a forte velocity of 90, and the attribute is a decimal, so the percentage is not rounded.

### An expression that plays through an executable shape has no sound

An executable shape replaces an expression's playback value with a series of values that changes over time. The expression's own value is then unused, and is often 0, which would silence the part if it were written as a key velocity. Denigma does not export the series, so such an expression writes no `<sound>` value from its playback settings, whatever those settings are. Its marking is written as usual.

A tempo expression of this kind at the start of the first measure also suppresses the starting tempo described below. The music does not start at the document's tempo, and no single number states the one it starts at.

### A swing expression's ratio comes from its percentage

The document stores a swing expression's value with 1024 as triplet swing. `<swing>` states a ratio, which is `300 + p : 300 - p` in lowest terms, where `p` is the value as a whole percentage of 1024. So 1024 is 2:1, 338 is 111:89, and 0 is `<straight>`. The value 1024 also gets the swing style "Standard".

### Every part starts with a tempo and a swing

The document has a tempo and a swing of its own, in its playback options. They are written as a bare `<sound>` at the start of every part, so that a reader does not fall back on a default of its own. Each is left out if an expression in any part sets one at the start of the first measure, because a tempo or swing governs the whole score even when only one part shows it. The tempo is also left out if an expression there takes its tempo from an executable shape.

A Tempo Tool change at the start of the first measure replaces the document's own tempo, even when Tempo Tool changes are not exported. The option is about changes during the music, and this is the tempo the music starts at. A document can turn off the playback of Tempo Tool changes, and then the one at the start is disregarded.

A document without swing says so with `<straight>`.

### A hidden expression is written as its playback

The tempo, key velocity or swing of a hidden expression is written as a bare `<sound>`, without the marking. Words cannot be hidden in MusicXML, and someone chose to hide these, but hiding a marking does not take away its playback. A hidden swing that repeats one already written in the same measure of the part is left out.

An expression whose marking is not written as a direction, such as a fermata on a note or one without text, has its playback written the same way. An expression assigned only to the score or only to the parts is different: it does not belong to the other at all, so neither its marking nor its playback is written there.

### A split-font metronome mark keeps both fonts

A metronome mark whose note and number come from different fonts, typically a music text font for the note and a text font for the number, writes the note's font on `<metronome>` and the number's on `<per-minute>`, which is what Finale's own export writes. A mark in one font writes that font on `<metronome>` alone. The equals sign and any dots are not given a font of their own, since MusicXML has nowhere to put one.

### A note drawn with its equals sign reads as both

Several legacy music fonts have one glyph that draws a note and an equals sign together; in Maestro it is character 242, a quarter note followed by "=". SMuFL has no such glyph, so no SMuFL mapping can name it. Denigma lists these glyphs by font and reads each one as a note followed by an equals sign, so a mark written with it becomes a `<metronome>` like any other. Finale v27 exports these marks the same way. A font is listed whether or not it has a SMuFL mapping. Without one, the mark is still recognized when its numerals are ASCII digits, because nothing else in the equation needs a mapping.

The numerals may also be a music font's own digit glyphs, such as Maestro's small tuplet numbers. These are read through the font's SMuFL mapping, so only a font with a mapping can supply them.

### Numerals drawn by music-font glyphs carry no font

When any digit of a metronome number comes from a music font's digit glyph rather than an ASCII digit, Denigma writes no font on `<metronome>` or `<per-minute>`. `<per-minute>` can only hold ASCII digits, and the source font draws something else at those codepoints (in Maestro, its large time-signature numerals), so naming it would show the wrong glyphs to a reader that has the font. Its point size is a music-font size and would misstate the text size for a reader that does not. The reader's default metronome style shows the number as intended. Finale's own export names the legacy font here; this is a deliberate difference. A number typed as ASCII digits keeps its font as usual, since that font then draws exactly what the page shows.

### Text in a standard symbol font becomes the Unicode it draws

A symbol font's character codes select glyphs. As text, they are whatever Latin-1 characters share those codes, so Greek typed in Symbol reads "Kurie" everywhere except in a program that has a symbol-encoded Symbol font and draws the text with it. When a published vendor table defines a symbol font's encoding, Denigma exports the text as the Unicode characters the font draws, and names no font family for it, since naming the font would ask a reader that has it to draw that Unicode in a symbol encoding. Only Symbol and Zapf Dingbats qualify; their tables are Adobe's, from unicode.org. A code the table assigns only a Corporate Use code point is left as its code.

No other symbol font is converted. A font's encoding is a fact only its vendor can state, so a mapping Denigma wrote for any other font would be a guess that Denigma must maintain indefinitely, and fonts like this are effectively unlimited. Wingdings has no published mapping file, and fonts such as SymbolGreek encode Greek with context-dependent diacritics that no character table can express. Their text keeps its codes and its font family, as Finale's own export does, so a reader that has the font still draws it and a post-processor can find it by font name. Each such font is reported once per export with a count of its runs, and the gap report marks those runs `unmapped`. A legacy music font that smufl-mapping describes is never reported: its table names its music glyphs, and the characters it does not name are ordinary text. A chord suffix in such a font names it on `<kind>`, which Finale's export does not, when the whole suffix is in that font. An ordinary suffix names no font, so the reader's own chord-symbol style still applies, and a suffix that changes font partway cannot name one, since `<kind>` holds the whole suffix as one string.

### Words keep the spaces at their ends

A `<words>` element whose text begins or ends with a space is written with `xml:space="preserve"`. Finale splits text at every font change and Denigma splits it again around music-font characters, so the space separating "Adagio espressivo" from the ♩ that follows, or "più" from its dynamic, is the last character of a run. An importer that trims the ends of each element would join the two. Leading and trailing line breaks do not count: they are returns left at the end of Finale text, and an importer is better left free to drop them.

### A pedal line's signs come from its text, not its caps

A visible pedal line writes `sign="yes"` on its start when the line's start text names a pedal, and on its stop when the end text is a release, so a "Ped. ____*" line draws its signs and a bare bracket does not. Finale's pedal caps are hooks drawn on the line itself, not the Ped. and * signs, so a line marked only by its caps stays a plain bracket. A start marking written with the single-letter P or S pedal glyph also writes `abbreviated="yes"`, on the line or on a sign-only pedal. Typed letters are not read as the short form, since a typed "P." is as likely to be a dynamic.

### Tuplet ratios are reduced, and the printed spelling travels separately

`<time-modification>` is written from the entry's cumulative ratio, so a Finale tuplet of six sixteenths in the space of four is exported as `3:2`. Finale's own export writes the unreduced `6:4`. The printed numbers are unaffected: `<tuplet-actual>` and `<tuplet-normal>` carry Finale's display number and reference number with their durations, so the tuplet still reads as "6 in the space of 4" on the page.

The two elements answer different questions, and MusicXML intends the split. `<time-modification>` states how long the note actually sounds, while the `<tuplet>` notation states what the engraver drew. Denigma takes the sounding ratio from `EntryInfo::cumulativeRatio`, which is the product of every tuplet in force at that entry, and lowest terms simply falls out of the fraction being normalized. Reduction is therefore a consequence of computing the right quantity, not a separate tidying step.

Copying Finale's display numbers into `<time-modification>` instead would be wrong as soon as tuplets nest, because the display numbers describe one tuplet while the timing effect is cumulative. Finale's own export shows the hazard. In `zwei_gesange.musx` it writes `36:16` for a tuplet whose notation reads 6:4, with durations that leave the piano's first voice holding 240 of the measure's 288 divisions, so the measure does not add up. Denigma's `3:2` for the same tuplet sums exactly.

Nothing is lost by reducing, and that holds unconditionally. `createTupletStart` always populates the display and reference numbers, including for a hidden tuplet, where `TupletDef::hidden` suppresses the show flags but leaves the values intact.

`<normal-type>` follows from the same reasoning. It names the reference duration of the tuplet whose ratio is being stated, so Denigma writes it only where one tuplet is in force and its reference duration differs from the note's own type. MusicXML reads an absent `<normal-type>` as the note's own type, which is what the common case wants and what Finale's own export also relies on.

Nested tuplets get none. There the ratio is cumulative and belongs to no single tuplet, so no reference duration describes it: pairing the innermost tuplet's reference with a cumulative count would state a span neither tuplet has. The default is the honest answer, and `<duration>` carries the timing regardless. This is why `tuplet-nested-singleton.musx` writes `12:1` with no `<normal-type>` on its last note while the first note of the same tuplet, under the outer tuplet alone, writes `6:1` with `<normal-type>quarter`.

### The tool a glissando was drawn with, not its line, chooses `<glissando>` or `<slide>`

`<glissando>` and `<slide>` are notated identically and differ only in the pitch motion they imply: a glissando sounds the discrete pitches in between, a slide is a continuous portamento. Denigma picks between them from the shape type, so the glissando tool yields `<glissando>` and the tab slide tool yields `<slide>`, whatever line either was drawn with. Finale's own export does the same.

The distinction is one of intent, and the tool the user reached for is where intent lives. The line's appearance travels separately in `line-type`, so nothing is lost by not consulting it, and consulting it would only restate what `line-type` already says. Deciding from appearance instead would discard the tool distinction entirely and preserve strictly less: in `glissando.musx` it disagrees with Finale on five of seventeen shapes, calling a wavy tab slide a glissando and a straight glissando a slide.

The roadmap once argued the opposite, that the referenced `others::SmartShapeCustomLine` should choose the element because a shape's type says nothing about its appearance. The premise is true and the conclusion does not follow. That a shape keeps whichever line style was in effect when it was created makes the style partly accidental, which is a reason to distrust it as a statement of intent, not a reason to promote it over the deliberate act of choosing a tool.

A tab slide on an ordinary staff still exports as a slide. The tool is meant for tablature but is routinely used elsewhere, and its meaning does not change with the staff it lands on.

There is no third case to fall back on. Finale attaches a line to noteheads only for the glissando, tab slide, and bend tools; a plain custom line is always beat-attached, so a note-attached pitch slide always carries a tool, and appearance is never consulted for this choice. Data outside what the Finale UI can author is not classified at all, for the reasons given under scope in the `classifier-design` skill.

Classification stays neutral about all of this. `classify::smartshape::Glissando` reports the two notes and the line, and `SmartShapeClassification::shapeType` reports the source tool; each exporter decides what to call it, because the vocabulary is MusicXML's, not the source's.

### A straight arrow beside a chord is an `<arrow>`, not an `<arpeggiate>`

A wavy arrow left of a chord is an arpeggio sign and exports as `<arpeggiate>`. A straight one in the same place is a strum arrow and exports as `<technical><arrow>` on the chord's first note, with the direction it points, as does a SMuFL strum-direction glyph wherever it is placed. The two signs do not mean the same thing: an arpeggio's arrow gives the order in which the pitches sound, while a strum arrow may point the way the hand moves, and a downstroke on a guitar sounds from low to high. Writing the arrow as an arrow leaves that interpretation to the reader instead of encoding a roll direction that may be reversed.

A straight arrow carries no placement, because it stands beside the chord rather than above or below it; a strum-direction glyph keeps its placement. The `smufl` attribute names the source glyph only when that is a standard SMuFL glyph: a Finale optional glyph such as `arrowUpShort` is not one a reader can look up, and `arrow-direction` already says which way it points.

### An unrecognized articulation is words at its note

An articulation symbol the classifier does not recognize has no MusicXML element, and `<other-articulation>` would claim it is an articulation. It is written instead as a `<direction>` at its note, with Finale's placement: a `<symbol>` when the classifier names a standard SMuFL glyph, and otherwise the character as `<words>` in its source font. When `--all-fonts-available` vouches for the reader's fonts, the character stays words in its font even when it has a SMuFL name, as text does. A Shape Designer shape has no text form and is not written. With `--drop-unknown-artics`, no unrecognized articulation is written: a reader without the source font prints the raw character, which in legacy files that draw music symbols at text-font code points is a stray letter or bracket.

### An ornament attaches to the note sounding under it

A wavy line's endpoint may fall where no entry begins, since these shapes are beat-attached. Denigma resolves such an endpoint to the note whose duration spans that tick, rather than synthesizing the hidden anchor rest that hosts a floating curve endpoint.

An ornament belongs to a note in a way a curve does not. A slur may legitimately begin in empty space, and its anchor rest carries a real position that the curve is drawn from. A trill beginning halfway through a whole note is still that whole note's trill, and MusicXML has no way to express an ornament floating between notes: `<wavy-line>` lives inside a note's `<ornaments>` or nowhere. Anchoring it to a hidden rest in a reserved voice would technically place it while leaving readers to render an ornament on a rest, or ignore it.

A hidden entry never hosts an ornament, whether it is the endpoint's own entry or the one sounding under it. Legacy Finale realized a trill as hidden playback entries in another layer with the line attached to them, and modern Finale keeps such data while re-anchoring the shape to a visible position. An ornament on a note nobody sees is an ornament on nothing, and a reader that draws the line from the visible notes can fail on it (OpenSheetMusicDisplay does). The endpoint falls through to the visible note sounding at its tick, then to the anchor rest. No checked-in fixture exercises this, because modern Finale discards the legacy playback entries when such music is copied; the case was verified against a legacy score.

The anchor rest remains the last resort, for an endpoint with no sounding note under it at all.

### A glissando's printed label comes from the line's center text

`<glissando>` and `<slide>` carry one unformatted string, which is the only place MusicXML has for the "gliss." label Finale keeps on a custom line. Denigma takes it from the center full text, falling back to the center abbreviated, start, and end texts in that order.

The label's own font, size, and styling are dropped, because the element has no attributes for them. That is the trade this element forces, and it is worth taking: the alternative is the label vanishing entirely, which is what `appendGeneralLine` still logs for center text on a bracket or dashes line, where MusicXML offers no home at all.

### A wavy line keeps its SMuFL glyph only when MusicXML can name it

`<wavy-line smufl="...">` accepts only the multi-segment `wiggle*` glyphs and the guitar vibrato strokes. Denigma sets the attribute for a line character in that vocabulary, meaning the `wiggleVibrato*`, `wiggleSawtooth*`, `guitarVibratoStroke`, and `guitarWideVibratoStroke` families a vibrato line uses, and omits it otherwise, notably for the `ornamentZigZagLine*` characters a trill line may use.

Omitting is not merely conservative. `mx::core::SmuflWavyLineGlyphName` repairs an unparseable value rather than rejecting it, rewriting an out-of-vocabulary name to a `wiggle` placeholder, so passing one through would silently substitute a different glyph. Losing the override leaves the reader to draw its default trill or vibrato line, which is closer to the source than a wrong glyph.

### A chord symbol MusicXML cannot represent is written as words

When a chord symbol cannot be represented as `<harmony>`, Denigma writes its visible text as
`<words>` in a `<direction>` at the chord's position. The text stays visible to every reader
without claiming harmonic content MusicXML cannot express. Finale's own export also writes text in
this situation.

Each stretch of the suffix in one font becomes its own `<words>`, in that font. A suffix can change
font partway, such as a letter in a text font followed by an arrow in a symbol font. Finale's export
writes the whole suffix in the first font, which turns the arrow into whatever letter its code is in
the text font. Keeping each font lets a reader that has the symbol font draw the arrow, and keeps the
font name for anyone who post-processes the text. A glyph that Denigma resolves to Unicode, such as
a flat in a music font, reads the same in any font, so it stays in the words beside it rather than
starting words of its own in the music font.

A chord that hides its root is the case that arises. Finale lets a chord hide its root and still
show its suffix, which is how a score prints plain text, such as "Un." for a unison passage, on the
chord-symbol line. `<harmony>` requires a root, numeral, or function, and a chord that hides its root
offers none.

A placeholder root, such as `<root-step text="">C</root-step>`, was rejected. It would assert a
chord the score does not contain, which a reader could play, transpose, or print as "C". The words
path applies whether or not the suffix parses as a harmonic quality, because a quality without a
root is still only printed text.

A chord that hides both its root and its suffix is still omitted, as is one whose hidden root leaves
only an alternate bass or a fretboard visible. A `<frame>` cannot exist outside `<harmony>`, and no
document has yet shown a bass-only chord symbol.

### A font-based fretboard is recognized from the chord assignment alone

Finale can draw a chord's fretboard from a font character instead of a diagram. Denigma counts those
so it can report them, and decides from `details::ChordAssign::useFretboardFont` together with that
assignment's own `showFretboard`.

`options::ChordOptions` is not consulted, even though it carries `useFretboardFont`, `fretStyleId`,
and `fretInstId`. Those are the values Finale copies into a chord when the chord is created; they do
not override it afterwards. A document whose option is off can hold chords whose own flag is on, so
reading the option would misreport every chord changed after creation.

Staff-level hiding is a genuine suppression rather than a creation default, but it stays with
`musx::util::calcFretboardDisplayData`, which owns the visibility decision. The count can therefore
include a chord whose fretboard the staff hides. That is accepted so the rules are not forked: the
report says these chords ask for a font fretboard, which those two flags establish on their own.

### A first-fret label is always printed to the right of the frame

MusicXML's `<first-fret>` takes a `location` of `left` or `right`. Denigma always writes `right`.

Finale offers no choice of side. Its fretboard style has a Show Fret Number option and a label
string, and that is all; `others::FretboardStyle` matches, carrying `fretNumText` and offsets for
nudging the label but no field for which side it sits on. Finale's own exports write
`location="right"` throughout. Emitting anything else would invent a distinction Finale does not
make.

The label itself is the fret number followed by `fretNumText`, giving `4fr.` for a diagram starting
on the fourth fret. Both attributes are omitted when the chord assignment has no fretboard style.

### A barre endpoint stopped above the barre gets its own frame note

A MusicXML barre is a `start` and a `stop` on two frame notes, and lies on their fret. Finale anchors a barre to its two endpoint strings and its own fret, whatever is played on those strings, so an endpoint string can be stopped above the barre: a barre at the eighth fret with string 1 stopped at the tenth. Denigma writes the marker on a second frame note on that string at the barre's fret, after the note for the stopped fret, so the string has two frame notes. The schema allows any number of frame notes per string.

This is how MuseScore writes such a diagram, and its importer pairs a `start` and a `stop` only when they share a fret. Finale's own export instead puts the marker on the stopped note, giving endpoints on different frets; MuseScore drops that barre, and a reader that draws it draws it at the wrong fret. A marker on an endpoint note that is already on the barre's fret needs no extra note, and an endpoint string with no note above the barre keeps the marker on its own note.

### A brass slide goes on the note the classifier names

A Finale brass articulation (scoop, plop, falloff, doit) belongs to the entry, but a slide belongs to one note. The articulation classifier deals an entry's slides to its notes and names each one's note in `classify::articulation::NoteSlide`, which documents the rule; the exporter appends the slide to that note and drops one that names none.

### Enclosing articulations become notehead parentheses or editorial levels

Finale cannot enclose a note or rest in parentheses or brackets, so an author draws the enclosure with a pair of positioned articulations. The articulation classifier pairs them in `classify::articulation::BracketEnclosure`, which documents the rule and names the enclosed note, or encloses the whole entry for a rest. The exporter writes neither articulation. Parentheses around a note become `parentheses="yes"` on its `<notehead>`. MusicXML has no notehead brackets, so brackets around a note become `<level bracket="yes"/>` on its `<note>`, which keeps the shape that distinguishes editorial additions from the composer's own parentheses. A rest has no notehead, so an enclosed rest writes `<level parentheses="yes"/>` or `<level bracket="yes"/>`, the encoding the MusicXML community recommends for an editorial rest. Each level has empty text, because Finale records no editorial source to name.

Writing the delimiters as `<other-articulation>` fallback marks would keep the glyphs, but importers would stack them above or below the note without knowing they enclose it, and positioning them beside the notehead would mean computing layout.

An enclosure around several entries is drawn with an opening delimiter on the first entry and a closing one on the last, which the classifier reports as the two ends of a `classify::articulation::SpanningEnclosure`. Each end is a `<level type="start">` or `<level type="stop">` on its entry's first note, with `parentheses` or `bracket`, the form MusicXML gives editorial marks that cover a run of symbols. The exporter does not pair the ends; a reader does. A note already carrying a level keeps it, and the end is not written, since a note has one level.

### A notehead glyph drawn in parentheses becomes notehead parentheses

Some glyphs draw a notehead and its parentheses together: `noteheadBlackParens` and its half, whole and double whole counterparts, and the legacy characters for them. A legacy double sharp in parentheses, used as a notehead, draws an x notehead in parentheses. The classifier reports such a glyph as the notehead inside the parentheses, marked `parenthesized` (`classify::NoteheadClassification`), and the note writes that notehead with `parentheses="yes"`. MusicXML 4.1 defines notehead parentheses to surround the accidental and augmentation dots as well as the notehead (w3c-cg/musicxml#736), while the glyph encloses only the notehead. The note is written with parentheses all the same, as MNX writes its enclosure, so one meaning holds wherever the glyph appears. Because the notehead inside is a regular one, a parenthesized note can be the stopped note of an artificial harmonic. It keeps its parentheses there, which commonly mark the string as open, so a reader can tell such a harmonic from one whose note is stopped.

### An arpeggio marks every note it rolls through, and stops at the part boundary

`<arpeggiate>` is a per-note element, not a span: MusicXML draws the roll from the notes that carry
one, so Denigma marks every exported note of the entries the arpeggio covers. `<non-arpeggiate>` is
the opposite and marks only the two ends, which is why the two share a candidate list but not an
attachment rule.

An arpeggio reaching a second entry of the same part, whether a second voice or a second staff of a
piano, is one roll drawn across both. Those notes take a shared `number` and `unbroken="yes"`. The
number only has to tell apart rolls that sound at the same time, so it cycles through the range
`number-level` allows rather than counting up without bound.

An arpeggio between two Finale staves that became two MusicXML parts is not representable: the
element has no cross-part form, and the notes at the far end are in a document region this part
cannot address. Denigma marks the notes it can reach and writes neither attribute, so the surviving
end reads as an ordinary arpeggio on one chord rather than as half of a broken pair.

The `direction` attribute is the arrowhead, not the roll direction, so only an arpeggio Finale drew
with an arrow becomes `arpeggiateUp` or `arpeggiateDown`. A plain rolled chord is written bare, which
is already an upward roll to a reader.

### A concert-pitch document is a concert score

The effective pitch display setting defaults to Finale’s `showTransposed` value for the score or linked part being exported. The MusicXML pitch-display override can force written or concert display without modifying the source document. Concert display respects `keepWrittenOctaveInConcertPitch`. The effective display setting is resolved once for each exported score or linked part. Written display uses musxdom’s `PitchMode::Written`; concert display uses `PitchMode::ConcertWithOctavePreference`. Musxdom handles octave retention for the current staff transposition, including unison and instrument changes.

Written display exports transposed pitches with `<transpose>` and no `<for-part>`. The explicit override supports importers that ignore `<for-part>` and would otherwise lose instrument transposition from a concert-score export. Preserve mode remains the default so each score or linked part follows its own Finale setting unless the caller requests an override. Other output formats ignore this option, following the general policy for inapplicable options.

A document exported in concert pitch is written with `<concert-score/>`, even when none of its instruments transposes. That is the display mode the file is in, and stating it costs nothing.

Its transposing instruments are written with `<for-part>`, which describes the part made from the score, rather than `<transpose>`, which MusicXML reserves in a concert score for octave transpositions the score itself shows. The one octave case Finale shows is the one `keepWrittenOctaveInConcertPitch` keeps written, so that stays a `<transpose>` with no for-part, since the part reads exactly what the score does. An octave that is not kept, such as a piccolo at sounding pitch, is a for-part like any other interval.

Only one of the two is in effect at a time, and each replaces whichever was in effect before. A change writes only the element it exports as, so a player changing from English horn to piccolo gets the piccolo's `<transpose>` and no cancelling for-part. A return to concert pitch is a `<transpose>` with no interval, whether it ends a transposition or a for-part. This matches Finale's own export of a concert score.

### Key signatures are evaluated per measure

Finale key changes occur at measure boundaries. The exporter uses musxdom's `Measure::createKeySignature(staffId)` for the effective global or independent staff key, and `Staff::calcUsesWrittenPitch(pitchMode)` to select its written or concert values. Contextual note properties are calculated by musxdom with the same pitch mode.

### A forced transposition clef is always the part's clef

A Finale transposition that forces a clef (`setToClef`) replaces every clef change on the staff at written pitch. When a concert score displays the staff at sounding pitch, that clef is written as the for-part's `<part-clef>` even when it matches the score's clef where the for-part begins, because without it a later clef change in the score would carry over into the part. When octave retention selects written pitch, the forced clef applies to the score itself. This includes unison: enabling octave retention activates a forced written clef even at a zero interval.

### A staff Finale lists twice is one part

A Finale staff list can name the same staff more than once. Finale's own export writes a part for each appearance and divides some of the staff's markings between them. Denigma writes one part with all of the content, because the staff is one instrument and a second part would make it play twice. MusicXML cannot say that a part is drawn in two places, so the other appearance is lost, and an Info message names the staff. The part is placed at the staff's first appearance.

### A part's names follow its top staff, and its sound follows its instrument

A staff style can change a staff's full or abbreviated name, or whether its names are shown, with or without changing its instrument. Names are therefore tracked as staff state. Each change of the top staff's names or their visibility writes `<part-name-display>` and `<part-abbreviation-display>` in that measure, with `print-object="no"` when the names are hidden. The two are always written together, even when only one of them changed, so a reader never pairs a new name with a stale abbreviation. A change that leaves the texts and their visibility the same, through different text blocks holding the same names, writes neither.

The new sound comes from musxdom's instrument for the part instead, since that is what the part was made from. musxdom already decides whether the staves of a multistaff instrument agree about a change and reports the ones that do not, so Denigma neither repeats nor second-guesses that check, and writes one `<instrument-change>` per change on the part's first staff. That instrument is the score's, so in a linked-part document the sound follows the score's staff styles while names and transpositions follow the part's.

### An accidental in a part or group name is an accidental-text run

`<part-name>` and `<part-abbreviation>` are plain text, so a name such as "Clarinet in B♭" keeps its accidental there as a Unicode character. Wherever a name has an accidental, Denigma also writes `<part-name-display>` and `<part-abbreviation-display>` as `<display-text>` and `<accidental-text>` runs, as Finale's own export does, so a reader can draw the accidental in a music font. This applies both at the start of a part and at mid-part name changes. Changes of name are still detected by comparing the Unicode text. A part group's `<group-name-display>` and `<group-abbreviation-display>` are written the same way.

At the start of a part, a hidden name gets the same display a shown one would, with `print-object="no"`, because a reader shows or hides the display independently of `<part-name>`. Finale's export writes no display for a hidden name, which loses its line breaks and accidental runs for a reader that later shows it.

### An instrument is named after its playback route

A part's instrument takes Finale's playback route name when there is one, which matches Finale's own export. Without one it falls back to the standardized SoundID string, and then to the raw instrument UUID. The part's and the instrument's display names are left out of this chain on purpose, because they name the part rather than the sound. `soloOrEnsemble` is written only when the instrument's solo and ensemble UUIDs map to the same SoundID, since only then does the SoundID leave the two indistinguishable.

### A kit piece is one instrument for each percussion sound

A note that a percussion map assigns is written as `<unpitched>`, placed by the map's staff position, and names the instrument that plays it. The part's first instrument stays the staff's own, so a part keeps its sound and name whether or not it has a kit. Once a part has kit pieces, every note in it names an instrument, as MusicXML expects of a part with more than one: a note off the percussion staff, such as one under a staff style that makes the staff pitched, and a percussion note whose note type Finale does not know, both name the staff's own instrument, as Finale's export does. Each other instrument is a kit piece: a percussion note type and the copy that distinguishes duplicates of it. Kit pieces are not keyed by percussion map, because the position and notehead a map gives a note travel on the note itself, so two maps that place the same drum differently still play one instrument.

A note on a percussion staff that the map does not assign is still a percussion note. Finale plays it as the MIDI key of its concert pitch, so it is written as `<unpitched>` at its own staff position, without its accidental, and names an instrument for that key: `P5-M75` for key 75, named `MIDI76` after the key counted from 1, as Finale names it.

A kit piece is declared the first time a note plays it, not for every note in the maps the part uses, so the instrument list holds only what the part plays. Its id is the part's id followed by the note type (`P5-pn8`, and `P5-pn8o2` for its second copy), so it leads back to the note type in the Finale document rather than to the order the notes came in. A piece writes its key as `<midi-unpitched>`, plus one, because MusicXML numbers MIDI notes from 1 and Finale from 0.

The key of a piece the map assigns is General MIDI's, whether or not Finale's playback resources are supplied. A note the map does not assign has only the key of its pitch, which belongs to whatever device the staff plays. Finale's own export writes the key of the note's playback device instead, but a device's numbering means nothing outside Finale: Garritan's snare drum plays key 60, which a reader that assumes General MIDI takes for a high bongo. Dorico builds the right kit from General MIDI's keys and [a stock one from Garritan's](implementation_notes.md#dorico-identifies-kit-pieces-by-general-midi-keys). For the same reason, a note type the device does not play is still a kit piece, where Finale writes no instrument for it.

A note type with no General MIDI key of its own, such as a left-hand snare stroke, takes that of its nearest parent instrument that has one. Finale's playback follows the same chain for a type its device does not list. The borrowed key can equal another piece's, which has [a cost in MuseScore](implementation_notes.md#musescore-draws-kit-pieces-that-share-a-key-alike), but a piece with no key fares worse there. The few types with no key anywhere in their chain write none.

Kit pieces carry no `<instrument-sound>`, as in Finale's own export: only the part's own instrument has a sound, such as `drum.group.set`. In tests, adding them [gained nothing](implementation_notes.md#sound-ids-on-kit-pieces-gain-nothing).

### A note under a percussion clef is unpitched

A note under a clef that exports as a percussion clef is written as `<unpitched>` at its staff position, without its accidental, even on a staff with no percussion map, because Finale's own export does so. Whether a clef is a percussion clef comes from its glyph or from the staff's percussion notation style, not from its position, so a percussion clef drawn on the treble clef's line is still one. A percussion notation style makes the clef a percussion clef even when its glyph is a pitched clef, where Finale's own export writes the pitched clef, as in the Melodic Dictation answer worksheets. Such a note names no instrument unless the part has kit pieces. A percussion clef is written without `<line>`, as Finale writes it, because MusicXML places notes under a percussion clef at treble positions whatever its line.

### A blank clef is a hidden clef

A blank clef, which draws nothing, is written as the clef its position describes with `print-object="no"`, so it keeps its line and octave. Finale's own export writes `<sign>none</sign>`, which MusicXML 4.0 deprecates in favour of `print-object`.

### Staff lines count from the bottom line the staff draws

MusicXML numbers a staff's lines from 1 at the bottom and has no notion of where a reduced staff sits within five lines, so a staff's line 1 is the bottom line it has. Finale numbers staff positions from the staff's reference line instead, and a one-line staff can draw its line at any height. `musicXmlStaffPosition` converts between the two, and everything placed by staff position goes through it: the clef's `<line>`, and the display step of rests and unpitched notes. A note under a percussion clef on a one-line staff that draws the middle line of five is therefore written at E4, the bottom line, not at B4, and the same note in the next measure can change display step when the staff's lines change. This matches Finale's export and the one-line staff of the MusicXML percussion tutorial. Under a pitched clef, the clef's line moves instead, so pitches are unchanged: a treble clef over a one-line staff that draws the middle line of five is written on line 0, so that the line is B4 as Finale draws it. Finale's own export keeps such a clef on line 2, which a reader would take to put E4 on the line.

MusicXML could instead keep every staff at five lines and hide the ones Finale does not draw with `<line-detail print-object="no">`, which would keep display steps steady and leave a pitched clef on its usual line. Denigma does not do this for contiguous lines: it depends on readers honoring hidden lines, since a reader that ignores them shows five visible lines, and it departs from the convention that tools and Finale's own export follow for one-line percussion staves. A custom staff that leaves lines out between its top and bottom lines has no other encoding, so only there is the full span written as `<staff-lines>`, with each line it leaves out hidden by `<line-detail print-object="no">`. Hidden lines count in MusicXML's line numbering, so its notes sit where they would on the contiguous staff with the same bottom line. Finale's own export closes the gaps instead, writing only the number of lines it draws. Neither encoding of a reduced or gapped staff imported usefully into the notation programs tried, so the choice rests on the specification and on what the file preserves: Finale's encoding loses the gaps, and Denigma's keeps them for a reader that honors hidden lines.

The same holds for a staff that hides all its lines while keeping their positions. Denigma writes its lines with every one hidden, so the clef and notes keep their places on lines that are not drawn. Finale's own export writes such a staff as visible lines, which a reader that ignores hidden lines also shows.

### A staff-details change is written where its staff style starts or ends

A staff style can start or end anywhere in a measure, and each change of a staff's lines, size, tablature settings or visibility is written as `<staff-details>` at that point, even partway through a note. The position is in the staff's time, scaled to the measure's time when the staff has its own time signature. Finale's own export can place `<attributes>` only between notes, so it moves a change that falls inside a note to the next note. Denigma keeps the authored location and lets mx reach it with `<backup>` and `<forward>`; the notes are unaffected either way, because each one is placed by the staff in effect where it starts.

### A repeat sign is written only where it hides nothing Finale shows

Finale's alternate notation can replace one layer with a one- or two-bar repeat sign and leave the other layers visible. MusicXML's `<measure-repeat>` covers the whole staff and cannot except a voice. Where another layer has visible notes, Denigma therefore writes the notes of every layer and no sign, because a reader that draws the sign would hide music the source shows. Slash and rhythmic notation can except voices, so visible notes in other layers do not prevent them: they are written with an `<except-voice>` for each voice that stays in ordinary notation.

A two-bar sign stands for two measures. Pairs are counted from the first measure of the style (`classify::appendMeasureRepeats`), so a style over an odd number of measures covers one more, as Finale draws it. A pair is written or left out as a whole. It is left out where it would reach back before the first measure or past the last, and a different repeat or slashes inside it are ignored.

A repeat sign stands for whole measures, so a measure cannot show both a sign and slashes. Where a staff's own repeat signs resume partway through a measure, after a style with slashes ends there, one of the two has to give way. The sign is written for the whole measure and the slashes are left out. The measure's notes are written either way.

### Force Hide Staff hides the staff with print-object

A staff hidden by Finale's Force Hide Staff, through its own setting or a staff style, writes `<staff-details print-object="no">` where it is hidden and `print-object="yes"` where it returns. Cutaway keeps the staff's space and writes `print-spacing="yes"`, as Finale's own export does. Collapse in Score and Parts gives up the space and writes `print-spacing="no"`. Finale's export leaves `print-spacing` out there, but an explicit value does not depend on what a reader assumes for a missing one. Collapse in Score Only hides the staff in the score's export and not in a linked part's. The notes of a hidden staff are written as usual: the staff's `print-object` hides them, and marking each one would only repeat it. A staff that an optimized system leaves out is layout, not hidden (see "System breaks come from authored sources only").

### A tablature staff states its open tuning, and the capo separately

A tablature staff writes the open pitch of each string as `<staff-tuning>`, its capo as `<capo>`, and `show-frets="letters"` when Finale shows letters, wherever its tablature settings change. The tuning is that of the open strings without the capo, at sounding pitch, as MusicXML specifies and as Finale's own export writes it (`BrookeWestSample.xml` in the mx corpus, written by Finale 2011 through Dolet, tunes D2 to D4 under a capo on the fourth fret). Lines are listed from the bottom up, as Finale lists them. Finale stores each string's pitch only as a MIDI number, so the tuning is spelled with flats when the staff's concert key has flats and with sharps otherwise. A capo or letters that Finale removes is stated as `<capo>0</capo>` or `show-frets="numbers"`, because MusicXML keeps the last value in effect. Finale's tablature layout settings that MusicXML cannot express are not exported: the vertical offset of fret numbers, breaking the lines at numbers, and showing the clef only on the first system.

### A tablature note states its string and fret as Finale shows them

Every note of a tablature staff carries `<string>` and `<fret>` from `musx::util::Tablature`, which reproduces the strings Finale chooses and the frets it displays. The fret counts from the capo, as Finale displays it and as its own export writes it. Both are always written, whatever the spacing of the frets: MusicXML has no way to state that spacing, so a reader could not work the fret out from the pitch for an instrument with diatonic frets. A note that falls between two diatonic frets is written at the fret below, where Finale shows it, and logged. A note below the open pitch of every string it could be on has no fret, and gets neither element.

### Repeat-ending geometry is left to the importer

Denigma exports ending structure, pass numbers, and labels, and leaves bracket position, hook length, and label offsets unspecified. MX can represent these fields, but mapping Finale's geometry to MusicXML has not been established. The importer engraves the endings with the rest of the score.

### Only an ending's Show setting hides it

An ending whose Show setting is off exports with `print-object="no"` on its `<ending>` elements, so the repeat still governs playback while the bracket stays hidden. An ending's staff list, Top Staff Only setting, per-staff hiding, and a staff's Display Endings and Text Repeats setting do not hide it. They choose which staves of a score display the bracket, which in MusicXML is the ending's system relation, and `mx::api::EndingData` cannot express that. Writing `print-object="no"` on the excluded parts would also hide the ending in parts extracted from the score, where every player needs it.

### Credits retain each visible font run

A page text block becomes one credit. Its first visible run carries the existing page anchor, justification, and enclosure; subsequent runs carry their own fonts and continue without explicit positions. Hidden text is omitted and adjacent visible chunks with equal fonts are joined. This preserves formatting without computing glyph positions.

### Staff-hidden key signatures keep their musical meaning

A staff's Display Key Signatures setting hides the exported key with `print-object="no"`, preserving its alterations and mode. Finale's separate keyless and Hide Key Signature and Show Accidentals modes retain their existing zero-fifths, mode-none representation.

### A staff that ignores key signatures is in C major

A staff with Ignore Key Signatures, or with a percussion map, reads and plays its notes as if the key were C major, whatever key the rest of the score is in. Percussion notation without a percussion map keeps the score's key. Its key is therefore written as C major, the key its music is in, transposed as the staff's transposition requires: a B-flat instrument that ignores key signatures is written in D major, with its notes transposed to match, as Finale shows the staff. Finale's own export writes the score's key on a non-transposing staff of this kind, which describes the staff as being in a key its notes do not follow and makes a document polytonal by one setting. On a transposing staff, its export writes the notes as if the written staff were in C, which is neither what Finale shows nor what it plays, and it also places them in an octave Finale does not show. Denigma writes the notes as Finale shows and plays them: a note on a percussion staff in G major that Finale plays as B5 is exported as B5, not F♯6.