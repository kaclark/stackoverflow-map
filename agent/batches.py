"""User-initiated repository scans, with optional per-account snapshots."""

import asyncio
from html import escape as e

from projects import GitHubLimit, ProjectError, scan, scan_slots

running = {}


def stop(user):
    batch = user.get("batch")
    if batch and batch["active"]:
        batch["active"] = False
        batch["status"] = "Scan stopped"
        batch["task"].cancel()


def start(user, authorize, save=None, incremental=False):
    uid = user["github_id"]
    if uid in running:
        raise ProjectError("A scan is already running for this GitHub account.")
    if not user.get("repositories"):
        raise ProjectError("Refresh your repositories before starting a scan.")
    if len(running) >= 4:
        raise ProjectError("The repository scanners are busy. Try again shortly.")
    names = [repo["name"] for repo in user["repositories"]]
    pushed = {r["name"]: r.get("pushed") for r in user["repositories"]}
    previous = user.get("batch", {}).get("reports", {}) if incremental else {}
    batch = user["batch"] = {
        "total": len(names),
        "active": True,
        "status": "Starting scan",
        "reports": {
            k: r
            for k, r in previous.items()
            if pushed.get(k)
            and pushed[k] == r.get("pushed")
            and r.get("commits_checked") == r.get("commits_available")
        },
        "errors": {},
    }

    async def run():
        try:
            for name in names:
                if name in batch["reports"]:
                    continue
                batch["status"] = "Scanning " + name
                while scan_slots.locked():
                    await asyncio.sleep(1)
                token = await authorize()
                if not token:
                    raise ProjectError("Sign in again to continue scanning.")
                try:
                    report = await scan(name, token)
                    report["pushed"] = pushed[name]
                    batch["reports"][name] = report
                except GitHubLimit:
                    raise
                except ProjectError as err:
                    batch["errors"][name] = str(err)
                except Exception:
                    batch["errors"][name] = "Could not analyze this repository. Try a single scan."
                if save:
                    save(name, batch["reports"].get(name) or batch["errors"].get(name))
            batch["status"] = "Scan complete"
        except ProjectError as err:
            batch["status"] = "Scan stopped. " + str(err)
        except Exception:
            batch["status"] = "Scan interrupted. Check your connection and try again."
        finally:
            batch["active"] = False

    def finish(task):
        running.pop(uid, None)
        batch.pop("task", None)

    task = asyncio.create_task(run())
    running[uid] = batch["task"] = task
    task.add_done_callback(finish)


def progress(user):
    batch = user.get("batch")
    count = len(user.get("repositories", []))
    output = []
    if batch:
        reports, errors = batch["reports"], batch["errors"]
        done, total = len(reports) + len(errors), batch["total"]
        output.append(f"""<section class="batchSummary">
        <strong role="status">{e(batch["status"])}</strong>
        <progress aria-label="Repository scan progress" value="{done}" max="{total}"></progress>
        <span>{done} of {total} checked · {len(reports)} reports · {len(errors)} skipped</span>""")
        if batch["active"]:
            output.append(
                '<button class="btn" id="batchRunning" data-action="stop-scan">Stop scan</button>'
            )
        output.append("</section>")
        if done:
            output.append('<div class="repoResults">')
            for name, report in reports.items():
                output.append(f"""<div class="repoRow"><div><strong>{e(name)}</strong>
                    <small>{len(report["recommendations"]) + len(report.get("file_recommendations", []))} suggested topics</small></div>
                    <button class="btn" data-action="view-report" data-value="{e(name)}">View report</button></div>""")
            for name, reason in errors.items():
                output.append(
                    f'<div class="repoRow"><div><strong>{e(name)}</strong><small>{e(reason)}</small></div></div>'
                )
            output.append("</div>")
    if count and not (batch and batch["active"]):
        output.append(f"""<div class="batchStart">
        <button class="btn primary" data-action="scan-all">Scan all {count} repositories</button>
        <small>Reads up to 32 files per project, including private repositories. {"Reports are saved to your reader account." if "name" in user else "Results stay in this session."}</small></div>""")
    return "".join(output)


def picker(user, collapsed=False):
    items = user.get("repositories", [])
    rows = []
    for repo in items:
        name = e(repo["name"])
        labels = ["Private" if repo["private"] else "Public"]
        if repo["archived"]:
            labels.append("Archived")
        if repo["language"]:
            labels.append(e(repo["language"]))
        if repo["pushed"]:
            labels.append("Pushed " + e(repo["pushed"][:10]))
        search = e((repo["name"] + " " + repo["language"]).lower())
        rows.append(f"""<div class="repoRow" data-search="{search}">
          <div><strong>{name}</strong><small>{" · ".join(labels)}</small></div>
          <button class="btn" data-action="scan" data-value="{name}" aria-label="Scan {name}">Scan</button></div>""")
    hint = ""
    if not items:
        hint = (
            '<p class="hint">'
            + e(
                user.get("repo_error")
                or "Grant the app repository access on GitHub, then refresh this list."
            )
            + "</p>"
        )
    field = (
        """<input id="repoFilter" data-input="filter-repos" type="search" maxlength="140"
        aria-label="Filter repositories" placeholder="Filter by name, owner or language" autocomplete="off">"""
        if items
        else ""
    )
    return f"""<section class="catalog">
    <div class="repoHeading"><h2>Your repositories <span>{len(items)}</span></h2>
        <button class="btn" data-action="retry">Refresh list</button></div>
    {hint}<div id="batch">{progress(user)}</div>
    <details {"open" if not collapsed else ""}><summary>Choose a repository</summary>{field}
    <div id="repoList">{"".join(rows)}</div>
    <p class="hint hidden" id="noRepos">No matching repositories.</p></details></section>"""
