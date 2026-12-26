// Copyright 2026 Robert G. Patterson.
// SPDX-License-Identifier: MIT
//
// Exercises the WebAssembly module's C ABI end to end: inspection, every
// exporter, linked-part selection, EnigmaXML and zipped EnigmaXML input,
// diagnostic reporting for invalid input, and stack headroom for MusicXML export.
// It has no dependencies beyond Node.
//
// usage: node tests/wasm/smoke.mjs <denigma.js> <denigma.wasm> [sample.musx]

import { readFile } from 'node:fs/promises';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const defaultSample = resolve(import.meta.dirname, '..', 'data', 'inputs', 'voiced_parts.musx');
const chordSample = resolve(import.meta.dirname, '..', 'data', 'inputs', 'chords.musx');
const techniqueSample = resolve(import.meta.dirname, '..', 'data', 'inputs', 'techniques.musx');
const noteheadSample = resolve(import.meta.dirname, '..', 'data', 'inputs', 'note_shapes.musx');
const arrowheadSample = resolve(import.meta.dirname, '..', 'data', 'inputs', 'custom_arrowheads.enigmaxml.zip');
// Each needs more than Emscripten's default 64 KiB stack to export as MusicXML.
const deepStackSamples = ['harmonics_artificial.musx', 'large_orchestra.musx']
  .map((name) => resolve(import.meta.dirname, '..', 'data', 'inputs', name));
const [, , moduleArg, wasmArg, musxArg = defaultSample] = process.argv;
if (!moduleArg || !wasmArg) {
  console.error('usage: node tests/wasm/smoke.mjs <denigma.js> <denigma.wasm> [sample.musx]');
  process.exit(2);
}

// Output format and diagnostic severity codes from the C ABI in src/wasm/denigma_wasm.cpp.
const FORMAT_MUSICXML = 0;
const FORMAT_MNX = 1;
const FORMAT_ENIGMAXML = 2;
const SEVERITY_VERBOSE = 3;
const MNX_INDENT_SPACES = 2;

const createModule = (await import(pathToFileURL(resolve(moduleArg)))).default;
const Module = await createModule({ wasmBinary: await readFile(resolve(wasmArg)) });

const mnxSchemaVersion = Module._denigma_mnx_schema_version();
console.log(`denigma ${Module.UTF8ToString(Module._denigma_version())} (${Module.UTF8ToString(Module._denigma_commit())}), MNX schema ${mnxSchemaVersion}`);

function messages(result) {
  const count = Module._denigma_result_diagnostic_count(result);
  return Array.from({ length: count }, (_, index) =>
    Module.UTF8ToString(Module._denigma_result_diagnostic_message(result, index))).join('\n');
}

function withAllocated(bytes, callback) {
  const pointer = Module._denigma_malloc(bytes.byteLength);
  Module.HEAPU8.set(bytes, pointer);
  try {
    return callback(pointer);
  } finally {
    Module._denigma_free(pointer);
  }
}

function withInput(bytes, name, callback) {
  return withAllocated(bytes, (dataPointer) =>
    withAllocated(new TextEncoder().encode(`${name}\0`), (namePointer) => callback(dataPointer, namePointer)));
}

function withSelection(indices, callback) {
  const bytes = new Uint8Array(new Int32Array(indices).buffer);
  return withAllocated(bytes, (pointer) => callback(pointer, indices.length));
}

function convert(dataPointer, size, namePointer, format, options = {}) {
  const { includeTempo = 0, allFonts = 0, finaleRestPosition = 0, cueLayer = 0, pitchDisplayMode = 0, selection = [],
    writeGapReport = 1, validate = 1, dropUnknownArticulations = 0, resources = 0 } = options;
  return withSelection(selection, (selectionPointer, selectionCount) => {
    const args = [dataPointer, size, namePointer, format, includeTempo, allFonts, finaleRestPosition,
      MNX_INDENT_SPACES, cueLayer, pitchDisplayMode, selectionCount ? selectionPointer : 0, selectionCount, writeGapReport, validate,
      dropUnknownArticulations];
    return resources ? Module._denigma_convert_with_resources(...args, resources) : Module._denigma_convert(...args);
  });
}

function assertResult(result, label, marker, { outputCount = 1, verbose = false, indices } = {}) {
  let firstOutput;
  try {
    if (!Module._denigma_result_success(result)) throw new Error(`${label} failed:\n${messages(result)}`);
    if (verbose) {
      const count = Module._denigma_result_diagnostic_count(result);
      const severities = Array.from({ length: count }, (_, index) => Module._denigma_result_diagnostic_severity(result, index));
      if (!severities.includes(SEVERITY_VERBOSE)) throw new Error(`${label} did not return verbose diagnostics`);
    }
    const actualCount = Module._denigma_result_output_count(result);
    if (actualCount !== outputCount) throw new Error(`${label} produced ${actualCount} outputs; expected ${outputCount}`);
    if (indices) {
      const actual = Array.from({ length: actualCount }, (_, index) => Module._denigma_result_output_index(result, index));
      if (actual.some((value, index) => value !== indices[index])) {
        throw new Error(`${label} output indices were ${actual}; expected ${indices}`);
      }
    }
    const pointer = Module._denigma_result_output_data(result, 0);
    const size = Module._denigma_result_output_size(result, 0);
    firstOutput = Module.HEAPU8.slice(pointer, pointer + size);
    if (!new TextDecoder().decode(firstOutput).includes(marker)) throw new Error(`${label} output did not include ${marker}`);
    console.log(`${label}: ${size} bytes`);
  } finally {
    Module._denigma_result_destroy(result);
  }
  return firstOutput;
}

// MNX validation announces itself in a verbose diagnostic, so its presence shows whether validation ran.
function assertValidation(dataPointer, size, namePointer) {
  const marker = 'Validation starting.';
  for (const validate of [1, 0]) {
    const result = convert(dataPointer, size, namePointer, FORMAT_MNX, { validate });
    try {
      if (!Module._denigma_result_success(result)) throw new Error(`MNX with validate=${validate} failed:\n${messages(result)}`);
      if (!Module._denigma_result_output_size(result, 0)) throw new Error(`MNX with validate=${validate} produced no output`);
      if (messages(result).includes(marker) !== (validate === 1)) {
        throw new Error(`MNX with validate=${validate} ${validate ? 'did not validate' : 'validated anyway'}`);
      }
    } finally {
      Module._denigma_result_destroy(result);
    }
  }
  console.log('MNX validation: runs when requested and is skipped otherwise.');
}

function gapReport(result) {
  const pointer = Module._denigma_result_gap_report_data(result);
  const size = Module._denigma_result_gap_report_size(result);
  if (!pointer || !size) throw new Error('MNX conversion returned no gap report.');
  return JSON.parse(new TextDecoder().decode(Module.HEAPU8.slice(pointer, pointer + size)));
}

function assertPageMetrics(label, width, height, spatium, hasMargins) {
  if (width <= 0 || height <= 0 || spatium <= 0) throw new Error(`${label} returned no page metrics`);
  if (hasMargins !== 1) throw new Error(`${label} returned no page margins`);
}

function inspect(dataPointer, size, namePointer, label) {
  const inspection = Module._denigma_inspect(dataPointer, size, namePointer);
  try {
    if (!Module._denigma_result_success(inspection)) throw new Error(`${label} failed:\n${messages(inspection)}`);
    const scoreName = Module.UTF8ToString(Module._denigma_result_score_name(inspection));
    if (!scoreName) throw new Error(`${label} returned no score name or fallback`);
    assertPageMetrics(`${label} score`,
      Module._denigma_result_score_page_width_mm(inspection),
      Module._denigma_result_score_page_height_mm(inspection),
      Module._denigma_result_score_spatium_mm(inspection),
      Module._denigma_result_score_has_page_margins(inspection));
    const margins = [
      Module._denigma_result_score_page_margin_top_sp(inspection),
      Module._denigma_result_score_page_margin_bottom_sp(inspection),
      Module._denigma_result_score_page_margin_left_sp(inspection),
      Module._denigma_result_score_page_margin_right_sp(inspection)
    ];
    if (margins.some((value) => !Number.isFinite(value) || value < 0)) {
      throw new Error(`${label} returned invalid score page margins: ${margins}`);
    }
    const partCount = Module._denigma_result_part_count(inspection);
    const parts = Array.from({ length: partCount }, (_, index) => {
      assertPageMetrics(`${label} part ${index}`,
        Module._denigma_result_part_page_width_mm(inspection, index),
        Module._denigma_result_part_page_height_mm(inspection, index),
        Module._denigma_result_part_spatium_mm(inspection, index),
        Module._denigma_result_part_has_page_margins(inspection, index));
      return {
        id: Module._denigma_result_part_id(inspection, index),
        name: Module.UTF8ToString(Module._denigma_result_part_name(inspection, index)),
        outputIndex: Module._denigma_result_part_output_index(inspection, index)
      };
    });
    console.log(`${label}: ${scoreName}, ${partCount} linked parts`);
    return parts;
  } finally {
    Module._denigma_result_destroy(inspection);
  }
}

// Builds a zip archive with one stored (uncompressed) entry, which is all the
// zipped-EnigmaXML input path needs.
function storedZip(name, data) {
  const crcTable = Uint32Array.from({ length: 256 }, (_, index) => {
    let value = index;
    for (let bit = 0; bit < 8; bit += 1) value = value & 1 ? 0xedb88320 ^ (value >>> 1) : value >>> 1;
    return value >>> 0;
  });
  let crc = 0xffffffff;
  for (const byte of data) crc = crcTable[(crc ^ byte) & 0xff] ^ (crc >>> 8);
  crc = (crc ^ 0xffffffff) >>> 0;

  const nameBytes = new TextEncoder().encode(name);
  const localHeaderSize = 30;
  const centralHeaderSize = 46;
  const endRecordSize = 22;
  const bytes = new Uint8Array(localHeaderSize + nameBytes.length + data.length + centralHeaderSize + nameBytes.length + endRecordSize);
  const view = new DataView(bytes.buffer);
  let offset = 0;
  const write32 = (value) => { view.setUint32(offset, value, true); offset += 4; };
  const write16 = (value) => { view.setUint16(offset, value, true); offset += 2; };
  const writeBytes = (value) => { bytes.set(value, offset); offset += value.length; };
  const writeEntryFields = () => {
    write16(20); write16(0); write16(0); write16(0); write16(0);
    write32(crc); write32(data.length); write32(data.length); write16(nameBytes.length); write16(0);
  };

  const localOffset = offset;
  write32(0x04034b50); writeEntryFields(); writeBytes(nameBytes); writeBytes(data);
  const centralOffset = offset;
  write32(0x02014b50); write16(20); writeEntryFields();
  write16(0); write16(0); write16(0); write32(0); write32(localOffset); writeBytes(nameBytes);
  const centralSize = offset - centralOffset;
  write32(0x06054b50); write16(0); write16(0); write16(1); write16(1); write32(centralSize); write32(centralOffset); write16(0);
  return bytes;
}

function exerciseEnigmaXmlInput(bytes, name, label) {
  withInput(bytes, name, (dataPointer, namePointer) => {
    inspect(dataPointer, bytes.byteLength, namePointer, `${label} inspection`);
    assertResult(convert(dataPointer, bytes.byteLength, namePointer, FORMAT_MUSICXML, { selection: [0] }),
      `${label} to MusicXML`, '<score-partwise', { indices: [0] });
    assertResult(convert(dataPointer, bytes.byteLength, namePointer, FORMAT_MNX), `${label} to MNX`, '"mnx"');
    assertResult(convert(dataPointer, bytes.byteLength, namePointer, FORMAT_ENIGMAXML), `${label} pass-through`, '<finale');
  });
}

const input = await readFile(resolve(musxArg));
withInput(input, 'sample.musx', (dataPointer, namePointer) => {
  const size = input.byteLength;
  const parts = inspect(dataPointer, size, namePointer, 'MUSX inspection');
  for (const pitchDisplayMode of [1, 2]) {
    const bytes = assertResult(convert(dataPointer, size, namePointer, FORMAT_MUSICXML, { selection: [0], pitchDisplayMode }),
      `MusicXML pitch mode ${pitchDisplayMode}`, '<score-partwise', { indices: [0] });
    const xml = new TextDecoder().decode(bytes);
    if (xml.includes('<concert-score') !== (pitchDisplayMode === 2)) throw new Error('Incorrect concert-score flag');
    if (pitchDisplayMode === 1 && xml.includes('<for-part')) throw new Error('Written export contains for-part');
  }
  for (const pitchDisplayMode of [1, 2]) {
    assertResult(convert(dataPointer, size, namePointer, FORMAT_MNX, { pitchDisplayMode }),
      `MNX ignores pitch display mode ${pitchDisplayMode}`, '"mnx"');
    assertResult(convert(dataPointer, size, namePointer, FORMAT_ENIGMAXML, { pitchDisplayMode }),
      `EnigmaXML ignores pitch display mode ${pitchDisplayMode}`, '<finale');
  }
  const invalidPitch = convert(dataPointer, size, namePointer, FORMAT_MUSICXML, { selection: [0], pitchDisplayMode: 3 });
  try {
    if (Module._denigma_result_success(invalidPitch)) throw new Error('Invalid pitch mode succeeded');
  } finally {
    Module._denigma_result_destroy(invalidPitch);
  }


  assertResult(convert(dataPointer, size, namePointer, FORMAT_MUSICXML, { allFonts: 1, selection: [0] }),
    'MusicXML with all source fonts available', '<score-partwise', { indices: [0] });
  if (parts.length) {
    const partIndex = parts[0].outputIndex;
    assertResult(convert(dataPointer, size, namePointer, FORMAT_MUSICXML, { includeTempo: 1, selection: [partIndex] }),
      'MusicXML linked part', '<score-partwise', { indices: [partIndex] });
    assertResult(convert(dataPointer, size, namePointer, FORMAT_MUSICXML, { selection: [0, partIndex] }),
      'MusicXML score and linked part', '<score-partwise', { outputCount: 2, indices: [0, partIndex] });
  }
  if (parts.length > 1) {
    // Only the selected documents are built, so the index of each must survive the ones skipped before it.
    const indices = parts.map((part) => part.outputIndex).sort((a, b) => a - b);
    const lastIndex = indices.at(-1);
    const alone = assertResult(convert(dataPointer, size, namePointer, FORMAT_MUSICXML, { selection: [lastIndex] }),
      'MusicXML last linked part', '<score-partwise', { indices: [lastIndex] });
    const withScore = convert(dataPointer, size, namePointer, FORMAT_MUSICXML, { selection: [lastIndex, 0] });
    try {
      const pointer = Module._denigma_result_output_data(withScore, 1);
      const last = Module.HEAPU8.slice(pointer, pointer + Module._denigma_result_output_size(withScore, 1));
      if (Module._denigma_result_output_index(withScore, 1) !== lastIndex || Buffer.compare(Buffer.from(alone), Buffer.from(last)) !== 0) {
        throw new Error('A linked part differs when the score is selected with it.');
      }
    } finally {
      Module._denigma_result_destroy(withScore);
    }
  }
  assertResult(convert(dataPointer, size, namePointer, FORMAT_MNX), 'MNX with verbose logging', '"mnx"', { verbose: true });
  assertValidation(dataPointer, size, namePointer);
  const enigmaXml = assertResult(convert(dataPointer, size, namePointer, FORMAT_ENIGMAXML), 'EnigmaXML', '<finale');

  exerciseEnigmaXmlInput(enigmaXml, 'sample.enigmaxml', 'EnigmaXML input');
  exerciseEnigmaXmlInput(storedZip('sample.enigmaxml', enigmaXml), 'sample.enigmaxml.zip', 'Zipped EnigmaXML input');

  withInput(new Uint8Array([1, 2, 3]), 'invalid.musx', (invalidPointer, invalidNamePointer) => {
    const invalid = Module._denigma_inspect(invalidPointer, 3, invalidNamePointer);
    try {
      if (Module._denigma_result_success(invalid)) throw new Error('Invalid MUSX input unexpectedly succeeded');
      if (!messages(invalid)) throw new Error('Invalid MUSX input returned no diagnostic');
      console.log('Invalid MUSX: rejected with diagnostics');
    } finally {
      Module._denigma_result_destroy(invalid);
    }
  });
});

const chordInput = await readFile(chordSample);
withInput(chordInput, 'chords.musx', (dataPointer, namePointer) => {
  const result = convert(dataPointer, chordInput.byteLength, namePointer, FORMAT_MNX);
  try {
    if (!Module._denigma_result_success(result)) throw new Error(`Chord MNX conversion failed:\n${messages(result)}`);
    const mnxPointer = Module._denigma_result_output_data(result, 0);
    const mnxSize = Module._denigma_result_output_size(result, 0);
    const mnxDocument = JSON.parse(new TextDecoder().decode(Module.HEAPU8.slice(mnxPointer, mnxPointer + mnxSize)));
    if (mnxDocument.mnx.version !== mnxSchemaVersion) {
      throw new Error(`MNX output declares schema ${mnxDocument.mnx.version}; the module reports ${mnxSchemaVersion}.`);
    }
    const report = gapReport(result);
    if (report.schemaVersion !== 10) {
      throw new Error('Chord gap report has invalid envelope metadata.');
    }
    const chordGaps = report.gaps.filter((gap) => gap.type === 'chord-symbol');
    if (!chordGaps.length || chordGaps.some((gap) => !gap.anchor
      || !gap.chord.root.step
      || !gap.position.denominator
      || 'source' in gap
      || 'cause' in gap)) {
      throw new Error('Chord gap report does not contain target-anchored chord classifications.');
    }
    const fretboardKeys = chordGaps.filter((gap) => 'fretboard' in gap.chord).map((gap) => gap.chord.fretboard);
    if (!fretboardKeys.length || fretboardKeys.some((key) => !report.fretboards?.[key]?.kind)) {
      throw new Error('Chord gap report does not resolve chord fretboards in its fretboard table.');
    }
    console.log(`MNX gap report: ${chordGaps.length} chord symbol gaps.`);
    console.log(`MNX gap example:\n${JSON.stringify(chordGaps[0], null, 2)}`);
  } finally {
    Module._denigma_result_destroy(result);
  }
  const skipped = convert(dataPointer, chordInput.byteLength, namePointer, FORMAT_MNX, { writeGapReport: 0 });
  try {
    if (!Module._denigma_result_success(skipped)) throw new Error(`Chord MNX conversion without gap report failed:\n${messages(skipped)}`);
    if (Module._denigma_result_gap_report_data(skipped) || Module._denigma_result_gap_report_size(skipped)) {
      throw new Error('MNX conversion returned a gap report although writeGapReport was 0.');
    }
    console.log('MNX without gap report: no report returned.');
  } finally {
    Module._denigma_result_destroy(skipped);
  }
});

const techniqueInput = await readFile(techniqueSample);
withInput(techniqueInput, 'techniques.musx', (dataPointer, namePointer) => {
  const result = convert(dataPointer, techniqueInput.byteLength, namePointer, FORMAT_MNX);
  try {
    if (!Module._denigma_result_success(result)) throw new Error(`Text MNX conversion failed:\n${messages(result)}`);
    const pointer = Module._denigma_result_output_data(result, 0);
    const size = Module._denigma_result_output_size(result, 0);
    const document = JSON.parse(new TextDecoder().decode(Module.HEAPU8.slice(pointer, pointer + size)));
    const texts = document.parts.flatMap((part) => part.measures.flatMap((measure) => measure.text ?? []));
    const elements = new Map(texts.flatMap((text) => text.text.map((element) => [element.id, element])));
    const report = gapReport(result);
    const formatting = report.gaps.filter((gap) => gap.type === 'text-formatting');
    if (!texts.length || !formatting.length) throw new Error('MNX text or formatting gaps are missing.');
    for (const gap of formatting) {
      if (gap.extent !== 'partial' || !report.fonts?.[gap.formatting.font]?.name || !gap.formatting.ranges?.length) {
        throw new Error('MNX formatting gap has incomplete metadata.');
      }
      for (const range of gap.formatting.ranges) {
        const element = elements.get(range.anchor);
        if (!element || 'style' in element) throw new Error('MNX formatting range has an invalid target.');
        const length = element.type === 'smufl' ? element.glyphs.length : Array.from(element.text).length;
        if (range.offset < 0 || range.length <= 0 || range.offset + range.length > length) {
          throw new Error('MNX formatting range exceeds its content element.');
        }
      }
    }
    console.log(`MNX general text: ${texts.length} text objects, ${formatting.length} formatting gaps.`);
  } finally {
    Module._denigma_result_destroy(result);
  }
});

const noteheadInput = await readFile(noteheadSample);
withInput(noteheadInput, 'note_shapes.musx', (dataPointer, namePointer) => {
  const result = convert(dataPointer, noteheadInput.byteLength, namePointer, FORMAT_MNX);
  try {
    if (!Module._denigma_result_success(result)) throw new Error(`Notehead MNX conversion failed:\n${messages(result)}`);
    // Every notehead in this fixture is classified, so MNX carries each one on its note and none is a gap.
    const pointer = Module._denigma_result_output_data(result, 0);
    const size = Module._denigma_result_output_size(result, 0);
    const document = JSON.parse(new TextDecoder().decode(Module.HEAPU8.slice(pointer, pointer + size)));
    const noteheads = document.parts.flatMap((part) => part.measures.flatMap((measure) => measure.sequences.flatMap(
      (sequence) => sequence.content.flatMap((event) => (event.notes ?? []).flatMap((note) => note.notehead ?? [])))));
    if (!noteheads.length || noteheads.some((notehead) => !notehead.shape)) {
      throw new Error('MNX notes do not carry notehead shapes.');
    }
    const noteheadGaps = gapReport(result).gaps.filter((gap) => gap.type === 'notehead');
    if (noteheadGaps.length) throw new Error('MNX reported notehead gaps for classified noteheads.');
    console.log(`MNX noteheads: ${noteheads.length} notes carry a notehead shape.`);
    console.log(`MNX notehead example:\n${JSON.stringify(noteheads[0], null, 2)}`);
  } finally {
    Module._denigma_result_destroy(result);
  }
});

// Smart shapes span between anchors, and custom arrowheads are embedded as SVG rendered without
// a text-metrics backend (the module has none, so shape text is sized heuristically).
const arrowheadInput = await readFile(arrowheadSample);
withInput(arrowheadInput, 'custom_arrowheads.enigmaxml.zip', (dataPointer, namePointer) => {
  const result = convert(dataPointer, arrowheadInput.byteLength, namePointer, FORMAT_MNX);
  try {
    if (!Module._denigma_result_success(result)) throw new Error(`Smart shape MNX conversion failed:\n${messages(result)}`);
    const report = gapReport(result);
    const shapeGaps = report.gaps.filter((gap) => gap.type === 'smart-shape');
    if (!shapeGaps.length || shapeGaps.some((gap) => !gap.anchor
      || !gap.smartShape?.end?.anchor
      || !gap.smartShape.shapeType
      || !gap.smartShape.kind
      || 'source' in gap)) {
      throw new Error('Smart shape gap report does not contain target-anchored spans.');
    }
    const glissando = shapeGaps.find((gap) => gap.smartShape.kind === 'glissando');
    if (!glissando || !glissando.anchor.startsWith('ev') || !glissando.smartShape.end.anchor.startsWith('ev')) {
      throw new Error('Entry-attached glissando gap is not anchored to events.');
    }
    const arrowheads = report.arrowheads ?? {};
    const references = shapeGaps
      .map((gap) => gap.smartShape.keyboardPedal?.line)
      .filter(Boolean)
      .flatMap((line) => [line.startCap, line.endCap])
      .filter((cap) => cap.type === 'arrowhead-custom')
      .map((cap) => cap.arrowhead);
    if (!references.length || references.some((key) => !arrowheads[key]
      || arrowheads[key].unit !== 'staff-space'
      || !arrowheads[key].svg.includes('<svg '))) {
      throw new Error('Custom arrowheads are not embedded as staff-space SVG images.');
    }
    console.log(`MNX gap report: ${shapeGaps.length} smart shape gaps, ${Object.keys(arrowheads).length} arrowheads.`);
  } finally {
    Module._denigma_result_destroy(result);
  }
});

// MusicXML export of these files needs more stack than Emscripten's 64 KiB default. An
// overflow aborts the module (STACK_OVERFLOW_CHECK), or without the check silently corrupts
// it, so the MNX export that follows in the same module also shows that nothing was damaged.
for (const sample of deepStackSamples) {
  const name = sample.split(/[\\/]/).pop();
  const sampleInput = await readFile(sample);
  withInput(sampleInput, name, (dataPointer, namePointer) => {
    const size = sampleInput.byteLength;
    const parts = inspect(dataPointer, size, namePointer, `${name} inspection`);
    const selection = [0, ...parts.map((part) => part.outputIndex)].sort((a, b) => a - b);
    assertResult(convert(dataPointer, size, namePointer, FORMAT_MUSICXML, { selection }),
      `${name} MusicXML score and all parts`, '<score-partwise', { outputCount: selection.length, indices: selection });
    assertResult(convert(dataPointer, size, namePointer, FORMAT_MNX, { writeGapReport: 0 }),
      `${name} MNX after MusicXML`, '"mnx"');
  });
}

// Recognition is independent of filename, resource configuration, and imports.
const legacyDirectory = resolve(import.meta.dirname, '..', 'data', 'inputs', 'legacy-mus');
for (const file of ['F100-note.mus', 'F300-baseline.mus', 'F2002-baseline.mus', 'F2012-noteartexp.mus']) {
  const input = await readFile(resolve(legacyDirectory, file));
  for (const name of ['score', 'score.binary', 'score.musx', 'score.enigmaxml.zip']) {
    withInput(input, name, (dataPointer, namePointer) => {
      if (Module._denigma_recognize_mus(dataPointer, input.length) !== 1) throw new Error(`${file} was not recognized`);
      inspect(dataPointer, input.length, namePointer, `${file} as ${name}`);
      if (name === 'score.enigmaxml.zip') {
        const mnx = JSON.parse(new TextDecoder().decode(assertResult(convert(dataPointer, input.length, namePointer, FORMAT_MNX),
          `${file} MNX as ${name}`, '"mnx"')));
        const source = mnx.mnx._x.mnxdom.source;
        if (source.format !== 'mus' || source.filename !== name) throw new Error('Legacy MNX provenance was inferred from the filename');
      }
      const musicXml = new TextDecoder().decode(assertResult(
        convert(dataPointer, input.length, namePointer, FORMAT_MUSICXML, { selection: [0] }),
        `${file} MusicXML as ${name}`, '<score-partwise'));
      if (!musicXml.includes('name="source-format">mus<') || !musicXml.includes(`name="source-filename">${name}<`)) {
        throw new Error('Legacy MusicXML provenance did not preserve the format and filename');
      }
    });
  }
  withInput(input, file, (dataPointer, namePointer) => {
    assertResult(convert(dataPointer, input.length, namePointer, FORMAT_MNX), `${file} MNX`, '"mnx"');
    assertStatus(convert(dataPointer, input.length, namePointer, FORMAT_ENIGMAXML), false, 'Legacy EnigmaXML rejection');
  });
}

function assertStatus(result, success, label) {
  try {
    if (Boolean(Module._denigma_result_success(result)) !== success) throw new Error(`${label}: ${messages(result)}`);
    if (!success && Module._denigma_result_diagnostic_count(result) === 0) throw new Error(`${label} omitted its diagnostic`);
  } finally {
    Module._denigma_result_destroy(result);
  }
}

if (Module._denigma_recognize_mus(0, 1) !== -1 || Module._denigma_recognize_mus(0, 0) !== 0) {
  throw new Error('Recognition buffer validation failed');
}
for (const [data, verdict] of [[new TextEncoder().encode('unrelated'), 0],
  [new TextEncoder().encode('ENIGMA TRANSPORTABLE FILE'), 2],
  [(await readFile(resolve(legacyDirectory, 'F300-baseline.mus'))).subarray(0, 1024), 3]]) {
  withAllocated(data, (pointer) => {
    if (Module._denigma_recognize_mus(pointer, data.length) !== verdict) throw new Error(`Recognition expected ${verdict}`);
  });
}

function addResource(handle, kind, name, text) {
  const bytes = new TextEncoder().encode(text);
  return withInput(bytes, name, (dataPointer, namePointer) =>
    Module._denigma_mus_resources_add(handle, kind, namePointer, dataPointer, bytes.length));
}

const resources = Module._denigma_mus_resources_create();
const otherResources = Module._denigma_mus_resources_create();
const badResources = Module._denigma_mus_resources_create();
try {
  const input = await readFile(resolve(legacyDirectory, 'F100-note.mus'));
  withInput(input, 'score', (dataPointer, namePointer) => {
    assertStatus(Module._denigma_inspect_with_resources(dataPointer, input.length, namePointer, resources), false, 'Unfinalized resources');
  });
  for (const [kind, name, text] of [[0, 'MacSymbolFonts.txt', 'Maestro\nPetaluma\n'],
    [1, 'Example.xml', '<FinaleNameDocument><MasterDeviceNames><NoteNameList Name="Example"/></MasterDeviceNames></FinaleNameDocument>'],
    [2, 'conversion.txt', '// empty table\n'],
    [3, 'first.soundmap', '<Soundmap><Description><Name>First</Name></Description></Soundmap>'],
    [3, 'second.soundmap', '<Soundmap><Description><Name>Second</Name></Description></Soundmap>'],
    [4, 'catalog.xml', '<InstrumentCatalog/>']]) {
    assertStatus(addResource(resources, kind, name, text), true, 'Add resource');
  }
  assertStatus(Module._denigma_mus_resources_finalize(resources), true, 'Finalize resources after releasing upload buffers');
  assertStatus(Module._denigma_mus_resources_finalize(resources), true, 'Finalize is idempotent');
  assertStatus(addResource(resources, 0, 'extra.txt', 'Maestro'), false, 'Frozen resources');
  assertStatus(Module._denigma_mus_resources_finalize(otherResources), true, 'Finalize defaults');
  for (const handle of [resources, otherResources, resources]) {
    withInput(input, 'score.binary', (dataPointer, namePointer) => {
      assertStatus(Module._denigma_inspect_with_resources(dataPointer, input.length, namePointer, handle), true, 'Inspect with resources');
      assertResult(convert(dataPointer, input.length, namePointer, FORMAT_MUSICXML, { selection: [0], resources: handle }),
        'Resource-backed MusicXML', '<score-partwise');
    });
  }
  assertStatus(addResource(badResources, 3, 'bad.soundmap', '<Other/>'), true, 'Stage malformed resource');
  assertStatus(Module._denigma_mus_resources_finalize(badResources), false, 'Invalid resource XML');
} finally {
  Module._denigma_mus_resources_destroy(resources);
  Module._denigma_mus_resources_destroy(otherResources);
  Module._denigma_mus_resources_destroy(badResources);
}

// The same resources are accepted for MUSX input, but do not change its kit pieces' keys. drumset.musx routes its drum
// staff to this sound, which a synthetic soundmap gives a device list playing the kick drum (note type 2) on key 40.
// The kick drum's key is General MIDI's, 36, with or without resources: <midi-unpitched> 37.
const drumset = await readFile(resolve(import.meta.dirname, '..', 'data', 'inputs', 'drumset.musx'));
const playbackResources = Module._denigma_mus_resources_create();
try {
  for (const [kind, name, text] of [
    [3, 'Synthetic.soundmap', '<Soundmap><Description><Name>Synthetic</Name><PluginID>SYNT</PluginID></Description>'
      + '<Sound id="Kit" uuid="db30b478-5871-3ba5-9553-6f964bb3aeb7"><Name>Synthetic Kit</Name>'
      + '<PercMIDIMap>Synthetic Kit</PercMIDIMap><PercMIDIMapFile>Synthetic.xml</PercMIDIMapFile></Sound></Soundmap>'],
    [1, 'Synthetic.xml', '<FinaleNameDocument><MasterDeviceNames><NoteNameList Name="Synthetic Kit">'
      + '<Note Number="40" PercNoteType="2"/></NoteNameList></MasterDeviceNames></FinaleNameDocument>']]) {
    assertStatus(addResource(playbackResources, kind, name, text), true, 'Add playback resource');
  }
  assertStatus(Module._denigma_mus_resources_finalize(playbackResources), true, 'Finalize playback resources');
  withInput(drumset, 'drumset.musx', (dataPointer, namePointer) => {
    assertResult(convert(dataPointer, drumset.length, namePointer, FORMAT_MUSICXML, { selection: [0], resources: playbackResources }),
      'MUSX kit with resources', '<midi-unpitched>37</midi-unpitched>');
    assertResult(convert(dataPointer, drumset.length, namePointer, FORMAT_MUSICXML, { selection: [0] }),
      'MUSX kit without resources', '<midi-unpitched>37</midi-unpitched>');
  });
} finally {
  Module._denigma_mus_resources_destroy(playbackResources);
}

const voicedMus = await readFile(resolve(legacyDirectory, 'F2008-parts-voiced.mus'));
withInput(voicedMus, 'voiced', (dataPointer, namePointer) => {
  const parts = inspect(dataPointer, voicedMus.length, namePointer, 'Legacy voiced parts');
  if (!parts.length) throw new Error('Legacy parts were not recovered');
  const selection = [0, ...parts.map((part) => part.outputIndex)];
  assertResult(convert(dataPointer, voicedMus.length, namePointer, FORMAT_MUSICXML, { selection }),
    'Legacy voiced score and parts', '<score-partwise', { outputCount: selection.length, indices: selection });
});
console.log('Legacy MUS recognition, resources, and conversion passed.');
