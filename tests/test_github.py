"""Isolated tests. OAuth, GitHub and project contents are simulated."""

import asyncio
import base64
import hashlib
import os
import re
import runpy
import tempfile
from html import unescape
from pathlib import Path
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit

import github_auth as auth
import httpx
from projects import ProjectError, analyze, eligible, repository
from server import mcp


def test_setup():
    helper = runpy.run_path("setup-github")
    manifest = helper["manifest"]()
    assert manifest["url"] == auth.SITE
    assert manifest["hook_attributes"] == {"url": auth.SITE + "/github/webhook", "active": False}
    assert manifest["callback_urls"] == [auth.CALLBACK]
    assert manifest["default_permissions"] == {"contents": "read"}
    with tempfile.TemporaryDirectory() as tmp, patch("subprocess.run") as run:
        target = Path(tmp, ".env")
        with patch.dict(helper["activate"].__globals__, {"ENV": target}):
            helper["activate"]({"slug": "archive", "client_id": "ABC", "client_secret": "test"})
            assert (os.stat(target).st_mode & 0o777) == 0o600
            assert "GITHUB_CLIENT_ID=ABC" in target.read_text()
            key = target.read_text().split("READER_ENCRYPTION_KEY=")[1].strip()
            assert len(base64.urlsafe_b64decode(key)) == 32
            assert run.call_count == 1


def test_scanner():
    items = [
        {"path": path, "type": "blob", "mode": "100644", "size": 500}
        for path in [
            "src/main.py",
            "node_modules/thing/index.js",
            ".env",
            "vendor/db.py",
            "package.json",
        ]
    ]
    files = eligible(items)
    assert [x["path"] for x in files] == ["package.json", "src/main.py"]
    tags, ev, _, _ = analyze(
        {"src/main.py": "from flask import request\n# docker sqlalchemy\nimport sqlite3"}, files
    )
    assert "flask" in tags and "docker" not in tags and "sqlalchemy" not in tags
    assert ev["sqlite"][0]["line"] == 3
    for bad in ("https://example.com/org/project", "org/..", "org/repo?token=foo", "org/repo/.git"):
        try:
            repository(bad)
        except ProjectError:
            continue
        raise AssertionError(bad)


async def test_oauth():
    auth.CLIENT_ID = "test-client"
    auth.CLIENT_SECRET = "test-secret"
    auth.SLUG = "test-app"
    auth.sessions.clear()
    auth.shares.clear()
    app = mcp.streamable_http_app()
    async with (
        app.router.lifespan_context(app),
        httpx.AsyncClient(transport=httpx.ASGITransport(app=app), base_url=auth.SITE) as web,
    ):
        start = await web.get("/github/login")
        q = parse_qs(urlsplit(start.headers["location"]).query)
        assert q["redirect_uri"] == [auth.CALLBACK] and q["code_challenge_method"] == ["S256"]
        assert "test-secret" not in str(start.headers)
        assert "denied" in (await web.get("/github/callback?state=wrong&code=wrong")).headers["location"]

        def provider(req):
            if req.url.path == "/login/oauth/access_token":
                body = parse_qs(req.content.decode())
                digest = hashlib.sha256(body["code_verifier"][0].encode()).digest()
                assert base64.urlsafe_b64encode(digest).decode().rstrip("=") == q["code_challenge"][0]
                assert body["client_secret"] == ["test-secret"]
                return httpx.Response(200, json={"access_token": "fake-private-credential"})
            assert req.url.path == "/user"
            assert req.headers["authorization"] == "Bearer fake-private-credential"
            return httpx.Response(200, json={"login": "user", "id": 3245})

        real_client = httpx.AsyncClient
        callback = "/github/callback?state=" + q["state"][0] + "&code=test"
        with patch(
            "github_auth.httpx.AsyncClient",
            side_effect=lambda **kw: real_client(transport=httpx.MockTransport(provider), **kw),
        ):
            done = await web.get(callback)
        assert done.headers["location"] == auth.SITE + "/#projects"
        assert "fake-private" not in str(done.headers)
        assert "HttpOnly" in done.headers["set-cookie"] and "Secure" in done.headers["set-cookie"]
        assert "denied" in (await web.get(callback)).headers["location"]
        with patch("github_auth.repositories", return_value=[]):
            assert "@user" in (await web.get("/github/panel")).text
        assert (
            await web.post("/github/scan", headers={"Origin": "https://example.com"})
        ).status_code == 403
        origin = {"Origin": auth.SITE}
        fake = {
            "repository": "owner/project",
            "tree_sha": "123456789",
            "files_read": 1,
            "eligible_files": 1,
            "tree_truncated": False,
            "technologies": ["python"],
            "recommendations": [],
        }
        with patch("github_auth.scan", return_value=fake) as scanner:
            response = await web.post("/github/scan", headers=origin, content="owner/project")
            scanner.assert_awaited_once_with("owner/project", "fake-private-credential")
            assert (
                "no-store" in response.headers["cache-control"] and "fake-private" not in response.text
            )
        key_page = await web.post("/github/share", headers=origin)
        key = re.search('value="(report_[^"]+)"', unescape(key_page.text))[1]

        async def report(bearer):
            reply = await web.post(
                "/mcp",
                headers={
                    "Authorization": "Bearer " + bearer,
                    "Accept": "application/json, text/event-stream",
                },
                json={
                    "jsonrpc": "2.0",
                    "id": 1,
                    "method": "tools/call",
                    "params": {"name": "project_report", "arguments": {}},
                },
            )
            return reply.json()["result"]

        assert (await report("wrong"))["isError"]
        assert (await report(key))["structuredContent"] == fake
        await web.post("/github/revoke", headers=origin)
        assert (await report(key))["isError"]
        await web.post("/github/logout", headers=origin)
        assert not auth.sessions and not auth.shares
        assert "@user" not in (await web.get("/github/panel")).text


if __name__ == "__main__":
    test_setup()
    test_scanner()
    asyncio.run(test_oauth())
    print("Setup, repository, PKCE, state, session, sharing and revocation checks passed.")
