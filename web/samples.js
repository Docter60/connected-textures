// Sample textures for trying the page without your own: small seamless textures drawn here from
// tileable noise, and sets of them with a layout to start from.
"use strict";

const Samples = (() => {
  const SIZE = 64;

  // A small random number generator, so every visit draws the same textures
  function random(seed) {
    let s = seed >>> 0;
    return () => {
      s = (s + 0x6d2b79f5) >>> 0;
      let t = s;
      t = Math.imul(t ^ (t >>> 15), t | 1);
      t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
  }

  // Value noise on a lattice of cells x cells that wraps around, so the texture tiles
  function noise(cells, seed) {
    const next = random(seed);
    const lattice = Array.from({ length: cells * cells }, next);
    const at = (x, y) => lattice[((y + cells) % cells) * cells + ((x + cells) % cells)];
    const smooth = (t) => t * t * (3 - 2 * t);
    const out = new Float32Array(SIZE * SIZE);
    for (let y = 0; y < SIZE; y++) {
      for (let x = 0; x < SIZE; x++) {
        const fx = (x / SIZE) * cells, fy = (y / SIZE) * cells;
        const ix = Math.floor(fx), iy = Math.floor(fy);
        const tx = smooth(fx - ix), ty = smooth(fy - iy);
        const top = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * tx;
        const bottom = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * tx;
        out[y * SIZE + x] = top + (bottom - top) * ty;
      }
    }
    return out;
  }

  // Octaves of noise, 0 to 1
  function fbm(cells, octaves, seed) {
    const out = new Float32Array(SIZE * SIZE);
    let amplitude = 1, total = 0;
    for (let o = 0; o < octaves; o++) {
      const layer = noise(Math.min(SIZE, cells << o), seed + o * 101);
      for (let i = 0; i < out.length; i++) out[i] += layer[i] * amplitude;
      total += amplitude;
      amplitude /= 2;
    }
    for (let i = 0; i < out.length; i++) out[i] /= total;
    return out;
  }

  const mix = (a, b, t) => a.map((v, i) => v + (b[i] - v) * Math.max(0, Math.min(1, t)));

  function image(paint) {
    const pixels = new Uint8ClampedArray(SIZE * SIZE * 4);
    for (let y = 0; y < SIZE; y++) {
      for (let x = 0; x < SIZE; x++) {
        const [r, g, b] = paint(y * SIZE + x, x, y);
        pixels.set([r, g, b, 255], (y * SIZE + x) * 4);
      }
    }
    return pixels;
  }

  const TEXTURES = {
    grass() {
      const base = fbm(4, 3, 11), blades = noise(32, 12), tint = fbm(2, 2, 13);
      return image((i) => {
        const c = mix([48, 104, 38], [104, 164, 58], base[i] * 1.2 - 0.1);
        return mix(c, [150, 190, 70], (blades[i] - 0.72) * 3 + (tint[i] - 0.5) * 0.4);
      });
    },
    dirt() {
      const base = fbm(4, 4, 21), pebbles = noise(16, 22);
      return image((i) => {
        const c = mix([96, 66, 40], [146, 104, 64], base[i] * 1.3 - 0.15);
        return pebbles[i] > 0.78 ? mix(c, [170, 150, 120], (pebbles[i] - 0.78) * 6) : c;
      });
    },
    sand() {
      const base = fbm(4, 3, 31), drift = fbm(2, 2, 32);
      return image((i, x, y) => {
        const ripple = Math.sin(2 * Math.PI * (3 * y / SIZE + x / SIZE + drift[i] * 0.8)) * 0.5 + 0.5;
        return mix(mix([206, 178, 118], [234, 214, 160], base[i]), [190, 160, 104], (1 - ripple) * 0.35);
      });
    },
    water() {
      const base = fbm(2, 3, 41), ripples = fbm(4, 2, 42);
      return image((i, x, y) => {
        // Soft bands of light across the water, bent by the ripples
        const light = Math.sin(2 * Math.PI * (2 * y / SIZE + x / SIZE + ripples[i] * 0.6)) * 0.5 + 0.5;
        return mix(mix([30, 78, 150], [48, 112, 186], base[i] * 1.3 - 0.15), [96, 160, 220], (light - 0.6) * 1.2);
      });
    },
    stone() {
      const base = fbm(4, 4, 51), cracks = fbm(4, 3, 52);
      return image((i) => {
        const ridge = 1 - Math.abs(cracks[i] - 0.5) * 2;
        return mix(mix([104, 104, 110], [158, 158, 164], base[i] * 1.2 - 0.1), [60, 60, 66], (ridge - 0.88) * 7);
      });
    },
    snow() {
      const base = fbm(2, 4, 61), sparkle = noise(64, 62);
      return image((i) => {
        const c = mix([200, 212, 230], [248, 250, 255], base[i] * 1.4 - 0.1);
        return sparkle[i] > 0.93 ? [255, 255, 255] : c;
      });
    },
    lava() {
      const base = fbm(4, 3, 71), cracks = fbm(4, 3, 72);
      return image((i) => {
        const ridge = 1 - Math.abs(cracks[i] - 0.5) * 2;
        const crust = mix([40, 22, 18], [80, 40, 28], base[i]);
        return mix(crust, mix([230, 80, 20], [255, 210, 80], (ridge - 0.8) * 5), (ridge - 0.62) * 4);
      });
    },
  };

  const NAMES = { grass: "grass", dirt: "dirt", sand: "sand", water: "water", stone: "stone", snow: "snow", lava: "lava" };

  // Sets to start from: the textures, lowest first, and a layout
  const SETS = [
    { key: "island", label: "Island: water, sand and grass", textures: ["water", "sand", "grass"], layout: "dual" },
    { key: "meadow", label: "Grass over dirt", textures: ["dirt", "grass"], layout: "dual" },
    { key: "road", label: "Dirt road through grass (paths)", textures: ["grass", "dirt"], layout: "paths" },
    { key: "lake", label: "Lake in grass (blob, 47 tiles)", textures: ["water", "grass"], layout: "blob" },
    { key: "volcano", label: "Lava under stone", textures: ["lava", "stone"], layout: "dual" },
    { key: "winter", label: "Snow on stone", textures: ["stone", "snow"], layout: "dual" },
  ];

  const made = {};

  // A terrain for the page: {name, width, height, pixels, url, sample}
  function terrain(key) {
    if (!made[key]) {
      const pixels = TEXTURES[key]();
      const canvas = document.createElement("canvas");
      canvas.width = canvas.height = SIZE;
      canvas.getContext("2d").putImageData(new ImageData(pixels, SIZE, SIZE), 0, 0);
      made[key] = { pixels, url: canvas.toDataURL() };
    }
    return { name: NAMES[key], width: SIZE, height: SIZE, pixels: made[key].pixels, url: made[key].url, sample: key };
  }

  return { SETS, terrain, has: (key) => Object.prototype.hasOwnProperty.call(TEXTURES, key) };
})();
