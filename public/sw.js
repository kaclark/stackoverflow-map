// The archive snapshot is immutable. Only the app shell changes between builds.
const shell = "so-shell-BUILD_ID";
const recent = "so-recent-july26-BUILD_ID";
const pinned = "so-pinned-july26";
const index = "/assets/BUILD_ID/index.html";
const assets = [
  index,
  "/manifest.webmanifest",
  "/assets/BUILD_ID/host.js",
  "/assets/BUILD_ID/canvas.js",
  "/assets/BUILD_ID/app.wasm",
  "/assets/BUILD_ID/style.css",
  "/logo.svg",
  "/atlas.svg",
  "/icon-192.png",
  "/icon-512.png",
  "/inter.woff2",
];

self.addEventListener("install", (event) => {
  event.waitUntil(
    caches
      .open(shell)
      .then((c) => c.addAll(assets.map(path => new Request(path, {cache: "reload"}))))
      .then(() => self.skipWaiting()),
  );
});
self.addEventListener("activate", (event) => {
  event.waitUntil(
    (async () => {
      for (const name of await caches.keys()) {
        if (
          (name.startsWith("so-shell-") || name.startsWith("so-recent-")) &&
          name !== shell &&
          name !== recent
        )
          await caches.delete(name);
      }
      await self.clients.claim();
    })(),
  );
});
async function offlineRead(request) {
  const saved = await caches.open(pinned);
  const cache = await caches.open(recent);
  const hit = (await saved.match(request)) || (await cache.match(request));
  if (hit) return hit;
  const response = await fetch(request);
  if (response.ok) {
    try {
      await cache.put(request, response.clone());
      const keys = await cache.keys();
      await Promise.all(keys.slice(0, Math.max(0, keys.length - 100)).map((k) => cache.delete(k)));
    } catch {
      /* Storage pressure shouldn't prevent online reading. */
    }
  }
  return response;
}
self.addEventListener("fetch", (event) => {
  const request = event.request;
  const url = new URL(request.url);
  if (request.method !== "GET" || url.origin !== location.origin) return;
  const navigation = request.mode === "navigate" && ["/", "/index.html"].includes(url.pathname);
  const key = navigation ? index : url.pathname + url.search;
  if (assets.includes(key))
    event.respondWith(caches.open(shell).then(c => c.match(key)).then(hit => hit || fetch(request)));
  else if (
    url.pathname.startsWith("/images/") ||
    (url.pathname.startsWith("/api/") && url.pathname !== "/api/random")
  )
    event.respondWith(offlineRead(request));
});
