// Run against docker compose up using a local Playwright installation.
const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const base = process.env.BASE_URL || "http://localhost:6677/";
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME });
  const context = await browser.newContext({ viewport: { width: 1300, height: 900 } });
  const p = await context.newPage();
  const errors = [];
  p.on("pageerror", (error) => {
    errors.push(error);
    console.error(error);
  });
  p.on("console", (msg) => {
    if (msg.type() === "error") console.error(msg.text());
  });
  const click = (selector) => p.locator(selector).first().click();
  const visible = (selector) => p.locator(selector).first().waitFor({ state: "visible" });
  const screenshot = (name) =>
    process.env.SHOTS && p.screenshot({ path: process.env.SHOTS + name + ".png" });
  const count = async (n) => {
    await p.waitForFunction(
      (n) => document.querySelectorAll("#rows .row:not([hidden])").length === n,
      n,
    );
  };
  try {
    await p.goto(base);
    await count(15);
    await p.evaluate(() => navigator.serviceWorker.ready.then(() => true));
    // Previous workers match by pathname only. Every executable asset needs
    // its own release path so a cached host cannot load a different WASM ABI.
    const release = await p.evaluate(async () => {
      const worker = (await navigator.serviceWorker.ready).active;
      const version = new URL(worker.scriptURL).searchParams.get("v");
      const shell = await caches.open("so-shell-" + version);
      return {
        version,
        scripts: Array.from(document.querySelectorAll("script[defer]"), s => s.getAttribute("src")),
        paths: (await shell.keys()).map(r => new URL(r.url).pathname),
      };
    });
    assert.match(release.version, /^[a-f0-9]{14}$/);
    const prefix = "/assets/" + release.version + "/";
    assert.ok(release.scripts.includes(prefix + "host.js"));
    assert.ok(release.scripts.includes(prefix + "canvas.js"));
    for (const asset of ["index.html", "style.css", "host.js", "canvas.js", "app.wasm"])
      assert.ok(release.paths.includes(prefix + asset));
    const cdp = await context.newCDPSession(p);
    await cdp.send("Page.enable");
    assert.deepEqual((await cdp.send("Page.getAppManifest")).errors, []);
    assert.deepEqual((await cdp.send("Page.getInstallabilityErrors")).installabilityErrors, []);
    await p.waitForFunction(async () => !!(await caches.match("/api/topics?page=1")));
    await context.setOffline(true);
    await p.reload();
    await count(15);
    await context.setOffline(false);
    await screenshot("home");
    console.log("App ready");
    await click('[data-value="answers"]');
    assert.equal(await p.locator(".row").first().getAttribute("data-id"), "927358");
    await click("#filterButton");
    await p.fill("#minimum", "25000");
    await click('[data-action="apply"]');
    await count(2);
    await click("#filterButton");
    await click('[data-action="reset"]');
    await count(15);
    await click("#more");
    await count(30);
    await click('[data-value="votes"]');
    console.log("Sort, filters, pagination passed");
    await click('.topic-link[href="#topic/11227809"]');
    await visible("#title");
    assert.equal(await p.locator(".post").count(), 27);
    await visible(".snippet[data-language=cpp] .tok-kw");
    await context.grantPermissions(["clipboard-read", "clipboard-write"]);
    const sample=await p.locator(".snippet pre").first().textContent();
    assert.match(sample, /#include <algorithm>/);
    await click('.snippet [data-action="copy"]');
    await p.waitForFunction(async text => await navigator.clipboard.readText()===text,sample);
    await screenshot("post");
    await click("#save");
    await visible("#save.active");
    await click('[data-action="jump"]');
    await p.waitForFunction(() => document.querySelector(".accepted").getBoundingClientRect().top < 200);
    await p.waitForFunction(() => document.querySelector("#place").textContent === "2 / 27");
    await screenshot("answer");
    await click('[data-action="end"]');
    await p.waitForFunction(() => document.querySelector("#progress").value === "27");
    await click('[data-action="start"]');
    await p.waitForFunction(() => document.querySelector("#progress").value === "1");
    await click('[data-action="back"]');
    await visible(".row");
    await count(30);
    await click('nav [href="#history"]');
    await count(1);
    await click("#clear");
    await count(0);
    await click('nav [href="#bookmarks"]');
    await count(1);
    await click('nav [href="#tags"]');
    await visible(".tag-card");
    await screenshot("tags");
    await click('.tag-card [href="#tag/c%2B%2B"]');
    await count(15);
    console.log("Thread, bookmarks, history, tags passed");
    await p.keyboard.press("/");
    await p.keyboard.type("python list");
    await p.keyboard.press("Enter");
    await p.waitForURL(/#search/);
    await p.waitForSelector("#loading", { state: "hidden" });
    await visible("#rows .row");
    assert.match(await p.innerText("#heading"), /python list/);
    await screenshot("search");
    await click("#random");
    await visible("#title");
    assert.match(p.url(), /#topic\/\d+/);
    console.log("Search and random topic passed");
    await p.setViewportSize({ width: 390, height: 844 });
    await click('[data-action="menu"]');
    await click('nav [href="#topics"]');
    await count(15);
    await click('[data-action="theme"]');
    await visible(".sun");
    await p.waitForTimeout(160);
    await screenshot("mobile");
    await click(".topic-link");
    await visible("#title");
    await screenshot("mobilePost");
    assert.equal(await p.evaluate(() => document.documentElement.scrollWidth), 390);
    await p.waitForFunction(
      async () => !!(await (await caches.open("so-pinned-july26")).match("/api/topic?id=11227809")),
    );
    await context.setOffline(true);
    await p.reload();
    await visible("#title");
    await visible("#save.active");
    await click('[data-action="menu"]');
    await click('nav [href="#bookmarks"]');
    await count(1);
    await click(".topic-link");
    await visible("#title");
    await click("#save");
    await visible("#save:not(.active)");
    await context.setOffline(false);
    await p.goto(base + "#answer/46350644");
    await p.waitForURL(/#topic\/2529971\/46350644$/);
    await visible("#post-46350644");
    await p.setViewportSize({width:1300,height:900});
    await click('nav [href="#projects"]');
    await visible("#scan");
    if (process.env.TEST_PUBLIC_PROJECT) {
      await p.fill("#scan input", "pallets/flask");
      await click("#scan button");
      await visible(".recommendation");
      await screenshot("projects");
      assert.equal(await p.locator(".report h2").innerText(), "pallets/flask");
      assert.ok(await p.locator(".recommendation").count() >= 2);
      await click(".recommendation a");
      await visible("#title");
    }
    assert.ok(await p.evaluate(async () => !(await caches.match("/github/panel"))));
    await p.goto(base + "refresh#projects");
    await visible("#scan");
    assert.equal(p.url(), base + "#projects");
    await p.reload();
    await visible("#scan");
    assert.deepEqual(errors, []);
    console.log("Mobile, offline reload and saved topic passed");
  } finally {
    await browser.close();
  }
})();
