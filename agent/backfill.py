"""One-off rebuild for a linked reader. Emit aggregate progress only."""

import argparse
import asyncio
from collections import Counter

import accounts
import projects


async def rebuild(name):
    store = accounts.configured()
    with store.db() as db:
        reader = db.execute("SELECT name, github_id FROM accounts WHERE name=?", (name,)).fetchone()
    if not reader or not reader["github_id"]:
        raise SystemExit("Reader is not linked.")
    token = store.credentials(reader)["token"]
    repos = await projects.repositories(token)
    names = [r["name"] for r in repos]
    pushed = {r["name"]: r["pushed"] for r in repos}
    print("Authorized", len(names))
    updates = {}
    gate = asyncio.Semaphore(2)

    async def check(repo):
        async with gate:
            try:
                updates[repo] = await projects.scan(repo, token)
                updates[repo]["pushed"] = pushed[repo]
                store.reports(reader, {repo: updates[repo]})
            except projects.GitHubLimit:
                raise
            except projects.ProjectError as err:
                updates[repo] = str(err)
            print(len(updates), "checked", sum(isinstance(v, dict) for v in updates.values()), "reports")

    await asyncio.gather(*(check(repo) for repo in names))
    reports = [v for v in updates.values() if isinstance(v, dict)]
    if not reports:
        raise SystemExit("No reports produced.")
    rows = [q for r in reports for q in r["recommendations"]]
    feed = [q for r in reports for q in r["feed"]]
    assert all(
        q["reason"] and q["evidence"] and all(e["line"] and e["url"] for e in q["evidence"])
        for q in rows + feed
    )
    print(
        len(rows),
        "recommendations",
        len(feed),
        "feed entries",
        sum(q["author_id"] == reader["github_id"] for q in feed),
        "personal",
    )
    print(Counter(v for v in updates.values() if isinstance(v, str)))
    if len(store.reports(reader, updates, set(names))) != len(names):
        raise SystemExit("Account changed.")
    print("Saved.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("reader")
    asyncio.run(rebuild(parser.parse_args().reader))
