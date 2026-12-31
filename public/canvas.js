// Canvas, network and input bindings. The C controller owns projection, selection and navigation.
const colors = [
  "#58d9c7",
  "#c197ff",
  "#55c5ff",
  "#778eff",
  "#ff95bb",
  "#ec8dff",
  "#649cff",
  "#50e5c3",
  "#ab91ff",
  "#ff947d",
  "#ffcc65",
  "#72b3ff",
  "#46cfeb",
  "#a6df78",
  "#a7afc9",
];
const space = document.querySelector("#space");
const sky = space.getContext("2d");
const stars = document.createElement("canvas");
const ink = stars.getContext("2d");
const halo = document.createElement("canvas");
const haze = halo.getContext("2d");
const hoverCard = document.createElement("div");
hoverCard.id = "skyHint";
hoverCard.hidden = true;
space.after(hoverCard);
let skyFrame = 0,
  pixelScale = 1;
function connectCanvas() {
  const measure = () => {
    const w = space.clientWidth,
      h = space.clientHeight;
    if (!w || !h) return;
    pixelScale = Math.min(devicePixelRatio, 2);
    halo.width = Math.ceil(w / 5);
    halo.height = Math.ceil(h / 5);
    for (const surface of [space, stars]) {
      surface.width = Math.round(w * pixelScale);
      surface.height = Math.round(h * pixelScale);
      surface.getContext("2d").scale(pixelScale, pixelScale);
    }
    wasm.skySize(w, h);
  };
  new ResizeObserver(measure).observe(space);
  const fingers = new Map();
  let moved = 0,
    dist = 0;
  const distance = () => {
    const [a, b] = fingers.values();
    return Math.hypot(a.x - b.x, a.y - b.y);
  };
  space.addEventListener("pointerdown", (e) => {
    space.setPointerCapture(e.pointerId);
    fingers.set(e.pointerId, { x: e.offsetX, y: e.offsetY });
    moved = 0;
    if (fingers.size === 2) dist = distance();
  });
  space.addEventListener("pointermove", (e) => {
    const old = fingers.get(e.pointerId);
    if (!old) {
      wasm.skyPointer(0, e.offsetX, e.offsetY, 0);
      return;
    }
    fingers.set(e.pointerId, { x: e.offsetX, y: e.offsetY });
    if (fingers.size === 2) {
      const [a, b] = fingers.values(),
        d = distance();
      if (dist) wasm.skyPointer(3, (a.x + b.x) / 2, (a.y + b.y) / 2, d / dist);
      dist = d;
      moved = 100;
    } else {
      const dx = e.offsetX - old.x,
        dy = e.offsetY - old.y;
      moved += Math.abs(dx) + Math.abs(dy);
      wasm.skyPointer(1, dx, dy, 0);
    }
  });
  space.addEventListener("pointerup", (e) => {
    if (fingers.size === 1 && moved < 6) wasm.skyPointer(2, e.offsetX, e.offsetY, 0);
    fingers.delete(e.pointerId);
  });
  space.addEventListener("pointercancel", (e) => fingers.delete(e.pointerId));
  space.addEventListener("pointerleave", () => wasm.skyPointer(0, -100, -100, 0));
  space.addEventListener(
    "wheel",
    (e) => {
      e.preventDefault();
      wasm.skyPointer(
        3,
        e.offsetX,
        e.offsetY,
        Math.exp(
          -Math.sign(e.deltaY) *
            Math.min(0.6, Math.abs(e.deltaY) * (e.ctrlKey ? 0.02 : e.deltaMode ? 0.06 : 0.002)),
        ),
      );
    },
    { passive: false },
  );
}
function atlasBindings() {
  const pending = new Map();
  return {
    skyFrame: () => {
      if (!skyFrame)
        skyFrame = requestAnimationFrame((t) => {
          skyFrame = 0;
          wasm.skyPaint(t);
        });
    },
    skyBase: (ptr, n, refresh) => {
      const w = space.width / pixelScale,
        h = space.height / pixelScale;
      if (refresh) {
        ink.clearRect(0, 0, w, h);
        const a = new Float32Array(wasm.memory.buffer, ptr, n * 4);
        ink.globalCompositeOperation = "lighter";
        for (let i = 0; i < a.length; i += 4) {
          ink.fillStyle = colors[a[i + 2]];
          const r = a[i + 3] * (w < 550 ? 0.68 : 1);
          ink.globalAlpha = Math.min(0.98, 0.23 + r * 0.24);
          ink.fillRect(a[i] - r / 2, a[i + 1] - r / 2, r, r);
        }
        ink.globalAlpha = 1;
        haze.clearRect(0, 0, halo.width, halo.height);
        haze.filter = "blur(2.7px)";
        haze.drawImage(stars, 0, 0, halo.width, halo.height);
      }
      sky.clearRect(0, 0, w, h);
      sky.globalAlpha = 0.84;
      sky.drawImage(halo, 0, 0, w, h);
      sky.globalAlpha = 1;
      sky.drawImage(stars, 0, 0, w, h);
    },
    skyLink: (x, y, X, Y, alpha) => {
      if (alpha < 0) {
        sky.beginPath();
        sky.moveTo(x, y);
        sky.quadraticCurveTo((x + X) / 2 - (Y - y) * 0.17, (y + Y) / 2 + (X - x) * 0.17, X, Y);
        sky.strokeStyle = "rgba(255,187,94," + -alpha + ")";
        sky.lineWidth = 1.45;
        sky.stroke();
        return;
      }
      sky.beginPath();
      sky.moveTo(x, y);
      sky.lineTo(X, Y);
      sky.strokeStyle = "rgba(255,213,135," + alpha + ")";
      sky.lineWidth = 1;
      sky.stroke();
    },
    skyDot: (x, y, state, t, mask) => {
      const tone = mask & 4 ? "#63efca" : mask & 2 ? "#bb9aff" : "#ffb85c";
      const glow = mask & 4 ? "#1fdbae" : mask & 2 ? "#996cff" : "#ff9634";
      const rim = (radius) => {
        const colors = [];
        if (mask & 4) colors.push("#65ffdb");
        if (mask & 2) colors.push("#c1a2ff");
        if (mask & 1 || !colors.length) colors.push("#ffca79");
        const angle = (2 * Math.PI) / colors.length;
        const gap = colors.length > 1 ? 0.09 : 0;
        sky.lineWidth = 2;
        colors.forEach((color, i) => {
          sky.beginPath();
          sky.arc(0, 0, radius, i * angle + gap, (i + 1) * angle - gap);
          sky.strokeStyle = color;
          sky.stroke();
        });
      };
      if (state < 0 || state === 3) {
        sky.save();
        sky.translate(x, y);
        sky.beginPath();
        sky.arc(0, 0, state === 3 ? 15 : 11, 0, Math.PI * 2);
        sky.strokeStyle = tone;
        sky.lineWidth = 1.5;
        sky.stroke();
        if (state < 0) {
          sky.shadowColor = glow;
          sky.shadowBlur = 10;
          sky.fillStyle = tone;
          sky.fill();
          sky.shadowBlur = 0;
          sky.fillStyle = "#181523";
          sky.font = "750 11px Inter,sans-serif";
          sky.textAlign = "center";
          sky.textBaseline = "middle";
          sky.fillText(String(-state), 0, 0.5);
          if (mask & (mask - 1)) rim(14);
        }
        sky.restore();
        return;
      }
      const r = state === 2 ? 5 : state === 1 ? 3.2 : 2.5;
      const orange = state > 0;
      sky.save();
      sky.translate(x, y);
      sky.beginPath();
      sky.arc(0, 0, r + 2, 0, Math.PI * 2);
      sky.shadowColor = orange ? glow : "#9bdcff";
      sky.shadowBlur = orange ? 16 : 6;
      sky.fillStyle = orange ? tone : "#a7cfff";
      sky.fill();
      sky.shadowBlur = 0;
      sky.fillStyle = orange ? "#fff6d6" : "#fff";
      sky.beginPath();
      sky.arc(0, 0, r - 0.7, 0, Math.PI * 2);
      sky.fill();
      if (orange) {
        rim(r + 5);
        sky.strokeStyle = tone;
        if (state === 2) {
          sky.globalAlpha = 1 - t;
          sky.beginPath();
          sky.arc(0, 0, 11 + 13 * t, 0, Math.PI * 2);
          sky.stroke();
        }
      }
      sky.restore();
    },
    skyLabel: (x, y, word, group, emphasis) => {
      const label = str(word);
      sky.font = (emphasis ? "650 13px " : "540 11px ") + "Inter,sans-serif";
      const w = sky.measureText(label).width + 17;
      sky.beginPath();
      sky.roundRect(x - w / 2, y - 11, w, 22, 6);
      sky.fillStyle = "rgba(9,15,30,.84)";
      sky.fill();
      sky.strokeStyle = colors[group] + "54";
      sky.lineWidth = 1;
      sky.stroke();
      sky.textAlign = "center";
      sky.textBaseline = "middle";
      sky.fillStyle = emphasis ? "#f4f6ff" : colors[group];
      sky.fillText(label, x, y + 1);
    },
    skyHint: (x, y, text) => {
      hoverCard.hidden = !text;
      if (!text) return;
      hoverCard.textContent = str(text);
      hoverCard.style.left =
        Math.max(6, Math.min(x + 14, space.clientWidth - hoverCard.offsetWidth - 8)) + "px";
      hoverCard.style.top = Math.max(6, y - hoverCard.offsetHeight - 12) + "px";
    },
    skyChoice: (n, title, sub, active, path, why) => {
      const button = document.createElement("button");
      button.dataset.action = "atlas-pick";
      button.dataset.value = n;
      button.classList.toggle("selected", !!active);
      const b = document.createElement("strong"),
        small = document.createElement("small");
      b.textContent = str(title);
      small.textContent = str(sub);
      button.append(b, small);
      if (path) {
        const code = document.createElement("code"),
          reason = document.createElement("span");
        code.textContent = str(path);
        reason.textContent = str(why);
        button.append(code, reason);
      }
      document.querySelector("#topicChoices").append(button);
    },
    skyOption: (label, value) =>
      document.querySelector("#repoChoice").add(new Option(str(label), String(value))),
    skyLoad: (kind, id, url, body) => {
      pending.get(kind)?.abort();
      const job = new AbortController();
      pending.set(kind, job);
      const path = str(url),
        options = { signal: job.signal, cache: "no-store" };
      if (body) Object.assign(options, { method: "POST", body: str(body) });
      fetch(path, options)
        .then(async (res) => {
          if (!res.ok) return [res.status, ""];
          if (kind === 2) return [200, new Uint8Array(await res.arrayBuffer())];
          const text = await res.text();
          if (!res.headers.get("content-type")?.includes("text/html")) return [200, text];
          // Read existing server-rendered topic/search and pre-upgrade report fragments in an inert template.
          const template = document.createElement("template");
          template.innerHTML = text;
          const root = template.content;
          const all = (s) => [...root.querySelectorAll(s)];
          if (path.startsWith("/api/topics"))
            return [
              200,
              all(".row")
                .map((r) => r.dataset.id)
                .join(","),
            ];
          const clean = (t) => t?.textContent.replace(/\s+/g, " ").trim() || "";
          const repo = clean(root.querySelector(".report h2"));
          const lines = all(".recommendation").map((r) =>
            [
              repo,
              r.querySelector("a").hash.split("/")[1],
              clean(r.querySelector("p")),
              clean(r.querySelector("code")),
            ].join("\t"),
          );
          if (root.querySelector('[data-action="revoke"]')) lines.push("!shared");
          const skipped = all(".repoResults .repoRow").filter(
            (row) => !row.querySelector("button"),
          ).length;
          if (skipped) lines.push("!skipped\t" + skipped);
          const names = all('[data-action="view-report"]').map((b) => b.dataset.value);
          // On the previous backend the last viewed report remains selected.
          if (names.includes(repo)) names.push(names.splice(names.indexOf(repo), 1)[0]);
          for (const name of names) lines.push("!repo\t" + name);
          return [200, lines.join("\n")];
        })
        .catch(() => [0, ""])
        .then(([status, data]) => {
          if (job.signal.aborted) return;
          if (typeof data === "string") wasm.skyData(kind, id, status, put(data), 0);
          else {
            const p = wasm.reserve(data.length + 1);
            new Uint8Array(wasm.memory.buffer, p, data.length).set(data);
            wasm.skyData(kind, id, status, p, data.length);
          }
        });
    },
  };
}
