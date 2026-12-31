const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const base = process.env.BASE_URL || "http://localhost:6677/";
const rows = ["!coverage\t4\t2"];
function add(repo, path, q, number, level = "Code pattern", sha = "") {
  rows.push(
    [
      "!file",
      sha ? "mine" : "scan",
      sha,
      sha ? "2026-12-31" : "",
      "python",
      "yield",
      100,
      1,
      15,
      10,
      path,
      level,
      repo,
      q,
      "Line " +
        number +
        " contains a yield statement. Check when iteration resumes and which state is preserved.",
      path + ":" + number,
      "https://github.com/" + repo + "/blob/" + (sha || "abc") + "/" + encodeURI(path) + "#L" + number,
      "yield",
    ].join("\t"),
  );
}
add("demo/alpha", "src/core.py", 231767, 32, "Code pattern", "abc1234");
add("demo/alpha", "src/core.py", 231767, 35);
add("demo/alpha", "src/core.py", 927358, 20, "Shared wording");
add("demo/alpha", "test/other&<b>.py", 231767, 14);
add("demo/beta", "src/core.py", 11227809, 10, "Tag only");
const body = process.env.DATA ? require("fs").readFileSync(process.env.DATA, "utf8") : rows.join("\n");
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
    p.setDefaultTimeout(12000);
    await context.route("**/github/**", (route) =>
      route.fulfill({
        body: route.request().url().includes("github/atlas") ? body : "demo",
        contentType: "text/plain; charset=utf-8",
      }),
    );
    const shot = async (name) => {
      await p.waitForTimeout(700);
      if (process.env.SHOTS) await p.screenshot({ path: process.env.SHOTS + name + ".png" });
    };
    await p.goto(base + "refresh#atlas");
    await p.waitForSelector("#connections .originLink");
    // Check every suggested title against the original file and revision rows.
    const expected = body
      .split("\n")
      .filter((line) => line.startsWith("!file\t"))
      .map((line) => line.split("\t"));
    const ids = [...new Set(expected.map((row) => row[13]))];
    await p.waitForFunction(
      (n) => document.querySelectorAll("#topicChoices button code").length === n,
      ids.length,
    );
    await p.setViewportSize({ width: 1366, height: 768 });
    await shot("questions");
    const shown = await p.evaluate(() => {
      const $ = (s) => document.querySelector(s),
        all = (s) => [...document.querySelectorAll(s)];
      const count = all("#topicChoices button").length;
      const questions = {};
      for (let i = 0; i < count; i++) {
        const card = all("#topicChoices button")[i];
        card.click();
        const id = $("#atlasOpen").hash.split("/")[1];
        if (
          $("#atlasTitle").textContent !== card.querySelector("strong").textContent ||
          !card.querySelector("code").textContent.includes($("#sourceName").textContent) ||
          card.querySelector("span").textContent !== $("#atlasWhy").textContent
        )
          throw Error("incorrect selection");
        const records = all("#codeMatch,#moreSources article").map((el) => [
          (el.closest(".repoGroup")?.querySelector("h4") || $("#sourceName")).textContent.trim(),
          el.querySelector("p").textContent,
          ...[...el.querySelectorAll(".originLink")].map((a) => a.href),
        ]);
        questions[id] = { stats: $("#connectionStats").textContent, records };
      }
      return questions;
    });
    assert.equal(Object.keys(shown).length, ids.length);
    let pairs = 0,
      links = 0;
    for (const id of ids) {
      const rows = expected.filter((row) => row[13] === id);
      const repos = new Set(rows.map((row) => row[12])).size;
      const paths = new Set(rows.map((row) => row[12] + ":" + row[10])).size;
      pairs += paths;
      const records = rows.map((row) => [
        row[12],
        row[14],
        ...row.slice(16).filter((_, i) => i % 3 === 0),
      ]);
      links += records.reduce((n, r) => n + r.length - 2, 0);
      assert.equal(
        shown[id].stats,
        repos + (repos === 1 ? " repo" : " repos") + " · " + paths + (paths === 1 ? " file" : " files"),
      );
      assert.ok(
        JSON.stringify(shown[id].records.sort()) === JSON.stringify(records.sort()),
        "incorrect evidence for question " + id,
      );
    }
    console.log(
      ids.length,
      "questions",
      pairs,
      "file pairs",
      expected.length,
      "reasons",
      links,
      "links",
    );
    const most = ids.reduce((a, b) => (shown[a].records.length >= shown[b].records.length ? a : b));
    await p.locator("#topicChoices button").nth(ids.indexOf(most)).click();
    await p.click("#expandCode");
    await shot("connections");
    await p.setViewportSize({ width: 390, height: 844 });
    await shot("connections-mobile");
    if (await p.isVisible("#jumpRepo select")) {
      const next = await p.locator("#jumpRepo option").nth(1).textContent();
      await p.selectOption("#jumpRepo select", { index: 1 });
      assert.equal(await p.innerText("#sourceName"), next);
      assert.equal(await p.getAttribute("#atlasOpen", "href"), "#topic/" + most);
    }
    await p.locator("#moreSources button").last().click();
    assert.ok(await p.isVisible("#atlasWhy"));
    assert.equal(await p.evaluate(() => document.querySelector(".atlasRail").scrollTop), 0);
    await p.click("#expandCode");
    await p.setViewportSize({ width: 1440, height: 900 });
    await p.goto(base + "refresh#atlas/files");
    await p.waitForSelector("#filePosts article");
    await shot("files");
    assert.equal(await p.evaluate(() => document.querySelector("#fileReading").scrollTop), 0);
    if (process.env.DATA) {
      const summary = await p.evaluate(() => {
        let pairs = 0,
          sources = 0,
          lines = 0;
        const files = [...document.querySelectorAll("#fileList button")];
        for (const file of files) {
          file.click();
          const name = document.querySelector("#fileName").textContent;
          if (file.querySelector("code").textContent !== name) throw Error("file mismatch");
          const cards = document.querySelectorAll("#filePosts article");
          pairs += cards.length;
          for (const section of document.querySelectorAll(".fileProofs section")) {
            if (!section.querySelector("p").textContent) throw Error("missing explanation");
            sources++;
            for (const ref of section.querySelectorAll("a.originLink code")) {
              if (!ref.textContent.startsWith(name + ":")) throw Error("incorrect path");
              lines++;
            }
          }
        }
        files[0].click();
        return { pairs, sources, lines };
      });
      console.log(summary);
      assert.deepEqual(summary, { pairs: 710, sources: 777, lines: 1059 });
    }
    const n = await p.locator("#fileList button").count();
    console.log(n, "files", await p.innerText("#fileSummary"));
    assert.equal(n, process.env.DATA ? 372 : 3);
    if (!process.env.DATA) {
      await p.fill("#findFile", "OTHER");
      assert.equal(await p.locator("#fileList button:visible").count(), 1);
      await p.click("#fileList button:visible");
      assert.equal(await p.innerText("#fileName"), "test/other&<b>.py");
      assert.equal(await p.locator("#filePosts article").count(), 1);
      assert.equal(await p.locator("#fileName b").count(), 0);
      await p.click("#filePosts details summary");
      await p.click("#filePosts details button");
      assert.equal(await p.innerText("#fileName"), "src/core.py");
      assert.equal(await p.innerText("#fileOwner"), "demo/alpha");
      await p.fill("#findFile", "demo/beta");
      await p.click("#fileList button:visible");
      assert.equal(await p.innerText("#fileOwner"), "demo/beta");
      assert.equal(await p.innerText(".fileLabel strong"), "Tag only");
      await p.fill("#findFile", "");
      await p.locator("#fileList button").first().click();
      assert.equal(await p.locator("#filePosts article").count(), 2);
      assert.equal(await p.locator("#filePosts .originLink").count(), 3);
    }
    const file = await p.innerText("#fileName");
    await p.locator('#filePosts article [data-action="file-read"]').first().click();
    await p.waitForSelector("#title");
    assert.ok((await p.innerText("#threadMatch")).includes(file));
    await p.click('[data-action="back"]');
    await p.waitForSelector("#filePosts article");
    assert.equal(await p.innerText("#fileName"), file);
    await p.click("#expandFile");
    await p.waitForSelector("#chosenFile");
    assert.ok((await p.innerText("#atlasLinks")).includes(file));
    await p.click("#fileFromPin");
    assert.equal(await p.innerText("#fileName"), file);
    await p.setViewportSize({ width: 390, height: 844 });
    await shot("file-mobile");
    assert.equal(await p.evaluate(() => document.documentElement.scrollWidth), 390);
    await p.click('#scanScopes [data-value="1"]');
    await p.waitForSelector("#filePosts article");
    await p.click("#expandFile");
    await p.click('[data-action="clear-file"]:visible');
    assert.ok(!(await p.isVisible("#chosenFile")));
    assert.deepEqual(errors, []);
    console.log(
      "File browsing, path isolation, original evidence, thread handoff, pins and mobile layout passed.",
    );
  } finally {
    await browser.close();
  }
})();
