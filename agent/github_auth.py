"""GitHub App authorization. Account links survive sign-out, reader reports are encrypted at rest."""

import asyncio
import base64
import hashlib
import os
import re
import secrets
import time
from html import escape as e
from urllib.parse import parse_qs, urlencode

import accounts
import batches
import file_matches
import httpx
from archive import SITE
from cachetools import TTLCache
from cryptography.fernet import InvalidToken
from projects import ProjectError, repositories, scan
from starlette.responses import HTMLResponse, PlainTextResponse, RedirectResponse

CLIENT_ID = os.getenv("GITHUB_CLIENT_ID", "")
CLIENT_SECRET = os.getenv("GITHUB_CLIENT_SECRET", "")
SLUG = os.getenv("GITHUB_APP_SLUG", "")
CALLBACK = SITE + "/github/callback"
SESSION = "__Host-stack-reader"
STATE = "__Host-stack-state"
store = accounts.configured()
sessions = TTLCache(500, 3600)
pending = TTLCache(1000, 600)
shares = TTLCache(500, 1800)
attempts = TTLCache(2048, 60)
refresh_locks = [asyncio.Lock() for _ in range(32)]
HEADERS = {
    "Cache-Control": "private, no-store",
    "Referrer-Policy": "no-referrer",
    "X-Content-Type-Options": "nosniff",
    "Content-Security-Policy": "default-src 'none'; frame-ancestors 'none'",
}
SIGNIN = SITE + "/github/sign-in"


def enabled():
    return bool(CLIENT_ID and CLIENT_SECRET and re.fullmatch("[a-z0-9-]+", SLUG))


def production(req):
    return req.headers.get("host", "") == SITE[8:]


def cookie(response, name, token, ttl):
    response.set_cookie(name, token, max_age=ttl, secure=True, httponly=True, samesite="lax", path="/")


def redirect(where):
    return RedirectResponse(where, status_code=303, headers=HEADERS)


def local(sid):
    return store.reader(sid) if store and sid else None


def current(sid):
    account = local(sid)
    user = sessions.get(sid)
    if account:
        if not user or user.get("github_id") != account["github_id"]:
            user = {"name": account["name"], "github_id": account["github_id"]}
            sessions[sid] = user
        user["login"] = account["github_login"]
        return user
    return user if user and "name" not in user else None


def revoke(sid):
    user = sessions.pop(sid, None)
    if user:
        batches.stop(user)
        shares.pop(user.get("key"), None)
    if store:
        store.signout(sid)


async def me(req):
    user = current(req.cookies.get(SESSION)) if production(req) else None
    return PlainTextResponse((user.get("name") or "@" + user["login"]) if user else "", headers=HEADERS)


def sign_form(connect, error="", status=200):
    headers = {
        **HEADERS,
        "Referrer-Policy": "same-origin",
        "Content-Security-Policy": "default-src 'none'; style-src 'self'; font-src 'self'; img-src 'self'; form-action 'self' https://github.com; frame-ancestors 'none'; base-uri 'none'",
    }
    return HTMLResponse(
        f"""<!doctype html><html lang="en"><head><meta charset="utf-8">
    <meta name="viewport" content="width=device-width,initial-scale=1">
    <title>Sign in · Stack Overflow Archive</title><link rel="stylesheet" href="/style.css"></head>
    <body class="sign-page"><main><div class="brand"><a href="/"><img src="/logo.svg" alt=""><span>stack<b>overflow</b></span></a></div>
    <h1>Sign in to the archive</h1><p>Use your reader account to keep your GitHub connection across devices.</p>
    {('<p role="alert">' + e(error) + "</p>") if error else ""}
    <form method="post" action="/github/sign-in">
    <label>Username<input name="username" required autocomplete="username" maxlength="40" autocapitalize="none" autofocus></label>
    <label>Password<input name="password" type="password" required autocomplete="current-password" maxlength="256"></label>
    {('<label class="connect"><input type="checkbox" name="connect" value="yes" ' + ("checked" if connect else "") + "> Connect GitHub if it isn’t linked yet</label>") if enabled() else ""}
    <button class="btn primary">Sign in</button></form>
    <a href="/#projects">Back to GitHub projects</a></main></body></html>""",
        status_code=status,
        headers=headers,
    )


async def sign_in(req):
    if not production(req):
        return redirect(SIGNIN)
    if not store:
        return PlainTextResponse("Local accounts are not enabled.", 503, headers=HEADERS)
    if req.method == "GET":
        account = local(req.cookies.get(SESSION))
        connect = req.query_params.get("connect") == "1"
        if account:
            return redirect(
                SITE + ("/github/login" if connect and not account["github_id"] else "/#projects")
            )
        return sign_form(connect)
    if req.headers.get("origin") != SITE or not req.headers.get("content-type", "").startswith(
        "application/x-www-form-urlencoded"
    ):
        return PlainTextResponse("Invalid sign-in request", 403, headers=HEADERS)
    try:
        form = parse_qs((await req.body()).decode(), max_num_fields=4)
    except ValueError:
        return sign_form(False, "Check the sign-in fields.", 400)
    name = form.get("username", [""])[0].strip().lower()[:40]
    password = form.get("password", [""])[0]
    connect = enabled() and form.get("connect") == ["yes"]
    if attempts.get(name, 0) >= 8:
        return sign_form(connect, "Too many attempts. Try again in a minute.", 429)
    attempts[name] = attempts.get(name, 0) + 1
    sid = await store.authenticate(name, password) if 0 < len(password) <= 256 else None
    if not sid:
        return sign_form(connect, "Incorrect username or password.", 401)
    attempts.pop(name, None)
    old = req.cookies.get(SESSION)
    guest = current(old)
    if (
        connect
        and not local(sid)["github_id"]
        and guest
        and "name" not in guest
        and guest.get("github_id")
    ):
        store.link(sid, guest["github_id"], guest["login"], guest["credentials"])
    revoke(old)
    response = redirect(
        SITE + ("/github/login" if connect and not local(sid)["github_id"] else "/#projects")
    )
    cookie(response, SESSION, sid, accounts.SESSION_TTL)
    return response


async def login(req):
    if not production(req) or not enabled():
        return redirect(SITE + "/#projects")
    state = secrets.token_urlsafe(32)
    verifier = secrets.token_urlsafe(48)
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).decode().rstrip("=")
    sid = req.cookies.get(SESSION)
    # A link callback must arrive in the same authenticated reader session.
    pending[state] = (verifier, accounts.digest(sid) if sid and local(sid) else None)
    args = urlencode(
        {
            "client_id": CLIENT_ID,
            "redirect_uri": CALLBACK,
            "state": state,
            "code_challenge": challenge,
            "code_challenge_method": "S256",
        }
    )
    response = redirect("https://github.com/login/oauth/authorize?" + args)
    cookie(response, STATE, state, 600)
    return response


async def exchange(**fields):
    async with httpx.AsyncClient(
        timeout=12, headers={"Accept": "application/json"}, trust_env=False
    ) as client:
        response = await client.post(
            "https://github.com/login/oauth/access_token",
            data={"client_id": CLIENT_ID, "client_secret": CLIENT_SECRET, **fields},
        )
        response.raise_for_status()
        data = response.json()
        token = data["access_token"]
        profile = await client.get(
            "https://api.github.com/user", headers={"Authorization": "Bearer " + token}
        )
        profile.raise_for_status()
        identity = profile.json()
        creds = {
            "token": token,
            "refresh": data.get("refresh_token"),
            "expires": int(time.time()) + int(data["expires_in"]) if data.get("expires_in") else None,
        }
        return str(identity["id"]), identity["login"], creds


async def callback(req):
    state = req.query_params.get("state", "")
    code = req.query_params.get("code", "")
    denied = SITE + "/#projects/denied"
    if (
        not production(req)
        or not enabled()
        or not state
        or not state.isascii()
        or not secrets.compare_digest(req.cookies.get(STATE, "").encode(), state.encode())
        or not (flow := pending.pop(state, None))
        or not code
    ):
        return redirect(denied)
    verifier, expected = flow
    sid = req.cookies.get(SESSION)
    if (accounts.digest(sid) if sid and local(sid) else None) != expected:
        return redirect(denied)
    try:
        uid, login_name, credentials = await exchange(
            code=code, redirect_uri=CALLBACK, code_verifier=verifier
        )
    except (httpx.HTTPError, KeyError, ValueError, TypeError):
        return redirect(denied)
    response = redirect(SITE + "/#projects")
    if expected:
        if not store.link(sid, uid, login_name, credentials):
            return redirect(SITE + "/#projects/conflict")
    else:
        revoke(sid)
        sid = secrets.token_urlsafe(32)
        sessions[sid] = {"login": login_name, "github_id": uid, "credentials": credentials}
        cookie(response, SESSION, sid, 3600)
    cookie(response, STATE, "", 0)
    return response


async def access_token(sid, user):
    if not user or not user.get("login"):
        return None
    if "name" not in user:
        return user["credentials"]["token"]
    async with refresh_locks[hash(user["name"]) % len(refresh_locks)]:
        reader = local(sid)
        error = ProjectError("Please reconnect GitHub to renew repository access.")
        if not reader or reader["github_id"] != user["github_id"]:
            raise error
        try:
            credentials = store.credentials(reader)
            if not credentials:
                raise error
            if credentials["expires"] and credentials["expires"] < time.time() + 300:
                if not credentials["refresh"]:
                    raise error
                uid, login, credentials = await exchange(
                    grant_type="refresh_token", refresh_token=credentials["refresh"]
                )
                if uid != reader["github_id"] or not local(sid) or local(sid)["github_id"] != uid:
                    raise error
                if not store.link(sid, uid, login, credentials):
                    raise error
            return credentials["token"]
        except (InvalidToken, httpx.HTTPError, ValueError, TypeError, KeyError):
            raise error from None


def saved_batch(data):
    return {
        "status": "Saved scans",
        "total": len(data),
        "active": False,
        "reports": {k: v for k, v in data.items() if isinstance(v, dict)},
        "errors": {k: v for k, v in data.items() if isinstance(v, str)},
    }


def save_result(user, repo, result):
    if store and user.get("name") and user.get("github_id"):
        store.reports(user, {repo: result})


async def load_projects(sid, user):
    """Validate GitHub access before restoring any private saved reports."""
    try:
        listing = await repositories(await access_token(sid, user))
        if current(sid) is not user:
            return False
        user["repositories"] = listing
        user.pop("repo_error", None)
        user["checked_at"] = time.monotonic()
        allowed = {r["name"] for r in listing}
        if user.get("report", {}).get("repository") not in allowed:
            shares.pop(user.pop("key", None), None)
            user.pop("report", None)
        if not user.get("batch", {}).get("active"):
            if store and user.get("name"):
                data = store.reports(user)
                if data.keys() - allowed:
                    data = store.reports(user, {}, allowed)
                if data:
                    user["batch"] = saved_batch(data)
                else:
                    user.pop("batch", None)
            elif batch := user.get("batch"):
                for field in ("reports", "errors"):
                    batch[field] = {n: v for n, v in batch[field].items() if n in allowed}
        return True
    except ProjectError as err:
        user["repositories"] = []
        user["repo_error"] = str(err)
        return False


def evidence_links(row):
    links = []
    for x in row["evidence"]:
        label = e(x["path"]) + (f":{int(x['line'])}" if x.get("line") else "")
        if x.get("url", "").startswith("https://github.com/"):
            links.append(f"""<a class="originLink" rel="noreferrer" target="_blank" href="{e(x["url"])}">
            <span>{e(x["kind"])}</span><code>{label}</code><b aria-hidden="true">↗</b></a>""")
        else:
            links.append(f"<code>{label}</code>")
    return "".join(links)


def context_card(repo, row):
    commit = ""
    if rev := row.get("commit_sha"):
        commit = f' · <a class="commitLink" target="_blank" rel="noreferrer" href="https://github.com/{e(repo)}/commit/{e(rev)}">{e(rev[:8])} ↗</a>'
    explanations = "".join(
        f"<p>{e(item['reason'])}</p>{evidence_links(item)}" for item in file_matches.split(row)
    )
    return f"""<div class="matchContext"><strong>Why this matched</strong>
    <span class="matchRepo">{e(repo)}{commit}</span>
    {explanations}</div>"""


def feed_view(user, message=""):
    connected = user and user.get("login")
    batch = user.get("batch", {}) if connected else {}
    reports = batch.get("reports", {})
    entries = [(repo, q) for repo, r in reports.items() for q in r.get("feed", [])]
    entries.sort(key=lambda entry: entry[1]["committed_at"], reverse=True)
    choices = sorted({repo for repo, q in entries})
    personal = any(row.get("author_id") == user["github_id"] for _, row in entries)
    result = ['<div class="feedHead"><div><small>GITHUB  /  FOR YOU</small><h1>Commit feed</h1></div>']
    if connected and batch.get("active"):
        done = len(reports) + len(batch["errors"])
        result.append(
            f'<a id="updatingFeed" href="#projects" class="btn">Scanning {done} of {batch["total"]} →</a>'
        )
    elif connected:
        result.append('<button data-action="refresh-feed" class="btn primary">Refresh feed</button>')
    else:
        result.append('<a class="btn primary" href="#projects">Connect GitHub</a>')
    result.append(
        "</div><p>Questions matched to lines added in the last three commits on each scanned default branch. Refresh to check for new pushes across your connected repositories.</p>"
    )
    if not connected:
        result.append(
            "<p>" + e(message or "Connect GitHub and scan a repository to build your feed.") + "</p>"
        )
    elif message or user.get("repo_error"):
        result.append('<p role="alert">' + e(message or user["repo_error"]) + "</p>")
    elif not entries:
        result.append(
            "<p>Refresh to scan your accessible repositories, including private ones. Only changes with matching topics appear here.</p>"
        )
    if connected and batch and not batch.get("active"):
        checked = sum(r.get("commits_checked", 0) for r in reports.values())
        missing = sum(
            r.get("commits_available", 0) - r.get("commits_checked", 0) for r in reports.values()
        )
        coverage = f"{checked} commits checked · {len(reports)} repositories"
        if missing:
            coverage += f" · {missing} commits unavailable"
        if batch.get("errors"):
            coverage += f" · {len(batch['errors'])} repositories skipped"
        result.append('<small class="feedCoverage">' + coverage + "</small>")
        if batch["status"].startswith(("Scan stopped", "Scan interrupted")):
            result.append('<p role="alert">' + e(batch["status"]) + "</p>")
    if connected:
        result.append('<a class="feedProjects" href="#projects">Manage scans →</a>')
    if entries:
        result.append('<button class="btn mapFeed" data-action="map-feed">Map this feed ↗</button>')
        opts = "".join(f'<option value="{e(repo)}">{e(repo)}</option>' for repo in choices)
        result.append(f"""<div class="feedControls">
        <select id="feedScope" data-input="feed-filter" aria-label="Commit author">
        <option value="all">All contributors</option><option value="mine" {"selected" if personal else ""}>My commits</option></select>
        <select id="feedRepo" data-input="feed-filter" aria-label="Feed repository"><option value="">All repositories</option>{opts}</select>
        <span id="feedCount" role="status"></span></div>
        <p class="hidden" id="emptyFilter">No matches for this selection. Try all contributors or another repository.</p><div id="feedItems">""")
        for repo, row in entries:
            mine = row.get("author_id") == user["github_id"]
            date = e(row["committed_at"][:10])
            solved = " · Accepted answer" if row["solved"] else ""
            result.append(f"""<article data-id="{int(row["id"])}" data-repo="{e(repo)}" data-mine="{int(mine)}">
              <div class="feedStamp"><span>{date}</span> {"· Your commit" if mine else ""} <b>{e(row["topic"])}</b></div>
              <a class="feedTitle" href="#topic/{int(row["id"])}">{e(row["title"])}</a>
              <small>{row["votes"]:,} votes{solved}</small>
              {context_card(repo, row)}
              <button class="mapChange" data-action="map-change" data-value="{int(row["id"])}">Show on map ↗</button></article>""")
        result.append("</div>")
    return HTMLResponse("".join(result), headers=HEADERS)


def report_view(report):
    name = e(report["repository"])
    result = [
        f'<div class="report"><h2>{name}</h2>',
        f"<p>Read {report['files_read']} of {report['eligible_files']} eligible files on the default branch. "
        f"Snapshot <code>{e(report.get('commit_sha', report['tree_sha'])[:9])}</code>.</p>",
    ]
    if report["tree_truncated"]:
        result.append("<p>GitHub returned a partial file tree.</p>")
    result.append(
        '<div class="tags">'
        + "".join(
            f'<a class="tag" href="#tag/{t.replace("#", "%23").replace("+", "%2B")}">{t}</a>'
            for t in report["technologies"]
        )
        + "</div>"
    )
    if report.get("commits_checked"):
        result.append(
            f'<p class="reportCommits">{report["commits_checked"]} of {report["commits_available"]} recent commits checked · <a href="#feed">Open commit feed →</a></p>'
        )
    if report.get("file_version") and report.get("commits_checked"):
        result.append(
            '<button class="btn reportFiles" data-action="report-files">Browse files &amp; posts →</button>'
        )
    for index, r in enumerate(report["recommendations"] + report.get("file_recommendations", []), 1):
        label = (
            "Code pattern"
            if r.get("match_type") == "code_pattern"
            else "Topic only"
            if r.get("match_type") == "tag_only"
            else "Shared terms"
        )
        result.append(f"""<article class="recommendation" data-id="{int(r["id"])}"><small>{e(r["topic"])} · {r["votes"]:,} votes · {label}</small>
            <a data-action="report-question" data-value="{index}" href="#topic/{int(r["id"])}">{e(r["title"])}</a>
            {context_card(report["repository"], r)}</article>""")
    return "".join(result) + "</div>"


def panel(user, report=None, message="", share_key=""):
    linked = bool(user and user.get("login"))
    controls = []
    if user and "name" in user:
        controls.append(f"<strong>Signed in as {e(user['name'])}</strong>")
    if linked:
        controls.append(f"<span>GitHub · @{e(user['login'])}</span>")
        controls.append(
            f'<a class="btn" data-action="grant" target="_blank" rel="noreferrer" href="https://github.com/apps/{SLUG}/installations/new">Grant repository access ↗</a>'
        )
        if "name" in user:
            controls.append(f'<a href="{SITE}/github/login" class="btn">Reconnect GitHub</a>')
            controls.append('<button data-action="unlink" class="btn">Unlink GitHub</button>')
        elif store:
            controls.append(f'<a href="{SIGNIN}?connect=1" class="btn">Save to reader account</a>')
    elif enabled():
        label = "Connect GitHub" if user else "Sign in with GitHub"
        controls.append(f'<a class="btn sign" href="{SITE}/github/login">{label}</a>')
    else:
        controls.append(
            '<p class="notice">Public projects are available. The site owner still needs to configure GitHub sign-in for private projects.</p>'
        )
    if user:
        controls.append('<button data-action="logout" class="btn">Sign out</button>')
    elif store:
        controls.insert(0, f'<a class="btn primary" href="{SIGNIN}?connect=1">Reader sign-in</a>')
    auth = '<div class="actions">' + "".join(controls) + "</div>"
    if user and not report:
        report = user.get("report")
    repo = e(report["repository"]) if report else ""
    output = f"""<h1>GitHub projects</h1>
        <p>Find Stack Overflow discussions for the languages and libraries in your repository.</p>
        {auth}"""
    if message:
        output += '<p role="alert" class="notice">' + e(message) + "</p>"
    if linked:
        output += '<a class="feedLaunch" href="#feed">Explore my commit feed →</a>'
        output += ' <a class="feedLaunch" href="#atlas/files">Browse files &amp; posts →</a>'
        output += batches.picker(user, bool(report or user.get("batch")))
    output += f'''<form data-action="scan" id="scan"><input aria-label="GitHub repository" maxlength="180" required
        placeholder="owner/repository" value="{repo}" autocomplete="off" spellcheck="false">
        <button class="btn primary">Scan project</button></form>
        <p class="hint">The scanner reads up to {32 if linked else 7} source files and manifests from GitHub.
        It never runs your code. Signed-in scans also check additions in up to three recent commits.</p>'''
    if report:
        if user:
            output += """<div class="sharing"><p>Let an agent read this report, including file paths, commit references and feed matches, for 30 minutes.</p>"""
            if share_key:
                output += f'''<label>MCP bearer key for this report<input aria-label="Report key" readonly value="{share_key}"></label>
                    <button data-action="revoke" class="btn">Revoke key</button>'''
            elif user.get("key") in shares:
                output += '<button data-action="revoke" class="btn">Revoke report key</button>'
            else:
                output += '<button data-action="share-report" class="btn">Create report key</button>'
            output += "</div>"
        output += report_view(report)
    return HTMLResponse(output, headers=HEADERS)


async def project_page(req):
    sid = req.cookies.get(SESSION) if production(req) else None
    user = current(sid)
    action = req.url.path.rsplit("/", 1)[1]
    if req.method == "GET":
        if action == "progress":
            if not user or not user.get("login"):
                return HTMLResponse(
                    "Sign in again to see scan progress.", status_code=401, headers=HEADERS
                )
            return HTMLResponse(batches.progress(user), headers=HEADERS)
        if user and user.get("login"):
            if action != "feed" or time.monotonic() - user.get("checked_at", -100) > 60:
                ok = await load_projects(sid, user)
                if current(sid) is not user:
                    user = current(sid)
                elif not ok:
                    return (
                        feed_view(None, user["repo_error"])
                        if action == "feed"
                        else panel(
                            {"name": user["name"]} if "name" in user else None,
                            message=user["repo_error"],
                        )
                    )
        if action == "feed":
            return feed_view(user)
        return panel(
            user,
            message="Sign-in didn’t complete. Please try again."
            if req.query_params.get("denied")
            else "This GitHub identity or reader account is linked elsewhere. Unlink it first."
            if req.query_params.get("conflict")
            else "",
        )
    if req.headers.get("origin") not in {SITE, "http://localhost:6677", "http://127.0.0.1:6677"} or (
        user and req.headers.get("origin") != SITE
    ):
        return PlainTextResponse("Invalid origin", 403, headers=HEADERS)
    if action in ("scan-all", "refresh-feed", "stop", "result"):
        if not user or not user.get("login"):
            if action == "refresh-feed":
                return feed_view(None)
            return panel(user, message="Connect GitHub to scan your repositories.")
        if action == "stop":
            batches.stop(user)
        elif action in ("scan-all", "refresh-feed"):
            refresh = action == "refresh-feed"
            if refresh and not await load_projects(sid, user):
                return feed_view(None, user.get("repo_error", "Reconnect GitHub."))

            async def authorize():
                if current(sid) is not user:
                    raise ProjectError("Session expired.")
                return await access_token(sid, user)

            try:
                batches.start(
                    user, authorize, lambda name, result: save_result(user, name, result), refresh
                )
                shares.pop(user.pop("key", None), None)
                user.pop("report", None)
                if refresh:
                    return feed_view(user)
            except ProjectError as err:
                return feed_view(user, str(err)) if refresh else panel(user, message=str(err))
        else:
            name = (await req.body()).decode("utf-8", "replace")
            report = user.get("batch", {}).get("reports", {}).get(name)
            if not report:
                return panel(user, message="Report unavailable. Refresh the projects page.")
            shares.pop(user.pop("key", None), None)
            user["report"] = report
        return panel(user)
    if action == "unlink":
        reader = local(sid)
        if not reader:
            return panel(user, message="Sign in to your reader account first.")
        store.unlink(reader["name"])
        for key, other in list(sessions.items()):
            if other.get("name") == reader["name"]:
                batches.stop(other)
                shares.pop(other.get("key"), None)
                sessions.pop(key, None)
        return panel(current(sid), message="GitHub unlinked. Your reader account remains signed in.")
    if action == "logout":
        revoke(sid)
        result = panel(None)
        cookie(result, SESSION, "", 0)
        return result
    if action in ("share", "revoke"):
        if not user or not user.get("report"):
            return panel(user, message="Sign in and scan a project first.")
        shares.pop(user.pop("key", None), None)
        if action == "revoke":
            return panel(user)
        key = "report_" + secrets.token_urlsafe(32)
        shares[key] = sid
        user["key"] = key
        return panel(user, share_key=key)
    try:
        repo = (await req.body()).decode("utf-8", "replace")
        if len(repo) > 180:
            raise ProjectError("Repository name too long.")
        report = await scan(repo, await access_token(sid, user))
        if user:
            if current(sid) is not user:
                return panel(current(sid))
            shares.pop(user.pop("key", None), None)
            user["report"] = report
            name = report["repository"]
            info = next((r for r in user.get("repositories", []) if r["name"] == name), None)
            if info:
                report["pushed"] = info.get("pushed")
                save_result(user, name, report)
            batch = user.setdefault("batch", saved_batch({}))
            if not batch["active"]:
                batch["reports"][name] = report
                batch["errors"].pop(name, None)
                batch["total"] = len(batch["reports"]) + len(batch["errors"])
        return panel(user, report)
    except ProjectError as err:
        return panel(user, message=str(err))


def shared_report(header):
    prefix = "Bearer report_"
    if not header.startswith(prefix):
        return None
    sid = shares.get(header[7:])
    user = current(sid) if sid else None
    if not user or user.get("key") != header[7:]:
        return None
    return user.get("report")


async def atlas(req):
    """Only return scan evidence for this browser, without changing the selected report."""
    sid = req.cookies.get(SESSION) if production(req) else None
    user = current(sid)
    if (
        user
        and user.get("name")
        and user.get("login")
        and time.monotonic() - user.get("checked_at", -100) > 60
    ):
        if not await load_projects(sid, user):
            return PlainTextResponse("", status_code=503, headers=HEADERS)
    if not user:
        return PlainTextResponse("", headers=HEADERS)
    reports = dict(user.get("batch", {}).get("reports", {}))
    if report := user.get("report"):
        reports.setdefault(report["repository"], report)
    lines = []
    if skipped := len(user.get("batch", {}).get("errors", {})):
        lines.append(f"!skipped\t{skipped}")
    detailed = req.query_params.get("activity") == "1"
    rows = [(repo, r) for repo, report in reports.items() for r in report["recommendations"]]
    if detailed:
        commits = [(repo, r) for repo, report in reports.items() for r in report.get("feed", [])]
        commits.sort(key=lambda item: item[1]["committed_at"], reverse=True)
        rows = commits + rows
        lines.append(
            f"!coverage\t{sum(r.get('commits_checked', 0) for r in reports.values())}\t{len(reports)}"
        )
    if detailed and req.query_params.get("files") == "1":
        rows.extend(
            (repo, r) for repo, report in reports.items() for r in report.get("file_recommendations", [])
        )
        rows = [(repo, item) for repo, row in rows for item in file_matches.split(row)]
    for repo, r in rows:
        fields = []
        if detailed:
            rev = r.get("commit_sha", "")
            source = "scan" if not rev else "mine" if r.get("author_id") == user["github_id"] else "team"
            fields = [
                "!match",
                source,
                rev,
                r.get("committed_at", "")[:10],
                r.get("topic", ""),
                ", ".join(r.get("matched_terms", [])),
                str(r.get("votes", 0)),
                "1" if r.get("solved") else "0",
                str(r.get("additions", 0)),
                str(r.get("deletions", 0)),
            ]
        if detailed and r.get("file"):
            fields[0] = "!file"
            fields.extend([r["file"], r["level"]])
        fields.extend([repo, str(r["id"]), r["reason"]])
        for x in r["evidence"]:
            fields.append(x["path"] + (f":{x['line']}" if "line" in x else ""))
            if x.get("url"):
                fields.extend([x["url"], x["kind"]])
        lines.append(
            "\t".join(field.replace("\t", " ").replace("\r", " ").replace("\n", " ") for field in fields)
        )

    return PlainTextResponse("\n".join(lines), headers=HEADERS)


def routes(mcp):
    mcp.custom_route("/github/feed", methods=["GET"])(project_page)
    mcp.custom_route("/github/atlas", methods=["GET"])(atlas)
    mcp.custom_route("/github/login", methods=["GET"])(login)
    mcp.custom_route("/github/callback", methods=["GET"])(callback)
    mcp.custom_route("/github/panel", methods=["GET"])(project_page)
    mcp.custom_route("/github/progress", methods=["GET"])(project_page)
    mcp.custom_route("/github/sign-in", methods=["GET", "POST"])(sign_in)
    mcp.custom_route("/github/me", methods=["GET"])(me)
    for action in (
        "scan",
        "scan-all",
        "refresh-feed",
        "result",
        "stop",
        "logout",
        "share",
        "revoke",
        "unlink",
    ):
        mcp.custom_route("/github/" + action, methods=["POST"])(project_page)
