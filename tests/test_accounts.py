"""Reader sign-in, account binding and persistence with a simulated GitHub account."""

import asyncio
import tempfile
from pathlib import Path
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit

import accounts
import github_auth as auth
import httpx
from cryptography.fernet import Fernet
from server import mcp


async def authorize(web, identity):
    start = await web.get("/github/login")
    state = parse_qs(urlsplit(start.headers["location"]).query)["state"][0]
    with patch("github_auth.exchange", return_value=identity):
        result = await web.get("/github/callback", params={"state": state, "code": "fake"})
    return result.headers["location"]


async def test_accounts():
    auth.CLIENT_ID, auth.CLIENT_SECRET, auth.SLUG = "test", "test", "test"
    app = mcp.streamable_http_app()
    form = {"username": "reader", "password": "temporary-password", "connect": "yes"}
    credentials = {"token": "fake-private-access", "refresh": "fake-private-refresh", "expires": 1}
    identity = ("456", "sample", credentials)
    origin = {"Origin": auth.SITE}
    with tempfile.TemporaryDirectory() as tmp:
        path, key = Path(tmp, "test.db"), Fernet.generate_key()
        auth.store = accounts.Store(path, key)
        auth.store.provision(form["username"], form["password"])
        auth.store.provision("other", form["password"])
        async with (
            app.router.lifespan_context(app),
            httpx.AsyncClient(transport=httpx.ASGITransport(app=app), base_url=auth.SITE) as web,
        ):
            post = "/github/sign-in"
            assert (await web.post(post, data=form)).status_code == 403
            assert (
                await web.post(post, data={**form, "password": "bad"}, headers=origin)
            ).status_code == 401
            response = await web.post(post, data=form, headers=origin)
            assert response.headers["location"] == auth.SITE + "/github/login"
            for flag in ["Secure", "HttpOnly", "SameSite=lax", "Max-Age=2592000"]:
                assert flag in response.headers["set-cookie"]
            sid = web.cookies[auth.SESSION]
            assert await authorize(web, identity) == auth.SITE + "/#projects"
            raw = path.read_bytes()
            for secret in (form["password"], credentials["token"], credentials["refresh"], sid):
                assert secret.encode() not in raw
            assert b"$argon2id$" in raw
            auth.sessions.clear()
            auth.store = accounts.Store(path, key)
            assert (await web.get("/github/me")).text == "reader"
            renewed = {"token": "renewed", "refresh": "new-refresh", "expires": None}
            with patch("github_auth.exchange", return_value=("456", "sample", renewed)) as refresh:
                assert await auth.access_token(sid, auth.current(sid)) == "renewed"
                refresh.assert_awaited_once_with(
                    grant_type="refresh_token", refresh_token=credentials["refresh"]
                )
            assert auth.store.credentials(auth.local(sid)) == renewed
            await web.post("/github/logout", headers=origin)
            assert not auth.current(sid) and (await web.get("/github/me")).text == ""
            response = await web.post(post, data=form, headers=origin)
            assert response.headers["location"] == auth.SITE + "/#projects"
            with patch("github_auth.repositories", return_value=[]) as listing:
                panel = await web.get("/github/panel")
                assert "@sample" in panel.text and "no-store" in panel.headers["cache-control"]
                listing.assert_awaited_once_with("renewed")
            assert (await authorize(web, ("789", "different", renewed))).endswith("/conflict")
            start = await web.get("/github/login")
            state = parse_qs(urlsplit(start.headers["location"]).query)["state"][0]
            await web.post(post, data={**form, "username": "other"}, headers=origin)
            with patch("github_auth.exchange") as exchange:
                result = await web.get("/github/callback", params={"state": state, "code": "fake"})
                assert result.headers["location"].endswith("/denied")
                exchange.assert_not_called()
            assert (await authorize(web, identity)).endswith("/conflict")
            await web.post(post, data=form, headers=origin)
            assert (await web.post("/github/unlink")).status_code == 403
            assert auth.local(web.cookies[auth.SESSION])["github_login"] == "sample"
            await web.post("/github/unlink", headers=origin)
            assert not auth.local(web.cookies[auth.SESSION])["github_id"]
            assert (await web.get("/github/me")).text == "reader"
            auth.store.provision("reader", "different-password", reset=True)
            assert (await web.get("/github/me")).text == ""
            assert await authorize(web, identity) == auth.SITE + "/#projects"
            assert (await web.get("/github/me")).text == "@sample"
            response = await web.post(
                post, data={**form, "password": "different-password"}, headers=origin
            )
            assert response.headers["location"] == auth.SITE + "/#projects"
            assert auth.local(web.cookies[auth.SESSION])["github_id"] == "456"


if __name__ == "__main__":
    asyncio.run(test_accounts())
    print("Reader persistence, OAuth account binding, refresh, sign-out, unlink and reset passed.")
