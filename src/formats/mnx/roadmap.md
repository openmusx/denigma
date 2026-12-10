# MNX Roadmap

Deferred MNX exporter work. An item here is not a `@todo` in the code; see the editing rules in `AGENTS.md`.

## Host beat-attached slurs

A slur Finale attached to beats rather than to entries is reported as a gap. When both of its endpoints coincide with entries (`smartshape::EndPoint::calcAssociatedEntry`), it could be exported as an MNX slur between those events, as the MusicXML exporter does; the gap would then remain only for a slur with a floating endpoint. `slurs_beatattached.musx` is the fixture.

## Measure glyphs for gap-report images in the WebAssembly module

The gap report embeds arrowhead SVGs, and text drawn inside such a shape is sized heuristically in the module because `denigma_textmetrics` (FreeType plus the platform font resolvers) is not linked there. `denigma::GlyphMetricsFn` (an alias of `musx::util::SvgConvert::GlyphMetricsFn`) is the seam: the module could pass a callback that reaches an optional `Module.denigmaMeasureText` hook through `EM_JS`, with no new exports and no function-table growth, and the hook would measure with canvas `measureText` (synchronous, and `OffscreenCanvas` works in workers, which the module targets). The hook must return null when `document.fonts.check()` fails, because canvas substitutes a font silently and the substitute's metrics are worse than the heuristic; Node has no canvas, so the smoke test would exercise only the fallback. Text inside an arrowhead is rare, which is why this is deferred.

## Accidental display on every note

`support.useAccidentalDisplay` promises that every note with a visible accidental carries `accidentalDisplay`. Today only frozen and parenthesized accidentals do. Finale's `Note::showAcci` could supply the rest, but Finale updates it only when a frame is edited, so it goes stale when, for instance, a key change is added later. Exporting it needs either confidence in that flag or an accidental calculation in `musxdom`.

## Enclosures around several events

One end of a parenthesis or bracket enclosure around several entries (`classify::articulation::SpanningEnclosure`) is a gap, because MNX has no enclosure that spans events (w3c-cg/mnx#156). When MNX gains one, the two ends need pairing across entries in the same voice, which the classifier leaves to the exporter, as the MusicXML exporter leaves it to the reader with `<level type="start">` and `type="stop"`.

## Staff size and visibility

MNX cannot say how large a staff is drawn or that Force Hide Staff hides it, and both are reported as `staff-state` gaps. Staff size is a layout feature whose MNX form is not yet known. Finale sets it in two places: the staff percent in each system's staff list (`classify::StaffState::staffScaling`), which is reported on each layout staff in `buildMnxStaff`, and staff-style line spacing (`lineSpace`), which is reported where it changes in `processStaffStateChanges`. Visibility is reported on layout staves, with the changes inside a system. When MNX gains a way to carry either, write it at the site that reports it, as the MusicXML exporter does for `<staff-size>` and `print-object`, and drop its member from the gap. The walk of each linked part's staff states in `createLayouts` then runs whether or not a report is requested.

## Complete text-insert occurrence provenance

The current musxdom text parser reports substitutions on emitted chunks without an occurrence identity. Empty substitutions are omitted, and nested expansions can replace an enclosing insert's provenance. MNX insert gaps therefore describe each emitted chunk, joining only the text/glyph runs split from that chunk. Complete replacement of an outer insert, or representing an empty insert as an insertion point, needs parser occurrence boundaries and nested provenance. Preserve the current substitutions until that API exists; never group adjacent inserts by matching commands and parameters.

## Kit sounds from the playback device

MNX kit sounds write the note type's General MIDI key as `midiNumber`. The MusicXML exporter instead
writes the key the note's playback device plays, from the document's playback resources
(`classify::PercussionNoteClassification::calcMidiKey`), which matches Finale's own export when the
device maps percussion to other keys. Decide whether MNX `midiNumber` should follow the device too.
One MNX sound can serve kit components from more than one percussion map, so a sound whose notes
play different keys on different devices would need a rule.

## Semantic technique markings

Recognized technique text remains general text with a partial expression gap. MNX technique objects also carry duration and other semantics, so exporting them requires a separate mapping of those properties from Finale rather than assigning a semantic technique from its displayed words alone.

## Custom text-frame shapes in the gap report

A text block can be framed by a Shape Designer shape instead of the standard rectangle, and the text-block gaps say only `hasCustomShape`. The report already embeds Shape Designer arrowheads as SVG in a report-level table keyed by a reference (see the gap report's design decisions), and a frame shape could go in the same kind of table, with the frame naming its key. Two questions come first. Whether Finale scales the shape to the frame or draws it at its own size has to be established from fixtures before any geometry is reported. And the arrowhead table's unit, staff spaces, suits measure text but not page text, which lives in page space; whichever unit is used, the entry states it with `unit` and `origin`, as arrowheads do.

## Staff changes within a system

MNX schema 63 adds `system.staffChanges`, which replaces the sources of one layout staff from a start position, and
optionally until an end position, within the system. The exporter writes none, so every system shows the sources of
its layout throughout.

## Tablature clefs

MNX has no clef sign for tablature, so a Finale tablature clef is not written: it is reported as a `clef` gap, and a
tablature staff starts with no clef. `mnxdom`'s semantic validation requires a clef at the start of every staff, so an
exported tablature staff fails it with "Missing clef at the beginning of staff". When MNX gains a tablature clef, or
another way to say that a staff is drawn as tablature, write it where Finale draws its tablature clef, and drop the
`clef` gap for it. Until then, `mnxdom` could exempt a part with string configs from the check, as it already exempts
kit parts.
