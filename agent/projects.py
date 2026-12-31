"""Bounded read-only repository analysis. Never clone, execute, or persist repository content."""

import ast
import asyncio
import base64
import re
import warnings
from collections import Counter, defaultdict
from pathlib import PurePosixPath
from urllib.parse import quote

import file_matches
import httpx
from archive import BOOK, SITE, load
from cachetools import TTLCache
from lxml import html

LANG = {
    ".py": "python",
    ".go": "go",
    ".c": "c",
    ".h": "c",
    ".cpp": "c++",
    ".hpp": "c++",
    ".cc": "c++",
    ".rs": "rust",
    ".ts": "typescript",
    ".tsx": "reactjs",
    ".jsx": "reactjs",
    ".js": "javascript",
    ".java": "java",
    ".kt": "kotlin",
    ".cs": "c#",
    ".php": "php",
    ".rb": "ruby",
    ".swift": "swift",
    ".sql": "sql",
    ".sh": "bash",
    ".vue": "vue.js",
    ".css": "css",
    ".html": "html",
    ".dart": "dart",
    ".scala": "scala",
    ".ex": "elixir",
    ".lua": "lua",
    ".r": "r",
    ".zig": "zig",
    ".m": "objective-c",
}
MANIFESTS = {
    "package.json",
    "requirements.txt",
    "pyproject.toml",
    "go.mod",
    "Cargo.toml",
    "pom.xml",
    "Gemfile",
    "Dockerfile",
    "compose.yml",
    "compose.yaml",
    "docker-compose.yml",
    "docker-compose.yaml",
    "CMakeLists.txt",
    "build.gradle",
    "composer.json",
    "Makefile",
    "pubspec.yaml",
    "mix.exs",
    "setup.py",
    "setup.cfg",
}
EXCLUDED = {
    ".git",
    "node_modules",
    "vendor",
    "dist",
    "build",
    "target",
    ".venv",
    "venv",
    "coverage",
    "third_party",
    "generated",
    "__pycache__",
    "fixtures",
}
# Scanner vocabulary is fixed. No repository text is forwarded as a search query.
RULES = {
    "flask": (r"\bflask\b", "Compare request handling and application context patterns."),
    "django": (r"\bdjango\b", "Check model and query behavior before changing the data layer."),
    "fastapi": (r"\bfastapi\b", "Check how route dependencies and async handlers interact."),
    "sqlalchemy": (r"\bsqlalchemy\b", "Review session lifetimes and query construction."),
    "sqlite": (r"\bsqlite3?\b", "Check how connections and transactions work across requests."),
    "postgresql": (
        r"\b(postgres(ql)?|psycopg2?|pgx)\b",
        "Review query plans, types and indexing choices.",
    ),
    "redis": (r"\bredis\b", "Review cache lifetimes and concurrent access."),
    "pandas": (r"\bpandas\b", "Check DataFrame indexing and copy behavior."),
    "numpy": (r"\bnumpy\b", "Compare array shapes and vectorized implementations."),
    "reactjs": (
        r"\b(react|useState|useEffect)\b",
        "Check rendering, hook dependencies and state updates.",
    ),
    "next.js": (r"['\"]next(/|['\"])", "Check routing and server versus client rendering."),
    "vue.js": (r"['\"]vue['\"]", "Check reactivity and component lifecycles."),
    "express": (r"['\"]express['\"]", "Review middleware and response handling."),
    "node.js": (
        r"\b(node:|require\(|process\.env|module\.exports)",
        "Review module loading and asynchronous execution.",
    ),
    "pytest": (r"\bpytest\b", "Compare test discovery, fixtures and isolation."),
    "jestjs": (r"\bjest\b", "Review mocks and asynchronous tests."),
    "asyncio": (r"\basyncio\b", "Check task scheduling, cancellation and event-loop ownership."),
    "multithreading": (
        r"\b(pthread_\w+|threading|ThreadPoolExecutor|std::thread)\b",
        "Review synchronization around shared state.",
    ),
    "docker": (r"(?m)^FROM\s+\S+", "Compare build and runtime configuration."),
    "docker-compose": (r"(?m)^services:\s*$", "Review container networking and volume behavior."),
    "webassembly": (
        r"\b(webassembly|wasm32|emscripten)\b",
        "Check host imports, compilation and memory boundaries.",
    ),
    "libcurl": (r"\b(libcurl|curl_easy_\w+)\b", "Check request lifetimes and response handling."),
    "spring-boot": (
        r"\b(SpringBootApplication|spring-boot)\b",
        "Review configuration and dependency injection.",
    ),
    "kubernetes": (r"\b(kubernetes|k8s\.io)\b", "Review workload and service configuration."),
    "graphql": (r"\bgraphql\b", "Review query and resolver behavior."),
    "tensorflow": (r"\btensorflow\b", "Review tensor shapes and model execution."),
    "pytorch": (r"\b(torch|pytorch)\b", "Check tensor devices and gradient tracking."),
    "rust-cargo": (r"(?m)^\[dependencies\]", "Check dependency resolution and build configuration."),
    "cmake": (
        r"\b(cmake_minimum_required|target_link_libraries)\b",
        "Compare dependency linking and target configuration.",
    ),
    "jinja2": (r"\bjinja2?\b", "Review template inheritance and rendering."),
}
PATTERNS = {tag: re.compile(rule[0], re.I) for tag, rule in RULES.items()}
WORDS = re.compile(r"[a-z][a-z0-9_]{3,35}")
IGNORE = set(
    "from import this with that true false self return value type into have what when which using does should would data file files error code function class string test used name only other then some more here there while first about also where they these will like".split()
)
scan_slots = asyncio.Semaphore(2)
public_reports = TTLCache(60, 900)


class ProjectError(Exception):
    pass


class GitHubLimit(ProjectError):
    """Stop a batch if the token can no longer be used."""


def repository(value):
    repo = value.strip().removeprefix("https://github.com/").rstrip("/").removesuffix(".git")
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9-]{0,38}/[A-Za-z0-9_.-]{1,100}", repo) or repo.split("/")[
        1
    ] in (".", ".."):
        raise ProjectError("Enter a GitHub repository as owner/repository.")
    return repo


async def github(client, path):
    try:
        r = await client.get(path)
    except httpx.HTTPError:
        raise ProjectError("GitHub could not be reached. Try again shortly.") from None
    if r.status_code == 401:
        raise GitHubLimit("GitHub authorization expired. Reconnect GitHub.")
    if r.status_code == 429 or (
        r.status_code == 403
        and (r.headers.get("x-ratelimit-remaining") == "0" or "retry-after" in r.headers)
    ):
        raise GitHubLimit("GitHub’s request limit was reached. Try again later.")
    if r.status_code in (403, 429):
        raise ProjectError(
            "GitHub denied access or reached its request limit. Check installation permissions or retry later."
        )
    if r.status_code == 409:
        raise ProjectError("GitHub could not read a default branch. The repository may be empty.")
    if r.status_code != 200:
        raise ProjectError(
            "Repository or file unavailable. Check its name and grant the GitHub App access to the selected repository."
        )
    return r.json()


def eligible(tree):
    def priority(item):
        path = PurePosixPath(item["path"])
        main = path.stem in ("main", "app", "index", "server", "lib", "core", "__init__")
        return (path.name not in MANIFESTS, not main, "test" in str(path), len(path.parts), str(path))

    files = []
    for item in tree:
        path = PurePosixPath(item["path"])
        if item.get("type") != "blob" or item.get("mode") not in ("100644", "100755"):
            continue
        if not 0 < item.get("size", 0) <= 120000 or EXCLUDED.intersection(path.parts):
            continue
        if any(p.startswith(".") for p in path.parts) or ".min." in path.name:
            continue
        if path.suffix.lower() in LANG or path.name in MANIFESTS:
            files.append(item)
    return sorted(files, key=priority)


def github_client(token):
    headers = {"Accept": "application/vnd.github+json", "User-Agent": "StackOverflow-Archive-Reader"}
    if token:
        headers["Authorization"] = "Bearer " + token
    return httpx.AsyncClient(
        base_url="https://api.github.com",
        headers=headers,
        timeout=12,
        follow_redirects=False,
        trust_env=False,
    )


async def repositories(token):
    """List only repositories shared with this GitHub App and the current user."""
    entries = {}

    async def pages(client, path, field):
        page = 1
        while True:
            data = await github(client, f"{path}?per_page=100&page={page}")
            for item in data[field]:
                yield item
            if page * 100 >= data["total_count"] or not data[field]:
                break
            page += 1

    try:
        async with asyncio.timeout(25), github_client(token) as client:
            async for app in pages(client, "/user/installations", "installations"):
                if app.get("suspended_at"):
                    continue
                path = f"/user/installations/{int(app['id'])}/repositories"
                async for repo in pages(client, path, "repositories"):
                    if repo.get("disabled"):
                        continue
                    name = repo["full_name"]
                    entries[name] = {
                        "name": name,
                        "private": repo["private"],
                        "language": repo.get("language") or "",
                        "pushed": repo.get("pushed_at") or "",
                        "archived": repo.get("archived", False),
                    }
    except (TimeoutError, ValueError, KeyError, TypeError):
        raise ProjectError("Couldn’t load all repositories from GitHub. Refresh to try again.") from None
    return sorted(entries.values(), key=lambda r: r["pushed"], reverse=True)


async def snapshot(repo, token, tree_sha=None):
    async with github_client(token) as client:
        commits = []
        if not tree_sha:
            commits = await github(client, f"/repos/{repo}/commits?per_page=3")
            if not commits:
                raise ProjectError("No commits on the default branch.")
            tree_sha = commits[0]["commit"]["tree"]["sha"]
        tree = await github(client, f"/repos/{repo}/git/trees/{tree_sha}?recursive=1")
        tree["revisions"] = [c["sha"] for c in commits]
        files = eligible(tree["tree"])
        if not files:
            raise ProjectError(
                "No supported source files or package manifests found on the default branch."
            )
        capacity = 32 if token else 7
        manifests = [i for i in files if PurePosixPath(i["path"]).name in MANIFESTS][
            : max(2, capacity // 3)
        ]
        source = [i for i in files if PurePosixPath(i["path"]).name not in MANIFESTS]
        selected = (manifests + source)[:capacity]
        gate = asyncio.Semaphore(3)

        async def read_file(item):
            if not re.fullmatch("[a-f0-9]{40,64}", item["sha"]):
                return None
            async with gate:
                blob = await github(client, f"/repos/{repo}/git/blobs/{item['sha']}")
            raw = base64.b64decode(blob["content"])
            return None if b"\0" in raw else (item["path"], raw.decode("utf-8", "replace"))

        results = await asyncio.gather(*(read_file(i) for i in selected), return_exceptions=True)
        for result in results:
            if isinstance(result, GitHubLimit):
                raise result
    texts = dict(r for r in results if isinstance(r, tuple))
    if not texts:
        raise ProjectError("Could not read the selected files. Check GitHub access and API limits.")
    return tree, files, texts


def python_imports(text):
    try:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", SyntaxWarning)
            nodes = ast.walk(ast.parse(text))
        result = []
        for node in nodes:
            if isinstance(node, ast.Import):
                result.extend((alias.lineno, alias.name) for alias in node.names)
            elif isinstance(node, ast.ImportFrom) and node.module and not node.level:
                result.append((node.lineno, node.module))
        return sorted(result)
    except (SyntaxError, ValueError, RecursionError):
        return []


def words(text):
    text = re.sub(r"([a-z])([A-Z])", r"\1 \2", text)
    return [w for w in WORDS.findall(text.lower().replace("_", " ")) if w not in IGNORE]


def analyze(texts, files):
    """Retain locations only for content that was actually read."""
    evidence = defaultdict(list)
    freq = Counter()
    counts = Counter()
    language_files = defaultdict(list)
    for path, text in texts.items():
        filename = PurePosixPath(path).name
        imports = python_imports(text) if path.endswith(".py") else None
        lines = [
            (n, s.strip())
            for n, s in enumerate(text.split("\n"), 1)
            if s.strip() and not s.lstrip().startswith(("//", "/*", "* ", "<!--", "# "))
        ]
        if not lines:
            continue
        lang = LANG.get(PurePosixPath(path).suffix.lower())
        if lang:
            language_files[lang].append({"path": path, "line": lines[0][0], "kind": "File type"})
        for tag, pattern in PATTERNS.items():
            if tag == "docker" and filename != "Dockerfile":
                continue
            if tag == "docker-compose" and filename not in {
                "compose.yml",
                "compose.yaml",
                "docker-compose.yml",
                "docker-compose.yaml",
            }:
                continue
            if imports is not None:
                line = next((n for n, module in imports if pattern.search(module)), None)
                kind = "Python import"
            else:
                line = next((n for n, s in lines if pattern.search(s)), None)
                kind = "Configuration" if filename in MANIFESTS else "Source pattern"
            if line:
                evidence[tag].append({"path": path, "line": line, "kind": kind})
                counts[tag] += 1
        freq.update(words(text))
    languages = Counter(
        LANG[p.suffix.lower()]
        for p in map(lambda i: PurePosixPath(i["path"]), files)
        if p.suffix.lower() in LANG
    )
    for tag, locations in language_files.items():
        if not evidence[tag]:
            evidence[tag] = locations
    tags = list(
        dict.fromkeys(
            [k for k, _ in counts.most_common(5)]
            + [k for k, _ in languages.most_common() if evidence[k]][:2]
        )
    )
    return tags, evidence, freq, languages


def explain(tag, locations, terms, hits):
    """Cite the technology and the strongest shared words in its own files."""

    def matches(location):
        return [w for w in terms if w in hits[location["path"]]]

    ordered = sorted(locations, key=lambda x: -len(matches(x)))
    anchor = ordered[0]
    kind = anchor["kind"]
    reason = {
        "Python import": f"This file imports a module associated with {tag}.",
        "Source pattern": f"This file contains a {tag} reference.",
        "Configuration": f"The project configuration references {tag}.",
        "File type": f"The file extension is associated with {tag}.",
    }[kind]
    evidence = []
    used = []
    for loc in ordered:
        for word in matches(loc):
            if word in used:
                continue
            used.append(word)
            line = hits[loc["path"]][word]
            if evidence and (loc["path"], line) == (evidence[-1]["path"], evidence[-1]["line"]):
                evidence[-1]["kind"] += ", " + word
            else:
                evidence.append({"path": loc["path"], "line": line, "kind": "Title term · " + word})
            if len(used) == 2:
                break
        if len(used) == 2:
            break
    if used:
        reason += (
            " The question title and the project share " + " and ".join(f"“{w}”" for w in used) + "."
        )
        if kind != "File type":
            if (anchor["path"], anchor["line"]) == (evidence[0]["path"], evidence[0]["line"]):
                evidence[0]["kind"] = kind + " · " + evidence[0]["kind"].split(" · ")[1]
            else:
                evidence.insert(0, anchor)
    else:
        evidence = ordered[:2]
        reason += (
            f" Suggested for its [{tag}] tag alone. "
            + RULES.get(tag, ("", "Use it as general language background."))[1]
        )
    return reason, [dict(x) for x in evidence], used


async def candidates(tag):
    # Only catalog constants can reach this internal URL.
    if tag not in RULES and tag not in LANG.values():
        return []

    path = "/content/" + BOOK + "/questions/tagged/" + quote(tag, safe="")
    from mcp.server.fastmcp.exceptions import ToolError

    try:
        raw = await load(path)
    except ToolError:
        return []
    doc = html.fromstring(raw.decode("utf-8"))
    rows = []
    for n in doc.xpath("//div[@class='question-summary']"):
        qid = n.get("id", "").removeprefix("question-summary-")
        if not qid.isdecimal():
            continue
        title = n.find(".//a[@class='question-hyperlink']").text_content()
        rows.append(
            {
                "id": qid,
                "title": title,
                "url": SITE + "/#topic/" + qid,
                "tags": [a.text_content() for a in n.xpath(".//a[@rel='tag']")],
                "votes": int(n.findtext(".//span[@class='vote-count-post']/strong") or 0),
                "solved": bool(n.xpath(".//*[contains(@class,'answered-accepted')]")),
            }
        )
    return rows


COMMON = set(
    "list object dict convert default make best difference between same work working possible change without want create need multiple different single another given just right know better other only take find getting example specific method ways following access check call read write print number line time length size path text".split()
)


async def rank(texts, files):
    tags, evidence, freq, langs = analyze(texts, files)
    groups = await asyncio.gather(*(candidates(t) for t in tags))
    vocabulary = {w for rows in groups for row in rows for w in words(row["title"])}
    hits = defaultdict(dict)
    for path, text in texts.items():
        for number, line in enumerate(text.split("\n"), 1):
            if line.lstrip().startswith(("#", "//", "/*", "* ", "<!--")):
                continue
            for word in words(line):
                if word in vocabulary:
                    hits[path].setdefault(word, number)
    ranked = []
    for tag, rows in zip(tags, groups):
        for index, row in enumerate(rows):
            terms = set(words(row["title"])) - COMMON - set(tags)
            overlaps = sorted((w for w in terms if freq[w]), key=lambda w: (-freq[w], w))
            why, locations, overlaps = explain(tag, evidence[tag], overlaps, hits)
            score = (
                4 * len(overlaps)
                + sum(freq[w] >= 2 for w in overlaps)
                + 2 * len(set(tags) & set(row["tags"]))
                + row["solved"]
                - index / 16
            )
            if tag in RULES:
                score += 3
            if not overlaps and tag not in RULES and len(tags) > 2:
                continue
            ranked.append(
                (
                    score,
                    tag,
                    {
                        **row,
                        "topic": tag,
                        "reason": why,
                        "matched_terms": overlaps,
                        "match_type": "title_terms" if overlaps else "tag_only",
                        "evidence": locations,
                    },
                )
            )

    results = []
    used = set()
    # Prefer distinct technologies before returning a second question for a tag.
    for round in (1, 2):
        for _, tag, item in sorted(ranked, key=lambda i: -i[0]):
            if sum(r["topic"] == tag for r in results) >= round or item["id"] in used:
                continue
            used.add(item["id"])
            results.append(item)
            if len(results) == 8:
                break
        if len(results) == 8:
            break
    return {"languages": dict(langs.most_common(8)), "technologies": tags, "recommendations": results}


async def scan(value, token=None):
    repo = repository(value)
    if not token and repo.lower() in public_reports:
        return public_reports[repo.lower()]
    if scan_slots.locked():
        raise ProjectError("Both repository scanners are busy. Retry shortly.")
    async with scan_slots:
        try:
            async with asyncio.timeout(50):
                tree, files, texts = await snapshot(repo, token)
                result = await rank(texts, files)
                await file_matches.enrich(result, texts)
                feed, checked = await recent(repo, token, tree["revisions"]) if token else ([], 0)
        except TimeoutError:
            raise ProjectError("Repository scan timed out. Try again shortly.") from None
    result.update(
        repository=repo,
        tree_sha=tree["sha"],
        commit_sha=tree["revisions"][0],
        tree_truncated=tree.get("truncated", False),
        files_read=len(texts),
        eligible_files=len(files),
    )
    link_evidence(result["recommendations"] + result["file_recommendations"], repo, result["commit_sha"])
    result["feed"] = feed
    result["commits_checked"] = checked
    result["commits_available"] = len(tree["revisions"])
    if not result["recommendations"] and not feed and not result["file_recommendations"]:
        raise ProjectError("No matching archive topics for the detected languages and libraries.")
    if not token:
        public_reports[repo.lower()] = result
    return result


def link_evidence(rows, repo, revision):
    for row in rows:
        for location in row["evidence"]:
            path = quote(location["path"], safe="/")
            location["url"] = f"https://github.com/{repo}/blob/{revision}/{path}#L{location['line']}"


def additions(changes):
    """Read bounded unified diffs, retaining new-side line numbers across hunks."""
    texts, lines = {}, {}
    for change in changes:
        path = change["filename"]
        patch = change.get("patch", "")
        item = dict(path=path, type="blob", mode="100644", size=len(patch))
        if not eligible([item]) or change["status"] == "removed":
            continue
        number = None
        added, positions = [], []
        for line in patch.split("\n"):
            if line.startswith("@@"):
                header = re.match(r"@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@", line)
                number = int(header[1]) if header else None
            elif number is not None and line.startswith((" ", "+")):
                if line.startswith("+") and line[1:].strip():
                    added.append(line[1:])
                    positions.append(number)
                number += 1
        if added:
            texts[path] = "\n".join(added)
            lines[path] = positions
        if len(texts) == 16:
            break
    return texts, lines


async def commit_matches(repo, commit):
    texts, lines = additions(commit.get("files", []))
    if not texts:
        return []
    result = await rank(texts, [{"path": p} for p in texts])
    items = []
    for row in result["recommendations"]:
        # A language extension alone cannot justify a commit recommendation.
        if row["match_type"] == "tag_only" and row["evidence"][0]["kind"] == "File type":
            continue
        for evidence in row["evidence"]:
            evidence["line"] = lines[evidence["path"]][evidence["line"] - 1]
        row.update(
            commit_sha=commit["sha"],
            additions=commit.get("stats", {}).get("additions", 0),
            deletions=commit.get("stats", {}).get("deletions", 0),
            committed_at=commit["commit"]["committer"]["date"],
            author_id=str((commit.get("author") or {}).get("id", "")),
        )
        row["reason"] = (
            row["reason"]
            .replace("and the project share", "and the added lines share")
            .replace("This file contains", "An added line contains")
            .replace("This file imports", "An added line imports")
        )
        items.append(row)
        if len(items) == 2:
            break
    file_matches.annotate(
        items, {p: file_matches.detections(p, text, lines[p]) for p, text in texts.items()}
    )
    link_evidence(items, repo, commit["sha"])
    return items


async def recent(repo, token, revisions):
    items, checked = [], 0
    async with github_client(token) as client:
        for revision in revisions:
            try:
                detail = await github(client, f"/repos/{repo}/commits/{revision}")
            except GitHubLimit:
                raise
            except ProjectError:
                continue
            checked += 1
            items.extend(await commit_matches(repo, detail))
    return items, checked
