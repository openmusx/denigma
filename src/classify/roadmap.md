# Classification roadmap

## Bracket enclosures

A pair of delimiting articulations is classified as `articulation::BracketEnclosure`. A notehead glyph that draws its
own parentheses, such as `noteheadBlackParens`, is not an enclosure and must not be classified as one. It is a notehead
change: it classifies as `notehead::Shape::Other` with its glyph name, so MusicXML writes it as
`<notehead smufl="…">other</notehead>`, and MNX writes it as a `custom` notehead naming the glyph.

A pair of delimiters enclosing a whole chord is not yet told apart from one enclosing one of its notes. Handle
positions alone may not settle it, so for now a note entry's enclosure always encloses one note.

## Unmapped Finale AlphaNotes characters

smufl-mapping's legacy mapping for Finale AlphaNotes stops at character 119, so later characters
classify as unclassified noteheads and MNX reports each Finale notehead override that uses one as a gap.
Finale's sample files use two of them as note overrides: 130 (a surprised face) in the Primer
*Jingle Bells* and 141 (a smiling face) in every part of *Frankenstein's Monster Goes Jogging*. Once
smufl-mapping maps the rest of the font, bump its pin. Characters that receive a SMuFL glyph name then
export as custom noteheads with no further Denigma change; any that SMuFL cannot name remain gaps,
which is correct.

## Tuplets hidden on tablature staves

A tablature staff can hide every tuplet on it (`Staff::hideTuplets`, the inverse of "Show Tuplets" in Tablature Staff
Attributes), and `classifyTuplet` does not yet consult it. It needs a fixture with tuplets on a tablature staff that
hides them; `tablature.musx` sets the option but has no tuplets.
