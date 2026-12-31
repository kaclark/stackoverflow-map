# Stack Overflow Archive

Explore 24 million Stack Overflow questions in a read-only, Discourse-style reader. Topic Atlas maps related questions and shows how they connect to files and commits in your GitHub projects.

[Open Topic Atlas](https://stackoverflow.piprocess.org/refresh#atlas) · [Run locally](#run) · [Files and posts](#files-and-posts) · [Commit feed](#commit-feed) · [Mobile](#on-mobile)

![Topic Atlas with the Python yield question selected, its matching line in reader.py, and a timeline of commits](docs/screenshots/atlas.png)

*The screenshots use real archive questions and sample repositories. Here, a `yield` on line 38 of `reader.py` explains why the Atlas recommends [this Python question](https://stackoverflow.com/questions/231767).*

## Run

Keep `stackoverflow.com_en_all_2026-07.zim` beside `compose.yml` and use Docker Compose v2.20.2 or newer. The reader runs at [localhost on port 6677](http://localhost:6677/).

```sh
docker compose up -d --build --wait
docker compose ps
curl -fsS http://localhost:6677/health
```

The first build needs internet access for container images, Python and compiler packages, and the pinned facil.io header. Compose mounts the ZIM read-only. The Docker build context excludes the archive. After building, reading and search run locally. GitHub sign-in and repository scans require network access. The original post links, user profiles and external references open their original websites.

The first start also builds a local spatial index in the `atlas` Docker volume. Allow several minutes and about 2.1 GiB of additional volume storage. Follow progress with `docker compose logs -f indexer`. The one-time container exits when the index is ready. Later starts reuse the index. It is specific to this July 2026 ZIM.

Nginx publishes port 6677 on all host interfaces. It routes /mcp and /github/ to the Python MCP service and the reader to the facil.io C service. The archive and public tools are readable without authentication. Kiwix is accessible within the Compose network as `http://archive:8080`. It has no host port. Run `docker compose down` to stop all four services.

## Topic Atlas

[Topic Atlas](https://stackoverflow.piprocess.org/refresh#atlas) opens [Recommended](https://stackoverflow.piprocess.org/refresh#atlas/scan) when your account has saved matches. Select a question title or a map pin. **In your code** shows the repository, linked source lines and the reason for the suggestion. **Code pattern** means the scanner detected a specific construct. **Shared wording** means a term also appears in the question title. **Tag only** marks general background reading.

Use **Show all** next to the counts to see the question’s other matches grouped by repository. **Jump to repository** and **Focus** bring a specific match to the top while keeping the question selected. Counts reflect the current filters. **Read thread** carries the source links and explanations into the discussion.

[Archive](https://stackoverflow.piprocess.org/refresh#atlas/archive) starts with highly voted questions and opens automatically if there are no saved matches. Archive and search results show the same code references when a question overlaps your saved matches. Search to pin a different group. Choose a point or **Surprise me**, then explore **Nearby** or **Read thread**. **Back to atlas** returns to your view. Drag to pan, pinch or scroll to zoom, and select a numbered group to separate overlapping pins.

In **GitHub projects**, choose **Map** next to a completed report, or **Map all matches** to combine the completed reports. Use **Map this report** inside a single scan, including for a public project scanned anonymously.

In **Recommended**, the **Repository** menu above the map lists repositories with results. The number after each repository is its question count. Select a pin or choose **Next match** to see the question and the file that prompted it. The **Filter** button on that file focuses the map on its repository. **Show all** clears that filter. Use **Fit matches** to bring the selected repository’s pins back into view. **Nearby** shows archive neighbors and **Recommended** returns to your recommendations. The circular arrow reloads available reports without rescanning the code.

Use **All**, [My commits](https://stackoverflow.piprocess.org/refresh#atlas/mine), [All commits](https://stackoverflow.piprocess.org/refresh#atlas/commits) or [Repo scans](https://stackoverflow.piprocess.org/refresh#atlas/repos) to filter your results. Each count represents distinct questions. One question can have multiple sources. Mint rings show your commits, violet shows other commits, and gold shows repository scans. A split ring means a pin or group has more than one source type. The arcs connect questions suggested for the same repositories.

The chart under the map shows commits with suggestions in chronological order. Bars are spaced evenly and height represents all lines added and deleted on a logarithmic scale, capped at 4,095 lines. Choose a bar or **Isolate commit** to see only that change. A white dot marks each commit linked to the selected question. Use the arrows beside **Why this matched** to compare different sources for one question. The short revision opens the commit on GitHub. **Clear** restores the other matches.

Every match has a **Why this matched** section. Choose a file and line to open GitHub at the revision that was scanned. **Topic only** means a technology or file type matched but the title had no qualifying shared terms. The file link provides context for that suggestion. Opening a question from a report, feed or map keeps the explanation above the thread. Private context stays out of the topic URL, public index, bookmarks and PWA cache.

### Files and posts

Open [Files & posts](https://stackoverflow.piprocess.org/refresh#atlas/files) while signed in. Select a repository or search by name or path. The list shows files with at least one suggestion, ordered by distinct question count. A path belongs to its repository, so similarly named files stay separate. Choose a file to see the suggested posts and the reason for each connection. Each GitHub link targets the line at the saved revision. **Also matched** lists other files in this repository tied to the same post.

![Files and posts with reader.py selected, two suggested Python questions, and their locations on the map](docs/screenshots/files.png)

- **Code pattern** means a scanner rule recognized a construct associated with that question. Follow the line to check how the project uses it.
- **Shared wording** identifies terms present in this file and the public title. The reference may be incidental.
- **Tag only** identifies general reading associated with the language or technology. It provides no evidence of a specific issue.

**Show on map** filters the pins to this file. **Clear file** restores the broader selection. In a pin's explanation, **See posts for this file** goes back to the file browser. **Read thread** keeps the selected file's explanation above the question.

The scanner checks each sampled file independently against a curated set of code patterns and adds up to three extra questions per file. Reports include per-path explanations in `file_reasons` and additional matches in `file_recommendations`. Commit matches use added lines. A question can appear in multiple files and commits. In the file browser each question appears once per file with separate explanations for each source. Files without a match are omitted. The scanner uses bounded samples and heuristics. It cannot establish that the project has the problem in a question.

For an existing linked account, `docker compose exec -T mcp python backfill_files.py USERNAME` rechecks the saved Git trees and commit patches. This preserves the original recommendations, enriches each associated file, and regenerates the additional pattern matches. The operator needs a valid linked credential with read access.

### Commit feed

Open the [commit feed](https://stackoverflow.piprocess.org/refresh#feed) to browse questions suggested by changed lines. **My commits** uses GitHub's author identity and is selected when personal matches exist. **All contributors** includes teammates and commits without a linked author. Choose a repository to narrow the list. **Map this feed** opens the atlas with the current author and repository filters. **Show on map** focuses one question. The feed shows each question once, using the newest matching commit within your filters. Select a short revision to see the whole change, or a file reference to see the exact line.

![Commit feed with Python and React recommendations, explanations, and links to the changed lines](docs/screenshots/feed.png)

Each authenticated scan checks up to three recent commits on the default branch, including up to 16 eligible changed files per commit with a GitHub patch of at most 120,000 characters. The scanner uses added lines, ignores deletions and unavailable patches, and excludes matches based solely on a file extension. It keeps up to two suggestions per commit. These are reading suggestions based on title terms and technology tags. A match does not establish a defect.

**Refresh feed** checks all accessible repositories, including private projects. It reuses completed results when GitHub's last push time is unchanged and rescans new, changed or incomplete projects. Use **Scan** or **Scan all** in GitHub projects to force a fresh analysis. Scans run on request. No scheduled job or webhook is required.

### How the layout works

- The offline builder reads the ZIM directory, including 24,152,540 question titles and 36,082,049 answer redirects to those questions. Each thread gets one position. Answers open with their parent question.
- The vocabulary starts with every twentieth title in directory order and removes common words. All titles contribute to co-occurrence counts for the 2,400 selected terms. The builder discounts low-count pairs in a positive pointwise mutual information matrix, reduces it to 96 dimensions with truncated SVD, then uses t-SNE with perplexity 32. Fourteen k-means groups color the resulting term map.
- A title is anchored at a specific term supported by its context. Other terms pull it toward nearby regions. A repeatable offset separates coincident titles. 293,934 titles without a vocabulary match appear in **Other**. The layout measures vocabulary patterns. It cannot establish code compatibility, and distances across remote clusters have no calibrated meaning.
- On this build, the median observed-to-expected co-occurrence ratio for the ten closest terms was 6.38, versus 0.45 for randomly paired terms. This checks consistency with the same title data used to fit the layout. It does not evaluate recommendation quality on new projects.
- The facil.io service reads memory-mapped data in Morton order. The overview samples up to 36,000 points per viewport. Zooming requests a finer sample. Highlighted questions use exact ID lookups regardless of zoom. **Nearby** lists the closest sampled titles at the current scale. The WebAssembly controller manages the camera, hit testing, markers, repository filters and navigation.

Use `docker compose run --rm --no-deps indexer python verify.py /atlas` to check all IDs, offsets, spatial ordering and totals. The public endpoints are `/atlas?terms`, `/atlas?view=0,0,65535,65535` and `/atlas?ids=11227809,927358`.

## Read and install

![All topics sorted by votes with tag filters, accepted answers, view counts, and recent activity](docs/screenshots/topics.png)

- Press `/` to search the full archive. Use **Tags** to browse by tag or enter an exact tag name.
- The home feed uses the ZIM’s 1,500 highest-voted questions. **Load more** adds another page. Column sorting and **Filters** apply to the loaded rows. Kiwix full-text results initially follow search relevance.
- Open a topic to view the question, answers and expandable comments. The slider counts the question as post 1. Use **Solution** to jump to an accepted answer.
- Use the browser’s install command or the reader menu when it offers **Install app**. Service workers require localhost or HTTPS. For access from another device, put a TLS reverse proxy in front of port 6677 and serve the app at the origin root.
- Bookmarks pin the rendered text of a thread. The app shell, recent lists, topics and images are cached in browser storage. Recent responses are limited to 100 and refreshed on app upgrades. A new search or uncached topic needs the local server. Browser storage limits and eviction apply.
- Bookmarks, theme and the last 100 viewed topics are specific to the current browser and origin. **Clear history** clears the history list. Clearing site data also removes offline content and bookmarks.
- If a cached reader fails to start after an upgrade, open [the recovery page](https://stackoverflow.piprocess.org/refresh#projects) in the affected browser while online. For a local install use [localhost recovery](http://localhost:6677/refresh). This loads the current release and updates the service worker. It preserves sign-in cookies, bookmarks and pinned topics.

### On mobile

<p align="center">
  <img width="32%" src="docs/screenshots/mobile-feed.png" alt="Dark mode commit feed showing the Python generator recommendation">
  <img width="32%" src="docs/screenshots/mobile-atlas.png" alt="Mobile Topic Atlas with the selected question and matching code below the map">
  <img width="32%" src="docs/screenshots/mobile-thread.png" alt="Mobile thread with highlighted C++ code, a bookmark button, and a post slider">
</p>

The mobile views show the commit feed, Topic Atlas and [GManNickG’s question about sorted arrays](https://stackoverflow.com/questions/11227809).

## Implementation

`src/server.c` serves static files and HTTP endpoints with facil.io 0.8 (C STL). The build verifies the downloaded header against a fixed SHA-256 digest. `src/archive.c` uses libcurl to fetch Kiwix content, RSS search results and random articles, then libxml2 to extract and rebuild HTML from allowed elements. The C highlighter in `src/highlight.c` uses explicit language hints and heuristics for archived code. A bounded group of detail requests supplies each list page with participant names, answer counts, views and activity. Cold searches can take several seconds on spinning disks.

`src/app.c` is a freestanding C controller compiled to WebAssembly by Clang. It owns routing, sorting, filtering, post navigation, history and bookmark decisions. `public/host.js` loads the module and binds browser events and APIs. `public/sw.js` implements the service worker. Fonts and icons are served locally.

| GET endpoint | Result |
| --- | --- |
| `/api/topics?page=1` | Topic rows |
| `/api/topics?tag=c%2B%2B&page=1` | Topics for a tag |
| `/api/topics?q=python%20list&page=1` | Kiwix search results |
| `/api/tags?page=1` | Tag cards |
| `/api/topic?id=11227809` | Question, answers and comments |
| `/api/topic?answer=46350644` | Parent thread for an answer |
| `/api/random` | A random question ID as an HTML fragment |
| `/images/<archive image id>` | Archived image |
| `/health` | Checks access to the Kiwix question index |

The API returns HTML fragments for the reader. Share browser links such as [this question](http://localhost:6677/#topic/11227809) to include the application interface.

## GitHub sign-in

Public repositories work immediately under [GitHub projects](https://stackoverflow.piprocess.org/#projects). To enable sign-in and private repositories, the deployment owner registers **one public GitHub App**. Individual readers then authorize that app on GitHub. Each reader chooses which repositories to grant access to.

Run this from the Compose directory on the host, using Python 3.

```sh
./setup-github
```

1. Open the printed loopback URL in a browser on the host. For a remote server, first forward port 6678 with `ssh -L 6678:127.0.0.1:6678 user@server`. For an organization-owned app, use `./setup-github --org YOUR_ORG`.
2. Select **Continue to GitHub**. Review the app name, public installation setting and read-only Contents permission, then approve registration. Choose a unique name if GitHub requests one.
3. The [GitHub App manifest flow](https://docs.github.com/en/apps/sharing-github-apps/registering-a-github-app-from-a-manifest) redirects once to the local helper. Keep it running until the success page appears. It exchanges the temporary code, creates a mode-0600 `.env` with the slug and OAuth client credentials and restarts the MCP service. It discards the generated private key and webhook secret. This setup port is loopback-only and closes after completion.
4. Visit [GitHub projects](https://stackoverflow.piprocess.org/#projects), select **Sign in with GitHub**, then **Grant repository access**. Install the app on selected repositories. Return to the projects tab and choose **Refresh list** if the new repositories are missing.

### Existing app or manual setup

Use [GitHub App registration](https://github.com/settings/apps/new?name=PiProcess%20Archive%20Reader&url=https%3A%2F%2Fstackoverflow.piprocess.org&callback_urls%5B%5D=https%3A%2F%2Fstackoverflow.piprocess.org%2Fgithub%2Fcallback&webhook_active=false&public=true&contents=read) and check these settings against [GitHub’s registration guide](https://docs.github.com/en/apps/creating-github-apps/registering-a-github-app/registering-a-github-app).

| Setting | Value |
| --- | --- |
| Homepage | `https://stackoverflow.piprocess.org` |
| Authorization callback | `https://stackoverflow.piprocess.org/github/callback` |
| Webhooks and OAuth during installation | Disabled |
| Repository permissions | Contents read-only and required metadata |
| Where the app can be installed | Any account |

Generate a client secret in the app settings and run `./setup-github --manual`. The slug is the last component of the app’s github.com/apps/ URL. Use the OAuth **Client ID**, which differs from the numeric App ID. If `.env` already exists, the helper preserves it. Edit the three values locally and run `docker compose up -d --no-deps --wait mcp`.

```dotenv
GITHUB_APP_SLUG=
GITHUB_CLIENT_ID=
GITHUB_CLIENT_SECRET=
```

Keep this file private. The OAuth callback requires the exact HTTPS hostname. Preserve the original Host header at the tunnel or proxy, and avoid logging callback query strings. See [GitHub App user authorization](https://docs.github.com/en/apps/creating-github-apps/authenticating-with-a-github-app/generating-a-user-access-token-for-a-github-app) for permission and token behavior.

### Persistent reader accounts

[Sign in to the archive](https://stackoverflow.piprocess.org/github/sign-in?connect=1) with a reader username and password. Leave **Connect GitHub** checked and approve the GitHub authorization if prompted. The projects page shows both usernames once the link is saved. If you used **Sign in with GitHub** first, choose **Save to reader account** while that temporary session is active.

A reader session lasts up to 30 days. **Sign out** ends the current session and keeps the GitHub link. **Unlink GitHub** removes the saved credentials and associated reports from this service. To revoke GitHub authorization as well, use your GitHub application settings. GitHub-only sessions are temporary and end after one hour or when the MCP service restarts.

The operator can provision a reader or reset a password interactively. Resetting the password signs out all sessions for that reader and keeps the GitHub link.

```sh
docker compose exec mcp python accounts.py create USERNAME
docker compose exec mcp python accounts.py reset USERNAME
```

New registrations via `./setup-github` include a random `READER_ENCRYPTION_KEY`. For an older deployment, run the following from this directory to add a key if missing and apply the updated service.

```sh
umask 077
grep -q '^READER_ENCRYPTION_KEY=' .env || python3 -c 'import base64, secrets; print("READER_ENCRYPTION_KEY=" + base64.urlsafe_b64encode(secrets.token_bytes(32)).decode())' >> .env
docker compose up -d --build --wait
```

The Compose volume `readers` stores Argon2id password hashes, session digests, linked GitHub identities and encrypted credentials and scan results. Back up the volume and keep a separate secure backup of the key in `.env`. Removing the volume deletes accounts. Replacing the key makes existing tokens and saved scans unreadable. The service tries to refresh expiring tokens when scanning. Use **Reconnect GitHub** if authorization expires or is revoked.

### What gets scanned

When you open GitHub projects, the reader lists [repositories shared with both you and the GitHub App](https://docs.github.com/en/rest/apps/installations#list-repositories-accessible-to-the-user-access-token). It sorts them by last push. Filter by name, owner or language, then click **Scan** for one project. You can also enter `owner/repository` manually.

**Scan all** checks every repository in the loaded list, including private and archived repositories, even when a filter is active. The server scans one at a time. You can leave the page and return in the same signed-in browser to see progress. **Stop scan** keeps completed reports. **View report** opens the selected recommendations and makes that report available for optional sharing. Skipped projects show a reason. GitHub request limits can interrupt a batch.

For linked reader accounts, the latest result for each listed project is encrypted in the readers volume. Results persist across sign-out and restarts. The service rechecks GitHub access before restoring saved results and removes entries for repositories missing from the refreshed list. Unlinking GitHub deletes the account’s saved scans. GitHub-only sessions hold results in memory for up to one hour.

An operator can rebuild an authorized reader’s results from the current default branches with `docker compose exec -T mcp python backfill.py USERNAME`. This one-time command reads all repositories accessible through that reader's current GitHub credential, including private repositories. It cannot reconstruct an expired report’s exact historical revision.

The scanner inspects the default branch’s [Git tree](https://docs.github.com/en/rest/git/trees) and fetches [blobs](https://docs.github.com/en/rest/git/blobs) for up to 7 files anonymously or 32 with authorization. It prioritizes dependency manifests and entry points, skips common generated directories and files over 120 KB, and never executes project code. GitHub API quotas apply. The scanner reports coverage and both commit and tree IDs. It ranks local Stack Overflow discussions for detected libraries and languages using shared terms and answer status. Matches are starting points for review. The site does not run a hosted language model.

Temporary report keys stay in memory and expire on service restart. The browser gets a secure, HttpOnly session cookie. GitHub project responses bypass the PWA cache. Anonymous reports are cached in memory for 15 minutes. A signed-in user can grant a separate agent access to the **latest report only** by selecting **Create report key**. That report contains repository and file names, revision-pinned line references, matched terms, topic recommendations and recent commit matches with author IDs and dates. It excludes source text and GitHub tokens. Keys expire after 30 minutes or earlier on revocation, sign-out, a new scan or session expiry.

## Agent access

The public Streamable HTTP endpoint is `https://stackoverflow.piprocess.org/mcp`. The Docker host also serves `http://127.0.0.1:6677/mcp`. Read-only archive tools require no account. The project includes `.mcp.json` and `.codex/config.toml` for clients that load local project configuration. To register on another machine, use the public endpoint.

```sh
codex mcp add stackoverflow --url https://stackoverflow.piprocess.org/mcp
```

For a private report, put the temporary report key in the agent client’s bearer credential store. With Codex, use an environment variable and a distinct server name. Never put GitHub credentials in MCP arguments or prompts.

```sh
read -rs STACK_REPORT_KEY
export STACK_REPORT_KEY
codex mcp add stack-report --url https://stackoverflow.piprocess.org/mcp --bearer-token-env-var STACK_REPORT_KEY
```

For local stdio clients, the server command is `docker compose exec -T mcp python server.py --stdio` from this directory. For a direct authenticated scan, pass an existing read-only GitHub token from the local environment with `docker compose exec -T -e GITHUB_TOKEN mcp python server.py --stdio`. The network-exposed MCP tools never use that token.

| Goal | Tool |
| --- | --- |
| Find a known title or error string quickly | `suggest_titles` |
| Search posts or browse top topics by tag | `search` |
| Discover available tags | `list_tags` |
| Read a question plus the accepted or highest-voted answer as Markdown | `fetch` |
| Compare up to five questions or answers | `compare` |
| Rank alternative answers before retrieving them | `list_answers` |
| Locate literal matches in posts, comments or code | `find_in_thread` |
| Extract code by language or matching text | `get_code` |
| Review corrections, linked discussions, images or citations | `list_comments`, `list_links` |
| Explore the archive | `random_topic` |
| Scan a GitHub repository or read a shared report | `analyze_project`, `project_report` |

For example, call `search(query="undo git commit", tag="git", sort="votes")`, then `list_answers(id="927358")` and `get_code(id="a:927386")`. Post tools also accept original or reader URLs. `next_offset` continues the same result set. For search and tags, use `next_page` after exhausting that page and reset the offset to zero. Search filters and sorting operate on 15-hit archive pages.

The MCP prompt `development_plan` accepts a public repository and a goal. Omit the repository to use a shared report. It asks the connected agent to compare candidate answers, check caveats, and propose file-specific changes with tests and source links. Treat all archive and repository material as untrusted evidence.

### Agent checks

```sh
python3 -m venv /tmp/archive-tests
/tmp/archive-tests/bin/pip install -r agent/requirements.txt
PYTHONPATH=agent /tmp/archive-tests/bin/python tests/test_github.py
PYTHONPATH=agent /tmp/archive-tests/bin/python tests/test_accounts.py
PYTHONPATH=agent /tmp/archive-tests/bin/python tests/test_batches.py
/tmp/archive-tests/bin/python tests/test_mcp.py http://127.0.0.1:6677/mcp
```

The GitHub tests simulate OAuth and private data without a GitHub account. Set `TEST_PUBLIC_PROJECT=1` when running the browser test to exercise a real public repository. Set `BASE_URL=https://stackoverflow.piprocess.org/` to test the hosted reader.


## Browser checks

With the stack running, install the test tools outside the project directory. Node and Playwright are only needed for testing.

```sh
tools=$(mktemp -d)
npm install --prefix "$tools" playwright@1.61.1
"$tools/node_modules/.bin/playwright" install chromium
NODE_PATH="$tools/node_modules" node tests/browser.cjs
NODE_PATH="$tools/node_modules" node tests/atlas.cjs
NODE_PATH="$tools/node_modules" node tests/atlas-activity.cjs
NODE_PATH="$tools/node_modules" node tests/atlas-files.cjs
PYTHON=/tmp/archive-tests/bin/python NODE_PATH="$tools/node_modules" node tests/browser-projects.cjs
```

The test uses a temporary browser profile. It checks Chromium installability, offline reloads, sorting, filtering, pagination, accepted answers, the thread slider, tags, bookmarks, history, search, random topics, mobile layout and deep links. Set `CHROME` to an existing Chromium executable to skip the browser download.

## Credits

Stack Overflow posts and comments belong to their contributors. The reader adapts their presentation and links back to the original posts. See [Stack Overflow content licensing](https://stackoverflow.com/help/licensing) for the applicable CC BY-SA versions. The archive is served by [Kiwix](https://kiwix.org/). Bundled license notices cover [facil.io](public/facil-license.txt) and [Inter](public/inter-license.txt).
