# MusicXML MX API Gaps

Notes collected while implementing Denigma's MusicXML exporter. These are MusicXML features or Finale/MUSX requirements that are currently difficult or impossible to express through `mx::api`. Denigma implementation work and MusicXML specification limitations belong in the [MusicXML feature roadmap](roadmap.md), not here.

## Compressed MusicXML Archives

### Score, linked parts, and archive relationships

The MusicXML archive format can contain a root score document and related part documents. For Denigma, a useful `.mxl` export must package the score and every linked part that the converter can emit, rather than placing only the score in an archive. The archive must preserve the relationship between those documents through the appropriate MusicXML linking model and identify the score as the package root.

Denigma's converter currently emits the score and parts as independent multi-output documents. `mx::api` has no package-level model for collecting those documents, assigning their archive paths, expressing the score-to-part relationships, or coordinating the root `META-INF/container.xml` entry with the linked documents. The existing ZIP utilities can write archive entries, but they do not provide this semantic layer.

Needed API shape: a package or multi-document export model that owns the score and linked parts, assigns stable document names, records the score/part relationships, and exposes the root document and archive entries to the writer. This is the prerequisite for meaningful compressed export. A score-only archive is a possible mechanical proof of concept, but is not a useful user-facing Denigma feature by itself.

### Embedded SVG shape resources

Finale's compressed MusicXML files may also carry SVG resources for Shape Designer artwork and link those resources from the MusicXML documents. The exporter already has SVG shape generation, but `mx::api` has no package-resource model for declaring embedded graphics, assigning archive paths, or linking them from the relevant MusicXML elements.

Properly converting Finale shapes that contain embedded text also requires access to the fonts used by those shapes and a font rasterization or outline library such as FreeType. That is a particular deployment challenge for WebAssembly builds, but it affects any environment where the source Finale fonts are unavailable. Without those fonts, an SVG conversion may preserve the shape geometry while rendering embedded text incorrectly or not at all.

Needed API shape: optional package resources with MIME type, stable archive path, and links from the MusicXML representation to the resource. The rendering path additionally needs a reliable font-loading and FreeType-compatible policy for the target environment. This should remain separate from the score/part packaging work: SVG shape embedding may improve fidelity, but it is not a prerequisite for the core linked-score-and-parts archive, and importer support appears inconsistent.

## Staff Details

### Staff-details fields beyond staff-lines and staff-size

MusicXML `<staff-details>` can represent more than line count and staff size, including staff type and print controls.

`mx::api::StaffData` exposes `staffLines`, `staffSize`, `staffScaling`, staff tunings, capo, show-frets, and per-line `<line-detail>` (`lineDetails`: width, color, line type, and visibility of a single line). Staff type and the `print-object` and `print-spacing` attributes of `<staff-details>` itself are still unavailable.

Needed API shape: a staff details data object with optional fields for the MusicXML `<staff-details>` children and attributes that MX intends to support.

### Mid-measure staff details

MusicXML allows `<attributes>` elements mid-measure, and `<attributes>` may include `<staff-details>`. The spec says mid-measure attributes affect the music in score order.

`mx::api::StaffData::staffDetailsTickTimePosition` places a staff's staff-details change partway through a measure, but a staff has only one such position per measure, shared by `staffLines`, `lineDetails`, `staffTunings`, `capo`, `showFrets`, `staffSize`, and `staffScaling`. A staff that changes these settings more than once in a measure cannot be represented. Requested in [webern/mx#597](https://github.com/webern/mx/issues/597).

Until then, `assignStaffAttributes` writes each measure's changes together at its last change, with the state the measure ends with (`classify::iterateStaffStateChangesByMeasure` and `classify::foldStaffStateChanges`), and logs the measure at Verbose. An earlier change in that measure takes effect late, and a staff style that begins and ends within the measure is lost.

Needed API shape: a vector of staff-details changes on `StaffData`, each with its own `tickTimePosition`, written and read the way `clefs` are.

## Clefs

### Clef size percent

MusicXML `<clef>` supports size-related attributes such as symbolic `size` and font-size/style attributes. Finale mid-measure clef entries include a percent value.

`mx::api::ClefData` does not expose clef size or font-size controls. Denigma cannot currently export Finale's per-clef percentage setting through `mx::api`.

The shared symbolic `size` attribute belongs to the cross-element gap below. The remaining clef-specific need is a font-size control, or another supported mapping that can represent Finale's arbitrary percentage value.

## Symbol Sizes

### Consistent `symbol-size` support across applicable elements

MusicXML uses the shared `symbol-size` values `full`, `cue`, `grace-cue`, and `large` on several elements, including note `<type>`, `<accidental>`, `<accidental-mark>`, `<clef>`, and `<level>`. This visual sizing is distinct from the semantic meaning of the element.

`mx::api::SymbolSize` is available for standalone and ornament accidental marks, but the API does not expose this attribute consistently across other elements. In particular, `mx::api::DurationData` carries the note type but not its `size`, while `mx::api::NoteData::isCue` only requests the semantic `<cue/>` element. The writer therefore cannot emit an explicit `<type size="cue">` or `<type size="grace-cue">`.

MusicXML defines an implicit cue size for a note containing `<cue/>`, and an implicit grace-cue size when `<grace>` and `<cue/>` are both present. However, importers do not all honor those defaults consistently. Denigma should retain `<cue/>` for cue semantics and also explicitly set `<type size="cue">` on ordinary cue notes and rests and `<type size="grace-cue">` on cue grace notes. The size must remain independently controllable so that the API can also represent visually cue-sized notes that are not semantic cues.

Remaining API work: expose the existing public symbol-size enum on each API data type whose MusicXML element supports the shared `size` attribute, with complete reader, writer, and comparison support. For notes, the field should belong to the data that writes `<type>` and remain independent of `NoteData::isCue` and grace state.

The remaining elements should share the existing public `SymbolSize` enum rather than adding a cue-note-only field. Once available, Denigma should explicitly populate it for both cue notes and cue grace notes.

## Ties

### Notation-only ties and one-ended visual ties

MusicXML separates sounding ties (`<tie>`) from notated ties (`<notations><tied>`). The `<tied>` element supports `start`, `stop`, `continue`, and `let-ring`.

`mx::api::NoteData` exposes `isTieStart` and `isTieStop`, which write `<tie>` and `<tied>` together, and `incomingPartialTie` and `outgoingPartialTie`, which write the one-ended ties into and out of repeats, endings, and codas, each with its `<tie>`. The generic `CurveType::tie` attachment path can emit notation-only start, stop, and continue elements, but it is separate from the tie fields above. Denigma therefore has no unified public API for a tie that is drawn but does not sound, or for playback `<tie>` / `time-only` semantics independent of the drawn tie.

Needed API shape: a tie-notation data model separate from playback tie booleans, allowing notation-only ties without writing `<tie>`, and playback semantics modeled separately when Denigma can infer them.

### Curve orientation on a regular (paired) tie

Finale can freeze a tie's curvature direction on a per-note basis (`details::TieAlterStart`), and its own MusicXML export writes this as `<tied orientation="over|under" type="start"/>` even on an ordinary paired tie (one with a matching `<tie>`/`<tied type="stop">` elsewhere).

`mx::api::NoteData::isTieStart`/`isTieStop` write both `<tie>` and an undecorated `<tied>` together, with no orientation field. The only other channel for `<tied>` orientation is `mx::api::TieLetRing` (which hardcodes `type="let-ring"`, so it cannot represent a paired tie) or a `CurveType::tie` entry in `noteAttachmentData.curveStarts`/`curveStops` (which `NotationsWriter` emits as its own separate `<notations>` block, independent of `isTieStart`/`isTieStop`). Setting both on the same note does not merge the two — it produces two `<notations>` blocks, each with its own `<tied type="start">`, i.e. duplicated/conflicting notation rather than one decorated `<tied>`. Switching to the `CurveType::tie` path instead of `isTieStart` would fix the duplication but silently drop the sound-level `<tie>`, since that element is only ever written from `isTieStart`/`isTieStop`. Denigma therefore currently applies `TieAlterStart` orientation only to let-ring ties (`applyTieAlterStart` in `musicxml_notes.cpp`), and drops it for regular paired ties.

Needed API shape: the same tie-notation data model requested above should also carry the shared curve attributes (orientation, placement, position, color) available on `CurveStart`/`CurveStop`, so a paired tie can be decorated without a second, conflicting `<notations>` block or the loss of `<tie>`.

## Noteheads

### Notehead text

The MusicXML spec writes the SMuFL note-name noteheads (U+E150–U+E1AF and U+EEE0–U+EEFF) as `<notehead-text>`, whose `<display-text>` and `<accidental-text>` children name the pitch shown inside the notehead, and says not to write them as `other` with a `smufl` glyph name. Finale draws these from its notehead fonts, and the classifier names their glyphs.

`mx::api::NoteData` exposes `notehead`, `noteheadFilled` and `noteheadSmufl`, but nothing for `<notehead-text>`, so Denigma writes no notehead for these notes and MusicXML draws them as ordinary noteheads.

Needed API shape: an optional notehead-text field on `NoteData` holding a sequence of display-text and accidental-text runs, written as `<notehead-text>` after `<notehead>`.

## Measures

### Multimeasure-rest attributes

`mx::api::MeasureData` supports the multimeasure-rest span and the `multiple-rest` `use-symbols` attribute. Denigma exports matching part-scoped `others::MultimeasureRest` records, including Finale's effective choice between rest symbols and a multimeasure-rest shape.

`mx::api` also exposes the enclosing `measure-style` `number` (staff) attribute as `multiMeasureRestStaffIndex`, and the rest's font and color. Denigma sets none of them: a Finale multimeasure rest covers every staff of the part, and Finale's own export writes no font or color for it. Finale/MUSX additionally records symbol spacing, a custom multimeasure-rest shape and dimensions, and number visibility and placement. Those layout details have no direct MusicXML equivalent.

### Alternate notation: measure repeats and slash notation

Finale's effective staff setting `others::Staff::AlternateNotation` can request one-bar repeats, two-bar repeats, slash notation on beats, or rhythmic notation. It can be changed by a staff style over a measure range and can apply to one Finale layer. MUSX supplies the effective notation, target layer, compound-meter slash-dot setting, rhythmic stem direction, and several options for hiding the affected or other layers' content.

MusicXML has direct measure-style vocabulary for the principal display modes: `<measure-repeat type="start">1</measure-repeat>` and `2` for one- and two-bar repeats, and `<slash type="start" use-stems="no|yes">` for slash-on-beats and rhythmic notation. These styles require a corresponding `type="stop"` at the first measure after the effective range. The actual music must remain in every MusicXML measure; measure-style controls its display rather than replacing the musical content.

MX's generated core layer models all three elements, but `mx::api` has no public data model for `measure-repeat`, `beat-repeat`, or `slash`, and its reader and writer do not handle them. Denigma consequently exports the underlying entries as ordinary notation and loses the alternate display mode.

Needed API shape: a staff-scoped, positionable measure-style collection on `MeasureData`. It should model start/stop state; measure-repeat pattern length and optional slash count; slash or beat-repeat `useStems`, `useDots`, display beat, and excluded voices; and the optional MusicXML staff number. This should supersede the scalar multimeasure-rest field with a common measure-style data object, or coexist with it while sharing the same writer path.

Full Finale fidelity is not possible through measure style alone. `altLayer` has no general equivalent for measure repeats, while slash/beat-repeat can only exclude other MusicXML voices. `Blank` and `BlankWithRests`, and Finale's independent hide-articulation, lyrics, expressions, and smart-shape settings, require selective `print-object="no"` handling in addition to any measure style. The alternate-notation slash and number fonts, glyph-position options, and two-bar-repeat number offset are likewise Finale-specific layout data with no direct standard MusicXML mapping.

## Instruments and Sound

### Mid-part MIDI instrument

MusicXML lets a `<sound>` carry a `<midi-instrument id="...">` that changes the MIDI program, bank, and volume of an existing `<score-instrument>`. `mx::api::SoundData` models `<instrument-change>` but not `<midi-instrument>`, so an instrument change can carry its new virtual instrument but not its MIDI settings. Denigma exports no MIDI data yet (see MIDI channels in [roadmap.md](roadmap.md)), so this matters only once that work lands.

Needed API shape: an optional `midi-instrument` member on `SoundData`, keyed to one of the part's instruments by its `uniqueId`, with the same fields as `MidiData`.

### Visibility of a part's starting name display

A `<part-name-display>` or `<part-abbreviation-display>` is shown or hidden by its own `print-object` attribute, independently of `<part-name>`. `mx::api::NameDisplayData`, used mid-part, writes `printData.printObject` there, but `PartData::displayNamePrintData` and `displayAbbreviationPrintData` leave it out, so a score part's display always reads as visible. Denigma therefore writes no display for a part whose names start hidden, as Finale's own export does, and such a part loses the line breaks and accidental runs of its names.

Needed API shape: write `printObject` from `displayNamePrintData` and `displayAbbreviationPrintData` on the score part's display elements.

### Accidentals in part-group names

`mx::api::PartGroupData` holds its display name and abbreviation as single strings, without the display-text and accidental-text runs that `PartData` and `NameDisplayData` now carry. A group name with an accidental, such as "Clarinets in B♭", is therefore written with the accidental as a Unicode character within one `<display-text>`.

Needed API shape: display-text and accidental-text runs on `PartGroupData`'s group-name and group-abbreviation displays, as `PartData` has.

### Nested sound children

MusicXML `<sound>` can include nested child elements such as `<instrument-change>`, `<midi-instrument>`, `<midi-device>`, `<play>`, `<swing>`, and `<offset>`.

`mx::api::SoundData` models common scalar attributes, `<swing>`, and `<instrument-change>`, but not the other nested child elements.

Needed API shape: optional support for nested sound children that matter for Denigma's playback export, especially if Finale data requires instrument-specific playback changes.

## Part Groups and Display

### Part-group display positioning

MusicXML name-display elements can carry formatting and position data, including placement controls that matter when multiple brackets or braces overlap.

`mx::api::PartGroupData` stores group names, abbreviations, bracket type, group barline, and number, and the position and color of the group symbol (`bracketPositionData`, `bracketColor`), but no position or print data for the group name and abbreviation displays.

Denigma will probably not try to export part-name or part-group positioning overrides, or will export very few of them. This is therefore a low-priority gap for Denigma, but it remains a possible API limitation for applications that need exact layout round-tripping.

Needed API shape: position/print data for group-name-display and group-abbreviation-display.

## Barlines and Endings

### Repeat-ending appearance and visibility

MusicXML `<ending>` carries, besides `number`, `type`, and its display text, the appearance attributes `print-object`, `end-length`, `text-x`, `text-y`, `system`, and the whole `print-style` group. Finale stores ending visibility, staff selection, font, and bracket/text offsets. Its own export writes appearance attributes, as in `<ending default-y="40" end-length="30" font-size="8.5" number="4" print-object="yes" system="only-top" type="start">`. The correspondence between Finale's stored geometry and MusicXML's coordinate semantics has not been established in Denigma.

`mx::api::EndingData` exposes `type`, `numbers`, `text`, `positionData`, `endLength`, `textX`, `textY`, and `printObject`, and Denigma writes `print-object="no"` for an ending whose Show setting is off. Font and system relation remain unavailable. Without system relation, an ending's staff list and Top Staff Only setting cannot be expressed, so every part shows the ending.

Remaining API work: expose font and system relation on `EndingData`. Denigma deliberately leaves ending geometry to the importer; see [design-decisions.md](design-decisions.md).

## Directions and Expressions

### Keyboard pedal appearance, identity, and playback

Finale custom-line smart shapes can use independent start, continuation, and end text; visible or blank lines;
ordinary hooks; four custom pedal-cap shapes; and solid, dashed, or character-based line bodies. MusicXML pedal
directions also support `line`, `sign`, `abbreviated`, and `number` attributes.

`mx::api::PedalLineData` exposes the complete MusicXML pedal-line event vocabulary, including sostenuto, change,
continue, discontinue, and resume, its `number` field distinguishes overlapping lines, and `sign` and `abbreviated`
select the Ped. and * signs drawn with the line and their short forms. Sign-only pedals (`line="no"`) are
`MarkType::pedal` and `MarkType::damp` marks, whose `PedalMarkData` carries `number`, `sign`, and `abbreviated`.

`PedalMarkData::number` is a plain integer that mx writes as given, clamped to MusicXML's range. A pedal line's
`number` is a `SpannerNumber` that mx's spanner resolver turns into a free MusicXML number and pairs with its stop,
but a mark never reaches the resolver, and a pedal written as a line is always `line="yes"`. Denigma therefore
leaves sign-only pedals unnumbered, so a reader pairs each * with the nearest open Ped., which is wrong only when
two sign-only pedals overlap.

MusicXML does not provide dash or hook geometry on `<pedal>`, nor a visual pedal type for una corda / Pedal III;
visible notation for those cases uses words and bracket/dashes directions. It does represent una-corda playback through
`<sound soft-pedal="...">`, including numeric half-pedal values, but `mx::api::SoundData` does not expose that
attribute. Denigma can preserve visible una-corda text and brackets through general direction words and lines, but
cannot preserve its playback semantics. Finale custom hook geometry, continuation text, and character-based line
bodies have no direct MusicXML pedal equivalent.

Remaining API work: make `PedalMarkData::number` a `SpannerNumber` resolved and paired the way a pedal line's is,
so an exporter can pass a source identity for each Ped. and * pair; and expose MusicXML's `soft-pedal` playback
attribute on `SoundData`.

### Direction-level technique playback

Finale technique text such as `pizz.`, `arco`, and `mute` carries playback meaning as well as visible text.

Denigma keeps technique text as a words direction. Only the playback-style `arco`/`pizzicato` values are copied into `DirectionData::soundData.pizzicato`; the rest remain textual until `mx::api` grows richer playback or direction-technical modeling.

Needed API shape: direction-level playback or technical modeling for the remaining technique vocabulary, so a recognized technique can carry its playback effect alongside its words.

## Harmony and Fretboards

### Printed text on chord degrees

MusicXML lets each `<degree>` child carry the text that should be printed for it: `<degree-value text="maj7">7</degree-value>` and `<degree-type text="add">add</degree-type>`. Finale relies on this. It writes the chord's base spelling in `<kind text="m9">` and moves the parenthesized remainder onto the degree elements, so the whole suffix renders exactly once.

`mx::api::Extension` models `extensionType`, `extensionAlter`, `extensionNumber`, and `printObject`, but has no text member, so Denigma cannot place the printed spelling on a degree. Denigma therefore writes the entire displayed suffix in `ChordData::text` and must suppress each degree with `print-object="no"` to avoid rendering the parenthesized text twice, which loses the degree text that Finale exports.

Needed API shape: an optional printed-text member on `Extension` for the `degree-value` and `degree-type` `text` attributes, so an exporter can split a suffix between the kind and its degrees the way Finale does.
