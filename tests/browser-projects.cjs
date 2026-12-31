// Serve the real reader with simulated account responses. No credentials or repository scans required.
const { chromium } = require("playwright");
const assert = require("node:assert/strict");
const { execFileSync } = require("node:child_process");
const base = process.env.BASE_URL || "http://localhost:6677/";
const fixtures = JSON.parse(
  execFileSync(
    process.env.PYTHON || "python3",
    [
      "-c",
      `
import sys, json
sys.path.insert(0, "agent")
import github_auth as auth
import batches
auth.SLUG = "test-app"
user = {"login":"example", "name":"test-reader","repositories":[
 {"name":"example/"+name, "private":i%2==0,"language":"Python" if i==0 else "C++",
 "pushed":"2026-12-25","archived":False}
 for i,name in enumerate(["reader","code-samples","archives","help","search"])]}
def page():
    return auth.panel(user).body.decode()
result = {"panel":page()}
job=user["batch"]={"total":5,"reports":{},"errors":{},"status":"Scanning example/reader","active":True}
result["scan-all"]=page()
job["active"]=False
job["status"]="Scan stopped"
result["stop"]=page()
report = {"repository":"example/reader","files_read":2,"eligible_files":2,"tree_sha":"abcd1234",
          "tree_truncated":False,"technologies":["python"],"recommendations":[{"id":"11227809",
          "title":"How to sort a list","reason":"Check sorting.","votes":300,"matched_terms":[],
          "evidence":[{"path":"src/list #1.py","line":42,"kind":"Title term · sort","url":"https://github.com/example/reader/blob/abcd1234/src/list%20%231.py#L42"}],"topic":"python"}]}
user["github_id"]="7"
first=dict(report["recommendations"][0],author_id="7",committed_at="2026-12-30T12:30:00Z",commit_sha="abcd1234",solved=True,title="Why is conditional processing of a sorted array faster than of an unsorted array?", reason="The question title and the added lines share “sort”.")
other=dict(first,author_id="8",title="How do I undo the most recent local commits in Git?",id="927358",committed_at="2026-12-29T10:40:00Z")
report["feed"]=[first,other,dict(first,author_id="8")]
job.update(status="Scan complete",reports={"example/reader":report},errors={k["name"]:"Empty project" for k in user["repositories"][1:]})
result["progress"]=batches.progress(user)
result["feed"]=result["refresh-feed"]=auth.feed_view(user).body.decode()
user["report"]=report
result["result"]=page()
print(json.dumps(result))
`,
    ],
    { encoding: "utf8" },
  ),
);
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME });
  try {
    const context = await browser.newContext({ viewport: { width: 1300, height: 920 } });
    const p = await context.newPage();
    const errors = [];
    p.on("pageerror", (err) => errors.push(err));
    p.setDefaultTimeout(12000);
    const calls = [];
    await context.route("**/github/**", (route) => {
      const req = route.request(),
        name = new URL(req.url()).pathname.split("/").pop();
      if (name === "atlas")
        return route.fulfill({
          contentType: "text/plain; charset=utf-8",
          body: "!coverage\t1\t1\n!match\tmine\tabcd1234\t2026-12-30\tpython\tsort\t300\t1\t15\t8\texample/reader\t11227809\tCheck sorting.\tsrc/list #1.py:42\thttps://github.com/example/reader/blob/abcd1234/src/list%20%231.py#L42\tTitle term · sort",
        });
      if (name === "me") return route.fulfill({ contentType: "text/plain", body: "test-reader" });
      calls.push([name, req.method(), req.postData()]);
      return route.fulfill({
        contentType: "text/html; charset=utf-8",
        body: fixtures[name] || "Unexpected action",
      });
    });
    await p.goto(base + "refresh#projects");
    await p.waitForSelector("#repoFilter");
    assert.equal(await p.locator("#repoList .repoRow").count(), 5);
    if (process.env.SHOTS) await p.screenshot({ path: process.env.SHOTS + "catalog.png" });
    await p.fill("#repoFilter", "PYTHON");
    assert.equal(await p.locator("#repoList .repoRow:visible").count(), 1);
    await p.fill("#repoFilter", "missing");
    await p.waitForSelector("#noRepos");
    await p.fill("#repoFilter", "");
    assert.deepEqual(
      calls.map((c) => c[0]),
      ["panel"],
    );
    await p.click('[data-action="scan-all"]');
    await p.waitForSelector("#batchRunning");
    await p.click("#batchRunning");
    await p.getByText("Scan stopped").waitFor();
    await p.click('[data-action="scan-all"]');
    await p.getByText("Scan complete").waitFor();
    assert.equal(await p.locator(".repoMap").count(), 1);
    assert.equal(await p.locator(".batchMap").getAttribute("href"), "#atlas/scan");
    assert.equal(calls.filter((c) => c[0] === "scan-all" && c[1] === "POST").length, 2);
    await p.click('[data-action="view-report"]');
    await p.waitForSelector(".report .recommendation");
    assert.deepEqual(calls.at(-1), ["result", "POST", "example/reader"]);
    await p.setViewportSize({ width: 390, height: 844 });
    assert.equal(await p.evaluate(() => document.documentElement.scrollWidth), 390);
    assert.ok(await p.evaluate(async () => !(await caches.match("/github/progress"))));
    await p.click(".reportMap");
    await p.waitForSelector("#atlasOpen");
    assert.equal(await p.locator("#topicChoices button").count(), 1);
    assert.equal(await p.locator("#atlasOpen").getAttribute("href"), "#topic/11227809");
    assert.match(await p.textContent("#sourceRows"), /example\/reader/);
    assert.equal(await p.inputValue("#repoChoice"), "1");
    await p.waitForSelector("#atlasLinks a");
    assert.match(await p.getAttribute("#atlasLinks a", "href"), /%231.py#L42$/);
    await p.click("#atlasOpen");
    await p.waitForSelector("#threadMatch a");
    assert.match(await p.innerText("#threadMatch"), /list #1.py:42/);
    await p.goto(base + "#feed");
    await p.waitForSelector(".feedTitle");
    assert.equal(await p.inputValue("#feedScope"), "mine");
    await p.selectOption("#feedScope", "all");
    assert.equal(await p.locator(".feedTitle:visible").count(), 2);
    if (process.env.SHOTS) await p.screenshot({ path: process.env.SHOTS + "mobile-feed.png" });
    assert.equal(await p.evaluate(() => document.documentElement.scrollWidth), 390);
    await p.setViewportSize({ width: 1300, height: 920 });
    if (process.env.SHOTS) await p.screenshot({ path: process.env.SHOTS + "feed.png" });
    await p.selectOption("#feedScope", "mine");
    assert.equal(await p.locator(".feedTitle:visible").count(), 1);
    await p.click(".feedTitle:visible");
    await p.waitForSelector("#title");
    assert.match(await p.innerText("#threadMatch"), /abcd1234/);
    await p.getByText("Back to feed").click();
    await p.waitForSelector("#feedScope");
    assert.equal(await p.inputValue("#feedScope"), "mine");
    await p.click('[data-action="refresh-feed"]');
    await p.waitForSelector("#feedScope");
    assert.deepEqual(calls.at(-1).slice(0, 2), ["refresh-feed", "POST"]);
    assert.ok(await p.evaluate(async () => !(await caches.match("/github/feed"))));
    await p.click(".mapChange:visible");
    await p.waitForSelector("#revisionLink");
    assert.equal(await p.getAttribute("#atlasOpen", "href"), "#topic/11227809");
    assert.equal(await p.getAttribute('#scanScopes [data-value="1"]', "aria-pressed"), "true");
    await p.goto(base + "#feed");
    await p.selectOption("#feedScope", "all");
    await p.click(".mapFeed");
    await p.waitForSelector("#revisionLink");
    assert.equal(await p.getAttribute('#scanScopes [data-value="2"]', "aria-pressed"), "true");
    await p.goto(base + "#projects");
    await p.click('[data-action="scan-all"]');
    await p.waitForSelector(".repoMap");
    await p.click(".repoMap");
    await p.waitForSelector("#atlasOpen");
    assert.equal(await p.innerText("#sourceName"), "example/reader");
    await p.goto(base + "#projects");
    await p.click('[data-action="scan-all"]');
    await p.click('[data-action="view-report"]');
    await p.click(".recommendation > a");
    await p.waitForSelector("#threadMatch .originLink");
    assert.match(await p.innerText("#threadMatch"), /Check sorting/);
    assert.deepEqual(errors, []);
    console.log(
      "Repository filtering, scan all, stop, live progress, report selection and mobile layout passed.",
    );
  } finally {
    await browser.close();
  }
})();
