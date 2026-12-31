"""Enrich existing recommendations at their original revisions, without changing the rankings."""

import argparse
import asyncio
import collections
import copy

import accounts
import file_matches
import projects


async def rebuild(name):
    store = accounts.configured()
    with store.db() as db:
        reader = db.execute("SELECT name,github_id FROM accounts WHERE name=?", (name,)).fetchone()
    if not reader or not reader["github_id"]:
        raise SystemExit("Reader is not linked.")
    token = store.credentials(reader)["token"]
    allowed = {r["name"] for r in await projects.repositories(token)}
    original = store.reports(reader)
    jobs = {
        repo: copy.deepcopy(r) for repo, r in original.items() if repo in allowed and isinstance(r, dict)
    }
    gate = asyncio.Semaphore(2)
    done = 0

    async def enrich(repo, report):
        nonlocal done
        async with gate:
            tree, _, texts = await projects.snapshot(repo, token, report["tree_sha"])
            if tree["sha"] != report["tree_sha"] or len(texts) < report["files_read"]:
                raise SystemExit("Could not reproduce the saved snapshot.")
            await file_matches.enrich(report, texts)
            projects.link_evidence(
                report["recommendations"] + report["file_recommendations"], repo, report["commit_sha"]
            )
            async with projects.github_client(token) as client:
                for rev in {q["commit_sha"] for q in report["feed"]}:
                    commit = await projects.github(client, f"/repos/{repo}/commits/{rev}")
                    changes, lines = projects.additions(commit.get("files", []))
                    rows = [q for q in report["feed"] if q["commit_sha"] == rev]
                    file_matches.annotate(
                        rows, {p: file_matches.detections(p, t, lines[p]) for p, t in changes.items()}
                    )
                    projects.link_evidence(rows, repo, rev)
            done += 1
            print(done, "of", len(jobs), "rechecked")

    await asyncio.gather(*(enrich(repo, r) for repo, r in jobs.items()))
    current = store.reports(reader)
    if any(original[repo] != current.get(repo) for repo in jobs):
        raise SystemExit("A report changed during the backfill.")
    pairs = set()
    levels = collections.Counter()
    for repo, r in jobs.items():
        for q in r["recommendations"] + r["feed"] + r["file_recommendations"]:
            assert {e["path"] for e in q["evidence"]} == set(q["file_reasons"])
            for path, info in q["file_reasons"].items():
                pairs.add((repo, path, q["id"]))
                levels[info["level"]] += 1
                assert info["reason"]
    if len(store.reports(reader, jobs)) < len(jobs):
        raise SystemExit("Link changed.")
    print(
        "Saved",
        len(pairs),
        "pairs",
        len({p[:2] for p in pairs}),
        "files",
        len({p[2] for p in pairs}),
        "questions",
        levels,
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("reader")
    asyncio.run(rebuild(parser.parse_args().reader))
