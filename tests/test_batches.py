"""Exercise the signed-in project workflow without opening real repositories."""

import asyncio
from unittest.mock import patch

import batches
import github_auth as auth
import httpx
import projects
from server import mcp


async def check():
    auth.SLUG = "test-app"
    requests = []

    def provider(req):
        assert req.headers["authorization"] == "Bearer fake"
        path = req.url.path
        requests.append(path)
        if path == "/user/installations":
            return httpx.Response(200, json={"total_count": 2, "installations": [{"id": 1}, {"id": 2}]})
        assert path in ("/user/installations/1/repositories", "/user/installations/2/repositories")
        page = req.url.params["page"]
        name = ("one" if page == "1" else "two") if "/1/" in path else "three"
        return httpx.Response(
            200,
            json={
                "total_count": 101 if "/1/" in path else 1,
                "repositories": [
                    {
                        "full_name": "org/" + name,
                        "private": True,
                        "language": "C++",
                        "pushed_at": "2024-06-13",
                    }
                ],
            },
        )

    async def fake_scan(name, token):
        assert token == "fake"
        if name.endswith("two"):
            raise projects.ProjectError("Empty project")
        return {
            "repository": name,
            "tree_sha": "abc",
            "files_read": 2,
            "eligible_files": 2,
            "technologies": ["c"],
            "tree_truncated": False,
            "recommendations": [],
        }

    real = httpx.AsyncClient
    with patch(
        "projects.httpx.AsyncClient",
        side_effect=lambda **kw: real(transport=httpx.MockTransport(provider), **kw),
    ):
        repos = await projects.repositories("fake")
    assert len(requests) == 4 and len(repos) == 3
    user = {"github_id": "123", "login": "reader", "credentials": {"token": "fake"}}
    auth.sessions["demo"] = user
    app = mcp.streamable_http_app()
    origin = {"Origin": auth.SITE}
    async with (
        app.router.lifespan_context(app),
        real(transport=httpx.ASGITransport(app=app), base_url=auth.SITE) as web,
    ):
        assert (await web.get("/github/progress")).status_code == 401
        assert "Connect GitHub" in (await web.post("/github/scan-all", headers=origin)).text
        web.cookies.set(auth.SESSION, "demo")
        with patch("github_auth.repositories", return_value=repos) as listing:
            panel = await web.get("/github/panel")
            listing.assert_awaited_once_with("fake")
            assert "Scan all 3 repositories" in panel.text and "Private" in panel.text
            assert 'data-search="org/two c++"' in panel.text
            assert not batches.running
            assert (await web.post("/github/scan-all")).status_code == 403
            gate = asyncio.Event()

            async def wait_scan(name, token):
                await gate.wait()
                return await fake_scan(name, token)

            with patch("batches.scan", side_effect=wait_scan):
                reply = await web.post("/github/scan-all", headers=origin)
                assert "Stop scan" in reply.text
                assert "already running" in (await web.post("/github/scan-all", headers=origin)).text
                assert "Stop scan" in (await web.get("/github/panel")).text
                task = batches.running["123"]
                gate.set()
                await task
            progress = await web.get("/github/progress")
            assert (
                "3 of 3 checked · 2 reports · 1 skipped" in progress.text
                and "Empty project" in progress.text
            )
            assert "no-store" in progress.headers["cache-control"]
            reply = await web.post("/github/result", content="org/three", headers=origin)
            assert "<h2>org/three</h2>" in reply.text
            user["batch"]["reports"]["org/one"]["recommendations"].append(
                {"id": "123", "reason": "Review indexing.", "evidence": [{"path": "src/app.py", "line": 8}]}
            )
            atlas = await web.get("/github/atlas")
            assert atlas.text == "!skipped\t1\norg/one\t123\tReview indexing.\tsrc/app.py:8"
            assert "no-store" in atlas.headers["cache-control"]
            assert user["report"]["repository"] == "org/three"
            web.cookies.clear()
            assert not (await web.get("/github/atlas")).text
            assert (await web.get("/github/progress")).status_code == 401
            web.cookies.set(auth.SESSION, "demo")
            gate.clear()
            with patch("batches.scan", side_effect=wait_scan):
                await web.post("/github/scan-all", headers=origin)
                await asyncio.sleep(0)
                task = batches.running["123"]
                assert "Scan stopped" in (await web.post("/github/stop", headers=origin)).text
                await asyncio.gather(task, return_exceptions=True)
                assert task.cancelled()
                await web.post("/github/scan-all", headers=origin)
                task = batches.running["123"]
                await web.post("/github/logout", headers=origin)
                await asyncio.gather(task, return_exceptions=True)
                assert task.cancelled() and not batches.running


if __name__ == "__main__":
    asyncio.run(check())
    print(
        "Repository pagination, batch progress, isolation, results, duplicate guard, stop and logout passed."
    )
