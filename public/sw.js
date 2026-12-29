/* Soilmate PWA Service Worker
   Enables Add-to-Home-Screen / standalone Web App installation across both root (/)
   and subpath (/soilmate-app/) deployments. */

const CACHE_NAME = "soilmate-pwa-v4";
const SHELL_ASSETS = [
  "./",
  "./manifest.webmanifest?v=2",
  "./favicon.png?v=2",
  "./icon-192.png?v=2",
  "./icon-512.png?v=2",
  "./apple-touch-icon.png?v=2",
];

self.addEventListener("install", (event) => {
  event.waitUntil(
    caches
      .open(CACHE_NAME)
      .then((cache) => cache.addAll(SHELL_ASSETS))
      .catch(() => {})
      .then(() => self.skipWaiting())
  );
});

self.addEventListener("activate", (event) => {
  event.waitUntil(
    caches
      .keys()
      .then((keys) =>
        Promise.all(
          keys
            .filter((key) => key !== CACHE_NAME)
            .map((key) => caches.delete(key))
        )
      )
      .then(() => self.clients.claim())
  );
});

self.addEventListener("fetch", (event) => {
  const { request } = event;
  if (request.method !== "GET") return;

  const url = new URL(request.url);
  if (url.origin !== self.location.origin) return;

  // Never intercept MP4 byte-range streaming requests
  if (request.headers.has("range") || url.pathname.includes("/videos/")) {
    return;
  }

  // Network-first for HTML navigations so users always get the latest deployment
  if (request.mode === "navigate") {
    event.respondWith(
      fetch(request)
        .then((response) => {
          if (response && response.ok) {
            const copy = response.clone();
            caches.open(CACHE_NAME).then((cache) => cache.put("./", copy)).catch(() => {});
          }
          return response;
        })
        .catch(() => caches.match("./") || caches.match("./index.html"))
    );
    return;
  }

  // Network-first with cache fallback for same-origin static assets
  event.respondWith(
    fetch(request)
      .then((response) => {
        if (response && response.ok && response.type === "basic") {
          const copy = response.clone();
          caches.open(CACHE_NAME).then((cache) => cache.put(request, copy)).catch(() => {});
        }
        return response;
      })
      .catch(() => caches.match(request))
  );
});
