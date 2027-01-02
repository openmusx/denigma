# MNX Design Decisions

Deliberate choices the MNX exporter makes, and why. These are settled positions, not open work.

Deferred features and concrete `mnxdom` limitations belong with the code that runs into them. If a decision recorded here is ever reversed, delete the entry rather than leaving it to contradict the code.

## Tempo

### A tempo states what Finale plays, not what the page shows

An MNX tempo is a playback instruction. It carries a number and a note value and nothing else: there is no way to give it visible text, and a reader that draws it at all draws a generic metronome marking of its own devising. So the number Denigma writes is the tempo Finale would play, and the appearance of the Finale expression that produced it is not part of the question.

A Finale text expression stores a playback tempo, as a value and a beat unit, separately from whatever its text happens to say, and the two are free to disagree. Those stored settings are what Denigma exports, because they are what Finale sounds. An expression with no playback settings at all falls back to its displayed equation, which is the only tempo it has. A displayed number written with a decimal point survives that fallback, since MNX `bpm` is a real number as of schema version 34.

Finale's "Match Playback to Metronome Marking Text" setting is not consulted. It appears to keep the stored value in step with the text as the text is edited, which leaves the stored value correct and makes reading the text unnecessary; what it does not do is supply a beat unit, so an expression can display one note value and sound another. `metronome_marks.musx` holds such a case: its first mark displays an eighth and stores a playback beat of a quarter, and it exports as the quarter it sounds.

The displayed equation is not lost by this. MusicXML has room for both numbers and writes both: `<per-minute>` takes the printed equation and `<sound tempo>` takes the playback tempo. Only MNX, having one field, has to choose.

### Every tempo carries a provenance id

A tempo is written with the id of the Finale object it came from, `m<cmper>.textExp<def>.inci<n>` (or `shapeExp`) for an expression and `m<cmper>.tempoDef.inci<n>` for a Tempo Tool record, whether or not a gap report was requested. The gap report anchors a tempo's lost text to this id, and an output that changed shape depending on whether a report was wanted would make the report describe a different document from the one the user has. Several expressions can share a position, so the id names the assignment rather than the position.

### The first measure has a starting tempo unless a shape supplies it

If no expression sets a tempo at the start of the first measure, a Tempo Tool change there does, even when Tempo Tool changes are not exported. The option is about changes during the music, and this is the tempo the music starts at. A document can turn off the playback of Tempo Tool changes, and then the one at the start is disregarded. Without a change to use, the tempo comes from the document's playback options. Its id is `startingTempo`, wherever it comes from, except that a Tempo Tool change keeps its own id when those changes are exported. A reader therefore does not have to fall back on a default of its own.

The exception is an expression there that takes its tempo from an executable shape, which replaces the expression's value with a series of values that changes over time. Denigma does not export the series, and no single number states the tempo, so neither the expression's value nor a starting tempo is written. A metronome mark of this kind still has its displayed equation, and exports that.

Nothing in the document shows this tempo, so it has the partial `playback-only` gap of any other tempo that is not drawn.

### A Tempo Tool change that loses its position is dropped, not reported

Expressions take precedence over Tempo Tool changes at the same position. A Tempo Tool change that loses is dropped silently and never becomes a gap: it is implicitly playback only, so nothing that could be drawn is lost with it, and Finale files routinely carry a Tempo Tool record beside a tempo expression, so the drop is the ordinary case rather than a finding worth a diagnostic. One that is exported is reported as a partial `playback-only` gap, because MNX cannot mark a tempo as hidden and a reader will draw it. A hidden expression assignment, which Finale also plays without drawing, gets the same `playback-only` gap and, when it has text, the text gap as well: the two say different things, that Finale shows nothing and what it would show, and a client that decides to display the tempo anyway needs the second.

### A playback beat unit that is not a note value is restated in quarter notes

MNX states a tempo as a count of one note value per minute, so the beat unit has to be a note value: a base with some number of augmentation dots. Finale's beat unit is a raw EDU duration and need not be either. `calcDurationInfoFromEdu` answers with the closest base and dot count for any duration in range rather than refusing, so the exporter spells its answer back out and compares it against the original before trusting it.

A beat unit that does not survive that comparison is restated as a count of quarter notes. Nothing is lost by the restatement: MNX `bpm` is a real number as of schema version 34, and dividing by the EDUs in a quarter note divides by a power of two, which is exact in binary floating point. The same path takes a beat unit outside the range of a note value, which `calcDurationInfoFromEdu` would otherwise throw on.

## Expressions

### Which expressions belong to the global measure is decided by type

The classifier says what a marking is; whether it attaches to the global measure or to a part measure is MNX's decision, made by expression type in `processGlobalExpressions`. Tempo marks, metronome marks, tempo alterations and rehearsal marks are one marking of the whole score however Finale distributes them, so the global pass handles them once per staff-list assignment group (`classify::groupExpressionAssignments`), whichever staff the assignment sits on. Everything else is a staff marking even when a staff list copies it onto several staves or a category staff list distributes it: a technique text on three staves is three staff expressions, and `processExpressions` handles each with its part measure. The presence of a staff group or a floating staff value therefore never routes an expression on its own.

Both passes read expressions as the full score shows them. What belongs to an MNX score, which stands for the full score or a linked part, is handled by a third pass, `processExpressionsForScore`, which reads them as that linked part shows them. An expression that the full score hides, or that is assigned to the parts only, is found there.

### Typed letters become a dynamic only with corroboration

The dynamic classifier is shared with MusicXML, and the evidence it requires is described under the same heading in the MusicXML design decisions. Typed text it declines as a dynamic is exported as general text.

## General text

### Staff text is exported even when its specialized meaning is unavailable

A visible general or technique expression is a positioned item in the part measure's `text` array. Other unsupported staff text expressions, including dynamics that the dynamic projection cannot spell, use the same fallback. Specialized meanings that general text does not express remain partial expression gaps anchored to that text object's id. A generic expression has no specialized meaning to report. Existing dynamics, fermatas, and other specialized exports are not duplicated as general text.

Tempo, tempo-alteration, and rehearsal text remain global expression gaps. MNX has no global positioned-text collection; choosing staff copies would impose a new layout policy. Hidden assignments, cue-layer expressions, and hidden text chunks are omitted. A text with no visible content creates no positioned-text object.

### Expressive intent and voice are carried independently

Classified expressive text uses MNX `type: expression`, whether recognized from its wording or from Finale's Expressive Text category. A recognized dynamic that falls back to text uses the same type. Technique text stays general: the richer technique representation needs its own mapping for duration and other semantics. Unrecognized Misc text remains general; its category supplies no expressive intent. A recognized technique keeps its technical classification even when Finale filed it under Expressive Text.

Expressive wording recognition ignores the modifiers `molto`, `poco`, and `sempre`, then requires the remaining phrase to match a known expressive phrase. The original display text is preserved. Ambiguous directions such as `con anima`, `con brio`, and `con fuoco` rely on Finale's category rather than wording recognition.

Text uses the same voice selection as dynamics. An explicit layer, a voice-2 assignment, or an associated voice-2 launch supplies a voice. The associated entry determines voice 1 or 2 and supplies the layer when the assignment does not name one; otherwise the assignment's layer is used. With no such restriction the voice property is omitted and the text applies to all voices on its staff.

Text and dynamics share placement and staff as well. MNX omits the staff of either to mean every staff in the part. A dynamic, a hairpin, or expression text on the first staff of a multistaff part omits its staff unless it names a voice, because importers handle a part-wide mark better than one tied to the top staff. A later staff is always named. Measure text and articulation text belong to one staff, so they name it in every multistaff part. In a multistaff part, a mark below the first staff or above a later one is placed `between`. A mark limited to a voice always names its staff, even in a single-staff part.

Text and dynamics also share grace positioning. An associated grace note supplies its reverse grace index; a main note preceded by grace notes requires an explicit zero. Measure-end positions without an associated entry also use zero to follow trailing grace notes. A position object is retained at the start of a measure whenever it carries a grace index.

### Text is converted with its source font, then reduced to alternating text and glyph elements

Music-font characters are resolved to canonical SMuFL glyph names before adjacent content is combined. Glyph and text elements alternate, with no boundaries solely for font changes or inserts. Whitespace, line breaks, and unmapped characters remain intact. Every positioned text and content element receives an id even without gap collection.

MNX carries no font formatting, so glyph conversion is unconditional, including when `allFontsAvailable` is set. That option cannot identify a legacy font to an ordinary MNX reader. Formatting gaps retain the font and original source characters for a gap-aware consumer that deliberately restores the original rendering.

### Formatting and substitutions describe ranges in the exported content

Formatting gaps preserve the full resolved font, baseline and superscript in EVPU, tracking in thousandths of an em, and source characters. Adjacent portions with identical formatting within one output element share a gap. Insert gaps independently preserve command, parameters, meaning, substituted source characters, and all ranges produced from one parser chunk. This includes accidental and fixed-symbol inserts; escaped carets are plain text.

Text offsets count Unicode scalar values; glyph offsets count glyph-array entries. All ranges are zero-based and half-open, measured against the original exported document. Consumers resolve the ranges before editing, and must update formatting coverage when replacing an insert. Formatting and insert ranges intentionally overlap.

The source parser can split or erase insert provenance. A source chunk ordinal joins the mixed text/glyph runs split from one emitted chunk, but never joins successive chunks merely because their commands match. Empty substitutions produce no range, and nested substitutions retain only the provenance the parser emits. Full occurrence reconstruction is deferred in the roadmap.

### Measure text is general positioned text

A measure-attached text block is the same kind of thing to a reader as a general staff expression: text at a place on a staff. It is therefore a positioned-text object in the part measure, with type `general`, the staff number in a multistaff part, and the metric position when Finale gives one. Its placement is `above` when the frame sits above the staff's top line, `below` when it sits below the bottom line, and otherwise left to the reader, the same test the MusicXML exporter applies. A position past the end of the measure is written as Finale stores it; Finale's own MusicXML export places such text the same distance past the barline. Hidden (screen-only) text is omitted. Everything positioned text cannot carry is a partial gap on the object; see the gap report's design decisions.

## Parts

### Each instrument a Finale staff plays is a part

MNX gives a part one instrument, so a Finale instrument whose staves change instruments (with an instrument-change
staff style) is written as one part for each instrument it plays, numbered in the order the instruments first appear.
Each part has content only where its staves play its instrument. An instrument that returns later goes back to the
part it already has.

An instrument change starts at the beginning of its measure, even when Finale has it inside the measure, and the part
of the instrument in effect at the end of the measure has all of it. Finale 2012 and later do not permit an instrument
change inside a measure. Only a legacy file from before 2012 might yield one, and that case is not supported unless one
turns up in the wild. Starting such a change at the barline keeps every measure, tuplet and beam whole in one part. The
music before the change is then in the new instrument's part, so the change is logged at Info level.

Whatever Finale states on a staff (a clef, a staff config, a string config, a measure repeat) goes only to the part
whose instrument the staff plays where it is stated. A part's other measures say nothing, because a setting written
there would be the other instrument's, and MNX cannot cancel some of them, such as a string config.

The one exception is the clef at the start of measure 1. MNX requires every staff to start with a clef and has no
default for it, so every part starts with the staff's clef at measure 1, including a part whose instrument the staff
plays only later. A clef that comes with an instrument change is then written where the new instrument starts, which
is where Finale draws it, and a scroll-view staff that draws from several parts shows the same clef from each at
measure 1. Settings that have a default, such as a staff config's five lines, need no such statement.

### A measure repeat is written only when it applies to every staff of the part

Finale's repeat signs belong to a staff, and MNX has no way to say which staves of a part a measure repeat applies to.
The exporter collects the staves that have each repeat, a repeat being identified by the measure where it starts and its
number of measures, and writes only those that every staff of the part has. Two staves whose two-bar signs start one
measure apart have none in common, even in the measures where both are repeating. If MNX gains a property for the staves,
every repeat can be written with the staves collected for it.

### Notes behind a repeat sign are written only when the sign is not

Finale keeps the entries that a repeat sign replaces. Where the measure repeat is written, they are omitted, because the
source does not show them. Where it is not, they are written as ordinary music, since the measure would otherwise lose
both the sign and the notes. That happens where the staves differ and where the repeat would reach outside the document.
If the measure has no entries, it is left without sequences rather than given a full-measure rest: the source asks for a
repeat there, not for silence.

### Notes behind slashes are written

MNX has no slash notation. Finale draws slashes on beats in place of a layer's entries, so the entries are written as
ordinary music, since the measure would otherwise be lost. They can be placeholders that the source does not show, but an
empty measure says less than they do. Rhythmic notation restyles the entries, which are written as well. The gap report
says where both begin and end. The entries of blank notation are omitted, because Finale shows nothing in their place.

### A repeat counter without its measure repeat is written as text

A number that Finale draws over a repeat sign is an ordinary text expression, which Denigma recognizes as a counter and
writes as the `counter` of the measure repeat. A counter can only go on the measure that declares a repeat. Where the
repeat is not written, or the measure is the second one of a two-bar repeat, the number is written as general text on
its own staff, because Finale shows it there.

### A Finale staff that changes instruments is a performer

The parts of a Finale staff that changes instruments, or of a multi-staff instrument whose staves change together, are
the parts of one MNX performer, which says that one person plays them one at a time. Its instrument changes are the
points where the staff starts playing another instrument's part, so each is at a barline, as above.

The performer is named after the linked part whose staves are exactly its staves, if there is one and it has a name.
Otherwise it has no name. If several linked parts have those staves, the first in user order names it, which is the
first of their scores in the MNX document. A linked part is not otherwise a performer: one with several staves may be
a percussionist's part or a condensed score such as a piano-vocal score, and nothing in Finale tells them apart.

MNX allows a performer's part content only where the part is active. Content is written only in the measures where its
part is active, but a hairpin, ottava or measure repeat that starts there can end after the next instrument change.
Moving or cutting the span would misstate the music, so the performer is then written without instrument changes, and
the span is logged at Info level. The parts still belong to the performer, but readers no longer know that only one
of them plays at a time.

### A layout staff follows the instrument with staff changes

A system's layout staff draws from the part in effect where the system starts, and takes its name from that part. A
change of instrument within the system is a staff change on the score's system, which replaces the staff's source
from the measure of the change until the next change in the system, or to the end of the system. A change back to the
instrument the system starts with is a staff change too.

The scroll-view layout has no systems, so it has no staff changes. Its staff draws from every part of the staff's
performer, which shows whichever instrument is in effect, since only that part has content there. When the
performer has instrument changes, a reader recognizes the shared staff as one staff of the full score. Its name refers
to the first instrument's part.

## Scores and pages

### Every score, page and system carries a provenance id

A score is `score<cmper>` for the linked part it comes from, the full score being linked part 0, a page is `score<cmper>.page<number>`, using the part's own page number, and a system is `score<cmper>.system<number>`, using the part's own system number, which counts through all its pages. They are written whether or not a gap report was requested, for the reason every tempo carries one: the gap report names pages in page-text placements and anchors page and system formats to these ids, and an output whose shape depended on whether a report was wanted would make the report describe a different document from the one the user has.

### A multimeasure rest carries an id only when a gap names it

A multimeasure rest gets the id `score<cmper>.mmrest<measure>`, using the measure it starts at, only when a gap report is requested and the rest has a `multimeasure-rest-symbols` gap. Unlike the ids of scores, pages and systems, it serves nothing but that gap, so other rests and exports without a report do not carry it.

### A number over an empty measure is a one-bar multimeasure rest

Finale does not normally make a multimeasure rest of a single measure, so documents imitate one by centering an expression with the number 1 over it. Where `classify::isExpressionOneBarRest` finds one in a score or linked part, its `multimeasureRests` gets a rest with a duration of 1. The measure shows an ordinary whole rest, so the rest counts as drawn with symbols, which is a gap. `processExpressionsForScore` looks for these, because the expression is usually hidden in the full score.

### The number of a multimeasure rest is not text

An expression that shows a multimeasure rest's number of measures at its start is that rest's number, whether the rest is stored or the expression stands in for it. It is not exported as text, and the rest gets no `label`, so a reader draws the usual number. An empty `label` is written only when neither the rest's own numbering nor an expression shows the number. A number in a later measure of a rest labels nothing, so it is left out. Any other number that matches no rest of the full score is general text.

### TACET over a multimeasure rest is its label

An expression that says "tacet", or a close variant of it, at the start of a multimeasure rest becomes that rest's `label`, exactly as written, and is not exported as text. Only `processExpressionsForScore` handles it, because the label belongs to the rest of one score. MNX shows a label in place of the number, and `duration` still gives the count. Anywhere else the expression is not a label, and is exported as if its words had no special meaning. A stored rest of one measure is labelled like any other. But unlike the number 1, a label does not make a rest of a measure that has none, because the measure looks the same either way.

## Jumps

### Jumps and their destinations are written as Finale has them

A jump's type comes from what Finale plays (`classifyJump`'s playback side). Its segno, coda and fine destinations are drawn markers, so they come from the visual side. MNX names no destination: a reader takes the document's only segno, coda or fine, and `mnxdom`'s semantic validation reports an error when a jump needs one and the document has none or several. A Finale score with two codas therefore exports both codas and fails semantic validation, rather than having the exporter guess which one to drop.

## Smart shapes

### A smart shape MNX cannot carry is a gap from its emission site

MNX has slurs, ties, ottavas, dynamic wedges, arpeggios and non-arpeggio brackets and nothing else that spans. Every other smart shape (a custom or built-in line, a glissando or tab slide, a trill or vibrato line, a keyboard pedal line, a bend, an entry-attached trill) is recorded as a gap by the function that would emit it: `processSmartShapes` for beat-attached shapes and `processEntrySmartShapes` for entry-attached ones, following the exporter's existing split of the two assignment lists. The gap report's design decisions say how the two are anchored.

A slur is exported only between two events. A beat-attached slur names positions rather than entries, so it is hosted on the events its endpoints coincide with, within `calcAssociatedEntry`'s quarter-beat tolerance, as the classifier resolves them for every exporter. This matches the MusicXML exporter, which attaches both kinds of slur to the same entries. The two differ where an endpoint coincides with no entry: MusicXML hangs that endpoint on a hidden anchor rest, but MNX has no such anchor. A slur whose endpoint coincides with no exported event, or whose ends coincide with the same one, is therefore reported rather than dropped, whether it is beat-attached or entry-attached. So is a slur that ends in a different MNX part from the one it starts in, such as a slur between two instruments' staves, because an MNX slur's target is an event in its own part; it is also logged at Info, because the output is usable but lacks a slur the score draws. A hidden slur is neither exported nor reported, as for any hidden shape: MNX slurs have no visibility, and Finale draws nothing for it.

### A hidden ottava is written only when it covers notes the export writes

MNX has no way to hide an ottava, so a hidden one is drawn. It is written anyway when it covers notes MNX writes, because it displaces their pitch: a hidden ottava commonly carries the octave shift for a stand-in drawn some other way, such as a text expression. A hidden ottava that covers no such notes has nothing to displace and is omitted. That includes one over rests only, one over hidden notes only, which MNX writes as spaces, and one over cue notes only, since MNX drops cues; a hidden ottava often exists only to show a cue in another octave. A visible ottava is always written, whatever it covers, and so is a hidden one whose visible custom line stands in for it.

### An articulation MNX has no marking for is a complete gap on its event

An articulation that MNX cannot mark, whether recognized (a string mute, an ornament, a strum arrow, one end of an enclosure around several entries) or not, is a complete `articulation` gap anchored to its event. It writes nothing to the document. The gap carries the classification, the character and its font, or the Shape Designer shape embedded in the report, which is everything a consumer needs to draw the mark. Positioned text would carry only the glyph: it would lose what a recognized mark means and that it belongs to the event rather than to a beat, and for an unrecognized mark in a font the reader lacks it prints a stray character, as legacy files drawing music symbols with text-font code points showed. With `--drop-unknown-artics`, an unrecognized mark is left out of the report as well; a recognized one is still reported.

A bracket enclosure is written as the `markings.enclosure` of the note, kit note, rest, or full-measure rest it surrounds. An MNX note enclosure also surrounds the displayed accidental, while Finale's delimiters may sit between the accidental and the notehead; the classifier does not tell the two apart, so every enclosure is written the same way. MNX has no enclosure around several events (w3c-cg/mnx#156), so each end of one is a gap.

A strum arrow is a gap rather than an `arpeggio`. An arpeggio would draw a wavy line the source does not have, and its direction could contradict the strum, since a strum arrow may point the way the hand moves rather than the way the pitches rise (see the MusicXML design decisions). A wavy arrow beside a chord is an arpeggio sign and is exported as one.

### A parenthesized accidental drawn as an articulation is the note's accidental

The classifier gives a parenthesized accidental glyph to the note it stands beside whose alteration it matches (`classify::articulation::ParenthesizedAccidental` documents the rule). The glyph stands for the note's accidental, so the note's `accidentalDisplay` is shown, forced, and enclosed in parentheses, and the note carries exactly one accidental even where Finale would also draw its own.

### MNX has no courtesy status for an accidental

Denigma knows whether an accidental restates the alteration already in force, from musxdom's accidental calculation, and MusicXML writes it as `cautionary`. MNX's `accidentalDisplay` has no such property: the MNX group decided against a `cautionary` attribute (w3c-cg/mnx#331), and `force` already says the accidental was set deliberately. The courtesy status is therefore not exported to MNX.

## Lyrics

### A word extension's extender names a target only when Finale names a later entry

Every syllable with a Finale word extension gets an `extender`, and `support.useLyricExtenders` says so. The extender's `target` is the event of the entry the word-extension smart shape ends on, when that is a different entry from the syllable's own. Otherwise it has no target, which leaves the length to the reader: a smart extension frequently has both ends on its own entry, with the length resolved at layout time. A legacy extension (smart word extensions off) stores only a drawn length, and its end is inferred from the music by `LyricAssign::calcWordExtensionEndpoint`, so it follows the same rule. A target whose entry is not exported (a cue layer, or a full-measure rest) is removed for the same reason. This matches the MusicXML exporter, which writes a stop `<extend>` only when the end is a different entry. Nothing about an extension is lost, so it is never a gap.

## Noteheads

### A kit component carries the notehead family of its quarter notehead

A Finale percussion note names a notehead for each of four duration ranges, while an MNX notehead names a shape from which the reader picks the glyph for the note value. A kit component therefore takes the family of its percussion note's notehead for quarter notes and shorter (`classify::PercussionNoteheadClassification`), which draws nearly every note it has. Its longer noteheads never block the family: Finale's stock X noteheads become circled X noteheads on half notes and longer, and the half notes say so themselves. A regular or unrecognized family writes nothing. A component's glyph would replace its notehead at every duration, so one is written only where the shape is `custom`.

### A note's notehead is written where it differs from what it inherits, and wherever Finale overrides it

A kit note inherits its component's notehead, and a pitched note the reader's default. A note writes its own notehead when the notehead MNX would write for it, shape and glyph, differs from the one it inherits. The comparison is made in MNX terms, so a difference MNX cannot express, such as the size of a circle, writes nothing. It also writes one whenever Finale's own notehead override supplies it, even when the result matches what it would inherit. The override is the author's choice for that note, so equality with the inherited notehead is a coincidence, and the note keeps its notehead if the component or the reader's default differs. This departs from the exporter's usual preference for omitting defaults. A glyph is written alongside the shape where the shape cannot reproduce it: a `custom` shape, a fill that differs from the note value's, and a glyph the classifier prefers to be named because it is not the standard glyph of its shape. The MusicXML exporter follows the same preference. For slashes, the standard glyph is of normal size with vertical ends, so a small slash or one with horizontal ends names its glyph. MNX has no round shape, so a round notehead is written as `custom` with its glyph, as MusicXML writes it as `other`. The classifier tells a large circled notehead from a regular one, but the size is an engraving choice rather than a different notehead, so both are written as `circled` and the size is left to the reader, as MusicXML leaves it. Any glyph Finale names can be a `custom` notehead. Only a notehead with no SMuFL name cannot be carried, and it is a gap only when it comes from Finale's notehead override: a percussion map or shape-note convention whose glyph has no name is most likely the regular notehead in its font, which is no loss.

### A notehead glyph drawn in parentheses is the notehead with an enclosure

Some glyphs draw a notehead and its parentheses together: `noteheadBlackParens` and its half, whole and double whole counterparts, and the legacy characters for them. A legacy double sharp in parentheses, used as a notehead, draws an x notehead in parentheses. The classifier reports such a glyph as the notehead inside the parentheses, marked `parenthesized` (`classify::NoteheadClassification`). The note writes that notehead and a parentheses `markings.enclosure`, so a reader sees the note's notehead and knows it is enclosed, rather than an unknown `custom` glyph. A kit note takes the enclosure on the kit note itself, because a kit component's notehead cannot carry one. The glyph encloses only the notehead, while an MNX note enclosure also surrounds a displayed accidental and the augmentation dots. Such a note is still written with the enclosure, as MusicXML's notehead parentheses are, so one meaning holds wherever the glyph appears.

### Each percussion map has its own kit components

A kit component's id combines the percussion map with the note type, because the staff position and noteheads belong to the map: two maps in one part can place or draw the same instrument differently, and a kit note can override neither. Components from different maps share their name and sound, so playback identity is unchanged.

## Measure time

### Every position is in the measure's time

MNX gives a measure one time signature, shared by every part, so a position in a measure means the same moment in every part. Denigma writes every position in that time. musxdom gives many positions in the time of the staff they belong to: clef changes, staff style assignments (and with them staff and string configs), expressions and dynamics, and measure text. `mnxFractionFromStaffPosition` and `calcExpressionMeasurePosition` convert them with `others::Measure::calcSnappedGlobalPosition`. Positions musxdom already gives in the measure's time, such as `smartshape::EndPoint::calcSnappedGlobalPosition`, an entry's `calcGlobalElapsedDuration`, and a Tempo tool change, need no conversion.

A staff with an independent time signature cannot keep its own meter in MNX. In a measure where that meter's length differs from the measure's, each of the staff's sequences is wrapped in one tuplet that fits the staff's length into the measure's: a 6/8 staff in a 2/4 measure becomes 3 quarters in the time of a half. The tuplet draws no bracket, number, or value, because Finale shows none. This is the same tuplet Finale users enter by hand to fake an independent time signature (a display-only time signature over a hidden measure-long tuplet), and the two scale their notes alike. Its notes then land in the measure's time with the positions converted above, and the measure validates. The staff's own time signature is not written, since MNX has nowhere to put it; the global measure carries the score's.

Revisit this when MNX supports a time signature per part. A staff could then keep its own meter without the tuplet, and its positions would be written in its own time.

### A position on an entry is the entry's exact position

Finale stores a position as a whole number of Edus, but an entry in a tuplet can start between two of them. The second eighth of a triplet starts at 341⅓, and Finale stores a dynamic on it at 341, the nearest Edu. Written as stored, that is 341/4096 where the note is at 1/12, and a reader cannot tell the difference from an intended offset. So a position within one Edu of an entry on the same staff, in any layer, is written as that entry's position (`others::Measure::calcSnappedGlobalPosition`). This is what musxdom already does for clef changes. If its own staff has no entry there, the other staves of the instrument are searched, and the nearest entry within one Edu is used. A dynamic on one staff of a piano part, for example, can be placed at a moment when only the other staff has a note. It applies to everything placed on a staff, including both ends of a hairpin, so that a hairpin and a dynamic on one note agree.

Any other position is written as stored, because Finale lets a marking be placed anywhere. It is never rounded to a likely tuplet fraction: that would guess at a tuplet the music may not have. The search stops at the instrument, which is one MNX part, so a marking keeps its Edu when only another instrument has a tuplet there, and so does a Tempo Tool change, which has no staff. Two tempos within one Edu of each other are for this reason taken to be at the same position, unless both are Tempo Tool changes.

## Sequences

### An empty staff measure is written as a full-measure rest

MNX requires a part-measure to carry a `sequences` array but says nothing about what an empty array means. A reader is free to draw nothing for it, and the spec's own full-measure-rest example spells an empty bar out as a sequence with `fullMeasure` set. So a staff that exports no music in a measure gets exactly that: one sequence with empty `content` and `fullMeasure: {}`, naming its staff when the part has more than one. This matches the MusicXML exporter, which writes a `<rest measure="yes"/>` for the same measures.

Whether the rest appears is decided from the staff as it stands at the start of the measure, the same way Finale decides it. "Display Rests in Empty Measures" turned off, whether on the staff or through a staff style, leaves the measure with no sequences. So does an alternate notation that replaces entries, since a measure repeat or slash region draws its own content and a blank-notation region draws nothing; the measure-repeat example in the spec likewise carries no full-measure rest. "Display Rests", which hides entered rests, is not consulted: MNX has no way to hide a rest, and the exporter already exports entered rests regardless of it. Consult it here and for entered rests if MNX ever gains a `hidden` option on rests.

Cue entries are skipped by the exporter and have no MNX representation yet. A measure whose layers hold nothing but cues and full-measure rests therefore exports no entries and is treated as an empty measure, with one difference: blank notation does not suppress its rest, because that is how a Finale user hides a cue in the score, not a statement about the measure without the cue. "Display Rests in Empty Measures" turned off suppresses it only where no visible rest was entered beside the cue, since the setting never affects entered rests. An exported measure repeat suppresses it either way. A slash region suppresses only a rest that was not entered, because MNX has no slashes and the entries under them are exported. The rest names no staff position. The rest entered beside a cue is moved to clear it, so its position means nothing once the cue is gone, but its fermata and enclosure are kept. Revisit this when MNX gains a cue encoding.

A staff-attached fermata over an empty measure attaches to that staff's full-measure rest. A staff whose settings suppressed the rest gets one created for the fermata anyway, because MNX has nowhere else to put it.

### A hidden full-measure rest is a space the length of the measure

MNX has no hidden rest, so a hidden entry is exported as a `space` of its own duration. A hidden full-measure rest is the exception: its space spans the measure instead. Finale enters a full-measure rest as a whole rest in any meter, so its written duration would overrun a shorter measure, and a longer one would need the rest of the measure padded with more spaces. `EntryInfoPtr::calcIsFullMeasureRest` does not consider visibility, so the exporter checks it before choosing between `fullMeasure` and the space.

### The entries of a zero-length tuplet are omitted

A Finale tuplet with a reference count of zero takes no time, and its entries are phantoms: a user or a plugin such as Beam Over Barline puts a note there so that a beam or a tie can reach across a barline, and the note that actually sounds sits at the same position. MNX has nowhere to put such an entry. A tuplet's ratio must be positive, an event outside a tuplet always takes its written duration, and a `grace` container would draw the note small. So the tuplet and its entries are omitted, and nothing else may refer to them: a beam skips them, a tie into one is written as `lv`, and a slur ending on one is a gap. The one form `musxdom` interprets, a singleton beam with the phantom's notehead and stem hidden, never reaches this path.

The count of omitted tuplets is logged once per conversion as a warning. Each occurrence is logged only at verbose level, because a document that carries the workaround carries it many times.

### A sequence's direction hint comes from its layer's stem setting

A v1 sequence carries `directionHint` exactly when Finale's layer attributes freeze its stems and those attributes are in effect (`EntryInfoPtr::calcIfLayerSettingsApply`). That holds when the layer is alone on the staff, because "Apply Settings Only if Notes are in Other Layers" can be off, and when the layer also has v2 entries, although every stem in such a layer is written explicitly. A v2 sequence never carries a hint: Finale stems voice 2 per v2 launch, so no one direction describes the sequence.

Events get an explicit `stemDirection` only for a manual stem freeze and in a layer that uses v2. A v1-only layer relies on the hint.

## Articulations

### A brass slide goes on the note the classifier names

A Finale brass articulation (scoop, plop, falloff, doit) belongs to the entry, but a slide belongs to one note. The articulation classifier deals an entry's slides to its notes and names each one's note in `classify::articulation::NoteSlide`, which documents the rule; the exporter appends the slide to that note and drops one that names none.

## Clefs

### A clef Finale does not draw is a hidden clef

A clef with `ShowClefMode::Never`, or with `WhenNeeded` on a staff that hides clefs, is exported with `hide`, matching the MusicXML exporter's `print-object`. A blank clef is hidden as well. On a percussion staff it becomes a percussion clef. On any other staff it keeps its letter clef when Finale's clef definition reads as one, and otherwise becomes a treble clef, which is what Finale's own blank clefs are. A clef with no MNX sign, such as a tablature clef or one with more than three octaves of transposition, is not written, nor is a clef that is not recognized; when Finale draws it, it is a gap where it stands.

### A clef is the one Finale draws at written pitch

MNX gives a staff one clef at a point, with no way to choose a different clef for concert-pitch or transposed display.
Every clef is therefore the clef Finale draws at written pitch: where a staff's transposition sets its own clef, that
clef, and otherwise the staff's clef. Whether the file was saved showing concert pitch does not change it. If MNX gains
a way to vary a clef with the display, by concert pitch or transposition or otherwise, this needs revisiting.

## Staff configs

### A staff config always states its line count

`lines` defaults to 5, so a staff config that returns a staff to five lines could omit it. It is written anyway, departing from the exporter's usual preference for omitting defaults. A config exists only where the count changes, so one that returns to five lines records a real change, and stating the count makes that change explicit rather than leaving it implied by the schema default. A staff that has five lines from the start gets no staff config at all.

### Staff settings a staff config cannot carry are gaps

A staff config carries only the line count. A staff's line spacing, the lines a custom staff leaves out between its top and bottom lines, and hidden staff lines are reported as `staff-state` gaps where they change, in the same walk that writes the staff configs. Staff scaling and Force Hide Staff visibility are layout features, so they are reported on layout staves instead; see the next section and the gap report's design decisions.

## Tablature

### String configs include the capo

A note's `tab.fret` counts from the capo, because Finale displays it that way, and a reader that works out an omitted fret subtracts the string's pitch from the note's. MNX has no capo, so each string in a string config is the pitch it sounds with the capo in place. A reader then shows the fret Finale shows and hears the right pitch, and the capo itself is reported as a gap. A string config is written where the sounding tuning changes, so a staff style that changes only the fret letters writes none. Strings are spelled as the MusicXML exporter spells them.

### A fret is written only when the frets are not chromatic

`tab.string` is always written. `tab.fret` is written only for an instrument whose frets are not all a half step apart, such as an Appalachian dulcimer. For chromatic frets a reader works the fret out from the string config, so writing it would state one fact twice. For other spacing the fret cannot be worked out, and the pitch and fret disagree under MNX's assumption of semitone frets, which `mnxdom`'s validator reports as a warning. A note that falls between two diatonic frets is written at the fret below, where Finale shows it.

### A part's string configs follow its first tablature staff

MNX gives a part one tuning at a time, while a Finale instrument can have several tablature staves. The part's string configs follow the first of its staves drawn as tablature. Another tablature staff shares them only if it is always tuned the same way; otherwise its notes are written without strings or frets, and a warning names it.

### Every tablature setting is a gap

MNX cannot say that a staff is drawn as tablature, nor carry a capo, fret letters or the spacing of the frets. So wherever a staff's tablature settings change, a partial gap anchored at that point carries the settings: the fret instrument, with the pitch of each fret when its frets are not chromatic, the capo and the letters choice. The string config written there is what stands for it. Finale's tablature layout settings (the vertical offset of fret numbers, breaking the lines at numbers, and showing the clef only on the first system) are neither exported nor reported, since they describe the drawing of tablature that MNX cannot ask for.

## Tuplets

### Stem-relative tuplet placement names its side

MNX `auto` placement leaves the side to the reader, so Finale's beam-side and note-side positioning styles are resolved against the stem direction of the tuplet's first entry and written as `above` or `below`. Manual positioning names no side and stays `auto`.

### An entry that overfills its tuplet is shortened to fit

Finale ends an entry that completes a tuplet at the tuplet's endpoint, even when its written duration would carry it further, and `musxdom` reports that shortened actual duration. MNX has no event positions: a reader sums written durations. So the event is written with the note value that, scaled by the enclosing tuplet ratios, fills the rest of the tuplet. The change is logged at info level. When no note value fits, the written duration is kept and a warning says that the MNX tuplet is overfilled. A hidden entry's space takes the fitted duration in every case, because a space accepts any fraction.

## Layouts

### A part's name is referred to, and the scroll view leaves its form to the reader

A staff or group name is written in one of two ways. A part-name label is the name of an MNX part: a single-staff instrument's staff name, or a multi-staff instrument's own group name. A plain label is text that no part carries: a group that is not an instrument, or a staff inside a multi-staff instrument. That staff has its own name, and the part's name belongs to the instrument's group.

The scroll-view layout has no system of its own, so which form of the name to show depends on where the reader breaks systems. Its part-name labels are therefore a `labelRef` with the default `auto`. A group's `labelRef` always names its target part, because MNX gives a group no default target.

Each system layout belongs to one Finale system, which shows either full or abbreviated names. MNX cannot make `auto` show the full name on a given system, so a system's part-name label names the form Finale draws there. It does so only when Finale's text is exactly the part's `name` or `shortName`. Otherwise the text is written as a `label`. That covers a staff style that renames the staff, a linked part's own group name, and a name that continues past a line break, since a part's name ends at its first line break. Plain labels are written as text, using the full name in the scroll view.

### A group stays a group on a system that shows one of its staves

A system that hides all but one staff of a group still draws the group's name and, when the bracket shows on a single staff, its bracket. The layout writes a group around that staff rather than a staff carrying the group's name. Finale positions group names separately from staff names, so whether the two coincide depends on the document's settings. MNX layouts carry no label positions, so where a group's label goes is the reader's choice. A staff could not hold both names when the remaining staff shows its own, nor a group's barline style.

### A staff Finale lists twice is one part drawn twice

A Finale staff list can name the same staff more than once. The staff is still one instrument, so it is one part with all of the staff's content. The layouts keep Finale's staff lists as they are: each appearance is a layout staff in its own place, and all of them draw from the same part. Nothing is lost, so nothing is logged. A staff group runs from the first appearance of its top staff to the next appearance of its bottom staff.

### Every layout staff has an id

A layout staff's id is its layout's id followed by `.slot<n>`, the staff's position in the Finale staff list, where the top staff is slot 1. The position identifies the Finale record the layout staff came from. The Finale staff number would not, because a list can name a staff more than once. The staff's sources say what it draws. Every layout staff gets one, in the scroll view too, whether or not a gap report is requested, so a gap can be anchored to the staff whose scaling or visibility MNX cannot carry.

## Schema items not exported

Each of these is omitted on purpose. Revisit one if Finale data turns out to carry it.

- `grace.graceType`: a playback nuance; the MNX default stands.
- `multi-note-tremolo.individualDuration`: derivable from `marks` and `outer`.
- `ottava.placement`: Finale draws an ottava where convention puts it, which is what `auto` means.
- `ottava.voice`: Finale ottavas apply to the whole staff.
- `page.layout`: each system already names its layout.
- `dynamic-group.visuallyContinues`: the spec asks readers to derive it from `position` and `end`.
- `dynamic-group.staffEnd`: Finale hairpins do not cross staves.
- `slur.sideEnd`: Finale has no mid-slur side change.
- `slur.startNote` and `endNote`: a Finale slur attaches to an entry, never to one note of a chord.
- Layout `staff-source.label` and `labelRef`, and `staff.symbol`: a Finale staff has one source, so its name goes on the staff, and a bracket on a single staff is already a group.
- `measure-repeat.displayNumber` and `staffPosition`: Finale draws both by convention.
- `lyric-line-metadata.lang` and `_c`: Finale has no source for either.
- `perform`: the schema defines it as an empty object.
- `performer.shortName`: a Finale linked part, the only source of a performer's name, has one name.
