// Copyright 2026 Robert G. Patterson.
// SPDX-License-Identifier: MIT
//
// Measures conversion time and WebAssembly heap size for one or more builds of the
// module. Every measurement runs in its own Node process, because a WebAssembly heap
// never shrinks and the module caches its last input. Builds are interleaved, so a
// change in machine load affects them alike.
//
// usage: node tests/wasm/benchmark.mjs [options] <build-dir>[,<build-dir>...] <score> [<score>...]
//   <build-dir>       directory holding denigma.js and denigma.wasm
//   --runs=N          measurements per case (default 3); the median is reported
//   --formats=LIST    any of musicxml, mnx (default both)
//   --selection=LIST  MusicXML output indices to keep, or "all" (default 0, the score)
//   --save=DIR        write each build's outputs below DIR, for comparing builds

import { spawnSync } from 'node:child_process';
import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { basename, join, resolve } from 'node:path';
import { performance } from 'node:perf_hooks';
import { fileURLToPath, pathToFileURL } from 'node:url';

// Output format codes from the C ABI in src/wasm/denigma_wasm.cpp.
const FORMATS = { musicxml: 0, mnx: 1 };
const MNX_INDENT_SPACES = 2;
const BYTES_PER_MIB = 1024 * 1024;
const CHILD_FLAG = '--measure-one';
const RESULT_PREFIX = 'BENCHMARK ';

async function measureOne({ buildDir, score, format, selection, saveDir }) {
  const createModule = (await import(pathToFileURL(join(buildDir, 'denigma.js')))).default;
  const Module = await createModule({ wasmBinary: await readFile(join(buildDir, 'denigma.wasm')) });
  const allocate = (bytes) => {
    const pointer = Module._denigma_malloc(bytes.byteLength);
    Module.HEAPU8.set(bytes, pointer);
    return pointer;
  };
  const heapMiB = () => Math.round(Module.HEAPU8.buffer.byteLength / BYTES_PER_MIB);
  const input = await readFile(score);
  const inputPointer = allocate(input);
  const namePointer = allocate(new TextEncoder().encode('benchmark.musx\0'));
  const report = { success: false };
  try {
    // A browser always inspects a file before converting it, and the conversion reuses the extraction.
    let start = performance.now();
    const inspection = Module._denigma_inspect(inputPointer, input.byteLength, namePointer);
    const partCount = Module._denigma_result_part_count(inspection);
    Module._denigma_result_destroy(inspection);
    report.inspectSeconds = (performance.now() - start) / 1000;
    report.inspectHeapMiB = heapMiB();

    const indices = selection === 'all' ? Array.from({ length: partCount + 1 }, (_, index) => index) : selection;
    const selectionPointer = allocate(new Uint8Array(new Int32Array(indices).buffer));
    start = performance.now();
    const result = Module._denigma_convert(inputPointer, input.byteLength, namePointer, FORMATS[format], 0, 0, 0, MNX_INDENT_SPACES, 0, 0,
      selectionPointer, indices.length, 0, 0, 0);
    report.seconds = (performance.now() - start) / 1000;
    report.heapMiB = heapMiB();
    report.success = Boolean(Module._denigma_result_success(result));
    report.bytes = 0;
    const outputCount = Module._denigma_result_output_count(result);
    for (let index = 0; index < outputCount; ++index) {
      const pointer = Module._denigma_result_output_data(result, index);
      const size = Module._denigma_result_output_size(result, index);
      report.bytes += size;
      if (saveDir) {
        const outputName = `${basename(score)}.${Module._denigma_result_output_index(result, index)}.${format}`;
        await mkdir(saveDir, { recursive: true });
        await writeFile(join(saveDir, outputName), Module.HEAPU8.slice(pointer, pointer + size));
      }
    }
  } catch (error) {
    report.error = String(error).slice(0, 200);
    report.heapMiB = heapMiB();
  }
  return report;
}

function median(values) {
  const sorted = values.filter((value) => value !== undefined).sort((lhs, rhs) => lhs - rhs);
  return sorted.length ? sorted[Math.floor(sorted.length / 2)] : undefined;
}

if (process.argv[2] === CHILD_FLAG) {
  console.log(RESULT_PREFIX + JSON.stringify(await measureOne(JSON.parse(process.argv[3]))));
} else {
  const options = { runs: '3', formats: 'musicxml,mnx', selection: '0', save: '' };
  const positional = [];
  for (const argument of process.argv.slice(2)) {
    const match = /^--(\w+)=(.*)$/.exec(argument);
    if (match && match[1] in options) options[match[1]] = match[2];
    else positional.push(argument);
  }
  const [buildList, ...scores] = positional;
  const formats = options.formats.split(',');
  if (!buildList || !scores.length || formats.some((format) => !(format in FORMATS)) || positional.some((name) => name.startsWith('--'))) {
    console.error('usage: node tests/wasm/benchmark.mjs [--runs=N] [--formats=musicxml,mnx] [--selection=0,2|all] [--save=DIR] '
      + '<build-dir>[,<build-dir>...] <score> [<score>...]');
    process.exit(2);
  }
  const builds = buildList.split(',').map((directory) => resolve(directory));
  const selection = options.selection === 'all' ? 'all' : options.selection.split(',').map(Number);

  for (const score of scores) {
    for (const format of formats) {
      const reports = builds.map(() => []);
      for (let run = 0; run < Number(options.runs); ++run) {
        builds.forEach((buildDir, buildIndex) => {
          const saveDir = options.save && run === 0 ? join(resolve(options.save), String(buildIndex)) : undefined;
          const request = JSON.stringify({ buildDir, score: resolve(score), format, selection, saveDir });
          const child = spawnSync(process.execPath, [fileURLToPath(import.meta.url), CHILD_FLAG, request], { encoding: 'utf8' });
          const line = child.stdout.split('\n').find((text) => text.startsWith(RESULT_PREFIX));
          reports[buildIndex].push(line ? JSON.parse(line.slice(RESULT_PREFIX.length)) : { success: false, error: child.stderr.slice(0, 200) });
        });
      }
      builds.forEach((_, buildIndex) => {
        const runs = reports[buildIndex];
        const show = (key, digits = 0) => median(runs.map((report) => report[key]))?.toFixed(digits) ?? '-';
        const failure = runs.find((report) => !report.success);
        console.log(`${basename(score)} | ${format} | build ${buildIndex} | ${failure ? `FAILED ${failure.error ?? ''}` : 'ok'}`
          + ` | inspect ${show('inspectSeconds', 2)}s ${show('inspectHeapMiB')}MiB`
          + ` | convert ${show('seconds', 2)}s ${show('heapMiB')}MiB | ${show('bytes')} bytes`);
      });
    }
  }
}
