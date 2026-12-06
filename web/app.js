// The Connected Textures page: reads the textures in the browser, calls the WebAssembly build
// (web.cpp), shows the preview and sheet in a zoomable view, and offers the sheet, preview, mask
// and engine files as downloads.
"use strict";

const $ = (id) => document.getElementById(id);

// Engine files by engine: [label, kind for ct_web_export (or several), file suffix (or several),
// image the file refers to ("sheet" or "mask"), file name prefix, description]
const EXPORTS = [
  ["Godot", [
    ["Tile set", "godot", ".tres", "sheet", "", "Godot 4 TileSet with a terrain set"],
    ["Script", "gdscript", ".gd", "sheet", "", "Godot 4 script for a TileMapLayer that draws corner tiles as a dual grid"],
    ["Shader", "godot-shader", ".gdshader", "sheet", "", "Godot 4 shader that mixes the textures in the game by the mask sheet"],
    ["Mask tile set", "godot", "_mask.tres", "mask", "", "TileSet for the mask sheet, for the shader"],
  ]],
  ["GameMaker", [
    ["Auto tiles", "gamemaker", ".txt", "sheet", "", "GameMaker 2 auto tile setup (GameMaker layouts)"],
    ["Script 2.3+", "gml", ".gml", "sheet", "", "GameMaker Studio 2.3+ functions that fill a tile map from a ds_grid"],
    ["Script GM1", "gml1", "_gm1.gml", "sheet", "", "GameMaker 1 script that places tiles from a ds_grid"],
    ["Shader", ["gm-shader-vsh", "gm-shader-fsh", "gm-shader-setup"], [".vsh", ".fsh", "_setup.gml"], "sheet", "shd_",
     "GameMaker shader (.vsh, .fsh and setup script) that mixes the textures by the mask sheet"],
  ]],
  ["Unity", [["Rule tiles", "unity", "", "sheet", "", "Sprite slicing (.png.meta) and a RuleTile per terrain"]]],
  ["LDtk", [["Project", "ldtk", ".ldtk", "sheet", "", "LDtk project with an IntGrid layer whose auto rules paint the tiles"]]],
  ["Tiled", [["Tile set", "tiled", ".tsx", "sheet", "", "Tiled tile set with terrains for automatic painting"]]],
  ["Other", [
    ["JSON", "json", ".json", "sheet", "", "Description of every tile in the sheet, for your own code"],
    ["GLSL shader", "glsl", ".frag", "sheet", "", "GLSL 3.30 fragment shader for your own engine"],
  ]],
];

// Controls for the common settings; a line is written only when a control differs from the
// program's default, and "More settings" comes after them, so it wins
const LOOK = [
  { key: "curve", label: "Seam shape", type: "select", value: "walk",
    options: [["walk", "Jagged"], ["wave", "Waves"], ["fractal", "Fractal"]] },
  { key: "roughness", label: "Roughness", type: "range", min: 0, max: 0.4, step: 0.01, value: 0.09,
    title: "How far the seam wanders" },
  { key: "blend", label: "Blend", type: "range", min: 0, max: 0.5, step: 0.01, value: 0.08,
    title: "How far blending reaches from the seam, in tiles; 0 = hard edge" },
  { key: "dither", label: "Dither", type: "select", value: "none",
    options: [["none", "None"], ["ordered", "Ordered"], ["noise", "Noise"]],
    title: "Pixel-art transitions without mixed colours" },
  { key: "edge-width", label: "Edge band", type: "range", min: 0, max: 0.2, step: 0.005, value: 0,
    title: "Width of a band along the seams, in tiles" },
  { key: "edge-color", label: "Band colour", type: "color", value: "#3a2a1a", when: "edge-width" },
  { key: "cliff", label: "Cliff", type: "range", min: 0, max: 0.5, step: 0.01, value: 0,
    title: "Height of cliff walls below raised terrain, in tiles" },
  { key: "frames", label: "Frames", type: "number", min: 1, max: 64, value: 1, title: "Animation frames" },
  { key: "padding", label: "Padding px", type: "number", min: 0, max: 64, value: 0,
    title: "Pixels around every tile, against texture bleeding" },
];

const STORAGE = "connected-textures-page";
const ZOOMS = [1 / 16, 1 / 8, 1 / 4, 1 / 3, 1 / 2, 2 / 3, 1, 1.5, 2, 3, 4, 5, 6, 8, 10, 12, 16, 24, 32, 48, 64];

let ct = null;        // the WebAssembly module
let result = 0;       // the current tile set (a pointer), or 0
let terrains = [];    // {name, width, height, pixels: Uint8ClampedArray | null, url}
let pending = 0;

function status(text, kind = "") {
  $("status").textContent = text;
  $("status").className = kind;
}

function fileName(base) {
  return ($("name").value.trim() || "terrain").replace(/[^A-Za-z0-9_.-]/g, "_") + base;
}

function download(name, blob) {
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1000);
}

// ---- The view: zoom and pan, separately for the preview and the sheet ----

const views = {
  preview: { canvas: null, zoom: 1, x: 0, y: 0, fitted: true },
  sheet: { canvas: null, zoom: 1, x: 0, y: 0, fitted: true },
};
let active = "preview";

function view() {
  return views[active];
}

function hasImage(v) {
  return v.canvas.width > 0 && v.canvas.height > 0;
}

function maxZoom(v) {
  // Browsers stop drawing canvases scaled past about 32000 pixels
  return Math.min(64, 32000 / Math.max(v.canvas.width, v.canvas.height, 1));
}

// Keeps the image in the view (centred when it is smaller), then moves the canvas there
function place(v) {
  const box = $("viewport").getBoundingClientRect();
  const w = v.canvas.width * v.zoom, h = v.canvas.height * v.zoom;
  v.x = w <= box.width ? (box.width - w) / 2 : Math.min(0, Math.max(box.width - w, v.x));
  v.y = h <= box.height ? (box.height - h) / 2 : Math.min(0, Math.max(box.height - h, v.y));
  Object.assign(v.canvas.style, { left: v.x + "px", top: v.y + "px", width: w + "px", height: h + "px" });
  if (v === view()) showZoom();
}

function showZoom() {
  const v = view(), z = v.zoom;
  $("zoomLevel").textContent = hasImage(v) ? (z >= 0.1 ? Math.round(z * 100) : (z * 100).toFixed(1)) + "%" : "–";
  for (const id of ["zoomIn", "zoomOut", "zoomActual", "zoomFit"]) $(id).disabled = !hasImage(v);
  if (hasImage(v)) {
    $("zoomIn").disabled = z >= maxZoom(v) - 1e-9;
    $("zoomOut").disabled = z <= ZOOMS[0] + 1e-9;
  }
}

// Zooms to z, keeping the image point under (cx, cy) in the view where it is
function zoomTo(v, z, cx, cy) {
  const box = $("viewport").getBoundingClientRect();
  if (cx === undefined) { cx = box.width / 2; cy = box.height / 2; }
  z = Math.max(ZOOMS[0], Math.min(maxZoom(v), z));
  const ix = (cx - v.x) / v.zoom, iy = (cy - v.y) / v.zoom;
  v.zoom = z;
  v.x = cx - ix * z;
  v.y = cy - iy * z;
  v.fitted = false;
  place(v);
}

function zoomStep(v, direction, cx, cy) {
  const next = direction > 0 ? ZOOMS.find((z) => z > v.zoom * 1.001) : [...ZOOMS].reverse().find((z) => z < v.zoom / 1.001);
  zoomTo(v, next ?? v.zoom, cx, cy);
}

function fit(v) {
  const box = $("viewport").getBoundingClientRect();
  if (!hasImage(v) || box.width === 0) return;
  const margin = 24;
  v.zoom = Math.max(ZOOMS[0], Math.min(maxZoom(v), (box.width - 2 * margin) / v.canvas.width,
                                       (box.height - 2 * margin) / v.canvas.height));
  v.fitted = true;
  place(v);
}

function showTab(name) {
  active = name;
  for (const [key, v] of Object.entries(views)) v.canvas.hidden = key !== name;
  $("tabPreview").setAttribute("aria-selected", name === "preview");
  $("tabSheet").setAttribute("aria-selected", name === "sheet");
  $("saveMask").hidden = name !== "sheet";
  if (view().fitted) fit(view()); else place(view());
  showZoom();
}

function setupView() {
  const viewport = $("viewport");
  views.preview.canvas = $("preview");
  views.sheet.canvas = $("sheet");
  const local = (e) => {
    const box = viewport.getBoundingClientRect();
    return [e.clientX - box.left, e.clientY - box.top];
  };
  viewport.addEventListener("wheel", (e) => {
    if (!hasImage(view())) return;
    e.preventDefault();
    const amount = e.deltaY * (e.deltaMode === 1 ? 0.05 : e.deltaMode === 2 ? 1 : 0.0015);
    zoomTo(view(), view().zoom * Math.exp(-amount), ...local(e));
  }, { passive: false });
  let drag = null;
  viewport.addEventListener("pointerdown", (e) => {
    if (e.button !== 0 || !hasImage(view()) || e.target.closest(".empty")) return;
    drag = { id: e.pointerId, x: e.clientX, y: e.clientY };
    viewport.setPointerCapture(e.pointerId);
    viewport.classList.add("panning");
  });
  viewport.addEventListener("pointermove", (e) => {
    if (!drag || e.pointerId !== drag.id) return;
    const v = view();
    v.x += e.clientX - drag.x;
    v.y += e.clientY - drag.y;
    drag.x = e.clientX;
    drag.y = e.clientY;
    place(v);
  });
  const end = () => { drag = null; viewport.classList.remove("panning"); };
  viewport.addEventListener("pointerup", end);
  viewport.addEventListener("pointercancel", end);
  viewport.addEventListener("dblclick", (e) => {
    const v = view();
    if (!hasImage(v)) return;
    if (Math.abs(v.zoom - 1) < 1e-9) fit(v); else zoomTo(v, 1, ...local(e));
  });
  viewport.addEventListener("keydown", (e) => {
    const v = view();
    if (!hasImage(v) || e.ctrlKey || e.metaKey || e.altKey) return;
    const pan = { ArrowLeft: [1, 0], ArrowRight: [-1, 0], ArrowUp: [0, 1], ArrowDown: [0, -1] }[e.key];
    if (e.key === "+" || e.key === "=") zoomStep(v, 1);
    else if (e.key === "-" || e.key === "_") zoomStep(v, -1);
    else if (e.key === "0" || e.key === "1") zoomTo(v, 1);
    else if (e.key === "f" || e.key === "F") fit(v);
    else if (pan) { v.x += pan[0] * 60; v.y += pan[1] * 60; place(v); }
    else return;
    e.preventDefault();
  });
  $("zoomIn").onclick = () => zoomStep(view(), 1);
  $("zoomOut").onclick = () => zoomStep(view(), -1);
  $("zoomActual").onclick = () => zoomTo(view(), 1);
  $("zoomFit").onclick = () => fit(view());
  $("tabPreview").onclick = () => showTab("preview");
  $("tabSheet").onclick = () => showTab("sheet");
  new ResizeObserver(() => {
    for (const v of Object.values(views)) if (hasImage(v)) { if (v.fitted) fit(v); else place(v); }
  }).observe(viewport);
  showZoom();
}

// Shows new pixels; the zoom stays unless the view was fitted, which it then stays
function draw(v, width, height, pointer) {
  const pixels = new Uint8ClampedArray(ct.HEAPU8.buffer, pointer, width * height * 4).slice();
  v.canvas.width = width;
  v.canvas.height = height;
  v.canvas.getContext("2d").putImageData(new ImageData(pixels, width, height), 0, 0);
  if (v.fitted) fit(v); else place(v);
}

// ---- Settings ----

function lookLines() {
  const values = Object.fromEntries(LOOK.map((c) => [c.key, $("look-" + c.key).value]));
  const lines = [];
  for (const c of LOOK) {
    const value = values[c.key];
    if (c.when) {
      if (Number(values[c.when]) !== 0) lines.push(`${c.key} = ${value}`);
    } else if (c.type === "range" || c.type === "number" ? Number(value) !== c.value : value !== c.value) {
      lines.push(`${c.key} = ${value}`);
    }
  }
  return lines;
}

function settingsText() {
  return [...lookLines(), $("settings").value].join("\n");
}

function setupLook() {
  for (const c of LOOK) {
    const row = document.createElement("div");
    row.className = "slider";
    if (c.title) row.title = c.title;
    const label = document.createElement("label");
    label.textContent = c.label;
    label.htmlFor = "look-" + c.key;
    let input;
    if (c.type === "select") {
      input = document.createElement("select");
      for (const [value, text] of c.options) input.add(new Option(text, value));
    } else {
      input = document.createElement("input");
      input.type = c.type;
      for (const k of ["min", "max", "step"]) if (c[k] !== undefined) input[k] = c[k];
    }
    input.id = "look-" + c.key;
    input.value = c.value;
    input.dataset.default = c.value;
    row.append(label, input);
    if (c.type === "range") {
      const out = document.createElement("output");
      const show = () => { out.textContent = Number(input.value).toFixed(c.step < 0.01 ? 3 : 2); };
      input.addEventListener("input", show);
      input.show = show;
      show();
      row.append(out);
    } else {
      input.style.gridColumn = "span 2";
    }
    $("look").append(row);
    input.addEventListener(c.type === "range" || c.type === "color" ? "input" : "change", settingChanged);
  }
  const showBand = () => { $("look-edge-color").parentElement.hidden = Number($("look-edge-width").value) === 0; };
  $("look-edge-width").addEventListener("input", showBand);
  showBand();
  $("look-edge-width").showBand = showBand;
  $("resetLook").onclick = () => {
    for (const c of LOOK) {
      const input = $("look-" + c.key);
      input.value = c.value;
      input.show?.();
    }
    showBand();
    settingChanged();
  };
}

const SAVED = ["layout", "variants", "seed", "isometric", "settings", "name", "auto"];

function save() {
  try {
    const state = {};
    for (const id of SAVED) state[id] = $(id).type === "checkbox" ? $(id).checked : $(id).value;
    for (const c of LOOK) state["look-" + c.key] = $("look-" + c.key).value;
    state.moreOpen = $("moreSettings").open;
    localStorage.setItem(STORAGE, JSON.stringify(state));
  } catch { /* storage can be off; nothing to remember then */ }
}

function restore() {
  let state;
  try { state = JSON.parse(localStorage.getItem(STORAGE) || "null"); } catch { state = null; }
  if (!state) return;
  for (const [id, value] of Object.entries(state)) {
    const input = $(id);
    if (!input || id === "moreOpen") continue;
    if (input.type === "checkbox") input.checked = !!value; else input.value = value;
    input.show?.();
  }
  $("look-edge-width").showBand();
  $("moreSettings").open = !!state.moreOpen || $("settings").value.trim() !== "";
}

function settingChanged() {
  save();
  if ($("auto").checked) schedule();
}

// ---- Terrains ----

// Decodes an image file into RGBA pixels
async function decode(file) {
  const bitmap = await createImageBitmap(file, { premultiplyAlpha: "none", colorSpaceConversion: "none" });
  const canvas = document.createElement("canvas");
  canvas.width = bitmap.width;
  canvas.height = bitmap.height;
  const context = canvas.getContext("2d", { willReadFrequently: true });
  context.drawImage(bitmap, 0, 0);
  const data = context.getImageData(0, 0, bitmap.width, bitmap.height).data;
  return { name: file.name.replace(/\.[^.]*$/, ""), width: bitmap.width, height: bitmap.height, pixels: data,
           url: URL.createObjectURL(file) };
}

function showTerrains() {
  const list = $("terrains");
  list.textContent = "";
  terrains.forEach((terrain, i) => {
    const item = document.createElement("li");
    const thumb = document.createElement(terrain.pixels ? "img" : "div");
    thumb.className = "thumb";
    if (terrain.pixels) { thumb.src = terrain.url; thumb.alt = ""; }
    const meta = document.createElement("div");
    meta.className = "meta";
    const name = document.createElement("input");
    name.type = "text";
    name.value = terrain.name;
    name.title = "Name in the engine files";
    name.setAttribute("aria-label", `Terrain ${i + 1} name`);
    name.oninput = () => { terrain.name = name.value; };
    const size = document.createElement("small");
    size.textContent = terrain.pixels ? `${terrain.width}×${terrain.height}` : "transparent";
    meta.append(name, size);
    const actions = document.createElement("div");
    actions.className = "actions";
    const button = (text, title, disabled, onclick) => {
      const b = document.createElement("button");
      b.type = "button";
      b.textContent = text;
      b.title = title;
      b.setAttribute("aria-label", title);
      b.disabled = disabled;
      b.onclick = onclick;
      actions.append(b);
    };
    const swap = (a, b) => { [terrains[a], terrains[b]] = [terrains[b], terrains[a]]; changed(); };
    button("↑", "Move lower (drawn under the terrains after it)", i === 0, () => swap(i - 1, i));
    button("↓", "Move higher (drawn over the terrains before it)", i === terrains.length - 1, () => swap(i, i + 1));
    button("✕", "Remove", false, () => {
      if (terrain.url) URL.revokeObjectURL(terrain.url);
      terrains.splice(i, 1);
      changed();
    });
    item.append(thumb, meta, actions);
    list.append(item);
  });
  updateEmpty();
}

function updateEmpty() {
  const images = terrains.filter((t) => t.pixels).length;
  $("empty").hidden = !!result && hasImage(view());
  $("emptyTitle").textContent = !ct ? "Loading…" : images === 0 ? "Add your textures" :
    terrains.length < 2 ? "Add one more terrain" : "Ready";
  $("emptyText").textContent = terrains.length < 2
    ? "Drop two or more textures of the same size anywhere on the page, lowest terrain first."
    : "Press Generate to make the tile sheet.";
}

function changed() {
  showTerrains();
  if ($("auto").checked) schedule();
}

async function addFiles(files) {
  if (!files.length) return;
  status("Reading…", "busy");
  try {
    for (const file of files) terrains.push(await decode(file));
    status("");
  } catch (e) {
    status(`Could not read that image: ${e}`, "error");
  }
  changed();
}

// ---- Generating ----

function schedule() {
  clearTimeout(pending);
  pending = setTimeout(generate, 250);
}

function generate() {
  if (!ct) return;
  const images = terrains.filter((t) => t.pixels);
  if (terrains.length < 2 || images.length === 0) {
    status("Add at least two terrains (textures of the same size).");
    return;
  }
  const { width, height } = images[0];
  const wrong = images.find((t) => t.width !== width || t.height !== height);
  if (wrong) {
    status(`All textures must be the same size: ${wrong.name} is ${wrong.width}×${wrong.height}, ` +
           `${images[0].name} is ${width}×${height}.`, "error");
    return;
  }
  status("Generating…", "busy");
  // Let the page show the message before the work starts
  requestAnimationFrame(() => setTimeout(() => run(width, height), 0));
}

function run(width, height) {
  const allocations = [];
  const alloc = (size) => { const p = ct._malloc(size); allocations.push(p); return p; };
  const text = (s) => { const p = ct.stringToNewUTF8(s); allocations.push(p); return p; };
  try {
    const list = alloc(terrains.length * 4);
    terrains.forEach((terrain, i) => {
      let p = 0;
      if (terrain.pixels) {
        p = alloc(terrain.pixels.length);
        ct.HEAPU8.set(terrain.pixels, p);
      }
      ct.HEAPU32[(list >> 2) + i] = p;
    });
    const started = performance.now();
    const next = ct._ct_web_generate(terrains.length, list, width, height, text(terrains.map((t) => t.name).join("\n")),
                                     text($("layout").value), Number($("variants").value) || 1,
                                     Math.max(0, Math.floor(Number($("seed").value) || 0)), text(settingsText()),
                                     $("isometric").checked ? 1 : 0);
    const message = ct.UTF8ToString(ct._ct_web_error());
    if (!next) {
      status(message, "error");
      return;
    }
    if (result) ct._ct_web_free(result);
    result = next;
    const sw = ct._ct_web_sheet_width(result), sh = ct._ct_web_sheet_height(result);
    const pw = ct._ct_web_preview_width(result), ph = ct._ct_web_preview_height(result);
    draw(views.sheet, sw, sh, ct._ct_web_sheet_pixels(result));
    draw(views.preview, pw, ph, ct._ct_web_preview_pixels(result));
    showZoom();
    updateEmpty();
    for (const id of ["saveImage", "saveMask"]) $(id).disabled = false;
    const ms = Math.round(performance.now() - started);
    $("info").textContent = `sheet ${sw}×${sh} · preview ${pw}×${ph} · ${ms} ms`;
    if (message) status(`Warning: ${message}`, "warning");
    else status("Done.");
  } catch (e) {
    status(String(e), "error");
  } finally {
    allocations.forEach((p) => ct._free(p));
  }
}

// ---- Saving ----

function saveCanvas(canvas, name) {
  canvas.toBlob((blob) => download(name, blob), "image/png");
}

function saveMask() {
  if (!result) return;
  const pointer = ct._ct_web_mask_pixels(result);
  if (!pointer) {
    status(ct.UTF8ToString(ct._ct_web_error()), "error");
    return;
  }
  const canvas = document.createElement("canvas");
  const width = ct._ct_web_sheet_width(result), height = ct._ct_web_sheet_height(result);
  canvas.width = width;
  canvas.height = height;
  const pixels = new Uint8ClampedArray(ct.HEAPU8.buffer, pointer, width * height * 4).slice();
  canvas.getContext("2d").putImageData(new ImageData(pixels, width, height), 0, 0);
  saveCanvas(canvas, fileName("_mask.png"));
  status(`Saved ${fileName("_mask.png")}.`);
}

function exportText(kind, imageName) {
  const kindText = ct.stringToNewUTF8(kind), nameText = ct.stringToNewUTF8(imageName);
  const pointer = ct._ct_web_export(result, kindText, nameText);
  ct._free(kindText);
  ct._free(nameText);
  return pointer ? ct.UTF8ToString(pointer) : null;
}

function saveExport([label, kinds, suffixes, image, prefix]) {
  if (!result) {
    status("Generate a tile set first.");
    return;
  }
  const imageName = fileName(image === "mask" ? "_mask.png" : ".png");
  kinds = [].concat(kinds);
  suffixes = [].concat(suffixes);
  const files = [];
  for (let i = 0; i < kinds.length; i++) {
    const text = exportText(kinds[i], imageName);
    if (text === null) {
      status(`${label}: ${ct.UTF8ToString(ct._ct_web_error())}`, "error");
      return;
    }
    if (kinds[i] === "unity") {
      // Several files: name \x1f text \x1e ...; Unity wants them beside the sheet in Assets
      for (const f of text.split("\x1e").filter((f) => f)) files.push(f.split("\x1f"));
    } else {
      files.push([prefix + fileName(suffixes[i]), text]);
    }
  }
  // Browsers drop downloads that come too close together
  files.forEach(([file, contents], i) =>
    setTimeout(() => download(file, new Blob([contents], { type: "text/plain" })), i * 200));
  const names = files.map((f) => f[0]).join(", ");
  const kind = kinds[0];
  status(`Saved ${names}. ` + (kind === "unity" ? `Put them in Assets beside ${imageName} (Save PNG on the sheet).`
    : image === "mask" || kind.includes("shader") || kind === "glsl"
      ? `It draws with ${fileName("_mask.png")} (Save mask on the sheet).`
      : `It refers to ${imageName} (Save PNG on the sheet).`));
}

// ---- Setup ----

function setupExports() {
  for (const [engine, entries] of EXPORTS) {
    const row = document.createElement("div");
    row.className = "engine";
    const title = document.createElement("strong");
    title.textContent = engine;
    const buttons = document.createElement("div");
    for (const entry of entries) {
      const button = document.createElement("button");
      button.type = "button";
      button.textContent = entry[0];
      button.title = entry[5];
      button.onclick = () => saveExport(entry);
      buttons.append(button);
    }
    row.append(title, buttons);
    $("exports").append(row);
  }
}

function setupDrop() {
  let depth = 0;
  const hasFiles = (e) => [...(e.dataTransfer?.types || [])].includes("Files");
  document.addEventListener("dragenter", (e) => {
    if (!hasFiles(e)) return;
    depth++;
    $("dropOverlay").hidden = false;
  });
  document.addEventListener("dragleave", (e) => {
    if (!hasFiles(e)) return;
    if (--depth <= 0) { depth = 0; $("dropOverlay").hidden = true; }
  });
  document.addEventListener("dragover", (e) => { if (hasFiles(e)) e.preventDefault(); });
  document.addEventListener("drop", (e) => {
    if (!hasFiles(e)) return;
    e.preventDefault();
    depth = 0;
    $("dropOverlay").hidden = true;
    const files = [...e.dataTransfer.files];
    const images = files.filter((f) => f.type.startsWith("image/"));
    if (images.length < files.length) status("Only images can be terrains; the other files were left out.", "warning");
    addFiles(images);
  });
}

function setup() {
  setupView();
  setupLook();
  setupExports();
  setupDrop();
  restore();
  const pick = () => $("addFiles").click();
  $("addButton").onclick = pick;
  $("emptyAdd").onclick = pick;
  $("addFiles").onchange = (e) => { addFiles([...e.target.files]); e.target.value = ""; };
  $("addClear").onclick = () => { terrains.push({ name: "clear", pixels: null }); changed(); };
  $("generate").onclick = generate;
  $("reseed").onclick = () => { $("seed").value = Math.floor(Math.random() * 1e9); settingChanged(); };
  for (const id of ["layout", "variants", "seed", "isometric", "settings"])
    $(id).addEventListener(id === "settings" ? "input" : "change", settingChanged);
  for (const id of ["name", "auto"]) $(id).addEventListener("change", save);
  $("moreSettings").addEventListener("toggle", save);
  $("saveImage").onclick = () => {
    if (active === "sheet") saveCanvas(views.sheet.canvas, fileName(".png"));
    else saveCanvas(views.preview.canvas, fileName("_preview.png"));
    status(`Saved ${active === "sheet" ? fileName(".png") : fileName("_preview.png")}.`);
  };
  $("saveMask").onclick = saveMask;
  status("Loading…", "busy");
  updateEmpty();
  // The build puts a hash of ct_web.wasm in the page, so a new build is not taken from the cache
  const wasmVersion = document.querySelector("meta[name=ct-wasm]")?.content;
  const locateFile = (path, prefix) => prefix + path + (path.endsWith(".wasm") && wasmVersion ? "?v=" + wasmVersion : "");
  createConnectedTextures({ locateFile }).then((module) => {
    ct = module;
    status("");
    updateEmpty();
  }, (e) => {
    status(`Could not load ct_web.wasm: ${e}`, "error");
    $("emptyTitle").textContent = "Could not load the tile generator";
    $("emptyText").textContent = location.protocol === "file:"
      ? "Browsers do not load it from a file. Serve the folder instead, for example with " +
        "python3 -m http.server -d build-web/web, and open http://localhost:8000."
      : "Check that ct_web.js and ct_web.wasm are beside this page.";
    $("emptyAdd").hidden = true;
  });
}

setup();
