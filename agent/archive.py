"""Read-only access to the two fixed internal HTTP services."""

import asyncio
import html
import re
from dataclasses import dataclass
from urllib.parse import quote, urlencode, urljoin, urlsplit

import httpx
from cachetools import LRUCache
from lxml import html as dom
from markdownify import markdownify
from mcp.server.fastmcp.exceptions import ToolError

SITE = "https://stackoverflow.piprocess.org"
FORUM = "http://forum:6677"
KIWIX = "http://archive:8080"
BOOK = "stackoverflow.com_en_all_2026-07"
CACHE = LRUCache(maxsize=32 * 1024 * 1024, getsizeof=len)
# Leave capacity for people using the forum, including during parallel tool calls.
slots = asyncio.Semaphore(3)
locks = [asyncio.Lock() for _ in range(64)]


async def load(path: str, **params) -> bytes:
    origin = KIWIX if path == "/suggest" or path.startswith("/content/") else FORUM
    key = origin + path + "?" + urlencode(params, quote_via=quote)
    async with locks[hash(key) % len(locks)]:
        if key in CACHE:
            return CACHE[key]
        async with (
            slots,
            httpx.AsyncClient(timeout=55, trust_env=False, follow_redirects=False) as client,
        ):
            try:
                r = await client.get(key)
            except httpx.HTTPError:
                raise ToolError("Archive unavailable or timed out. Retry or narrow the query.") from None
        if r.status_code == 404:
            raise ToolError("No such tag or post in July 2026. Use a:<id> for an answer.")
        if r.status_code != 200:
            raise ToolError(f"Archive returned HTTP {r.status_code}. Check the query and page.")
        if path != "/api/random" and len(r.content) < 4 * 1024 * 1024:
            CACHE[key] = r.content
        return r.content


async def fragment(path, **params):
    raw = await load(path, **params)
    return dom.fragment_fromstring(raw.decode("utf-8") or "<div></div>", create_parent="div")


def compact(text, limit=200):
    text = " ".join(text.split())
    return text[: limit - 1] + "…" if len(text) > limit else text


def absolute(ref):
    return urljoin(SITE + "/", ref)


def parse_id(raw: str):
    """Extract numbers only. Never request a user-provided URL."""
    value = raw.strip()
    if value.startswith(("https://", "http://")):
        url = urlsplit(value)
        if url.hostname == "stackoverflow.com" or url.hostname == "www.stackoverflow.com":
            if url.path.startswith("/questions/") and url.fragment.isdecimal():
                value = "a:" + url.fragment
            elif match := re.fullmatch(r"/(questions|q|a)/(\d+)(?:/[^/]*)*(?:/)?", url.path):
                value = ("a:" if match[1] == "a" else "") + match[2]
        elif url.hostname in {urlsplit(SITE).hostname, "localhost", "127.0.0.1"}:
            if match := re.fullmatch(r"(topic|answer)/(\d+)(?:/(\d+))?", url.fragment):
                value = (
                    "a:" + match[3] if match[3] else ("a:" if match[1] == "answer" else "") + match[2]
                )
    m = re.fullmatch(r"(a:|q:)?([1-9][0-9]{0,9})", value)
    if not m:
        raise ToolError("Expected a question ID, a:<answer ID>, or a Stack Overflow or reader URL.")
    return m[1] == "a:", m[2]


def summary(row):
    qid = row.get("data-id")
    return {
        "id": qid,
        "title": row.find(".//a[@class='topic-link']").text_content(),
        "url": f"{SITE}/#topic/{qid}",
        "tags": [t.text_content() for t in row.findall(".//a[@class='tag']")],
        "votes": int(row.get("data-votes")),
        "answers": int(row.get("data-answers")),
        "solved": row.get("data-solved") == "1",
        "views": int(row.get("data-views")),
        "active": row.get("data-activity")[:10],
    }


@dataclass
class Post:
    node: dom.HtmlElement
    qid: str

    @property
    def aid(self):
        return self.node.get("id")[5:]

    @property
    def id(self):
        return "a:" + self.aid if self.aid else self.qid

    @property
    def url(self):
        return f"{SITE}/#topic/{self.qid}" + ("/" + self.aid if self.aid else "")

    @property
    def body(self):
        return self.node.find(".//div[@class='prose']")

    @property
    def votes(self):
        return int(self.node.find(".//div[@class='byline']/strong").text.split()[0])

    @property
    def accepted(self):
        return "accepted" in self.node.get("class", "").split()

    @property
    def comments(self):
        return self.node.findall(".//div[@class='comment']")

    @property
    def code(self):
        return self.body.findall(".//div[@class='snippet']")

    def metadata(self):
        by = self.node.find(".//div[@class='byline']")
        return {
            "id": self.id,
            "url": self.url,
            "original": "https://stackoverflow.com/"
            + ("a/" + self.aid if self.aid else "questions/" + self.qid),
            "author": by[0].text_content(),
            "date": by.findtext("span"),
            "votes": self.votes,
            "accepted": self.accepted,
            "comments": len(self.comments),
            "code_blocks": len(self.code),
        }

    def markdown(self):
        # Flatten only highlighter spans. Preserve whitespace and backticks in code.
        markup = dom.tostring(self.body, encoding="unicode", with_tail=False)
        return markdownify(
            markup,
            heading_style="ATX",
            strip=["button", "svg"],
            code_language_callback=lambda pre: pre.parent.get("data-language", ""),
        ).strip()


class Thread:
    def __init__(self, root, aid):
        self.info = summary(root.find(".//article[@class='row']"))
        self.qid = self.info["id"]
        for node in root.xpath(".//a[@href] | .//img[@src]"):
            key = "href" if node.tag == "a" else "src"
            node.set(key, absolute(node.get(key)))
        self.posts = [Post(n, self.qid) for n in root.xpath("./article[starts-with(@id,'post-')]")]
        self.question = self.posts[0]
        self.answers = sorted(self.posts[1:], key=lambda a: -a.votes)
        self.accepted = next((a for a in self.answers if a.accepted), None)
        self.best = self.accepted or next(iter(self.answers), None)
        self.selected = next((p for p in self.posts if p.aid == aid), None)
        if self.selected is None:
            raise ToolError("Answer is absent from this archived thread.")

    def scope(self):
        return [self.selected] if self.selected.aid else self.posts


async def thread(raw):
    answer, number = parse_id(raw)
    root = await fragment("/api/topic", **{"answer" if answer else "id": number})
    return Thread(root, number if answer else "")


async def suggestions(term, limit):
    import json

    raw = await load("/suggest", content=BOOK, term=term, count=limit)
    results = []
    for hit in json.loads(raw):
        match = re.match(r"questions/(\d+)(?:/|$)", hit.get("path", ""))
        if match:
            results.append(
                {
                    "id": match[1],
                    "title": html.unescape(hit["value"]),
                    "url": f"{SITE}/#topic/{match[1]}",
                }
            )
    return results[:limit]
