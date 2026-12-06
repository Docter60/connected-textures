// Keeps the page working offline: the build fills in FILES with the page's files, each with a hash
// of its contents in its address, so a new build brings new addresses and this cache is replaced.
"use strict";

const VERSION = "@VERSION@";
const FILES = [@FILES@];
const CACHE = "connected-textures-" + VERSION;

self.addEventListener("install", (event) => {
  event.waitUntil(caches.open(CACHE).then((cache) => cache.addAll(FILES)).then(() => self.skipWaiting()));
});

self.addEventListener("activate", (event) => {
  event.waitUntil(caches.keys()
    .then((keys) => Promise.all(keys.filter((key) => key.startsWith("connected-textures-") && key !== CACHE)
                                    .map((key) => caches.delete(key))))
    .then(() => self.clients.claim()));
});

self.addEventListener("fetch", (event) => {
  const request = event.request;
  if (request.method !== "GET" || new URL(request.url).origin !== location.origin) return;
  if (request.mode === "navigate") {
    // The page itself: the newest from the network, the kept copy when offline
    event.respondWith(fetch(request).then((response) => {
      const copy = response.clone();
      if (response.ok) caches.open(CACHE).then((cache) => cache.put("./", copy));
      return response;
    }).catch(() => caches.match("./")));
    return;
  }
  // Everything else has its hash in its address, so a kept copy is always right
  event.respondWith(caches.match(request).then((kept) => kept || fetch(request)));
});
