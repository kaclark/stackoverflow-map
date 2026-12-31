// A real title index and reader, with private GitHub reports simulated.
const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const base = process.env.BASE_URL || "http://localhost:6677/";
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME });
  try {
    const ctx = await browser.newContext({
      viewport: { width: 1440, height: 900 },
      serviceWorkers: "block",
    });
    const p = await ctx.newPage(),
      errors = [];
    p.setDefaultTimeout(20000);
    p.on("pageerror", (e) => {
      errors.push(e);
      console.error(e);
    });
    let legacy = false,
      posts = 0;
    const names = ["acme/reader", "acme/dashboard", "test/samples"];
    const reports = [
      [11227809, 927358, 231767, 292357, 477816, 348170],
      [231767, 5767325, 348170, 6591213],
      [11227809, 348170, 2003505, 292357],
    ];
    await ctx.route("**/github/**", (route) => {
      const req = route.request(),
        path = new URL(req.url()).pathname;
      const send = (body, type = "text/plain") => route.fulfill({ body, contentType: type });
      if (path === "/github/me") return send("demo");
      if (path === "/github/atlas") {
        if (legacy) return route.fulfill({ status: 404 });
        return send(
          reports
            .flatMap((a, i) =>
              a.map(
                (id) =>
                  names[i] +
                  "\t" +
                  id +
                  "\tReview array indexing and data structures.\tsrc/main.cpp:28\thttps://github.com/" +
                  names[i] +
                  "/blob/abc123/src/main.cpp#L28\tSource pattern",
              ),
            )
            .join("\n"),
        );
      }
      if (path === "/github/panel")
        return send(
          names
            .map((n) => '<button data-action="view-report" data-value="' + n + '">View report</button>')
            .join(""),
          "text/html",
        );
      if (path === "/github/result") {
        ++posts;
        const i = names.indexOf(req.postData());
        return send(
          '<div class="report"><h2>' +
            names[i] +
            "</h2>" +
            reports[i]
              .map(
                (id) =>
                  '<article class="recommendation"><a href="#topic/' +
                  id +
                  '">Link</a><p>Review indexing.</p><code>main.cpp:28</code></article>',
              )
              .join("") +
            "</div>",
          "text/html",
        );
      }
      return route.abort();
    });
    await p.goto(base + "refresh#atlas/archive");
    await p.waitForSelector("#atlasOpen");
    assert.equal(await p.locator("#topicChoices button").count(), 15);
    await p.waitForSelector("#topicChoices button code");
    await p.locator("#topicChoices button:has(code)").first().click();
    await p.waitForSelector("#atlasLinks a");
    assert.equal(await p.innerText("#atlasWhy"), "Review array indexing and data structures.");
    await p.click("#nearTab");
    await p.waitForSelector("#topicChoices button");
    assert.equal(await p.locator("#topicChoices button").count(), 12);
    await p.click("#luckyMap");
    await p.waitForFunction(() => document.querySelector("#atlasFlag").textContent === "EXPLORING");
    await p.click("#atlasOpen");
    await p.waitForSelector("#title");
    await p.getByText("Back to atlas").click();
    await p.waitForSelector("#atlasOpen");
    await p.click("#scanLayer");
    await p.waitForSelector("#matchNav");
    await p.waitForSelector("#repoChoice:enabled");
    assert.equal(await p.locator("#repoChoice option").count(), 4);
    assert.equal(await p.locator("#topicChoices button").count(), 9);
    assert.match(await p.textContent("#sourceRows"), /src\/main.cpp/);
    assert.match(await p.innerText("#atlasLinks"), /src\/main.cpp/);
    assert.match(await p.getAttribute("#atlasLinks a", "href"), /main.cpp#L28$/);
    assert.match(await p.innerText("#scanStatus"), /9 questions from 3 repos/);
    await p.waitForTimeout(500);
    if (process.env.SHOTS) await p.screenshot({ path: process.env.SHOTS + "scanmap.png" });
    await p.click("#focusSource");
    assert.equal(await p.inputValue("#repoChoice"), "1");
    assert.equal(await p.locator("#topicChoices button").count(), 6);
    await p.click("#focusSource");
    assert.equal(await p.inputValue("#repoChoice"), "0");
    await p.selectOption("#repoChoice", "2");
    assert.equal(await p.locator("#topicChoices button").count(), 4);
    await p.click('[data-action="atlas-next"]');
    assert.equal(await p.innerText("#matchPlace"), "2 / 4");
    assert.match(await p.innerText("#focusSource"), /acme\/dashboard/);
    await p.click('[data-action="atlas-prev"]');
    assert.equal(await p.innerText("#matchPlace"), "1 / 4");
    await p.click("#nearTab");
    await p.waitForSelector("#repoChoice");
    await p.click("#fitMatches");
    assert.equal(await p.locator("#topicChoices button").count(), 4);
    await p.locator("#topicChoices button").nth(1).click();
    await p.waitForFunction(() => document.querySelector("#zoomLevel").textContent === "2.2×");
    await p.click("#atlasOpen");
    await p.waitForSelector("#title");
    await p.click('[data-action="back"]');
    await p.waitForSelector("#repoChoice");
    assert.equal(await p.inputValue("#repoChoice"), "2");
    await p.fill("#atlasQuery", "python list");
    await p.press("#atlasQuery", "Enter");
    await p.waitForFunction(() => document.querySelector("#atlasFlag").textContent === "SEARCH RESULT");
    await p.click('[data-action="atlas-in"]');
    await p.click("#infoMap");
    await p.waitForSelector("#atlasInfo");
    await p.click("#infoMap");
    await p.setViewportSize({ width: 390, height: 844 });
    await p.waitForTimeout(300);
    assert.equal(await p.evaluate(() => document.documentElement.scrollWidth), 390);
    assert.equal(posts, 0);
    legacy = true;
    await p.click("#scanLayer");
    await p.waitForFunction(() =>
      document.querySelector("#scanStatus").textContent.includes("9 questions"),
    );
    assert.equal(await p.evaluate(() => document.documentElement.scrollWidth), 390);
    if (process.env.SHOTS) await p.screenshot({ path: process.env.SHOTS + "scanmobile.png" });
    assert.equal(await p.locator("#topicChoices button").count(), 9);
    assert.equal(posts, 3);
    await ctx.route("**/github/atlas**", (r) => r.fulfill({ body: "", contentType: "text/plain" }));
    await p.goto(base + "refresh#atlas");
    await p.waitForSelector("#allLayer.picked");
    await p.waitForSelector("#atlasOpen");
    assert.equal(await p.locator("#topicChoices button").count(), 15);
    assert.equal(await p.locator("#topicChoices code,#connections a.originLink").count(), 0);
    assert.deepEqual(errors, []);
    console.log(
      "Atlas highlights, neighbors, selection, search, navigation, current and earlier scan formats, repo filter, zoom and mobile layout passed.",
    );
  } finally {
    await browser.close();
  }
})();
