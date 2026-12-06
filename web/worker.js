// Runs the WebAssembly build (ct_web.js, ct_web.wasm) away from the page, so the page stays
// responsive while tiles are made. The page sends {id, op, args} and gets {id, out} or {id, error}.
"use strict";

const versions = new URLSearchParams(location.search);
importScripts("ct_web.js" + (versions.get("js") ? "?v=" + versions.get("js") : ""));

let ct = null;
let result = 0; // the current tile set

const ready = createConnectedTextures({
  locateFile: (path, prefix) => prefix + path + (path.endsWith(".wasm") && versions.get("wasm") ? "?v=" + versions.get("wasm") : ""),
}).then((module) => { ct = module; });
ready.then(() => postMessage({ loaded: true }), (e) => postMessage({ loaded: false, error: String(e) }));

function lastError() {
  return ct.UTF8ToString(ct._ct_web_error());
}

// Calls f with C strings for the given texts, and frees them afterwards
function withText(texts, f) {
  const pointers = texts.map((t) => ct.stringToNewUTF8(t));
  try {
    return f(...pointers);
  } finally {
    pointers.forEach((p) => ct._free(p));
  }
}

// RGBA pixels from the module's memory, as a buffer the page can take over
function pixels(pointer, width, height) {
  return { width, height, pixels: ct.HEAPU8.slice(pointer, pointer + width * height * 4).buffer };
}

function exportText(kind, image) {
  const pointer = withText([kind, image], (k, i) => ct._ct_web_export(result, k, i));
  if (!pointer) throw new Error(lastError());
  return ct.UTF8ToString(pointer);
}

function setLevel(level) {
  if (level === undefined) return;
  if (!withText([level], (l) => ct._ct_web_set_level(result, l))) throw new Error(lastError());
}

const ops = {
  // terrains: [{pixels: ArrayBuffer | null}], lowest first
  generate({ terrains, width, height, names, layout, variants, seed, settings, isometric, tileSeeds }) {
    const allocations = [];
    try {
      const list = ct._malloc(terrains.length * 4);
      allocations.push(list);
      terrains.forEach((terrain, i) => {
        let p = 0;
        if (terrain.pixels) {
          p = ct._malloc(terrain.pixels.byteLength);
          allocations.push(p);
          ct.HEAPU8.set(new Uint8Array(terrain.pixels), p);
        }
        ct.HEAPU32[(list >> 2) + i] = p;
      });
      const started = performance.now();
      const next = withText([names, layout, settings, tileSeeds], (n, l, s, t) =>
        ct._ct_web_generate(terrains.length, list, width, height, n, l, variants, seed, s, isometric ? 1 : 0, t));
      if (!next) throw new Error(lastError());
      const warning = lastError();
      if (result) ct._ct_web_free(result);
      result = next;
      const sheet = pixels(ct._ct_web_sheet_pixels(result), ct._ct_web_sheet_width(result), ct._ct_web_sheet_height(result));
      const grid = ct.UTF8ToString(ct._ct_web_preview_grid(result));
      return { sheet, grid, json: exportText("json", "sheet.png"), warning, ms: performance.now() - started };
    } finally {
      allocations.forEach((p) => ct._free(p));
    }
  },

  // A map: rows of terrain digits, one per line
  render({ grid, frame }) {
    const pointer = withText([grid], (g) => ct._ct_web_render(result, g, frame));
    if (!pointer) throw new Error(lastError());
    return pixels(pointer, ct._ct_web_map_width(result), ct._ct_web_map_height(result));
  },

  mask() {
    const pointer = ct._ct_web_mask_pixels(result);
    if (!pointer) throw new Error(lastError());
    return pixels(pointer, ct._ct_web_sheet_width(result), ct._ct_web_sheet_height(result));
  },

  normal() {
    const pointer = ct._ct_web_normal_pixels(result);
    if (!pointer) throw new Error(lastError());
    return pixels(pointer, ct._ct_web_sheet_width(result), ct._ct_web_sheet_height(result));
  },

  // An engine file's text; level: the painted map for level files ("" for the preview's)
  export({ kind, image, level }) {
    setLevel(level);
    return exportText(kind, image);
  },

  // A package as zip bytes: "gamemaker" or "godot"
  package({ kind, image, level }) {
    setLevel(level);
    const pointer = withText([kind, image], (k, i) => ct._ct_web_package(result, k, i));
    if (!pointer) throw new Error(lastError());
    return ct.HEAPU8.slice(pointer, pointer + ct._ct_web_bytes_length(result)).buffer;
  },
};

onmessage = async ({ data: { id, op, args } }) => {
  try {
    await ready;
  } catch (e) {
    postMessage({ id, error: "The tile generator did not load: " + e });
    return;
  }
  try {
    if (op !== "generate" && !result) throw new Error("Generate a tile set first.");
    const out = ops[op](args || {});
    // Hand over pixel buffers instead of copying them
    const transfer = [];
    for (const value of [out, out && out.sheet])
      if (value instanceof ArrayBuffer) transfer.push(value);
      else if (value && value.pixels instanceof ArrayBuffer) transfer.push(value.pixels);
    postMessage({ id, out }, transfer);
  } catch (e) {
    postMessage({ id, error: e && e.message ? e.message : String(e) });
  }
};
