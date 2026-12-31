// Browser imports for the freestanding C module. All strings are UTF-8.
const decoder = new TextDecoder(),
  encoder = new TextEncoder();
let wasm, clicked, pendingInstall, currentRequest, response;
const timers = new Map();
const str = (p) => {
  const bytes = new Uint8Array(wasm.memory.buffer);
  return decoder.decode(bytes.subarray(p, bytes.indexOf(0, p)));
};
const put = (text) => {
  const bytes = encoder.encode(text ?? "");
  const p = wasm.reserve(bytes.length + 1);
  new Uint8Array(wasm.memory.buffer, p, bytes.length + 1).set(bytes);
  return p;
};
const node = (p) => (p ? document.querySelector(str(p)) : clicked);
const send = (action, value = "") => wasm.action(put(action), put(value));
let identityRequest;
const env = {
  ...atlasBindings(),
  checkIdentity: () => {
    identityRequest?.abort();
    identityRequest = new AbortController();
    fetch("/github/me", {cache:"no-store",signal:identityRequest.signal})
      .then(r => r.ok && r.headers.get("content-type")?.startsWith("text/plain") ? r.text() : "")
      .then(name => wasm.identity(put(name.slice(0,64))))
      .catch(() => {});
  },
  get: (s, k) => put(node(s)?.[str(k)]),
  set: (s, k, v) => {
    node(s)[str(k)] = str(v);
  },
  attr: (s, k, v) => node(s).setAttribute(str(k), str(v)),
  css: (s, k, state) =>
    document
      .querySelectorAll(str(s))
      .forEach((el) => (state < 0 ? el.classList.toggle(str(k)) : el.classList.toggle(str(k), !!state))),
  has: (s, k) => +node(s).classList.contains(str(k)),
  count: (s) => document.querySelectorAll(str(s)).length,
  append: (s, html) => node(s).insertAdjacentHTML("beforeend", str(html)),
  item: (s, i, k) => put(node(s).children[i].dataset[str(k)]),
  hideItem: (s, i, hide) => {
    node(s).children[i].hidden = !!hide;
  },
  move: (s, i, j) => {
    const el = node(s);
    el.insertBefore(el.children[i], el.children[j]);
  },
  focus: (s) => node(s).focus(),
  blur: () => document.activeElement.blur(),
  jump: (s) => node(s)?.scrollIntoView(),
  topOf: (s) => node(s).getBoundingClientRect().top,
  remaining: () => document.documentElement.scrollHeight - innerHeight - scrollY,
  scroll: (y) => window.scrollTo(0, y),
  position: () => window.scrollY,
  narrow: () => +matchMedia("(max-width:900px)").matches,
  title: (p) => {
    document.title = str(p);
  },
  hash: () => put(location.hash.slice(1)),
  replaceHash: (p) => history.replaceState(null, "", "#" + str(p)),
  url: () => put(location.href),
  navigate: (p, replace) => {
    if (replace) location.replace("#" + str(p));
    else location.hash = str(p);
  },
  encode: (p) => put(encodeURIComponent(str(p))),
  decode: (p) => {
    try {
      return put(decodeURIComponent(str(p)));
    } catch {
      return put("");
    }
  },
  read: (p) => {
    try {
      return put(localStorage.getItem(str(p)));
    } catch {
      return put("");
    }
  },
  write: (p, v) => {
    try {
      if (v) localStorage.setItem(str(p), str(v));
      else localStorage.removeItem(str(p));
      return 1;
    } catch {
      return 0;
    }
  },
  request: (p, id, payload) => {
    currentRequest?.abort();
    currentRequest = new AbortController();
    const path = str(p);
    // The worker may claim this tab while the very first fetch is in flight.
    const firstVisit = "serviceWorker" in navigator && !navigator.serviceWorker.controller;
    const options = {signal:currentRequest.signal};
    if (payload) Object.assign(options,{method:"POST",body:str(payload)});
    fetch(path, options)
      .then(async (res) => {
        if (res.ok && firstVisit && path.startsWith("/api/") && "caches" in window && path !== "/api/random") {
          const first = res.clone();
          caches
            .open("so-recent-july26-BUILD_ID")
            .then((c) => c.put(path, first))
            .catch(() => {});
        }
        return { code: res.status, body: res.ok ? await res.text() : "" };
      })
      .then(
        ({ code, body }) => {
          if (wasm.pending() !== id) return;
          response = body;
          wasm.received(code);
        },
        (e) => {
          if (e.name !== "AbortError" && wasm.pending() === id) wasm.received(0);
        },
      );
  },
  render: (s, append) => {
    if (append) node(s).insertAdjacentHTML("beforeend", response);
    else node(s).innerHTML = response;
  },
  pin: (p, keep) => {
    if (!window.caches) return;
    const path = str(p),
      body = response;
    caches
      .open("so-pinned-july26")
      .then((cache) =>
        keep
          ? cache.put(
              path,
              new Response(body, { headers: { "Content-Type": "text/html; charset=utf-8" } }),
            )
          : cache.delete(path),
      )
      .catch(() => send("quota"));
  },
  copy: (s) => {
    const text = s ? str(s) : clicked.nextElementSibling.textContent;
    if (!navigator.clipboard) return void Promise.resolve().then(() => send("copy-error"));
    navigator.clipboard.writeText(text).then(
      () => send("copied"),
      () => send("copy-error"),
    );
  },
  later: (p, ms) => {
    const action = str(p);
    clearTimeout(timers.get(action));
    timers.set(action, setTimeout(send, ms, action));
  },
  install: () => pendingInstall?.prompt(),
};
addEventListener("beforeinstallprompt", (e) => {
  e.preventDefault();
  pendingInstall = e;
  if (wasm) send("installable");
});

async function start() {
  const module = await fetch("/assets/BUILD_ID/app.wasm");
  if (!module.ok) throw new Error(`Reader module returned HTTP ${module.status}`);
  const { instance } = await WebAssembly.instantiate(await module.arrayBuffer(), { env });
  wasm = instance.exports;
  connectCanvas();
  if (location.pathname === "/refresh") history.replaceState(null, "", "/" + location.hash);
  addEventListener("pageshow", event => { if(event.persisted) send("init"); });
  addEventListener("hashchange", () => send("route"));
  addEventListener("focus", () => send("focus"));
  let frame;
  addEventListener(
    "scroll",
    () => {
      if (!frame)
        frame = requestAnimationFrame(() => {
          frame = 0;
          wasm.scrolled();
        });
    },
    { passive: true },
  );
  document.addEventListener("input", (e) => {
    if (e.target.dataset.input) send(e.target.dataset.input, e.target.value);
  });
  document.addEventListener("click", (e) => {
    clicked = e.target.closest("button[data-action],a[data-action]");
    if (clicked) send(clicked.dataset.action, clicked.dataset.value);
    else if (!e.target.closest(".popup")) send("dismiss");
  });
  document.addEventListener("submit", (e) => {
    e.preventDefault();
    send(e.target.dataset.action, e.target.querySelector("input").value.trim());
  });
  document.addEventListener("keydown", (e) => {
    if (e.metaKey || e.ctrlKey || e.altKey) return;
    if (e.key !== "Escape" && e.target.matches("input,select,textarea")) return;
    if (wasm.key(put(e.key))) e.preventDefault();
  });
  history.scrollRestoration = "manual";
  send("init");
  if (pendingInstall) send("installable");
  document.querySelector("#recover").remove();
}
// A broken module must not block a worker update that can repair the shell.
if ("serviceWorker" in navigator) {
  navigator.serviceWorker.register("/sw.js?v=BUILD_ID", {updateViaCache: "none"})
    .catch(error => console.warn("Reader offline update unavailable", error));
}
start().catch((error) => {
  console.error(error);
  const loading = document.querySelector("#loading");
  loading.classList.remove("hidden");
  loading.querySelector("i").remove();
  loading.querySelector("span").textContent = typeof WebAssembly === "undefined"
    ? "Enable WebAssembly in your browser to open this reader."
    : "The reader couldn’t start. Connect to the internet and get a fresh copy.";
  document.querySelector("#recover").hash = location.hash;
});
