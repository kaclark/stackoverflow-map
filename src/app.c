// Freestanding wasm32 controller. host.js supplies browser primitives.
typedef const char *Str;
#define export(name) __attribute__((export_name(#name)))
extern Str get(Str, Str), item(Str, int, Str), read(Str), hash(void), url(void), encode(Str),
    decode(Str);
extern int has(Str, Str), count(Str), position(void), narrow(void), write(Str, Str);
extern void set(Str, Str, Str), attr(Str, Str, Str), css(Str, Str, int), append(Str, Str);
extern void hideItem(Str, int, int), move(Str, int, int), focus(Str), blur(void), jump(Str),
    scroll(int);
extern void title(Str), navigate(Str, int), request(Str, int, Str), render(Str, int), pin(Str, int);
extern void copy(Str), later(Str, int), install(void);
extern int topOf(Str), remaining(void);
extern void replaceHash(Str);
extern void checkIdentity(void);

static char scratch[4194304];
static unsigned used;
export(reserve) char *reserve(unsigned size) {
  if (size > sizeof scratch - used)
    __builtin_trap();
  char *s = scratch + used;
  used += size;
  s[size - 1] = 0;
  return s;
}
static int len(Str s) {
  int i = 0;
  while (s[i])
    i++;
  return i;
}
static int cmp(Str a, Str b) {
  while (*a && *a == *b) {
    a++;
    b++;
  }
  return (unsigned char)*a - (unsigned char)*b;
}
static int eq(Str a, Str b) { return !cmp(a, b); }
static void assign(char *out, int capacity, Str s) {
  while (--capacity > 0 && *s)
    *out++ = *s++;
  *out = 0;
}
#define store(out, s) assign(out, sizeof(out), s)
static Str join(Str a, Str b) {
  char *s = reserve(len(a) + len(b) + 1), *p = s;
  while (*a)
    *p++ = *a++;
  while (*b)
    *p++ = *b++;
  return s;
}
static Str wrap(Str a, Str b, Str c) { return join(join(a, b), c); }
static Str num(unsigned n) {
  char *s = reserve(12) + 11;
  do {
    *--s = '0' + n % 10;
    n /= 10;
  } while (n);
  return s;
}
static int integer(Str s) {
  int n = 0, sign = *s == '-' ? -1 : 1;
  if (sign < 0)
    s++;
  while (*s >= '0' && *s <= '9' && n < 100000000)
    n = n * 10 + *s++ - '0';
  return n * sign;
}
static int valid_id(Str s) {
  if (!*s || len(s) > 10)
    return 0;
  while (*s) {
    if (*s < '0' || *s > '9')
      return 0;
    s++;
  }
  return 1;
}
static Str part(Str *p, char delimiter) {
  Str start = *p;
  while (**p && **p != delimiter)
    (*p)++;
  int n = *p - start;
  if (**p)
    (*p)++;
  char *s = reserve(n + 1);
  assign(s, n + 1, start);
  return s;
}
static void show(Str selector, int yes) { css(selector, "hidden", !yes); }
static void text(Str s, Str v) { set(s, "textContent", v); }
static void expanded(Str s, int yes) { attr(s, "aria-expanded", yes ? "true" : "false"); }
static void toast(Str msg) {
  text("#toast", msg);
  show("#toast", 1);
  later("hide-toast", 2600);
}
static void menus(int filter, int profile) {
  show("#filters", filter);
  show("#profile", profile);
  expanded("#filterButton", filter);
  expanded("#reader", profile);
}

enum Mode {
  TOPICS,
  TAGS,
  TAG,
  SEARCH,
  BOOKMARKS,
  HISTORY,
  THREAD,
  ABOUT,
  RANDOM,
  PROJECTS,
  FEED,
  ATLAS
};
static enum Mode mode;
static int page, serial, ascending, minimum, offset, loaded, more;
static char view[1100], id[12], answer[12], endpoint[1400];
static char sort[18], status[12], lastList[1100];
static Str historyKey = "recent", bookmarkKey = "saved";

export(pending) int pending(void) { return serial; }
static void busy(int yes) {
  show("#loading", yes);
  show("#more", !yes && more && mode <= SEARCH);
  show("#error", 0);
}
static void fetch_page(void) {
  busy(1);
  text("#loading span", mode == SEARCH                     ? "Searching the archive…"
                        : mode == TAGS                     ? "Loading tags…"
                        : mode == THREAD || mode == RANDOM ? "Loading topic…"
                                                           : "Loading topics…");
  Str path = mode <= SEARCH ? join(endpoint, num(page)) : endpoint;
  request(path, ++serial, 0);
}
static void sort_rows(void) {
  css(".columns button", "active", 0);
  css(".columns button", "asc", 0);
  if (!*sort)
    return;
  Str selector = wrap(".columns [data-value='", sort, "']");
  css(selector, "active", 1);
  css(selector, "asc", ascending);
  // Binary insertion keeps equal rows in archive order.
  int n = count("#rows .row");
  for (int i = 1; i < n; i++) {
    unsigned mark = used;
    Str value = item("#rows", i, sort);
    int lo = 0, hi = i;
    while (lo < hi) {
      int mid = (lo + hi) / 2;
      Str other = item("#rows", mid, sort);
      int delta = eq(sort, "activity") ? cmp(value, other) : integer(value) - integer(other);
      if (ascending ? delta < 0 : delta > 0)
        hi = mid;
      else
        lo = mid + 1;
    }
    if (lo != i)
      move("#rows", i, lo);
    used = mark;
  }
}
static void filter(void) {
  int n = count("#rows .row"), visible = 0;
  css("#filterButton", "active", minimum || !eq(status, "all"));
  if (mode == TAGS) {
    show("#empty", 0);
    return;
  }
  for (int i = 0; i < n; i++) {
    unsigned mark = used;
    int solved = integer(item("#rows", i, "solved"));
    int ok = eq(status, "all") || (eq(status, "open") && !solved) ||
             (eq(status, "solved") && solved) ||
             (eq(status, "none") && !integer(item("#rows", i, "answers")));
    if (minimum > 0 && integer(item("#rows", i, "votes")) < minimum)
      ok = 0;
    hideItem("#rows", i, !ok);
    visible += ok;
    used = mark;
  }
  show("#empty", !visible);
  if (!visible)
    text("#empty", n                   ? "No loaded topics match these filters."
                   : mode == HISTORY   ? "Topics you read will appear here."
                   : mode == BOOKMARKS ? "Open a topic and choose Bookmark to save it here."
                                       : "No topics found. Try a different search.");
  show("#clear", mode == HISTORY && n);
}

// Persist a compact row per topic and ordered lists of IDs. Only saved
// topics are pinned outside the browser's bounded recent-response cache.
static Str key(Str topic) { return join("row:", topic); }
static int contains(Str list, Str target) {
  while (*list)
    if (eq(part(&list, ','), target))
      return 1;
  return 0;
}
static int remember(Str name, int add) {
  int recent = eq(name, historyKey);
  Str list = read(name), saved = recent ? read(bookmarkKey) : read(historyKey);
  if (add && !write(key(id), get("#summary", "innerHTML")))
    return 0;
  char *out = reserve(len(list) + 16), *p = out;
  if (add) {
    for (Str s = id; *s; s++)
      *p++ = *s;
    *p++ = ',';
  }
  int n = add;
  while (*list) {
    Str x = part(&list, ',');
    if (eq(x, id) || !valid_id(x))
      continue;
    if (recent && n >= 100) {
      if (!contains(saved, x))
        write(key(x), 0);
      continue;
    }
    for (Str s = x; *s; s++)
      *p++ = *s;
    *p++ = ',';
    n++;
  }
  *p = 0;
  if (!add && !contains(saved, id))
    write(key(id), 0);
  return write(name, out);
}
static void local_list(void) {
  text("#rows", "");
  Str list = read(mode == BOOKMARKS ? bookmarkKey : historyKey);
  while (*list) {
    Str x = part(&list, ',');
    unsigned mark = used;
    if (valid_id(x))
      append("#rows", read(key(x)));
    used = mark;
  }
  filter();
}
static void saved_state(void) {
  int saved = contains(read(bookmarkKey), id);
  css("#save", "active", saved);
  attr("#save", "aria-pressed", saved ? "true" : "false");
  text("#save span", saved ? "Saved" : "Bookmark");
}
static void go(Str destination) {
  if (!eq(destination, hash()))
    navigate(destination, 0);
}
static int totalPosts, currentPost;
static Str postAt(int index) { return wrap("#thread > .post:nth-of-type(", num(index), ")"); }
static void track(void) {
  if (totalPosts < 2)
    return;
  int first = 1, last = totalPosts;
  if (remaining() <= 1 && position() > 0)
    first = last;
  while (first < last) {
    int mid = (first + last + 1) / 2;
    if (topOf(postAt(mid)) <= 140)
      first = mid;
    else
      last = mid - 1;
  }
  if (currentPost != first) {
    currentPost = first;
    set("#progress", "value", num(first));
    text("#place", wrap(num(first), " / ", num(totalPosts)));
  }
}
export(scrolled) void scrolled(void) {
  track();
  used = 0;
}
static int polling, granting, open_report;

static int matches(Str name, Str query) {
  if (!*query)
    return 1;
  for (; *name; name++) {
    int i = 0;
    while (query[i] && name[i]) {
      char c = query[i];
      if (name[i] != (c >= 'A' && c <= 'Z' ? c + 32 : c))
        break;
      i++;
    }
    if (!query[i])
      return 1;
  }
  return 0;
}

static void filter_repositories(Str query) {
  int n = count("#repoList > div"), visible = 0;
  for (int i = 0; i < n; i++) {
    unsigned mark = used;
    int ok = matches(item("#repoList", i, "search"), query);
    hideItem("#repoList", i, !ok);
    visible += ok;
    used = mark;
  }
  show("#noRepos", !visible);
  set("#repoList", "scrollTop", "0");
}

static void project(Str path, Str payload) {
  polling = granting = 0;
  open_report = eq(path, "/github/result") || eq(path, "/github/scan");
  busy(1);
  text("#projectPanel", "");
  text("#loading span", eq(path, "/github/scan") ? "Reading project files and matching topics…"
                                                 : "Loading GitHub projects…");
  request(path, ++serial, payload);
}

// Keep the map beside the report it opens, including during live batch updates.
static void reportLinks(void) {
  int rows = count(".repoResults > .repoRow");
  for (int i = 1; i <= rows; i++) {
    unsigned mark = used;
    Str row = wrap(".repoResults > .repoRow:nth-child(", num(i), ")");
    if (count(join(row, " [data-action='view-report']"))) {
      Str name = item(row, 1, "value");
      append(row, "<button class='btn repoMap' data-action='map-report'><svg "
                  "aria-hidden='true'><use href='#i-atlas'/></svg>Map</button>");
      Str button = join(row, " .repoMap");
      attr(button, "data-value", name);
      attr(button, "aria-label", join("Map matches for ", name));
    }
    used = mark;
  }
  if (count(".repoMap"))
    append(".batchSummary", "<a class='btn batchMap' href='#atlas/scan'>Map all matches ↗</a>");
}

#include "atlas.c"
static int fromFeed, fromProjects, feedScroll, reportIndex;
static char scope[8], feedRepo[160];

static void filterFeed(void) {
  if (!count("#feedItems"))
    return;
  store(scope, get("#feedScope", "value"));
  store(feedRepo, get("#feedRepo", "value"));
  int n = count("#feedItems article"), visible = 0;
  used = (used + 3) & ~3u;
  int *seen = (int *)reserve((n + 1) * sizeof(int));
  for (int i = 0; i < n; i++) {
    unsigned mark = used;
    int matched = (!*feedRepo || eq(item("#feedItems", i, "repo"), feedRepo)) &&
                  (!eq(scope, "mine") || eq(item("#feedItems", i, "mine"), "1"));
    int qid = integer(item("#feedItems", i, "id"));
    for (int j = 0; matched && j < visible; j++)
      if (seen[j] == qid)
        matched = 0;
    if (matched)
      seen[visible++] = qid;
    hideItem("#feedItems", i, !matched);
    used = mark;
  }
  show("#emptyFilter", !visible);
  text("#feedCount", join(num(visible), visible == 1 ? " question" : " questions"));
}

// Keep private context outside the public thread response used by offline bookmarks.
static void threadContext(Str kind, Str rest) {
  text("#threadMatch", "");
  fromFeed = fromProjects = 0;
  if (!eq(kind, "topic") || !valid_id(rest))
    return;
  if (mode == ATLAS && selected.p.id == (unsigned)integer(rest) && !has("#codeMatch", "hidden")) {
    append("#threadMatch", "<div class='matchContext'><strong>Why this matched</strong> <span "
                           "class='matchRepo'></span><p></p><div class='refs'></div></div>");
    text("#threadMatch .matchRepo", get("#sourceName", "textContent"));
    text("#threadMatch p", get("#atlasWhy", "textContent"));
    if (!has("#revision", "hidden")) {
      append("#threadMatch .matchRepo",
             " · <a class='commitLink' rel='noreferrer' target='_blank'></a>");
      text("#threadMatch .commitLink", get("#revisionLink", "textContent"));
      attr("#threadMatch .commitLink", "href", get("#revisionLink", "href"));
    }
    append("#threadMatch .refs", get("#atlasLinks", "innerHTML"));
    if (!fileMode && count("#moreSources article")) {
      append("#threadMatch",
             "<details class='threadSources'><summary></summary><div></div></details>");
      text("#threadMatch summary", get("#sourceCount", "textContent"));
      append("#threadMatch .threadSources > div", get("#moreSources", "innerHTML"));
      while (count("#threadMatch .refFooter button"))
        set("#threadMatch .refFooter button", "outerHTML", "");
    }
  } else if (mode == PROJECTS || mode == FEED) {
    Str selector = wrap(mode == FEED ? "#feedItems article:not([hidden])[data-id='"
                                     : ".report article[data-id='",
                        rest, "'] .matchContext");
    if (mode == PROJECTS && reportIndex) {
      Str specific = join(wrap(".report article:nth-of-type(", num(reportIndex), ")"),
                          wrap("[data-id='", rest, "'] .matchContext"));
      if (count(specific))
        selector = specific;
    }
    if (!count(selector))
      return;
    append("#threadMatch", get(selector, "outerHTML"));
    fromFeed = mode == FEED;
    fromProjects = mode == PROJECTS;
    if (fromFeed)
      feedScroll = position();
  }
}

static void loadFeed(int refresh) {
  busy(1);
  text("#loading span", refresh ? "Checking for new commits…" : "Loading your commit feed…");
  request(refresh ? "/github/refresh-feed" : "/github/feed", ++serial, refresh ? "" : 0);
}

static void route(void) {
  polling = granting = 0;
  serial++;
  currentPost = totalPosts = 0;
  show("#timeline,#toast", 0);
  menus(0, 0);
  if (narrow())
    css("body", "collapse", 0);
  if (mode <= HISTORY && *view) {
    offset = position();
    store(lastList, view);
  }
  Str loc = hash();
  store(view, *loc ? loc : "topics");
  Str rest = view, kind = part(&rest, '/');
  if (!eq(kind, "feed") && mode != FEED) {
    feedScroll = 0;
    *scope = *feedRepo = 0;
  }
  threadContext(kind, rest);
  reportIndex = 0;
  if (mode == FEED)
    text("#feed", "");
  if (mode == ATLAS)
    returnToAtlas = eq(kind, "topic");
  else if (mode != THREAD || !eq(kind, "atlas"))
    returnToAtlas = 0;
  mode = eq(kind, "tags")                            ? TAGS
         : eq(kind, "tag")                           ? TAG
         : eq(kind, "search")                        ? SEARCH
         : eq(kind, "bookmarks")                     ? BOOKMARKS
         : eq(kind, "history")                       ? HISTORY
         : (eq(kind, "topic") || eq(kind, "answer")) ? THREAD
         : eq(kind, "projects")                      ? PROJECTS
         : eq(kind, "feed")                          ? FEED
         : eq(kind, "atlas")                         ? ATLAS
         : eq(kind, "about")                         ? ABOUT
         : eq(kind, "random")                        ? RANDOM
                                                     : TOPICS;
  show("#listing", mode <= HISTORY);
  show("#about", mode == ABOUT);
  show("#atlas", mode == ATLAS);
  css("body", "mapping", mode == ATLAS);
  if (mode != ATLAS && !returnToAtlas && (activeLayer == 1 || nsource || nrepos)) {
    resetPins();
    activeLayer = 0;
  }
  show("#projects", mode == PROJECTS);
  show("#feed", mode == FEED);
  if (mode != ATLAS)
    text("#projectPanel", "");
  show("#discussion", mode == THREAD);
  css("nav a", "active", 0);
  Str current = mode == TAG ? join("tag/", encode(decode(rest)))
                : mode == TOPICS || mode == SEARCH || mode >= THREAD ? "topics"
                                                                     : kind;
  if (mode == PROJECTS)
    current = "projects";
  if (mode == FEED)
    current = "feed";
  if (mode == ABOUT)
    current = "about";
  css(wrap("nav a:not(.alltags)[href=\"#", current, "\"]"), "active", 1);
  set("#query", "value", mode == SEARCH ? decode(rest) : "");
  busy(0);
  scroll(0);
  if (mode == ATLAS) {
    atlasEnter(rest);
    text("#projectPanel", "");
    return;
  }
  if (mode == FEED) {
    title("Commit feed · Stack Overflow Archive");
    loadFeed(0);
    return;
  }
  if (mode == PROJECTS) {
    title("GitHub projects · Stack Overflow Archive");
    project(eq(rest, "denied")     ? "/github/panel?denied=1"
            : eq(rest, "conflict") ? "/github/panel?conflict=1"
                                   : "/github/panel",
            0);
    return;
  }
  if (mode == ABOUT) {
    title("About · Stack Overflow Archive");
    return;
  }
  if (mode == THREAD || mode == RANDOM) {
    text("#backText", fromFeed        ? "Back to feed"
                      : fromProjects  ? "Back to projects"
                      : returnToAtlas ? (fileMode ? "Back to files" : "Back to atlas")
                                      : "Back to topics");
    show("#save", 0);
    text("#thread", "");
    if (mode == RANDOM)
      store(endpoint, "/api/random");
    else {
      Str tid = part(&rest, '/');
      store(id, valid_id(tid) ? tid : "0");
      store(answer, eq(kind, "answer") ? id : valid_id(rest) ? rest : "");
      store(endpoint, join(eq(kind, "answer") ? "/api/topic?answer=" : "/api/topic?id=", id));
    }
    fetch_page();
    return;
  }
  Str heading = mode == SEARCH      ? wrap("Results for “", decode(rest), "”")
                : mode == TAGS      ? "Tags"
                : mode == TAG       ? join("Tagged ", decode(rest))
                : mode == BOOKMARKS ? "Bookmarks"
                : mode == HISTORY   ? "History"
                                    : "All topics";
  text("#heading", heading);
  title(join(heading, " · Stack Overflow Archive"));
  show("#tagSearch", mode == TAGS);
  show(".columns,#filterButton", mode != TAGS);
  show("#random", mode != HISTORY && mode != BOOKMARKS);
  css("#rows", "tag-grid", mode == TAGS);
  Str arg = encode(decode(rest));
  store(endpoint, mode == SEARCH ? wrap("/api/topics?q=", arg, "&page=")
                  : mode == TAG  ? wrap("/api/topics?tag=", arg, "&page=")
                  : mode == TAGS ? "/api/tags?page="
                                 : "/api/topics?page=");
  if (loaded && eq(lastList, view) && mode <= SEARCH) {
    page = loaded;
    scroll(offset);
    return;
  }
  loaded = more = ascending = minimum = 0;
  page = 1;
  store(sort, mode == TOPICS || mode == TAG ? "votes" : "");
  store(status, "all");
  css("#filterButton", "active", 0);
  show("#clear,#more,#empty", 0);
  text("#rows", "");
  sort_rows();
  if (mode == BOOKMARKS || mode == HISTORY)
    local_list();
  else
    fetch_page();
}
export(received) void received(int code) {
  if (polling) {
    polling = 0;
    if (code == 401) {
      project("/github/panel", 0);
      return;
    }
    if (code == 200) {
      Str pos = get(".repoResults", "scrollTop");
      render("#batch", 0);
      reportLinks();
      if (*pos && count(".repoResults"))
        set(".repoResults", "scrollTop", pos);
    }
    if (count("#batchRunning"))
      later("scan-progress", code == 200 ? 2500 : 6000);
    used = 0;
    return;
  }
  busy(0);
  if (code != 200) {
    show("#more", 0);
    show("#error", 1);
    text("#error p", code == 404   ? "This topic or tag isn’t in the archive."
                     : code == 400 ? "Please check the tag or search term."
                     : code == 0   ? "Offline. Open a saved topic or reconnect to the archive."
                                   : "Couldn’t reach the archive. Please try again.");
  } else if (mode == FEED) {
    int y = position();
    render("#feed", 0);
    if (count("#feedScope")) {
      if (*scope)
        set("#feedScope", "value", scope);
      set("#feedRepo", "value", feedRepo);
      if (!*get("#feedRepo", "value"))
        set("#feedRepo", "value", "");
      filterFeed();
    }
    if (count("#updatingFeed"))
      later("feed-progress", 5000);
    scroll(feedScroll ? feedScroll : y);
    feedScroll = 0;
  } else if (mode == PROJECTS) {
    render("#projectPanel", 0);
    reportLinks();
    if (count(".report .tags"))
      append(".report .tags", "<a class='reportMap' href='#atlas/report'>Map this report ↗</a>");
    checkIdentity();
    if (count("#batchRunning"))
      later("scan-progress", 2500);
    if (open_report == 2 && count(".report .recommendation") && !count("#projectPanel .notice"))
      go("atlas/report");
    else if (open_report)
      jump(count("#projectPanel .notice") ? "#projectPanel .notice" : ".report");
  } else if (mode == RANDOM) {
    render("#thread", 0);
    navigate(join("topic/", get("#picked", "textContent")), 1);
  } else if (mode == THREAD) {
    render("#thread", 0);
    Str canonical = get(".thread-head", "id");
    if (valid_id(canonical) && !eq(canonical, id)) {
      store(id, canonical);
      store(endpoint, join("/api/topic?id=", id));
      store(view, join(join("topic/", id), *answer ? join("/", answer) : ""));
      replaceHash(view);
    }
    title(join(get("#title", "textContent"), " · Stack Overflow Archive"));
    remember(historyKey, 1);
    saved_state();
    show("#save", 1);
    totalPosts = count("#thread > .post");
    show("#timeline", totalPosts > 1);
    set("#progress", "max", num(totalPosts));
    if (*answer)
      jump(join("#post-", answer));
    track();
  } else {
    render("#rows", page > 1);
    more = count("#rows .more") > 0;
    if (more)
      set("#rows .more", "outerHTML", "");
    show("#more", more);
    loaded = page;
    sort_rows();
    filter();
  }
  used = 0;
}
static void handle(Str event, Str value) {
  if (eq(event, "init")) {
    checkIdentity();
    css("html", "dark", eq(read("theme"), "dark"));
    route();
  } else if (eq(event, "route"))
    route();
  else if (mode == ATLAS)
    atlasEvent(event, value);
  else if ((eq(event, "map-feed") || eq(event, "map-change")) && mode == FEED) {
    targetQuestion = integer(value);
    store(targetRepo, feedRepo);
    go(eq(scope, "mine") ? "atlas/mine" : "atlas/commits");
  } else if (eq(event, "feed-filter") && mode == FEED)
    filterFeed();
  else if (eq(event, "refresh-feed") && mode == FEED)
    loadFeed(1);
  else if (eq(event, "feed-progress") && mode == FEED && count("#updatingFeed"))
    request("/github/feed", ++serial, 0);
  else if (eq(event, "retry") && mode == FEED)
    loadFeed(0);
  else if (eq(event, "report-question") && mode == PROJECTS)
    reportIndex = integer(value);
  else if (eq(event, "report-files") && mode == PROJECTS) {
    store(targetRepo, get(".report h2", "textContent"));
    go("atlas/files");
  } else if (eq(event, "scan"))
    project("/github/scan", value);
  else if (eq(event, "filter-repos"))
    filter_repositories(value);
  else if (eq(event, "grant"))
    granting = 1;
  else if (eq(event, "focus") && granting && mode == PROJECTS)
    project("/github/panel", 0);
  else if (eq(event, "scan-all"))
    project("/github/scan-all", "");
  else if (eq(event, "stop-scan"))
    project("/github/stop", "");
  else if (eq(event, "view-report"))
    project("/github/result", value);
  else if (eq(event, "map-report")) {
    project("/github/result", value);
    open_report = 2;
  } else if (eq(event, "scan-progress") && mode == PROJECTS && count("#batchRunning")) {
    polling = 1;
    request("/github/progress", ++serial, 0);
  } else if (eq(event, "unlink"))
    project("/github/unlink", "");
  else if (eq(event, "logout"))
    project("/github/logout", "");
  else if (eq(event, "share-report"))
    project("/github/share", "");
  else if (eq(event, "revoke"))
    project("/github/revoke", "");
  else if (eq(event, "retry") && mode == PROJECTS)
    project("/github/panel", 0);
  else if (eq(event, "menu")) {
    menus(0, 0);
    css("body", "collapse", -1);
  } else if (eq(event, "theme")) {
    css("html", "dark", -1);
    write("theme", has("html", "dark") ? "dark" : "light");
  } else if (eq(event, "profile"))
    menus(0, has("#profile", "hidden"));
  else if (eq(event, "popular")) {
    css("#shortcuts", "hidden", -1);
    expanded("#popular", !has("#shortcuts", "hidden"));
  } else if (eq(event, "dismiss")) {
    menus(0, 0);
    if (narrow())
      css("body", "collapse", 0);
  } else if (eq(event, "search") || eq(event, "find-tag")) {
    blur();
    Str dest = *value ? join(eq(event, "search") ? "search/" : "tag/", encode(value)) : "topics";
    if (eq(dest, hash()))
      route();
    else
      go(dest);
  } else if (eq(event, "sort")) {
    ascending = eq(value, sort) ? !ascending : 0;
    store(sort, value);
    sort_rows();
  } else if (eq(event, "filters")) {
    set("#status", "value", status);
    set("#minimum", "value", minimum ? num(minimum) : "");
    menus(has("#filters", "hidden"), 0);
  } else if (eq(event, "apply") || eq(event, "reset")) {
    int reset = eq(event, "reset");
    store(status, reset ? "all" : get("#status", "value"));
    minimum = reset ? 0 : integer(get("#minimum", "value"));
    menus(0, 0);
    filter();
  } else if (eq(event, "more")) {
    page++;
    fetch_page();
  } else if (eq(event, "retry"))
    fetch_page();
  else if (eq(event, "save")) {
    int add = !contains(read(bookmarkKey), id);
    if (remember(bookmarkKey, add)) {
      pin(endpoint, add);
      saved_state();
      toast(add ? "Topic bookmarked" : "Bookmark removed");
    } else
      toast("Couldn’t update browser storage");
  } else if (eq(event, "clear")) {
    Str list = read(historyKey), saved = read(bookmarkKey);
    while (*list) {
      Str x = part(&list, ',');
      unsigned mark = used;
      if (!contains(saved, x))
        write(key(x), 0);
      used = mark;
    }
    write(historyKey, 0);
    local_list();
  } else if (eq(event, "back"))
    go(fromFeed        ? "feed"
       : fromProjects  ? "projects"
       : returnToAtlas ? (activeLayer == 1 ? mapRoute() : "atlas/archive")
       : *lastList     ? lastList
                       : "topics");
  else if (eq(event, "jump") && valid_id(value))
    jump(join("#post-", value));
  else if (eq(event, "answers"))
    jump("#responses");
  else if (eq(event, "start"))
    scroll(0);
  else if (eq(event, "end"))
    jump(postAt(totalPosts));
  else if (eq(event, "seek")) {
    int index = integer(value);
    if (index == 1)
      scroll(0);
    else if (index > 1 && index <= totalPosts)
      jump(postAt(index));
  } else if (eq(event, "share"))
    copy(url());
  else if (eq(event, "copy"))
    copy(0);
  else if (eq(event, "copied"))
    toast("Copied to clipboard");
  else if (eq(event, "copy-error"))
    toast("Clipboard unavailable");
  else if (eq(event, "quota"))
    toast("Couldn’t keep an offline copy");
  else if (eq(event, "hide-toast"))
    show("#toast", 0);
  else if (eq(event, "installable"))
    show("#install", 1);
  else if (eq(event, "install")) {
    install();
    show("#install", 0);
    menus(0, 0);
  }
}
export(identity) void identity(Str name) {
  Str destination =
      *name ? "#projects" : "https://stackoverflow.piprocess.org/github/sign-in?connect=1";
  attr("#accountLink", "href", destination);
  attr("#accountMenu", "href", destination);
  text("#accountLink", *name ? name : "Sign in");
  text("#accountMenu", *name ? join("Signed in as ", name) : "Sign in to the archive");
  used = 0;
}
export(action) void action(Str event, Str value) {
  handle(event, value);
  used = 0;
}
export(key) int keypress(Str keyname) {
  int handled = 1;
  if (eq(keyname, "/"))
    focus(mode == ATLAS ? "#atlasQuery" : "#query");
  else if (mode == ATLAS) {
    if (eq(keyname, "Escape")) {
      if (!has("#atlasInfo", "hidden"))
        show("#atlasInfo", 0);
      else
        navigate("topics", 0);
    } else if (eq(keyname, "+") || eq(keyname, "="))
      atlasEvent("atlas-in", "");
    else if (eq(keyname, "-"))
      atlasEvent("atlas-out", "");
    else if (eq(keyname, "ArrowLeft"))
      skyPointer(1, 60, 0, 0);
    else if (eq(keyname, "ArrowRight"))
      skyPointer(1, -60, 0, 0);
    else if (eq(keyname, "ArrowUp"))
      skyPointer(1, 0, 60, 0);
    else if (eq(keyname, "ArrowDown"))
      skyPointer(1, 0, -60, 0);
    else
      handled = 0;
  } else if (eq(keyname, "Escape")) {
    blur();
    handle("dismiss", "");
  } else
    handled = 0;
  used = 0;
  return handled;
}
