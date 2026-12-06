// The Connected Textures page: reads the textures in the browser, has the WebAssembly build make
// the tiles in a worker (worker.js, web.cpp), shows a map you can paint and the tile sheet in a
// zoomable view, and offers the sheet, map, mask, engine files and packages as downloads.
"use strict";

const $ = (id) => document.getElementById(id);

// Engine files by engine: {label, kind for ct_web_export (or several), suffix (or several), image
// the file refers to ("sheet" or "mask"), prefix, title, package: a zip from ct_web_package}
const EXPORTS = [
  ["Godot", [
    { label: "Tile set", kind: "godot", suffix: ".tres", title: "Godot 4 TileSet with a terrain set" },
    { label: "Level", kind: "tscn", suffix: "_level.tscn", title: "Godot 4 scene with a TileMapLayer of the map you painted (uses the tile set)" },
    { label: "Script", kind: "gdscript", suffix: ".gd", title: "Godot 4 script for a TileMapLayer that draws corner tiles as a dual grid" },
    { label: "Shader", kind: "godot-shader", suffix: ".gdshader", title: "Godot 4 shader that mixes the textures in the game by the mask sheet" },
    { label: "Mask tile set", kind: "godot", suffix: "_mask.tres", image: "mask", title: "TileSet for the mask sheet, for the shader" },
    { label: "Project (.zip)", package: "godot", suffix: "_godot.zip", title: "A Godot 4 project with the sheet, tile set and level: open it in Godot and press Play" },
  ]],
  ["GameMaker", [
    { label: "Package (.yymps)", package: "gamemaker", suffix: ".yymps", title: "GameMaker 2.3+ local package with the sprite, tile set, scripts and level: Tools → Import Local Package" },
    { label: "Auto tiles", kind: "gamemaker", suffix: ".txt", title: "GameMaker 2 auto tile setup (GameMaker layouts)" },
    { label: "Script 2.3+", kind: "gml", suffix: ".gml", title: "GameMaker Studio 2.3+ functions that fill a tile map from a ds_grid" },
    { label: "Level 2.3+", kind: "gml-level", suffix: "_level.gml", title: "GameMaker 2.3+ function returning the painted map as a ds_grid" },
    { label: "Script GM1", kind: "gml1", suffix: "_gm1.gml", title: "GameMaker 1 script that places tiles from a ds_grid" },
    { label: "Level GM1", kind: "gml1-level", suffix: "_level_gm1.gml", title: "GameMaker 1 script returning the painted map as a ds_grid" },
    { label: "Shader", kind: ["gm-shader-vsh", "gm-shader-fsh", "gm-shader-setup"], suffix: [".vsh", ".fsh", "_setup.gml"],
      prefix: "shd_", title: "GameMaker shader (.vsh, .fsh and setup script) that mixes the textures by the mask sheet" },
  ]],
  ["Unity", [{ label: "Rule tiles", kind: "unity", suffix: "", title: "Sprite slicing (.png.meta) and a RuleTile per terrain" }]],
  ["LDtk", [{ label: "Project", kind: "ldtk", suffix: ".ldtk", title: "LDtk project with an IntGrid layer whose auto rules paint the tiles, and the map you painted" }]],
  ["Tiled", [
    { label: "Tile set", kind: "tiled", suffix: ".tsx", title: "Tiled tile set with terrains for automatic painting" },
    { label: "Map", kind: "tmx", suffix: ".tmx", title: "Tiled map of the map you painted (uses the tile set)" },
  ]],
  ["Other", [
    { label: "JSON", kind: "json", suffix: ".json", title: "Description of every tile in the sheet, for your own code" },
    { label: "GLSL shader", kind: "glsl", suffix: ".frag", title: "GLSL 3.30 fragment shader for your own engine" },
    { label: "Level text", kind: "level", suffix: "_level.txt", title: "The painted map as rows of terrain numbers, for --level and your own code" },
  ]],
];

// Folders of "Download everything"
const FOLDERS = { Godot: "godot", GameMaker: "gamemaker", Unity: "unity", LDtk: "ldtk", Tiled: "tiled", Other: "other" };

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
  { key: "tileable", label: "Make tileable", type: "range", min: 0, max: 0.5, step: 0.01, value: 0,
    title: "For textures that do not tile: how wide a band at their edges is cross-faded so they do" },
  { key: "normal-map", label: "Normal map", type: "range", min: 0, max: 4, step: 0.1, value: 0,
    title: "Strength of a normal map sheet for 2D lighting (Godot lights the tile set with it); 0 = none" },
];

// Style presets: LOOK values; the others go back to their defaults
const STYLES = [
  ["natural", "Natural (the defaults)", {}],
  ["waves", "Soft waves", { curve: "wave", roughness: 0.06, blend: 0.16 }],
  ["pixel", "Pixel art", { dither: "ordered", blend: 0.12, roughness: 0.12 }],
  ["outlined", "Outlined", { "edge-width": 0.03, "edge-color": "#2b1d12", blend: 0.03 }],
  ["cliffs", "Cliffs", { cliff: 0.25, blend: 0.02, roughness: 0.07 }],
  ["coast", "Fractal coast", { curve: "fractal", roughness: 0.16, blend: 0.06 }],
  ["hard", "Hard edges", { blend: 0, roughness: 0.12 }],
];

const CONTROLS = ["layout", "variants", "seed", "isometric", "settings", "name"];
const STORAGE = "connected-textures-page";
const ZOOMS = [1 / 16, 1 / 8, 1 / 4, 1 / 3, 1 / 2, 2 / 3, 1, 1.5, 2, 3, 4, 5, 6, 8, 10, 12, 16, 24, 32, 48, 64];
const MAX_MAP = 64;

let terrains = [];      // {name, width, height, pixels: Uint8ClampedArray | null, url, sample}
let tileSeeds = {};     // tile id -> seed, for single corner tiles
let map = null;         // the painted map: {width, height, cells: Uint8Array}, points or cells
let mapEdited = false;  // false: the map follows the layout's sample map
let sampleMap = "";     // the layout's sample map, as text
let sheet = null;       // the current set: the JSON description, parsed
let geometry = null;    // how the map image lies over the map: {columns, rows, w, h, corner, iso}
let loaded = false;
let pending = 0;

function status(text, kind = "") {
  $("status").textContent = text;
  $("status").className = kind;
}

function fileName(suffix) {
  return ($("name").value.trim() || "terrain").replace(/[^A-Za-z0-9_.-]/g, "_") + suffix;
}

function download(name, blob) {
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1000);
}

// ---- The worker ----

const worker = { instance: null, next: 1, waiting: new Map() };

function call(op, args, transfer = []) {
  return new Promise((resolve, reject) => {
    if (!worker.instance) { reject(new Error("The tile generator is not loaded.")); return; }
    const id = worker.next++;
    worker.waiting.set(id, { resolve, reject });
    worker.instance.postMessage({ id, op, args }, transfer);
  });
}

function loadFailed(message) {
  loaded = false;
  status(`Could not load the tile generator: ${message}`, "error");
  $("emptyTitle").textContent = "Could not load the tile generator";
  $("emptyText").textContent = location.protocol === "file:"
    ? "Browsers do not run it from a file. Serve the folder instead, for example with " +
      "python3 -m http.server -d build-web/web, and open http://localhost:8000."
    : "Check that worker.js, ct_web.js and ct_web.wasm are beside this page.";
  $("emptyAdd").hidden = $("emptySample").hidden = true;
}

function startWorker() {
  // The build puts hashes of the files in the page, so a new build is not taken from the cache
  const meta = (name) => document.querySelector(`meta[name=${name}]`)?.content || "";
  const query = new URLSearchParams();
  for (const [key, name] of [["v", "ct-worker"], ["js", "ct-js"], ["wasm", "ct-wasm"]]) if (meta(name)) query.set(key, meta(name));
  try {
    worker.instance = new Worker("worker.js" + (query.toString() ? "?" + query : ""));
  } catch (e) {
    loadFailed(e.message || e);
    return;
  }
  worker.instance.onmessage = ({ data }) => {
    if ("loaded" in data) {
      if (!data.loaded) { loadFailed(data.error); return; }
      loaded = true;
      status("");
      updateEmpty();
      if (terrains.length >= 2) generate();
      return;
    }
    const waiting = worker.waiting.get(data.id);
    worker.waiting.delete(data.id);
    if (!waiting) return;
    if (data.error !== undefined) waiting.reject(new Error(data.error)); else waiting.resolve(data.out);
  };
  worker.instance.onerror = (e) => { e.preventDefault(); if (!loaded) loadFailed(e.message || "worker.js did not start"); };
}

// ---- The view: zoom and pan, separately for the map and the sheet ----

const views = {
  map: { canvas: null, zoom: 1, x: 0, y: 0, fitted: true },
  sheet: { canvas: null, zoom: 1, x: 0, y: 0, fitted: true },
};
let active = "map";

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
  const style = { left: v.x + "px", top: v.y + "px", width: w + "px", height: h + "px" };
  Object.assign(v.canvas.style, style);
  if (v === views.sheet) Object.assign($("marks").style, style);
  if (v === view()) showZoom();
  hideCursor();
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
  $("tabMap").setAttribute("aria-selected", name === "map");
  $("tabSheet").setAttribute("aria-selected", name === "sheet");
  $("saveMask").hidden = name !== "sheet";
  $("saveNormal").hidden = name !== "sheet" || !normalsWanted();
  $("marks").hidden = name !== "sheet";
  $("tools").hidden = name !== "map" || !sheet;
  showReset();
  $("viewport").classList.toggle("painting", name === "map" && paint.tool === "paint");
  if (name !== "map") stopPlaying();
  hideTip();
  hideCursor();
  $("help").textContent = $("help").title = name === "map"
    ? "Drag to paint · right-drag paints the lowest terrain · wheel zooms"
    : sheet && sheet.kind === "corner"
      ? "Click a tile for a new version of it · Shift+click keeps it when the seed changes · Alt+click resets it"
      : "Point at a tile to see what it is";
  if (view().fitted) fit(view()); else place(view());
  showZoom();
  save();
}

// Shows new pixels; the zoom stays unless the view was fitted, which it then stays
function draw(v, { width, height, pixels }) {
  const resized = v.canvas.width !== width || v.canvas.height !== height;
  v.canvas.width = width;
  v.canvas.height = height;
  v.canvas.getContext("2d").putImageData(new ImageData(new Uint8ClampedArray(pixels), width, height), 0, 0);
  if (resized) { if (v.fitted) fit(v); else place(v); }
}

// The image pixel under a pointer event, in the active view
function imagePoint(e) {
  const box = $("viewport").getBoundingClientRect(), v = view();
  return [(e.clientX - box.left - v.x) / v.zoom, (e.clientY - box.top - v.y) / v.zoom];
}

// ---- The map ----

function mapText() {
  const top = Math.max(0, terrains.length - 1);
  let text = "";
  for (let y = 0; y < map.height; y++) {
    for (let x = 0; x < map.width; x++) text += Math.min(map.cells[y * map.width + x], top);
    text += "\n";
  }
  return text;
}

function parseMap(text) {
  const rows = text.split("\n").filter((row) => row && !row.startsWith("#"));
  const width = Math.min(MAX_MAP, Math.max(...rows.map((row) => row.length))), height = Math.min(MAX_MAP, rows.length);
  if (rows.length < 2 || width < 2) return null;
  const cells = new Uint8Array(width * height);
  for (let y = 0; y < height; y++)
    for (let x = 0; x < width; x++) {
      const c = rows[y][x] || ".";
      cells[y * width + x] = c === "." || c === " " ? 0 : c >= "0" && c <= "9" ? Number(c) : 1;
    }
  return { width, height, cells };
}

function resizeMap(width, height) {
  width = Math.max(2, Math.min(MAX_MAP, width | 0));
  height = Math.max(2, Math.min(MAX_MAP, height | 0));
  if (width === map.width && height === map.height) return;
  const cells = new Uint8Array(width * height);
  for (let y = 0; y < Math.min(height, map.height); y++)
    for (let x = 0; x < Math.min(width, map.width); x++) cells[y * width + x] = map.cells[y * map.width + x];
  map = { width, height, cells };
  mapEdited = true;
}

function randomMap() {
  const { width, height } = map, n = Math.max(2, terrains.length);
  // Smooth bumps, then levels by height: lower terrains in the dips
  const bumps = Array.from({ length: Math.ceil(width * height / 12) + 3 }, () =>
    [Math.random() * width, Math.random() * height, (Math.random() - 0.35) * 2, 1.5 + Math.random() * 3]);
  const cells = new Uint8Array(width * height);
  for (let y = 0; y < height; y++)
    for (let x = 0; x < width; x++) {
      let h = 0;
      for (const [bx, by, a, r] of bumps) h += a * Math.exp(-((x - bx) ** 2 + (y - by) ** 2) / (r * r));
      cells[y * width + x] = Math.max(0, Math.min(n - 1, Math.floor((h + 0.4) * (n - 1) + 0.5)));
    }
  map = { width, height, cells };
  mapEdited = true;
}

function showMapSize() {
  $("mapWidth").value = map.width;
  $("mapHeight").value = map.height;
}

// Where the map's points (corner sets) or cells (the others) lie in the map image
function sitePixel(a, b) {
  const g = geometry, off = g.corner ? 0 : 0.5;
  if (!g.iso) return [(a + off) * g.w, (b + off) * g.h];
  return [(a - b + g.rows - 1) * g.w / 2 + g.w / 2, (a + b) * g.h / 2 + off * g.h];
}

function siteAt(x, y) {
  const g = geometry, off = g.corner ? 0 : 0.5;
  let a, b;
  if (!g.iso) {
    a = x / g.w - off;
    b = y / g.h - off;
  } else {
    const u = (x - g.w / 2) / (g.w / 2) - (g.rows - 1), v = (y - off * g.h) / (g.h / 2);
    a = (u + v) / 2;
    b = (v - u) / 2;
  }
  return [Math.round(a), Math.round(b)];
}

const paint = { tool: "paint", brush: 1, size: 1, stroke: null, space: false };

// The sites a brush covers around (a, b)
function footprint(a, b) {
  const a0 = a - Math.floor((paint.size - 1) / 2), b0 = b - Math.floor((paint.size - 1) / 2);
  return [a0, b0, a0 + paint.size - 1, b0 + paint.size - 1];
}

function paintAt(a, b, terrain) {
  const [a0, b0, a1, b1] = footprint(a, b);
  let changed = false;
  for (let y = Math.max(0, b0); y <= Math.min(map.height - 1, b1); y++)
    for (let x = Math.max(0, a0); x <= Math.min(map.width - 1, a1); x++)
      if (map.cells[y * map.width + x] !== terrain) { map.cells[y * map.width + x] = terrain; changed = true; }
  return changed;
}

function showCursor(e) {
  if (!geometry || active !== "map" || paint.tool !== "paint" || paint.space) { hideCursor(); return; }
  const [x, y] = imagePoint(e);
  const [a, b] = siteAt(x, y);
  if (a < -1 || b < -1 || a > map.width || b > map.height) { hideCursor(); return; }
  const [a0, b0, a1, b1] = footprint(a, b);
  const v = views.map, g = geometry;
  const [cx, cy] = sitePixel((a0 + a1) / 2, (b0 + b1) / 2);
  const cursor = $("cursor");
  if (!g.iso) {
    const w = paint.size * g.w * v.zoom, h = paint.size * g.h * v.zoom;
    Object.assign(cursor.style, { left: v.x + cx * v.zoom - w / 2 + "px", top: v.y + cy * v.zoom - h / 2 + "px",
                                  width: w + "px", height: h + "px", transform: "" });
  } else {
    // A diamond: a square turned and squashed
    const side = paint.size * g.w * v.zoom / Math.SQRT2;
    Object.assign(cursor.style, { left: v.x + cx * v.zoom - side / 2 + "px", top: v.y + cy * v.zoom - side / 2 + "px",
                                  width: side + "px", height: side + "px",
                                  transform: `scale(1, ${g.h / g.w}) rotate(45deg)` });
  }
  cursor.hidden = false;
}

function hideCursor() {
  $("cursor").hidden = true;
}

function setTool(tool) {
  paint.tool = tool;
  $("toolPaint").setAttribute("aria-pressed", tool === "paint");
  $("toolMove").setAttribute("aria-pressed", tool === "move");
  $("viewport").classList.toggle("painting", tool === "paint" && active === "map");
  hideCursor();
}

function setBrush(terrain) {
  if (terrain >= terrains.length) return;
  paint.brush = terrain;
  for (const button of $("brushes").children) button.setAttribute("aria-pressed", Number(button.dataset.terrain) === terrain);
}

function showBrushes() {
  const list = $("brushes");
  list.textContent = "";
  paint.brush = Math.min(paint.brush, Math.max(0, terrains.length - 1));
  terrains.forEach((terrain, i) => {
    const button = document.createElement("button");
    button.type = "button";
    button.dataset.terrain = i;
    button.title = `${terrain.name || "terrain " + (i + 1)} (${i + 1})`;
    button.setAttribute("aria-label", button.title);
    const swatch = document.createElement(terrain.pixels ? "img" : "div");
    if (terrain.pixels) { swatch.src = terrain.url; swatch.alt = ""; } else swatch.className = "clear";
    const number = document.createElement("span");
    number.textContent = i + 1;
    button.append(swatch, number);
    button.onclick = () => setBrush(i);
    list.append(button);
  });
  setBrush(paint.brush);
}

// Renders the map; while one render runs, the latest request waits for it
const rendering = { busy: false, again: false, frame: 0, frames: [], version: 0 };

async function renderMap() {
  if (!sheet || !map || terrains.length < 2) return;
  if (rendering.busy) { rendering.again = true; return; }
  rendering.busy = true;
  rendering.frames = [];
  rendering.version++;
  try {
    const grid = mapText();
    const image = await call("render", { grid, frame: playing.on ? rendering.frame : 0 });
    const corner = sheet.kind === "corner", iso = sheet.projection === "isometric";
    const columns = map.width - (corner ? 1 : 0), rows = map.height - (corner ? 1 : 0);
    geometry = { columns, rows, corner, iso,
                 w: iso ? 2 * image.width / (columns + rows) : image.width / columns,
                 h: iso ? 2 * image.height / (columns + rows) : image.height / rows };
    draw(views.map, image);
    updateEmpty();
  } catch (e) {
    status(`The map: ${e.message}`, "error");
  } finally {
    rendering.busy = false;
    if (rendering.again) { rendering.again = false; renderMap(); }
  }
}

// Playing animated sets: every frame rendered once, then shown in turn
const playing = { on: false, timer: 0 };

async function playStep() {
  if (!playing.on || !sheet) return;
  const frames = sheet.frames, version = rendering.version;
  const index = rendering.frame = (rendering.frame + 1) % frames;
  try {
    if (!rendering.frames[index]) {
      const image = await call("render", { grid: mapText(), frame: index });
      if (version !== rendering.version) { schedulePlay(); return; }
      rendering.frames[index] = image;
    }
    const image = rendering.frames[index];
    draw(views.map, { width: image.width, height: image.height, pixels: image.pixels.slice(0) });
  } catch (e) {
    status(e.message, "error");
    stopPlaying();
    return;
  }
  schedulePlay();
}

function schedulePlay() {
  if (playing.on) playing.timer = setTimeout(playStep, 1000 / Math.max(1, sheet.frameRate || 8));
}

function startPlaying() {
  if (!sheet || sheet.frames < 2) return;
  playing.on = true;
  $("play").textContent = "⏸ Pause";
  schedulePlay();
}

function stopPlaying() {
  if (!playing.on) return;
  playing.on = false;
  clearTimeout(playing.timer);
  $("play").textContent = "▶ Play";
}

// ---- The sheet: what a tile is, and new versions of single tiles ----

function tileAt(x, y) {
  if (!sheet) return null;
  return sheet.tiles.find((t) => x >= t.x && y >= t.y && x < t.x + sheet.tileWidth && y < t.y + sheet.tileHeight) || null;
}

function escapeHtml(text) {
  return String(text).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
}

function terrainName(t) {
  return escapeHtml(sheet.terrains[t] || `terrain ${t + 1}`);
}

const SIDES = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"];

function describeTile(tile) {
  const lines = [`<b>Tile ${tile.index}</b> · id ${tile.id}` + (sheet.variants > 1 ? ` · variant ${tile.variant + 1}` : "") +
                 (sheet.frames > 1 ? ` · frame ${tile.frame + 1}` : "")];
  if (tile.corners) {
    const c = tile.corners.map(terrainName);
    lines.push(`Corners: ${c[0]} ↖ · ${c[1]} ↗ · ${c[2]} ↙ · ${c[3]} ↘`);
    if (tile.edges.some((e) => e > 0)) lines.push(`Crossings: ${tile.edges.join(", ")}`);
    const seeded = tile.id in tileSeeds;
    lines.push(`<div class="keys">${seeded ? "Has its own seed. " : ""}Click: new version · Shift+click: keep · Alt+click: reset</div>`);
  } else if (tile.plain) {
    lines.push(`Plain ${terrainName(0)}`);
  } else {
    const sides = SIDES.filter((_, i) => tile.neighbours & (1 << i));
    lines.push(`${terrainName(tile.terrain)}` + (sides.length ? `, joined to the ${sides.join(", ")}` : ", on its own"));
  }
  return lines.join("<br>");
}

function hideTip() {
  $("tip").hidden = true;
  $("marks").querySelector(".hover")?.remove();
}

function showTip(e) {
  if (active !== "sheet" || !sheet) { hideTip(); return; }
  const [x, y] = imagePoint(e);
  const tile = tileAt(x, y);
  if (!tile) { hideTip(); return; }
  const tip = $("tip"), box = $("viewport").getBoundingClientRect();
  tip.innerHTML = describeTile(tile);
  tip.hidden = false;
  const left = e.clientX - box.left + 16, top = e.clientY - box.top + 16;
  tip.style.left = Math.min(left, box.width - tip.offsetWidth - 8) + "px";
  tip.style.top = (top + tip.offsetHeight > box.height - 8 ? e.clientY - box.top - tip.offsetHeight - 12 : top) + "px";
  let hover = $("marks").querySelector(".hover");
  if (!hover) { hover = document.createElement("div"); hover.className = "hover"; $("marks").append(hover); }
  markRect(hover, tile);
}

function markRect(element, tile) {
  Object.assign(element.style, {
    left: (tile.x / sheet.imageWidth) * 100 + "%", top: (tile.y / sheet.imageHeight) * 100 + "%",
    width: (sheet.tileWidth / sheet.imageWidth) * 100 + "%", height: (sheet.tileHeight / sheet.imageHeight) * 100 + "%",
  });
}

function showMarks() {
  for (const mark of [...$("marks").querySelectorAll(".seeded")]) mark.remove();
  if (!sheet) return;
  for (const tile of sheet.tiles) {
    if (!(tile.id in tileSeeds)) continue;
    const mark = document.createElement("div");
    mark.className = "seeded";
    markRect(mark, tile);
    $("marks").append(mark);
  }
  showReset();
}

function showReset() {
  $("resetTiles").hidden = active !== "sheet" || Object.keys(tileSeeds).length === 0;
}

function clickTile(e) {
  const [x, y] = imagePoint(e);
  const tile = tileAt(x, y);
  if (!tile) return;
  if (!tile.corners) {
    status("New versions of single tiles are for corner layouts (dual, legacy, GameMaker 16): blob and path tiles share their parts.", "warning");
    return;
  }
  if (e.altKey) delete tileSeeds[tile.id];
  else if (e.shiftKey) tileSeeds[tile.id] = tileSeeds[tile.id] ?? seedValue();
  else tileSeeds[tile.id] = Math.floor(Math.random() * 2 ** 32);
  changed();
}

// Whether the set has a normal map sheet (the normal-map setting, from the slider or More settings)
function normalsWanted() {
  const line = settingsText().split("\n").reverse().find((l) => /^\s*normal-map\s*=/.test(l));
  return !!line && Number(line.split("=")[1]) > 0;
}

function seedValue() {
  return Math.max(0, Math.floor(Number($("seed").value) || 0));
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

function showLook() {
  for (const c of LOOK) $("look-" + c.key).show?.();
  $("look-edge-color").parentElement.hidden = Number($("look-edge-width").value) === 0;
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
    row.append(label, input);
    if (c.type === "range") {
      const out = document.createElement("output");
      input.show = () => { out.textContent = Number(input.value).toFixed(c.step < 0.01 ? 3 : 2); };
      input.show();
      row.append(out);
    } else {
      input.style.gridColumn = "span 2";
    }
    $("look").append(row);
    // Sliders make a new set as they move, and an undo step when let go
    if (c.type === "range" || c.type === "color") {
      input.addEventListener("input", () => { showLook(); edited(false); });
      input.addEventListener("change", () => changed());
    } else {
      input.addEventListener("change", () => changed());
    }
  }
  showLook();
  $("resetLook").onclick = () => applyStyle({});
  for (const [key, label] of STYLES) $("style").add(new Option(label, key));
  $("style").onchange = () => {
    const style = STYLES.find((s) => s[0] === $("style").value);
    $("style").value = "";
    if (style) applyStyle(style[2]);
  };
}

function applyStyle(values) {
  for (const c of LOOK) $("look-" + c.key).value = values[c.key] ?? c.value;
  showLook();
  changed();
}

// ---- State: saving between visits, undo and redo, and links ----

function snapshot() {
  const controls = {};
  for (const id of CONTROLS) controls[id] = $(id).type === "checkbox" ? $(id).checked : $(id).value;
  const look = Object.fromEntries(LOOK.map((c) => [c.key, $("look-" + c.key).value]));
  return { controls, look, tileSeeds: { ...tileSeeds }, map: map ? mapText() : "", mapEdited,
           terrains: terrains.map((t) => ({ terrain: t, name: t.name })) };
}

function applySnapshot(state) {
  for (const id of CONTROLS) {
    if (!(id in state.controls)) continue;
    if ($(id).type === "checkbox") $(id).checked = !!state.controls[id]; else $(id).value = state.controls[id];
  }
  for (const c of LOOK) if (state.look && c.key in state.look) $("look-" + c.key).value = state.look[c.key];
  showLook();
  tileSeeds = { ...(state.tileSeeds || {}) };
  if (state.terrains) terrains = state.terrains.map(({ terrain, name }) => { terrain.name = name; return terrain; });
  mapEdited = !!state.mapEdited;
  if (state.map) { map = parseMap(state.map) || map; }
  if (map) showMapSize();
  showTerrains();
}

// Snapshots compared by their text, with terrains by identity
function same(a, b) {
  if (!a || !b || a.terrains.length !== b.terrains.length) return false;
  if (a.terrains.some((t, i) => t.terrain !== b.terrains[i].terrain || t.name !== b.terrains[i].name)) return false;
  const text = (s) => JSON.stringify({ ...s, terrains: null });
  return text(a) === text(b);
}

const steps = { past: [], future: [], current: null };

function commit() {
  const now = snapshot();
  if (same(now, steps.current)) return;
  if (steps.current) steps.past.push(steps.current);
  if (steps.past.length > 100) steps.past.shift();
  steps.future = [];
  steps.current = now;
  showHistory();
}

function showHistory() {
  $("undo").disabled = steps.past.length === 0;
  $("redo").disabled = steps.future.length === 0;
}

function undo(forward) {
  const from = forward ? steps.future : steps.past, to = forward ? steps.past : steps.future;
  if (!from.length) return;
  to.push(steps.current);
  steps.current = from.pop();
  applySnapshot(steps.current);
  showHistory();
  save();
  generate();
}

function save() {
  try {
    const state = snapshot();
    // Pictures are too big to keep; samples come back by their names
    const samples = terrains.every((t) => t.sample || !t.pixels);
    delete state.terrains;
    if (samples) state.samples = terrains.map((t) => ({ sample: t.sample || null, name: t.name }));
    state.auto = $("auto").checked;
    state.moreOpen = $("moreSettings").open;
    state.tab = active;
    localStorage.setItem(STORAGE, JSON.stringify(state));
  } catch { /* storage can be off; nothing to remember then */ }
}

function sampleTerrains(list) {
  return list.map(({ sample, name }) => {
    const terrain = sample && Samples.has(sample) ? Samples.terrain(sample) : { name: "clear", pixels: null };
    if (name) terrain.name = name;
    return terrain;
  });
}

function restore() {
  let state;
  try { state = JSON.parse(localStorage.getItem(STORAGE) || "null"); } catch { state = null; }
  if (!state || !state.controls) return null;
  if (state.samples) state.terrains = sampleTerrains(state.samples).map((t) => ({ terrain: t, name: t.name }));
  applySnapshot(state);
  $("auto").checked = state.auto !== false;
  $("moreSettings").open = !!state.moreOpen || $("settings").value.trim() !== "";
  return state;
}

const base64url = {
  encode: (text) => btoa(String.fromCharCode(...new TextEncoder().encode(text))).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, ""),
  decode: (text) => new TextDecoder().decode(Uint8Array.from(atob(text.replace(/-/g, "+").replace(/_/g, "/")), (c) => c.charCodeAt(0))),
};

function shareLink() {
  const state = snapshot();
  const samples = terrains.length > 0 && terrains.every((t) => t.sample || !t.pixels);
  const link = { v: 1, controls: state.controls, look: {}, tileSeeds: state.tileSeeds };
  for (const c of LOOK) if (state.look[c.key] !== String(c.value)) link.look[c.key] = state.look[c.key];
  if (mapEdited) link.map = state.map;
  if (samples) link.samples = terrains.map((t) => ({ sample: t.sample || null, name: t.name }));
  const url = location.href.replace(/#.*$/, "") + "#v1=" + base64url.encode(JSON.stringify(link));
  const done = () => status(samples ? "Copied a link to this page as it is." :
    "Copied a link to these settings and the map. Your textures stay on your computer: whoever opens it adds their own.");
  const show = () => status(`Copy this link: ${url}`);
  if (navigator.clipboard?.writeText) navigator.clipboard.writeText(url).then(done, show); else show();
  return url;
}

function openLink() {
  const match = location.hash.match(/^#v1=([A-Za-z0-9_-]+)$/);
  if (!match) return false;
  try {
    const link = JSON.parse(base64url.decode(match[1]));
    const state = { controls: link.controls || {}, look: { ...Object.fromEntries(LOOK.map((c) => [c.key, String(c.value)])), ...link.look },
                    tileSeeds: Object.fromEntries(Object.entries(link.tileSeeds || {})
                      .filter(([id, seed]) => /^\d+$/.test(id) && Number.isSafeInteger(seed) && seed >= 0)), map: link.map || "", mapEdited: !!link.map };
    if (link.samples) state.terrains = sampleTerrains(link.samples).map((t) => ({ terrain: t, name: t.name }));
    applySnapshot(state);
    status(link.samples ? "Opened the link." : "Opened the link's settings: add your textures.");
  } catch (e) {
    status(`That link is damaged: ${e.message}`, "error");
  }
  window.history.replaceState(null, "", location.pathname + location.search);
  return true;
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
  return { name: file.name.replace(/\.[^.]*$/, "").replace(/[\s]+/g, "_"), width: bitmap.width, height: bitmap.height,
           pixels: data, url: URL.createObjectURL(file) };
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
    name.onchange = () => changed();
    const size = document.createElement("small");
    size.textContent = (terrain.pixels ? `${terrain.width}×${terrain.height}` : "transparent") + (terrain.sample ? " · sample" : "");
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
    button("✕", "Remove", false, () => { terrains.splice(i, 1); changed(); });
    item.append(thumb, meta, actions);
    list.append(item);
  });
  showBrushes();
  updateEmpty();
}

function updateEmpty() {
  const images = terrains.filter((t) => t.pixels).length;
  $("empty").hidden = loaded && !!sheet && terrains.length >= 2 && hasImage(view());
  $("emptyTitle").textContent = !loaded ? "Loading…" : images === 0 ? "Add your textures" :
    terrains.length < 2 ? "Add one more terrain" : "Ready";
  $("emptyText").textContent = terrains.length < 2
    ? "Drop two or more textures of the same size anywhere on the page, lowest terrain first, or try a sample."
    : "Press Generate to make the tile sheet.";
  $("tools").hidden = active !== "map" || !sheet || terrains.length < 2;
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

function useSample(key) {
  const set = Samples.SETS.find((s) => s.key === key);
  if (!set) return;
  terrains = set.textures.map((t) => Samples.terrain(t));
  $("layout").value = set.layout;
  tileSeeds = {};
  mapEdited = false;
  changed();
}

// ---- Generating ----

// A change: an undo step, saved, and a new set if updating as things change
function changed() {
  showTerrains();
  commit();
  edited(true);
}

function edited(saving) {
  if (saving) save();
  if ($("auto").checked) schedule();
}

function schedule() {
  clearTimeout(pending);
  pending = setTimeout(generate, 200);
}

const generation = { busy: false, again: false };

async function generate() {
  clearTimeout(pending);
  pending = 0;
  if (!loaded) return;
  const images = terrains.filter((t) => t.pixels);
  if (terrains.length < 2 || images.length === 0) {
    status(terrains.length ? "Add at least two terrains (textures of the same size)." : "");
    sheet = null;
    for (const v of Object.values(views)) { v.canvas.width = v.canvas.height = 0; }
    updateEmpty();
    showZoom();
    return;
  }
  const { width, height } = images[0];
  const wrong = images.find((t) => t.width !== width || t.height !== height);
  if (wrong) {
    status(`All textures must be the same size: ${wrong.name} is ${wrong.width}×${wrong.height}, ` +
           `${images[0].name} is ${width}×${height}.`, "error");
    return;
  }
  if (generation.busy) { generation.again = true; return; }
  generation.busy = true;
  status("Generating…", "busy");
  try {
    const out = await call("generate", {
      terrains: terrains.map((t) => ({ pixels: t.pixels ? t.pixels.slice().buffer : null })),
      width, height,
      names: terrains.map((t, i) => (t.name || "").trim() || `terrain${i + 1}`).join("\n"),
      layout: $("layout").value,
      variants: Number($("variants").value) || 1,
      seed: seedValue(),
      settings: settingsText(),
      isometric: $("isometric").checked,
      tileSeeds: Object.entries(tileSeeds).map(([id, seed]) => `${id}=${seed}`).join(","),
    });
    sheet = JSON.parse(out.json);
    draw(views.sheet, out.sheet);
    sampleMap = out.grid;
    if (!map || !mapEdited) {
      map = parseMap(out.grid);
      showMapSize();
    }
    stopPlaying();
    $("play").hidden = sheet.frames < 2;
    await renderMap();
    showMarks();
    showTab(active);
    for (const id of ["saveImage", "saveMask"]) $(id).disabled = false;
    $("info").textContent = `${sheet.tiles.length} tiles · sheet ${sheet.imageWidth}×${sheet.imageHeight} · ` +
      `map ${views.map.canvas.width}×${views.map.canvas.height} · ${Math.round(out.ms)} ms`;
    if (out.warning) status(`Warning: ${out.warning}`, "warning");
    else status("Done.");
  } catch (e) {
    status(e.message, "error");
  } finally {
    generation.busy = false;
    updateEmpty();
    if (generation.again) { generation.again = false; generate(); }
  }
}

// ---- Saving ----

function canvasBlob(canvas) {
  return new Promise((resolve) => canvas.toBlob(resolve, "image/png"));
}

async function maskBlob(op = "mask") {
  const image = await call(op);
  const canvas = document.createElement("canvas");
  canvas.width = image.width;
  canvas.height = image.height;
  canvas.getContext("2d").putImageData(new ImageData(new Uint8ClampedArray(image.pixels), image.width, image.height), 0, 0);
  return canvasBlob(canvas);
}

// The files of one entry: [[name, text or bytes]]
async function entryFiles(entry) {
  const imageName = fileName(entry.image === "mask" ? "_mask.png" : ".png");
  if (entry.package) {
    const bytes = await call("package", { kind: entry.package, image: imageName, level: mapText() });
    return [[fileName(entry.suffix), new Uint8Array(bytes)]];
  }
  const kinds = [].concat(entry.kind), suffixes = [].concat(entry.suffix);
  const files = [];
  for (let i = 0; i < kinds.length; i++) {
    const text = await call("export", { kind: kinds[i], image: imageName, level: mapText() });
    if (kinds[i] === "unity") {
      // Several files: name \x1f text \x1e ...; Unity wants them beside the sheet in Assets
      for (const f of text.split("\x1e").filter((f) => f)) files.push(f.split("\x1f"));
    } else {
      files.push([(entry.prefix || "") + fileName(suffixes[i]), text]);
    }
  }
  return files;
}

async function saveExport(entry) {
  if (!sheet) { status("Generate a tile set first."); return; }
  let files;
  try {
    files = await entryFiles(entry);
  } catch (e) {
    status(`${entry.label}: ${e.message}`, "error");
    return;
  }
  // Browsers drop downloads that come too close together
  files.forEach(([file, contents], i) =>
    setTimeout(() => download(file, new Blob([contents], { type: typeof contents === "string" ? "text/plain" : "application/zip" })), i * 200));
  const imageName = fileName(".png"), names = files.map((f) => f[0]).join(", ");
  const kind = [].concat(entry.kind || "")[0];
  status(`Saved ${names}. ` + (entry.package ? "The sheet is inside." :
    kind === "unity" ? `Put them in Assets beside ${imageName} (Save PNG on the sheet).` :
    entry.image === "mask" || kind.includes("shader") || kind === "glsl"
      ? `It draws with ${fileName("_mask.png")} (Save mask on the sheet).`
      : kind === "godot" && normalsWanted()
        ? `It refers to ${imageName} and ${fileName("_normal.png")} (Save PNG and Save normal map on the sheet).`
        : `It refers to ${imageName} (Save PNG on the sheet).`));
}

// A zip without compression: the PNGs are compressed already, and the rest is small
const CRC_TABLE = Array.from({ length: 256 }, (_, n) => {
  let c = n;
  for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
  return c >>> 0;
});

function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 255] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

function zip(files) {
  const parts = [], central = [];
  let offset = 0;
  for (const [name, data] of files) {
    const nameBytes = new TextEncoder().encode(name);
    const bytes = typeof data === "string" ? new TextEncoder().encode(data) : data;
    const crc = crc32(bytes);
    const header = new DataView(new ArrayBuffer(30));
    header.setUint32(0, 0x04034b50, true);
    header.setUint16(4, 20, true);
    header.setUint16(6, 0x0800, true); // UTF-8 names
    header.setUint32(14, crc, true);
    header.setUint32(18, bytes.length, true);
    header.setUint32(22, bytes.length, true);
    header.setUint16(26, nameBytes.length, true);
    const entry = new DataView(new ArrayBuffer(46));
    entry.setUint32(0, 0x02014b50, true);
    entry.setUint16(4, 20, true);
    entry.setUint16(6, 20, true);
    entry.setUint16(8, 0x0800, true);
    entry.setUint32(16, crc, true);
    entry.setUint32(20, bytes.length, true);
    entry.setUint32(24, bytes.length, true);
    entry.setUint16(28, nameBytes.length, true);
    entry.setUint32(42, offset, true);
    parts.push(header, nameBytes, bytes);
    central.push(entry, nameBytes);
    offset += 30 + nameBytes.length + bytes.length;
  }
  const size = central.reduce((n, part) => n + part.byteLength, 0);
  const end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true);
  end.setUint16(8, files.length, true);
  end.setUint16(10, files.length, true);
  end.setUint32(12, size, true);
  end.setUint32(16, offset, true);
  return new Blob([...parts, ...central, end], { type: "application/zip" });
}

async function downloadAll() {
  if (!sheet) { status("Generate a tile set first."); return; }
  status("Packing…", "busy");
  const files = [], skipped = [];
  const sheetBytes = new Uint8Array(await (await canvasBlob(views.sheet.canvas)).arrayBuffer());
  const mapBytes = new Uint8Array(await (await canvasBlob(views.map.canvas)).arrayBuffer());
  let maskBytes = null, normalBytes = null;
  try { maskBytes = new Uint8Array(await (await maskBlob()).arrayBuffer()); } catch (e) { skipped.push(`${fileName("_mask.png")}: ${e.message}`); }
  if (normalsWanted()) normalBytes = new Uint8Array(await (await maskBlob("normal")).arrayBuffer());
  for (const [engine, entries] of EXPORTS) {
    const folder = FOLDERS[engine] + "/";
    let any = false, needsMask = false;
    for (const entry of entries) {
      try {
        for (const [name, data] of await entryFiles(entry)) files.push([folder + name, data]);
        any = true;
        needsMask ||= entry.image === "mask" || [].concat(entry.kind || "").some((k) => k.includes("shader") || k === "glsl");
      } catch (e) {
        skipped.push(`${folder}${entry.label}: ${e.message}`);
      }
    }
    if (any) files.push([folder + fileName(".png"), sheetBytes]);
    if (any && needsMask && maskBytes) files.push([folder + fileName("_mask.png"), maskBytes]);
    if (any && normalBytes && (engine === "Godot" || engine === "Other")) files.push([folder + fileName("_normal.png"), normalBytes]);
  }
  files.push(["other/" + fileName("_map.png"), mapBytes]);
  const settings = settingsText().trim();
  files.push(["other/" + fileName("_settings.txt"), `# Settings of this set (connected-textures --settings)\n${settings}\n`]);
  files.push(["README.txt", "Made with Connected Textures.\n\nEvery folder has the files for one engine and the sheet they refer to.\n" +
    "The level files hold the map painted on the page.\n" +
    (skipped.length ? "\nNot made for this set:\n" + skipped.map((s) => "  " + s).join("\n") + "\n" : "")]);
  download(fileName("_all.zip"), zip(files));
  status(`Saved ${fileName("_all.zip")} with ${files.length} files` + (skipped.length ? `; ${skipped.length} kinds do not suit this set (see README.txt).` : "."));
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
      button.textContent = entry.label;
      button.title = entry.title;
      if (entry.package) button.className = "package";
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

function setupPointer() {
  const viewport = $("viewport");
  const local = (e) => {
    const box = viewport.getBoundingClientRect();
    return [e.clientX - box.left, e.clientY - box.top];
  };
  viewport.addEventListener("wheel", (e) => {
    if (!hasImage(view()) || e.target.closest(".tools")) return;
    e.preventDefault();
    const amount = e.deltaY * (e.deltaMode === 1 ? 0.05 : e.deltaMode === 2 ? 1 : 0.0015);
    zoomTo(view(), view().zoom * Math.exp(-amount), ...local(e));
  }, { passive: false });
  viewport.addEventListener("contextmenu", (e) => { if (!e.target.closest(".tools")) e.preventDefault(); });

  let drag = null;
  viewport.addEventListener("pointerdown", (e) => {
    if (!hasImage(view()) || e.target.closest(".empty, .tools")) return;
    viewport.focus({ preventScroll: true });
    const pan = e.button === 1 || paint.space || (active === "map" ? paint.tool === "move" && e.button === 0 : e.button === 0);
    if (active === "map" && !pan && (e.button === 0 || e.button === 2) && geometry) {
      const [a, b] = siteAt(...imagePoint(e));
      if (e.altKey && e.button === 0) {
        if (a >= 0 && b >= 0 && a < map.width && b < map.height) setBrush(Math.min(map.cells[b * map.width + a], terrains.length - 1));
        e.preventDefault();
        return;
      }
      stopPlaying();
      drag = { id: e.pointerId, paint: e.button === 2 ? 0 : paint.brush, last: [a, b], changed: false };
      drag.changed = paintAt(a, b, drag.paint);
      if (drag.changed) renderMap();
    } else if (pan) {
      drag = { id: e.pointerId, x: e.clientX, y: e.clientY, startX: e.clientX, startY: e.clientY, pan: true, button: e.button };
      viewport.classList.add("panning");
    } else {
      return;
    }
    try { viewport.setPointerCapture(e.pointerId); } catch { /* a pointer that is gone already */ }
    e.preventDefault();
  });
  viewport.addEventListener("pointermove", (e) => {
    if (drag && e.pointerId === drag.id && drag.pan) {
      const v = view();
      v.x += e.clientX - drag.x;
      v.y += e.clientY - drag.y;
      drag.x = e.clientX;
      drag.y = e.clientY;
      place(v);
      return;
    }
    if (drag && e.pointerId === drag.id) {
      // A line of brush steps from the last site, so fast strokes leave no gaps
      const [a, b] = siteAt(...imagePoint(e));
      const [la, lb] = drag.last, steps = Math.max(Math.abs(a - la), Math.abs(b - lb));
      let changed = false;
      for (let s = 1; s <= steps; s++)
        changed = paintAt(Math.round(la + (a - la) * s / steps), Math.round(lb + (b - lb) * s / steps), drag.paint) || changed;
      drag.last = [a, b];
      if (changed) { drag.changed = true; renderMap(); }
    }
    if (active === "map") showCursor(e); else if (!drag) showTip(e);
  });
  const end = (e) => {
    if (!drag || e.pointerId !== drag.id) return;
    const was = drag;
    drag = null;
    viewport.classList.remove("panning");
    if (was.pan) {
      const still = Math.abs(e.clientX - was.startX) < 4 && Math.abs(e.clientY - was.startY) < 4;
      if (still && active === "sheet" && was.button === 0 && e.type === "pointerup") clickTile(e);
    } else if (was.changed) {
      mapEdited = true;
      commit();
      save();
    }
  };
  viewport.addEventListener("pointerup", end);
  viewport.addEventListener("pointercancel", end);
  viewport.addEventListener("pointerleave", () => { hideCursor(); hideTip(); });
  viewport.addEventListener("dblclick", (e) => {
    const v = view();
    if (!hasImage(v) || active === "map" && paint.tool === "paint" || e.target.closest(".tools, .empty")) return;
    if (Math.abs(v.zoom - 1) < 1e-9) fit(v); else zoomTo(v, 1, ...local(e));
  });
}

function setupKeys() {
  const typing = (e) => e.target.closest?.("input, textarea, select") && !["checkbox", "range", "color"].includes(e.target.type);
  document.addEventListener("keydown", (e) => {
    if (typing(e)) return;
    const key = e.key.toLowerCase();
    if ((e.ctrlKey || e.metaKey) && key === "z") { undo(e.shiftKey); e.preventDefault(); return; }
    if ((e.ctrlKey || e.metaKey) && key === "y") { undo(true); e.preventDefault(); return; }
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    if (e.key === " " && active === "map" && (e.target === document.body || e.target === $("viewport"))) {
      if (!paint.space) { paint.space = true; $("viewport").classList.add("panning"); hideCursor(); }
      e.preventDefault();
      return;
    }
    const v = view();
    const pan = { ArrowLeft: [1, 0], ArrowRight: [-1, 0], ArrowUp: [0, 1], ArrowDown: [0, -1] }[e.key];
    if (active === "map" && /^[1-8]$/.test(e.key)) setBrush(Number(e.key) - 1);
    else if (active === "map" && key === "b") setTool("paint");
    else if (active === "map" && key === "h") setTool("move");
    else if (active === "map" && key === "p" && !$("play").hidden) playing.on ? stopPlaying() : startPlaying();
    else if (!hasImage(v)) return;
    else if (e.key === "+" || e.key === "=") zoomStep(v, 1);
    else if (e.key === "-" || e.key === "_") zoomStep(v, -1);
    else if (e.key === "0") zoomTo(v, 1);
    else if (key === "f") fit(v);
    else if (pan && e.target === $("viewport")) { v.x += pan[0] * 60; v.y += pan[1] * 60; place(v); }
    else return;
    e.preventDefault();
  });
  document.addEventListener("keyup", (e) => {
    if (e.key === " " && paint.space) { paint.space = false; $("viewport").classList.remove("panning"); }
  });
}

function setupMapTools() {
  $("toolPaint").onclick = () => setTool("paint");
  $("toolMove").onclick = () => setTool("move");
  $("brushSize").onchange = () => { paint.size = Number($("brushSize").value) || 1; };
  const resize = () => {
    if (!map) return;
    resizeMap(Number($("mapWidth").value), Number($("mapHeight").value));
    showMapSize();
    commit();
    save();
    renderMap();
  };
  $("mapWidth").addEventListener("change", resize);
  $("mapHeight").addEventListener("change", resize);
  const replace = (make) => () => {
    if (!map) return;
    make();
    commit();
    save();
    renderMap();
  };
  $("mapRandom").onclick = replace(randomMap);
  $("mapClear").onclick = replace(() => { map.cells.fill(0); mapEdited = true; });
  $("mapSample").onclick = replace(() => {
    map = parseMap(sampleMap) || map;
    mapEdited = false;
    showMapSize();
  });
  $("play").onclick = () => (playing.on ? stopPlaying() : startPlaying());
}

function setup() {
  views.map.canvas = $("preview");
  views.sheet.canvas = $("sheet");
  setupPointer();
  setupKeys();
  setupLook();
  setupExports();
  setupDrop();
  setupMapTools();
  for (const set of Samples.SETS) $("sample").add(new Option(set.label, set.key));
  $("sample").onchange = () => { const key = $("sample").value; $("sample").value = ""; useSample(key); };
  $("emptySample").onclick = () => useSample("island");
  const pick = () => $("addFiles").click();
  $("addButton").onclick = pick;
  $("emptyAdd").onclick = pick;
  $("addFiles").onchange = (e) => { addFiles([...e.target.files]); e.target.value = ""; };
  $("addClear").onclick = () => { terrains.push({ name: "clear", pixels: null }); changed(); };
  $("generate").onclick = generate;
  $("reseed").onclick = () => { $("seed").value = Math.floor(Math.random() * 1e9); changed(); };
  for (const id of ["layout", "variants", "seed", "isometric", "settings", "name"]) $(id).addEventListener("change", () => changed());
  $("settings").addEventListener("input", () => edited(false));
  $("auto").addEventListener("change", save);
  $("moreSettings").addEventListener("toggle", save);
  $("undo").onclick = () => undo(false);
  $("redo").onclick = () => undo(true);
  $("share").onclick = shareLink;
  $("downloadAll").onclick = downloadAll;
  $("resetTiles").onclick = () => { tileSeeds = {}; changed(); };
  $("zoomIn").onclick = () => zoomStep(view(), 1);
  $("zoomOut").onclick = () => zoomStep(view(), -1);
  $("zoomActual").onclick = () => zoomTo(view(), 1);
  $("zoomFit").onclick = () => fit(view());
  $("tabMap").onclick = () => showTab("map");
  $("tabSheet").onclick = () => showTab("sheet");
  $("saveImage").onclick = async () => {
    const name = active === "sheet" ? fileName(".png") : fileName("_map.png");
    download(name, await canvasBlob(view().canvas));
    status(`Saved ${name}.`);
  };
  $("saveNormal").onclick = async () => {
    try {
      download(fileName("_normal.png"), await maskBlob("normal"));
      status(`Saved ${fileName("_normal.png")}. The Godot tile set lights with it.`);
    } catch (e) {
      status(e.message, "error");
    }
  };
  $("saveMask").onclick = async () => {
    try {
      download(fileName("_mask.png"), await maskBlob());
      status(`Saved ${fileName("_mask.png")}.`);
    } catch (e) {
      status(e.message, "error");
    }
  };
  new ResizeObserver(() => {
    for (const v of Object.values(views)) if (hasImage(v)) { if (v.fitted) fit(v); else place(v); }
  }).observe($("viewport"));

  const state = restore();
  if (!openLink() && state?.tab) active = state.tab === "sheet" ? "sheet" : "map";
  showTerrains();
  setTool("paint");
  showTab(active);
  commit();
  status("Loading…", "busy");
  updateEmpty();
  startWorker();
  if ("serviceWorker" in navigator && location.protocol !== "file:" && document.querySelector("meta[name=ct-worker]")?.content)
    navigator.serviceWorker.register("sw.js").catch(() => { /* the page works without it */ });
}

setup();
