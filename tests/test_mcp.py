"""Integration checks against the running archive using the official MCP client."""

import asyncio
import sys

from mcp import ClientSession
from mcp.client.streamable_http import streamable_http_client


async def exercise(session):
    init = await session.initialize()
    prompt = await session.get_prompt("development_plan", {"repository": "pallets/flask"})
    assert "pallets/flask" in prompt.messages[0].content.text
    listed = (await session.list_tools()).tools
    assert all(t.annotations.readOnlyHint for t in listed)
    called = set()
    print(init.serverInfo.name, init.protocolVersion, len(listed), "tools", flush=True)

    async def call(name, **kwargs):
        result = await session.call_tool(name, kwargs)
        assert not result.isError, (name, result.content)
        assert result.structuredContent is not None, name
        called.add(name)
        print(name, "ok", flush=True)
        return result.structuredContent

    home = await call("search", limit=3)
    assert home["results"][0]["id"] == "11227809" and home["next_offset"] == 3
    more = await call("search", limit=3, offset=3)
    assert not {r["id"] for r in home["results"]} & {r["id"] for r in more["results"]}
    hits = await call("search", query="undo git commit", tag="git", status="solved", sort="votes")
    assert hits["results"][0]["id"] == "927358", hits
    assert "c#" in (await call("search", tag="c#"))["results"][0]["tags"]
    assert (await call("suggest_titles", term="Undo git commit"))["results"]
    assert (await call("list_tags", contains="python"))["results"][0]["tag"] == "python"
    q = await call("fetch", id=hits["results"][0]["url"], max_chars=500)
    assert q["metadata"]["included_answer"]["id"] == "a:927386"
    rest = await call(
        "fetch", id="https://stackoverflow.com/questions/927358/undo", offset=q["next_offset"]
    )
    assert "git reset" in q["text"] + rest["text"]
    a = await call("fetch", id="https://stackoverflow.com/a/927386")
    assert a["id"] == "a:927386" and "\x60\x60\x60bash" in a["text"] and "tok-" not in a["text"]
    assert (await call("list_answers", id="927358", limit=2))["results"][0]["accepted"]
    found = await call("find_in_thread", id="927358", term="ORIG_HEAD", where="code")
    assert any(x["id"] == "a:927386" for x in found["results"])
    code = await call("get_code", id="a:927386", contains="git reset")
    assert "git commit -c ORIG_HEAD" in code["results"][0]["code"]
    assert (await call("list_comments", id="a:927386"))["total"] > 0
    assert (await call("list_links", id="927358"))["total"] > 0
    assert (await call("compare", ids=["927358", "231767"]))["results"][1]["answer"]["id"] == "a:231855"
    assert (await call("random_topic"))["id"].isdigit()
    for name, args in [
        ("fetch", {"id": "https://invalid.example/questions/123"}),
        ("search", {"page": -1}),
        ("compare", {"ids": ["927358"] * 6}),
    ]:
        assert (await session.call_tool(name, args)).isError
    assert (await session.call_tool("project_report", {})).isError
    assert (await session.call_tool("analyze_project", {"repository":"invalid"})).isError
    assert called | {"project_report","analyze_project"} == {t.name for t in listed}
    print("All tool, error and pagination checks passed.")


async def main():
    endpoint = sys.argv[1] if len(sys.argv) > 1 else "http://localhost:6677/mcp"
    async with streamable_http_client(endpoint) as (read, write, _):
        async with ClientSession(read, write) as session:
            await exercise(session)


if __name__ == "__main__":
    asyncio.run(main())
