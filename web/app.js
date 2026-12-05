// The Connected Textures page: reads the textures in the browser, calls the WebAssembly build
// (web.cpp) and offers the sheet, preview, mask and engine files as downloads.
"use strict";

const $ = (id) => document.getElementById(id);

// Engine files: [label, kind for ct_web_export, file suffix, image the file refers to ("sheet" or "mask")]
const EXPORTS = [
  ["Godot tile set", "godot", ".tres", "sheet"],
  ["Godot script", "gdscript", ".gd", "sheet"],
  ["Godot shader", "godot-shader", ".gdshader", "sheet"],
  ["Godot mask tile set", "godot", "_mask.tres", "mask"],
  ["GameMaker 2 auto tiles", "gamemaker", ".txt", "sheet"],
  ["GameMaker 2 script", "gml", ".gml", "sheet"],
  ["GameMaker 1 script", "gml1", ".gml", "sheet"],
  ["GameMaker shader .vsh", "gm-shader-vsh", ".vsh", "sheet", "shd_"],
  ["GameMaker shader .fsh", "gm-shader-fsh", ".fsh", "sheet", "shd_"],
  ["GameMaker shader setup", "gm-shader-setup", "_setup.gml", "sheet", "shd_"],
  ["Unity rule tiles", "unity", "", "sheet"],
  ["LDtk project", "ldtk", ".ldtk", "sheet"],
  ["Tiled tile set", "tiled", ".tsx", "sheet"],
  ["JSON description", "json", ".json", "sheet"],
  ["GLSL shader", "glsl", ".frag", "sheet"],
];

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
    item.className = "row";
    const thumb = document.createElement(terrain.pixels ? "img" : "div");
    if (terrain.pixels) thumb.src = terrain.url; else thumb.className = "clear";
    const name = document.createElement("input");
    name.type = "text";
    name.value = terrain.name;
    name.title = "Name in the engine files";
    name.oninput = () => { terrain.name = name.value; };
    const up = document.createElement("button");
    up.textContent = "↑";
    up.title = "Make this a lower terrain (lower terrains are drawn under higher ones)";
    up.disabled = i === 0;
    up.onclick = () => { [terrains[i - 1], terrains[i]] = [terrains[i], terrains[i - 1]]; changed(); };
    const remove = document.createElement("button");
    remove.textContent = "✕";
    remove.title = "Remove";
    remove.onclick = () => { terrains.splice(i, 1); changed(); };
    item.append(thumb, name, up, remove);
    list.append(item);
  });
}

function changed() {
  showTerrains();
  if ($("auto").checked) schedule();
}

function schedule() {
  clearTimeout(pending);
  pending = setTimeout(generate, 250);
}

function draw(canvas, width, height, pointer) {
  const pixels = new Uint8ClampedArray(ct.HEAPU8.buffer, pointer, width * height * 4).slice();
  canvas.width = width;
  canvas.height = height;
  canvas.getContext("2d").putImageData(new ImageData(pixels, width, height), 0, 0);
  zoom(canvas);
}

function zoom(canvas) {
  const z = Number($("zoom").value);
  canvas.style.width = canvas.width * z + "px";
  canvas.style.height = canvas.height * z + "px";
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
  status("Generating…");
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
                                     Math.max(0, Math.floor(Number($("seed").value) || 0)), text($("settings").value),
                                     $("isometric").checked ? 1 : 0);
    const message = ct.UTF8ToString(ct._ct_web_error());
    if (!next) {
      status(message, "error");
      return;
    }
    if (result) ct._ct_web_free(result);
    result = next;
    draw($("sheet"), ct._ct_web_sheet_width(result), ct._ct_web_sheet_height(result), ct._ct_web_sheet_pixels(result));
    draw($("preview"), ct._ct_web_preview_width(result), ct._ct_web_preview_height(result),
         ct._ct_web_preview_pixels(result));
    for (const id of ["saveSheet", "saveMask", "savePreview"]) $(id).disabled = false;
    const seconds = ((performance.now() - started) / 1000).toFixed(2);
    if (message) status(`Done in ${seconds} s. Warning: ${message}`, "warning");
    else status(`Done in ${seconds} s: ${ct._ct_web_sheet_width(result)}×${ct._ct_web_sheet_height(result)} sheet.`);
  } catch (e) {
    status(String(e), "error");
  } finally {
    allocations.forEach((p) => ct._free(p));
  }
}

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
}

function saveExport([label, kind, suffix, image, prefix = ""]) {
  if (!result) {
    status("Generate a tile set first.");
    return;
  }
  const imageName = fileName(image === "mask" ? "_mask.png" : ".png");
  const kindText = ct.stringToNewUTF8(kind), nameText = ct.stringToNewUTF8(imageName);
  const pointer = ct._ct_web_export(result, kindText, nameText);
  ct._free(kindText);
  ct._free(nameText);
  if (!pointer) {
    status(`${label}: ${ct.UTF8ToString(ct._ct_web_error())}`, "error");
    return;
  }
  const text = ct.UTF8ToString(pointer);
  if (kind === "unity") {
    // Several files: name \x1f text \x1e ...; Unity wants them beside the sheet in Assets
    const files = text.split("\x1e").filter((f) => f).map((f) => f.split("\x1f"));
    files.forEach(([file, contents], i) =>
      setTimeout(() => download(file, new Blob([contents], { type: "text/plain" })), i * 200));
    status(`Saved ${files.map((f) => f[0]).join(", ")}. Put them in Assets beside ${imageName} (Save PNG).`);
    return;
  }
  const file = prefix ? prefix + fileName(suffix) : fileName(suffix);
  download(file, new Blob([text], { type: "text/plain" }));
  status(`Saved ${file}` + (image === "mask" || kind.includes("shader") || kind === "glsl"
    ? `. It draws with ${fileName("_mask.png")} (Save mask).` : `. It refers to ${imageName} (Save PNG).`));
}

async function addFiles(files) {
  status("Reading…");
  try {
    for (const file of files) terrains.push(await decode(file));
    status("");
  } catch (e) {
    status(`Could not read that image: ${e}`, "error");
  }
  changed();
}

function setup() {
  for (const entry of EXPORTS) {
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = entry[0];
    button.onclick = () => saveExport(entry);
    $("exports").append(button);
  }
  $("addButton").onclick = () => $("addFiles").click();
  $("addFiles").onchange = (e) => { addFiles([...e.target.files]); e.target.value = ""; };
  $("addClear").onclick = () => { terrains.push({ name: "clear", pixels: null }); changed(); };
  $("generate").onclick = generate;
  $("reseed").onclick = () => { $("seed").value = Math.floor(Math.random() * 1e9); if ($("auto").checked) schedule(); };
  for (const id of ["layout", "variants", "seed", "isometric", "settings"])
    $(id).addEventListener(id === "settings" ? "input" : "change", () => { if ($("auto").checked) schedule(); });
  $("zoom").onchange = () => { zoom($("sheet")); zoom($("preview")); };
  $("saveSheet").onclick = () => saveCanvas($("sheet"), fileName(".png"));
  $("savePreview").onclick = () => saveCanvas($("preview"), fileName("_preview.png"));
  $("saveMask").onclick = saveMask;
  document.body.addEventListener("dragover", (e) => e.preventDefault());
  document.body.addEventListener("drop", (e) => {
    e.preventDefault();
    addFiles([...e.dataTransfer.files].filter((f) => f.type.startsWith("image/")));
  });
  status("Loading…");
  createConnectedTextures().then((module) => {
    ct = module;
    status("Add two or more textures of the same size (or drop them on the page).");
  }, (e) => status(`Could not load ct_web.wasm: ${e}`, "error"));
}

setup();
