"""Local integration tests with synthetic, private repository fixtures."""

import asyncio
import tempfile
from pathlib import Path
from unittest.mock import patch

import accounts
import batches
import file_matches
import github_auth as auth
import httpx
import projects
from cryptography.fernet import Fernet
from server import mcp


async def fixture():
    repo = "example/reader"
    path = "src/list #1.py"
    source = (
        "# flask in a comment\nfrom flask import request\nsecret = 'do-not-store'\narrays = request.args"
    )
    rev = "a" * 40

    async def questions(tag):
        return [
            {"title": t, "id": str(i), "tags": [tag], "solved": True, "votes": 20}
            for i, t in enumerate(
                ["How does a request work?", "Can arrays be sorted?", "How to handle a redirect?"], 1
            )
        ]

    commit = {
        "sha": rev,
        "author": {"id": 7},
        "commit": {"committer": {"date": "2026-12-28T11:22:33Z"}},
        "files": [
            {
                "filename": path,
                "status": "modified",
                "patch": "@@ -10,2 +10,2 @@\n-old\n+from flask import request\n context\n@@ -22 +22,2 @@\n context\n+arrays = request.args",
            },
            {"filename": "deleted.py", "status": "removed", "patch": "-old"},
        ],
    }
    tree = {"sha": "b" * 40, "revisions": [rev]}
    with (
        patch("projects.snapshot", return_value=(tree, [{"path": path}], {path: source})),
        patch("projects.candidates", side_effect=questions),
        patch("projects.github", return_value=commit),
    ):
        report = await projects.scan(repo, "fake")
    assert "do-not-store" not in str(report)
    assert report["commit_sha"] == rev
    assert report["feed"] and report["commits_checked"] == 1
    assert all(row["evidence"] and row["reason"] for row in report["recommendations"] + report["feed"])
    assert any(
        x["line"] == 2 and "Python import" in x["kind"]
        for row in report["recommendations"]
        for x in row["evidence"]
    )
    assert {x["line"] for row in report["feed"] for x in row["evidence"]} == {10, 23}
    for row in report["feed"]:
        for x in row["evidence"]:
            assert x["url"] == f"https://github.com/{repo}/blob/{rev}/src/list%20%231.py#L{x['line']}"
    return report


async def file_checks():
    source = {
        "one.py": "# yield ignored\nfor i, x in enumerate(xs):\n    yield x",
        "two.py": "# unrelated\npass",
    }
    multi = {
        "id": "231767",
        "topic": "python",
        "matched_terms": ["yield"],
        "evidence": [
            {"path": "one.py", "line": 3, "kind": "Title term · yield"},
            {"path": "two.py", "line": 2, "kind": "File type"},
        ],
    }
    report = {"recommendations": [multi]}
    with patch.dict(file_matches._catalog, {"231767": {"id": "231767"}, "522563": {"id": "522563"}}):
        await file_matches.enrich(report, source)
    one, two = list(file_matches.split(multi))
    assert one["level"] == "Code pattern" and "Line 3" in one["reason"]
    assert two["level"] == "Tag only" and not two["matched_terms"]
    assert [x["path"] for x in one["evidence"]] == ["one.py"]
    assert "yield" not in two["reason"]
    assert len(report["file_recommendations"]) == 1
    extra = report["file_recommendations"][0]
    assert extra["id"] == "522563" and "Line 2" in extra["reason"]
    assert "xs" not in str(report)


async def check():
    await file_checks()
    report = await fixture()
    repo = report["repository"]
    listing = [dict(name=repo, pushed="2026-12-30", private=True, archived=False, language="Python")]
    app = mcp.streamable_http_app()
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp, "readers.db")
        key = Fernet.generate_key()
        db = auth.store = accounts.Store(path, key)
        db.provision("reader", "temporary-password")
        sid = await db.authenticate("reader", "temporary-password")
        assert db.link(sid, "7", "example", {"token": "testing", "expires": None})
        origin = {"Origin": auth.SITE}
        async with (
            app.router.lifespan_context(app),
            httpx.AsyncClient(transport=httpx.ASGITransport(app=app), base_url=auth.SITE) as web,
        ):
            assert repo not in (await web.get("/github/feed")).text
            web.cookies.set(auth.SESSION, sid)
            with (
                patch("github_auth.repositories", return_value=listing),
                patch("github_auth.scan", return_value=report),
            ):
                await web.get("/github/panel")
                scan = await web.post("/github/scan", content=repo, headers=origin)
                assert "originLink" in scan.text and "Why this matched" in scan.text
                assert repo.encode() not in path.read_bytes()
                assert not db.reports({"name": "reader", "github_id": "8"})
                auth.sessions.clear()
                auth.store = accounts.Store(path, key)
                atlas = await web.get("/github/atlas")
                assert "src/list%20%231.py#L2" in atlas.text
                activity = await web.get("/github/atlas?activity=1")
                assert "no-store" in activity.headers["cache-control"]
                assert activity.text.count("!match\tmine\t") == len(report["feed"])
                assert activity.text.count("!match\tscan\t") == len(report["recommendations"])
                assert "src/list%20%231.py#L23" in activity.text
                assert "do-not-store" not in activity.text
                files = await web.get("/github/atlas?activity=1&files=1")
                assert "!file\tmine" in files.text and "!file\tscan" in files.text
                assert "src/list #1.py" in files.text and "no-store" in files.headers["cache-control"]
                assert "do-not-store" not in files.text
                feed = await web.get("/github/feed")
                assert "no-store" in feed.headers["cache-control"]
                assert "Your commit" in feed.text and "src/list%20%231.py#L23" in feed.text
                assert (await web.post("/github/refresh-feed")).status_code == 403
                with patch("batches.scan", return_value=report) as run:
                    await web.post("/github/refresh-feed", headers=origin)
                    await batches.running["7"]
                    run.assert_not_awaited()
                    listing[0]["pushed"] = "2026-12-31"
                    await web.post("/github/refresh-feed", headers=origin)
                    await batches.running["7"]
                    run.assert_awaited_once_with(repo, "testing")
                    assert db.reports(db.reader(sid))[repo]["pushed"] == "2026-12-31"
                auth.sessions.clear()
                listing.clear()
                assert repo not in (await web.get("/github/feed")).text
                assert not db.reports(db.reader(sid))
                db.reports(db.reader(sid), {repo: report})
                await web.post("/github/unlink", headers=origin)
                assert db.link(sid, "7", "example", {"token": "testing", "expires": None})
                assert not db.reports(db.reader(sid))


if __name__ == "__main__":
    asyncio.run(check())
    print(
        "Multi-hunk evidence, account restore, access removal, incremental commit feed and unlink passed."
    )
