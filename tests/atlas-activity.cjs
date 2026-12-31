// Simulate the private overlay, with real titles and projection from the running archive.
const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const base = process.env.BASE_URL || "http://localhost:6677/";
const rows = ["!coverage\t106\t38", "!skipped\t4"];
function match(repo, q, type, sha, day) {
  const author = type === "scan" ? "" : String(sha).padEnd(40, "a");
  const date = author ? "2026-12-" + String(day).padStart(2, "0") : "";
  const path = "src/arrays.cpp";
  rows.push(
    [
      "!match",
      type,
      author,
      date,
      "c++",
      "array, sorted",
      "27354",
      "1",
      (sha || 0) * 3,
      27,
      repo,
      q,
      "The question title and the added lines share “array” and “sorted”.",
      path + ":42",
      "https://github.com/" + repo + "/blob/" + (author || "abc") + "/" + path + "#L42",
      "Title term · array, sorted",
    ].join("\t"),
  );
}
const questions = [927358, 231767, 292357, 477816, 348170, 5767325, 6591213, 2003505, 11227809];
match("example/engine", 11227809, "mine", 101, 31);
match("example/engine", 927358, "mine", 101, 31);
match("example/engine", 11227809, "team", 102, 30);
match("example/engine", 11227809, "mine", 103, 29);
for (let i = 0; i < 60; i++) {
  const repo = "example/project-" + i,
    day = 28 - Math.floor(i / 3);
  match(repo, questions[i % 7], i % 3 ? "mine" : "team", 200 + i, day);
  if (i % 3) match(repo, questions[(i + 1) % 7], "mine", 200 + i, day);
}
match("example/engine", 11227809, "scan");
match("example/engine", 2003505, "scan");
match("example/docs", 292357, "scan");
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME });
  try {
    const context = await browser.newContext({
      viewport: { width: 1440, height: 900 },
      serviceWorkers: "block",
    });
    const p = await context.newPage();
    const errors = [];
    p.on("pageerror", (e) => {
      errors.push(e);
      console.error(e);
    });
    p.setDefaultTimeout(9000);
    await context.route("**/github/**", (route) => {
      const req = new URL(route.request().url());
      const body = req.pathname === "/github/atlas" ? rows.join("\n") : "example";
      return route.fulfill({ body, contentType: "text/plain; charset=utf-8" });
    });
    await p.goto(base + "refresh#atlas");
    await p.waitForSelector("#track button");
    const value = (sel) => p.innerText(sel);
    const shot = async (name) => {
      await p.waitForTimeout(600);
      if (process.env.SHOTS) await p.screenshot({ path: process.env.SHOTS + name + ".png" });
    };
    await shot("commit-map");
    assert.ok(
      await p.evaluate(
        () =>
          document.querySelector("#atlasTitle").scrollWidth ===
          document.querySelector("#atlasTitle").clientWidth,
      ),
    );
    assert.equal(await value("#allCount"), "9");
    assert.equal(await value("#proofPlace"), "1 / 4");
    assert.equal(await value("#atlasFlag"), "YOUR COMMIT");
    assert.equal(await p.locator("#track button").count(), 63);
    await p.click('[data-action="proof-next"]');
    assert.equal(await value("#atlasFlag"), "COMMIT MATCH");
    assert.equal(await value("#delta b:first-child"), "+306");
    await p.click("#onlyChange");
    assert.equal(await value("#matchPlace"), "1 / 1");
    assert.match(await p.getAttribute("#revisionLink", "href"), /commit\/102a/);
    await p.click("#clearRevision");
    assert.equal(await p.locator("#moreSources article").count(), 3);
    assert.match(
      await value("#topicChoices button.selected code"),
      /example\/engine.*src\/arrays.cpp:42/,
    );
    assert.match(await value("#topicChoices button.selected span"), /sorted/);
    await p.click("#expandCode");
    await p.locator("#moreSources button").nth(1).click();
    assert.match(await value("#revisionLink"), /^103a/);
    await p.click("#atlasOpen");
    await p.waitForSelector("#title");
    assert.match(await value("#threadMatch"), /103a/);
    assert.equal(await p.locator("#threadMatch .sourceEvidence").count(), 3);
    await p.click('[data-action="back"]');
    await p.waitForSelector("#proofSteps");
    assert.match(await value("#revisionLink"), /^103a/);
    await p.click("#expandCode");
    await p.click("#focusSource");
    assert.equal(await value("#allCount"), "3");
    assert.equal(await value("#mineCount"), "2");
    await p.click('#scanScopes [data-value="1"]');
    assert.equal(await p.locator("#track button").count(), 2);
    await p.locator("#track button").last().click();
    assert.equal(await value("#matchPlace"), "1 / 2");
    await p.click('[data-action="atlas-next"]');
    assert.equal(await value("#matchPlace"), "2 / 2");
    await p.click('#scanScopes [data-value="3"]');
    assert.ok(!(await p.isVisible("#changes")));
    assert.equal(await value("#atlasFlag"), "REPO SCAN");
    await p.click('#scanScopes [data-value="2"]');
    await p.selectOption("#repoChoice", "0");
    for (const width of [1180, 940, 768, 390, 320]) {
      await p.setViewportSize({ width, height: 844 });
      await p.waitForTimeout(170);
      if (width === 390) await shot("commit-mobile");
      assert.equal(await p.evaluate(() => document.documentElement.scrollWidth), width);
      assert.ok(await p.evaluate(() => document.querySelector("#scanTools").scrollWidth <= innerWidth));
    }
    await p.reload();
    await p.waitForSelector("#track button");
    assert.equal(await p.getAttribute('#scanScopes [data-value="2"]', "aria-pressed"), "true");
    await p.click("#allLayer");
    assert.equal(await p.locator("#track button").count(), 0);
    assert.deepEqual(errors, []);
    console.log(
      "Timeline, scopes, source paging, revision navigation, filters and responsive layouts passed.",
    );
  } finally {
    await browser.close();
  }
})();
