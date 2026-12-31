// Topic Atlas: all camera, projection, filtering, navigation and hit testing lives in WASM.
extern void skyLoad(int, int, Str, Str), skyFrame(void), skyBase(void *, int, int);
extern void skyDot(float, float, int, float, int), skyLabel(float, float, Str, int, int);
extern void skyLink(float, float, float, float, float), skyHint(float, float, Str);
extern void skyChoice(int, Str, Str, int, Str, Str), skyOption(Str, int);
typedef unsigned short U16;
typedef struct {
  unsigned id;
  U16 x, y, t, a;
} Dot;
typedef struct {
  char name[28];
  int x, y, group, freq, total;
} Anchor;
typedef struct {
  Dot p;
  char title[640];
} Card;
typedef struct {
  float x, y, r;
  int i;
} Label;
typedef struct {
  int id, repo, type, change, pin, votes, solved, additions, deletions;
  char sha[65], date[12], tag[40], terms[90];
  int file;
  char level[32], reason[620], path[320];
  Str links;
} Source;
enum { TERMS = 1, CLOUD, QUERY, HITS, CLOSE, TIP, RECS, OLD, IMPORT, CONTEXT };
#define MAX_PINS 2048
#define SOURCES 4096
static Anchor land[2401];
static Dot dust[36000], closePoints[12];
static Card pins[MAX_PINS], nearby[12], selected;
static float pixels[36000][4];
static Label labels[65];
static int orderLabel[2401], pinSize[MAX_PINS], related[MAX_PINS], returnToAtlas;
static int nland;
static void orderLabels(void) {
  Str priority =
      "python,java,sql,c++,react,javascript,pandas,android,css,git,docker,regex,ios,spring,html,"
      "api,json,php,c#,string,linux,excel,azure,swift,image,angular,google,mysql,Other";
  int k = 0;
  while (*priority) {
    Str word = part(&priority, ',');
    for (int j = 0; j < nland; j++)
      if (eq(word, land[j].name)) {
        orderLabel[k++] = j;
        break;
      }
  }
  int front = k;
  for (int j = 0; j < nland; j++) {
    int seen = 0;
    for (int i = 0; i < front; i++)
      if (orderLabel[i] == j)
        seen = 1;
    if (!seen)
      orderLabel[k++] = j;
  }
}
static Source sources[SOURCES];
static char linkPool[4194304];
static unsigned linkUsed;

static void originLinks(Str target, Str data) {
  text(target, "");
  while (*data) {
    Str path = part(&data, '\t'), link = part(&data, '\t'), kind = part(&data, '\t');
    Str prefix = "https://github.com/", probe = link;
    while (*prefix && *prefix == *probe) {
      prefix++;
      probe++;
    }
    if (*prefix || !*path)
      break;
    append(target, "<a target='_blank' rel='noreferrer' "
                   "class='originLink'><span></span><code></code><b aria-hidden='true'>↗</b></a>");
    Str a = join(target, " .originLink:last-child");
    attr(a, "href", link);
    text(join(a, " span"), kind);
    text(join(a, " code"), path);
  }
}
static char repos[512][150], scanQueue[512][150], searchText[144];
static int sequence[12], ndust, nlabels, npins, nnear, nsource, nrepos, repoFilter, activeLayer;
static int scanN, scanI, shared, fetchIndex, railNear, focusFirst, dirty, hover, hot, zoomTo,
    collecting;
static int lastMatch, singleReport, excluded, autoOpen;
static char targetPath[1024];
static float sw, sh, cx = 32768, cy = 32768, magnify = 1, dxTarget, dyTarget, scaleTarget, clockMs;
static unsigned seed = 83297;
static float clampf(float f, float a, float b) { return f < a ? a : f > b ? b : f; }
static float absf(float x) { return x < 0 ? -x : x; }
static float plotWidth(void) { return sw * .945f; }
static float plotHeight(void) { return sh > 420 ? sh - 91 : sh * .82f; }
static float px(float x) { return (x - cx) * magnify * plotWidth() / 65536 + sw / 2; }
static float py(float y) { return (y - cy) * magnify * plotHeight() / 65536 + sh / 2 + 6; }
static float wx(float x) { return cx + (x - sw / 2) * 65536 / magnify / plotWidth(); }
static float wy(float y) { return cy + (y - sh / 2 - 6) * 65536 / magnify / plotHeight(); }
static int inView(float x, float y) { return x >= 0 && y >= 0 && x < sw && y < sh; }
static void ask(int type, Str uri, Str payload) { skyLoad(type, ++sequence[type], uri, payload); }
static void statusMap(Str s) {
  text("#mapNote", s);
  show("#mapNote", *s);
}
static void transient(Str s) {
  statusMap(s);
  later("atlas-hide", 4300);
}
static void dirtySky(void) {
  dirty = 1;
  skyFrame();
}
static void loadCloud(void) {
  if (sw <= 0 || sh <= 0)
    return;
  Str path = "/atlas?view=";
  int box[] = {(int)clampf(wx(-sw * .17f), 0, 65535), (int)clampf(wy(-sh * .17f), 0, 65535),
               (int)clampf(wx(sw * 1.17f), 0, 65535), (int)clampf(wy(sh * 1.17f), 0, 65535)};
  for (int j = 0; j < 4; j++)
    path = wrap(path, j ? "," : "", num(box[j]));
  ask(CLOUD, path, 0);
}
static void camera(void) {
  cx = clampf(cx, 32768 / magnify, 65536 - 32768 / magnify);
  cy = clampf(cy, 32768 / magnify, 65536 - 32768 / magnify);
  hot = hover = 0;
  skyHint(0, 0, 0);
  dirtySky();
  int tenth = (int)(magnify * 10 + .5f);
  text("#zoomLevel", join(wrap(num(tenth / 10), ".", num(tenth % 10)), "×"));
  later("atlas-cloud", 170);
}
static void fly(float x, float y, float zoom) {
  dxTarget = x;
  dyTarget = y;
  scaleTarget = zoom;
  zoomTo = 1;
  skyFrame();
}
static void scaleAt(float x, float y, float ratio) {
  float a = wx(x), b = wy(y);
  zoomTo = 0;
  magnify = clampf(magnify * ratio, 1, 8192);
  cx += a - wx(x);
  cy += b - wy(y);
  camera();
}
static int indexPin(int id) {
  for (int i = 0; i < npins; i++)
    if (pins[i].p.id == (unsigned)id)
      return i;
  return -1;
}
// A pin can have multiple commits (even within one repository) and scan matches.
enum { SCAN = 1, TEAM = 2, MINE = 4 };
static int lens, onlyChange, proof, checked, reportTotal, targetQuestion;
static char targetRepo[150];
static int flags[MAX_PINS], groupFlags[MAX_PINS];
static int scopeMask(int v) { return v == 1 ? MINE : v == 2 ? MINE | TEAM : v == 3 ? SCAN : 7; }
static int fileMode;
static Str mapRoute(void) {
  if (fileMode)
    return "atlas/files";
  return lens == 1   ? "atlas/mine"
         : lens == 2 ? "atlas/commits"
         : lens == 3 ? "atlas/repos"
                     : "atlas/scan";
}
// The private file browser is indexed by repository and full path, never basename.
typedef struct {
  int repo, n, patterns;
  Str path;
} RepoFile;
static RepoFile files[SOURCES + 1];
static int nfiles, fileFocus, wantFiles, firstProof;
static int fileOrder[MAX_PINS], fileCount;
static Str byline(Source *s);
static Str shortRev(Source *s);
static int sourceFits(Source *s) {
  return (s->type & scopeMask(lens)) && (!repoFilter || s->repo == repoFilter) &&
         (!onlyChange || s->change == onlyChange);
}
static int fileKey(int repo, Str path) {
  if (!*path)
    return 0;
  for (int i = 1; i <= nfiles; i++)
    if (files[i].repo == repo && eq(files[i].path, path))
      return i;
  unsigned n = len(path) + 1;
  if (n > sizeof linkPool - linkUsed || nfiles >= SOURCES)
    return 0;
  char *p = linkPool + linkUsed;
  assign(p, n, path);
  linkUsed += n;
  files[++nfiles] = (RepoFile){repo, 0, 0, p};
  return nfiles;
}
static Str fileRow(int i) { return join("#rf", num(i)); }
static Str fileCard(int i) { return join("#fc", num(i)); }
static int strength(Source *s) {
  return eq(s->level, "Code pattern") ? 3 : eq(s->level, "Tag only") ? 1 : 2;
}
static int searchPath(Str path, Str q) {
  char *p = reserve(len(path) + 1), *d = p;
  while (*path) {
    char c = *path++;
    *d++ = c >= 'A' && c <= 'Z' ? c + 32 : c;
  }
  return matches(p, q);
}
static void filterFiles(Str query) {
  int visible = 0;
  for (int i = 1; i <= nfiles; i++)
    if (files[i].n) {
      unsigned mark = used;
      int hit = searchPath(files[i].path, query) || searchPath(repos[files[i].repo], query);
      show(fileRow(i), hit);
      visible += hit;
      used = mark;
    }
  text("#fileTotal", num(visible));
  show("#fileMiss", !visible);
  set("#fileList", "scrollTop", "0");
}
static void filePanel(void) {
  css("#atlas", "fileMode", fileMode);
  show("#fileBrowser", fileMode);
  show("#chosenFile", !fileMode && fileFocus);
  text("#chosenPath", fileFocus ? files[fileFocus].path : "");
  attr("#filesButton", "aria-pressed", fileMode ? "true" : "false");
}
static void fileList(void) {
  text("#fileList", "");
  set("#findFile", "value", "");
  int order[SOURCES], n = 0, last[MAX_PINS] = {0};
  for (int i = 1; i <= nfiles; i++)
    files[i].n = files[i].patterns = 0;
  for (int i = 1; i <= nfiles; i++) {
    RepoFile *file = files + i;
    for (int j = 0; j < nsource; j++) {
      Source *s = &sources[j];
      if (s->file != i || !sourceFits(s) || s->pin < 0)
        continue;
      if (last[s->pin] != i) {
        last[s->pin] = i;
        file->n++;
      }
      if (strength(s) == 3)
        file->patterns++;
    }
    if (!file->n)
      continue;
    int k = n++;
    while (k > 0) {
      RepoFile *other = &files[order[k - 1]];
      if (other->n > file->n || (other->n == file->n && other->patterns >= file->patterns))
        break;
      order[k] = order[k - 1];
      k--;
    }
    order[k] = i;
  }
  if (!n) {
    fileMode = fileFocus = 0;
    filePanel();
    return;
  }
  if (!fileFocus || !files[fileFocus].n)
    fileFocus = order[0];
  for (int k = 0; k < n; k++) {
    unsigned mark = used;
    int i = order[k];
    Str row = fileRow(i);
    append("#fileList", wrap("<button data-action='choose-file' id='rf", num(i),
                             "'><span></span><code></code><b></b></button>"));
    attr(row, "data-value", num(i));
    text(join(row, " span"), repos[files[i].repo]);
    text(join(row, " code"), files[i].path);
    text(join(row, " b"), num(files[i].n));
    used = mark;
  }
  append("#fileList", "<p class='hidden' id='fileMiss'>No matching files in this selection.</p>");
  text("#fileTotal", num(n));
  filePanel();
  set("#fileList", "scrollTop", get(fileRow(fileFocus), "offsetTop"));
}
static void fileCards(void) {
  if (!fileMode || !fileFocus)
    return;
  RepoFile *file = files + fileFocus;
  css("#fileList button", "picked", 0);
  css(fileRow(fileFocus), "picked", 1);
  text("#fileOwner", repos[file->repo]);
  text("#fileName", file->path);
  text("#fileSummary", join(num(file->n), file->n == 1 ? " suggested post" : " suggested posts"));
  text("#filePosts", "");
  firstProof = -1;
  fileCount = 0;
  int shown[MAX_PINS] = {0};
  for (int rank = 3; rank; rank--)
    for (int j = 0; j < nsource; j++) {
      Source *s = sources + j;
      if (s->file != fileFocus || s->pin < 0 || !sourceFits(s) || strength(s) != rank ||
          shown[s->pin])
        continue;
      if (firstProof < 0)
        firstProof = j;
      shown[s->pin] = 1;
      fileOrder[fileCount++] = j;
      unsigned mark = used;
      Str row = fileCard(s->pin);
      append("#filePosts",
             wrap("<article id='fc", num(s->pin),
                  "'><div class='fileLabel'><strong></strong><small></small></div><button "
                  "class='fileTitle' data-action='file-pin'></button><div "
                  "class='fileProofs'></div></article>"));
      attr(row, "data-rank", num(rank));
      text(join(row, " strong"), *s->level ? s->level : "Match");
      text(join(row, " small"), wrap(s->tag, " · ", join(num(pins[s->pin].p.a), " answers")));
      text(join(row, " .fileTitle"), pins[s->pin].title);
      attr(join(row, " .fileTitle"), "data-value", num(j));

      for (int k = 0; k <= nsource; k++) {
        int at = k ? k - 1 : j;
        Source *other = sources + at;
        if ((k && at == j) || other->pin != s->pin || other->file != fileFocus ||
            !sourceFits(other))
          continue;
        unsigned sub = used;
        Str group = join(row, " .fileProofs");
        append(group, "<section><small></small><p></p><div></div></section>");
        Str block = join(group, " section:last-child");
        Str who = other->change
                      ? wrap(byline(other), " · ", wrap(shortRev(other), " · ", other->date))
                      : "Repository scan";
        text(join(block, " small"), k ? wrap(who, " · ", other->level) : who);
        text(join(block, " p"), other->reason);
        originLinks(join(block, " div"), other->links);
        append(block, "<button data-action='file-read'>Read thread →</button>");
        attr(join(block, " button"), "data-value", num(at));
        used = sub;
      }
      int seen[SOURCES + 1] = {0}, otherFiles = 0;
      for (int k = 0; k < nsource; k++) {
        Source *other = sources + k;
        int f = other->file;
        if (!f || f == fileFocus || seen[f] || other->pin != s->pin || other->repo != s->repo ||
            !sourceFits(other))
          continue;
        seen[f] = 1;
        if (!otherFiles++)
          append(row, "<details><summary></summary></details>");
        unsigned sub = used;
        append(join(row, " details"), "<button data-action='choose-file'></button>");
        Str link = join(row, " details button:last-child");
        text(link, files[f].path);
        attr(link, "data-value", num(f));
        used = sub;
      }
      if (otherFiles)
        text(join(row, " summary"),
             wrap("Also matched ", num(otherFiles),
                  otherFiles == 1 ? " other file in this repo" : " other files in this repo"));
      used = mark;
    }
  set("#fileReading", "scrollTop", "0");
}

static int fits(Source *s) { return sourceFits(s) && (!fileFocus || s->file == fileFocus); }
static Str byline(Source *s) {
  return s->type == MINE ? "Your commit" : s->type == TEAM ? "Commit" : "Repo scan";
}
static Str shortRev(Source *s) {
  char *hash = reserve(9);
  assign(hash, 9, s->sha);
  return hash;
}
static void resetFlags(void) {
  for (int i = 0; i < npins; i++)
    flags[i] = 0;
  for (int j = 0; j < nsource; j++) {
    Source *s = sources + j;
    s->pin = indexPin(s->id);
    if (s->pin >= 0 && fits(s))
      flags[s->pin] |= s->type;
  }
}
static int matchRepo(int id) {
  if (activeLayer != 1)
    return 1;
  int i = indexPin(id);
  return i >= 0 && flags[i];
}
static int matchCount(int id) {
  int n = 0;
  for (int i = 0; i < nsource; i++)
    if (sources[i].id == id && fits(&sources[i]))
      n++;
  return n;
}
static int scanPin(int i) {
  return i >= 0 && i < npins && pins[i].title[0] && (activeLayer != 1 || flags[i]);
}
static void timeline(void) {
  int previous = integer(get("#track", "scrollLeft"));
  text("#track", "");
  show("#changes", 0);
  if (singleReport || !reportTotal)
    return;
  int ends[2] = {-1, -1}, size = 0, totals[4] = {0}, mask[MAX_PINS] = {0};
  for (int i = 0; i < nsource; i++) {
    Source *s = &sources[i];
    if (s->pin < 0 || (repoFilter && s->repo != repoFilter))
      continue;
    mask[s->pin] |= s->type;
  }
  for (int j = 0; j < 4; j++) {
    for (int i = 0; i < npins; i++)
      if (mask[i] & scopeMask(j))
        totals[j]++;
    Str btn = wrap("#scanScopes button[data-value='", num(j), "']");
    set(btn, "disabled", totals[j] ? "" : "1");
    attr(btn, "aria-pressed", lens == j ? "true" : "false");
    text(join(btn, " b"), num(totals[j]));
  }
  // Several files may support the same question in one commit.
  for (int i = nsource - 1; i >= 0; i--) {
    Source *s = &sources[i];
    if (s->pin < 0 || !s->change || s->change != i + 1 || !(scopeMask(lens) & s->type) ||
        (repoFilter && s->repo != repoFilter))
      continue;
    unsigned mark = used;
    int two = 0;
    for (int k = i + 1; k < nsource && sources[k].change == s->change; k++)
      if (sources[k].id != s->id)
        two = 1;
    if (!size++)
      ends[0] = i;
    ends[1] = i;
    append("#track", "<button data-action='atlas-change'><i></i></button>");
    Str bar = "#track button:last-child";
    attr(bar, "data-value", num(s->change));
    attr(bar, "class", s->type == MINE ? "mine" : "team");
    attr(bar, "aria-pressed", onlyChange == s->change ? "true" : "false");
    unsigned lines = s->additions + s->deletions;
    unsigned level = 31 - __builtin_clz(lines + 1);
    attr(bar, "data-level", num(level > 12 ? 12 : level));
    Str tip = wrap(wrap(s->date, " · ", repos[s->repo]), " · ",
                   wrap(shortRev(s), " · ", two ? "2 questions" : "1 question"));
    tip = wrap(tip, " · ", join(num(lines), " lines changed"));
    attr(bar, "aria-label", join(join(byline(s), " · "), tip));
    attr(bar, "title", tip);
    used = mark;
  }
  if (!size)
    return;
  show("#changes", 1);
  set("#track", "scrollLeft", onlyChange ? num(previous) : get("#track", "scrollWidth"));
  text("#oldDate", sources[ends[0]].date);
  text("#newDate", size > 1 ? sources[ends[1]].date : "");
  text("#changeCount", join(num(size), size == 1 ? " matched commit" : " matched commits"));
  show("#clearRevision", onlyChange);
  text("#changeHint",
       onlyChange ? wrap(shortRev(&sources[onlyChange - 1]), " · ", sources[onlyChange - 1].date)
                  : "Choose a bar to isolate a commit");
  text("#coverage", repoFilter ? "Height shows lines changed · log scale"
                               : wrap(join(num(checked), " commits checked across "),
                                      num(reportTotal), " reports"));
}

static void scanControls(void) {
  if (activeLayer != 1)
    return;
  int total = 0, current = 0;
  for (int i = 0; i < npins; i++)
    if (scanPin(i)) {
      total++;
      if (pins[i].p.id == selected.p.id)
        current = total;
    }
  if (fileMode)
    for (int j = 0; j < fileCount; j++)
      if (sources[fileOrder[j]].id == (int)selected.p.id)
        current = j + 1;
  show("#matchNav", total > 0);
  show("#fitMatches", total > 0);
  show("#scanHint", total > 0 && !railNear && !reportTotal);
  text("#matchPlace",
       current ? wrap(num(current), " / ", num(total)) : join(num(total), " matches"));
  text("#matchCount", total ? num(total) : "");
  if (collecting) {
    text("#scanStatus", scanN ? wrap("Loading reports · ", num(scanI), join(" / ", num(scanN)))
                              : "Loading your reports…");
  } else if (total) {
    Str questions = join(num(total), total == 1 ? " question" : " questions");
    if (!repoFilter && !reportTotal)
      questions = join(questions, wrap(" from ", num(nrepos), nrepos == 1 ? " repo" : " repos"));
    if (excluded && !reportTotal)
      questions = join(questions, wrap(" · ", num(excluded), " skipped"));
    text("#scanStatus", questions);
  }
}
static void noScan(Str heading, Str reason) {
  collecting = 0;
  text("#emptyTitle", heading);
  text("#emptyReason", reason);
  text("#scanStatus", "No matches loaded");
  statusMap("");
  show("#scanEmpty", 1);
  show("#atlasCard,#atlasTabs,#topicChoices", 0);
  text("#repoChoice", "");
  skyOption("No reports available", 0);
  set("#repoChoice", "disabled", "1");
  show("#matchNav,#scanHint,#fitMatches", 0);
}
static void repoOptions(void) {
  if (!nrepos) {
    text("#repoChoice", "");
    skyOption("Loading repositories…", 0);
    set("#repoChoice", "disabled", "1");
    return;
  }
  set("#repoChoice", "disabled", "");
  text("#repoChoice", "");
  int counts[512] = {0}, active = 0, seen[MAX_PINS] = {0};
  for (int i = 1; i <= nrepos; i++) {
    for (int j = 0; j < nsource; j++) {
      Source *s = &sources[j];
      if (s->repo != i || !(s->type & scopeMask(lens)))
        continue;
      int k = s->pin;
      if (k >= 0 && seen[k] != i) {
        counts[i]++;
        seen[k] = i;
      }
    }
    if (counts[i])
      active++;
  }
  if (!singleReport)
    skyOption(wrap("All repositories (", num(active), ")"), 0);
  for (int i = 1; i <= nrepos; i++)
    if (counts[i])
      skyOption(wrap(repos[i], "  ·  ", num(counts[i])), i);
  if (singleReport) {
    repoFilter = 1;
    skyOption("Load all GitHub scans…", -1);
  }
  set("#repoChoice", "value", num(repoFilter));
}
static Str details(Dot p) {
  Str line = join(num(p.a), p.a == 1 ? " answer" : " answers");
  if (p.t < nland)
    line = wrap(land[p.t].name, "  ·  ", line);
  return line;
}
// Question-first navigation. Keep the strongest evidence first, then preserve
// the incoming order within a strength (recent commits before snapshots).
static int leadSource(int id) {
  int lead = -1;
  for (int i = 0; i < nsource; i++) {
    Source *s = sources + i;
    if (s->id == id && fits(s) && (lead < 0 || strength(s) > strength(sources + lead)))
      lead = i;
  }
  return lead;
}
static Str sourcePreview(Source *s) { return wrap(repos[s->repo], "  ›  ", s->path); }
static void expandCode(int yes) {
  css("#atlas", "readingCode", yes);
  expanded("#expandCode", yes);
  int m = selected.p.id ? matchCount(selected.p.id) : 0;
  text("#expandCode", yes ? "Collapse" : m > 1 ? join("Show all ", num(m)) : "Expand");
}
static void connectionRows(int id, int m) {
  int best[512] = {0}, repoList[512], nr = 0, nf = 0;
  unsigned char seenFile[SOURCES + 1] = {0};
  Source *main = sources + proof;
  // Keep other locations in the selected repository adjacent.
  repoList[nr++] = main->repo;
  best[main->repo] = proof + 1;
  for (int i = 0; i < nsource; i++) {
    Source *s = sources + i;
    if (s->id != id || !fits(s))
      continue;
    int prev = best[s->repo];
    if (!prev)
      repoList[nr++] = s->repo;
    if (!prev || strength(s) > strength(sources + prev - 1))
      best[s->repo] = i + 1;
    if (s->file && !seenFile[s->file]) {
      seenFile[s->file] = 1;
      nf++;
    }
  }
  Str metric = wrap(num(nr), nr == 1 ? " repo · " : " repos · ",
                    join(num(nf), nf == 1 ? " file" : " files"));
  text("#connectionStats", nf ? metric : join(num(nr), nr == 1 ? " repo" : " repos"));
  text("#sourceCount",
       m > 1 ? join(num(m - 1), m == 2 ? " more connection" : " more connections") : "");
  text("#jumpRepo select", "");
  show("#jumpRepo", nr > 1 && !fileMode);
  if (m < 2 || fileMode)
    return;
  for (int r = 0; r < nr; r++) {
    if (nr > 1) {
      int repo = repoList[r];
      append("#jumpRepo select", "<option></option>");
      text("#jumpRepo option:last-child", repos[repo]);
      attr("#jumpRepo option:last-child", "value", join("-", num(best[repo])));
    }
    int start = 1;
    for (int rank = 3; rank; rank--)
      for (int j = 0; j < nsource; j++) {
        Source *s = sources + j;
        if (j == proof || s->id != id || s->repo != repoList[r] || !fits(s) || strength(s) != rank)
          continue;
        unsigned mark = used;
        if (start) {
          append("#moreSources", "<section class='repoGroup'><h4><svg><use "
                                 "href='#i-repo'/></svg><span></span></h4></section>");
          text("#moreSources section:last-child h4 span", repos[s->repo]);
          start = 0;
        }
        Str group = "#moreSources section:last-child";
        append(group, "<article class='sourceEvidence'><div class='sourceRefs'></div><p></p><div "
                      "class='refFooter'><span></span><button data-action='atlas-proof'>Focus "
                      "↗</button></div></article>");
        Str row = join(group, " article:last-child");
        Str refs = join(row, " .sourceRefs");
        originLinks(refs, s->links);
        if (!count(join(refs, " a")))
          text(refs, s->path);
        text(join(row, " p"), s->reason);
        Str meta = s->change ? wrap(byline(s), " · ", s->date) : byline(s);
        text(join(row, " .refFooter span"), *s->level ? wrap(s->level, " · ", meta) : meta);
        attr(join(row, " button"), "data-value", join("-", num(j + 1)));
        attr(join(row, " button"), "aria-label", join("Focus on ", sourcePreview(s)));
        used = mark;
      }
  }
}

static void choices(void) {
  int old = integer(get("#topicChoices", "scrollTop"));
  text("#topicChoices", "");
  int n = railNear ? nnear : npins, shown = 0;
  for (int i = 0; i < n; i++) {
    Card *card = (railNear ? nearby : pins) + i;
    if (!card->title[0] || (!railNear && !matchRepo(card->p.id)))
      continue;
    unsigned mark = used;
    Str sub = details(card->p);
    int lead = leadSource(card->p.id);
    if (lead >= 0) {
      int m = matchCount(card->p.id);
      sub = wrap(num(m), m == 1 ? " match  ·  " : " matches  ·  ", sub);
    }
    skyChoice(i, card->title, sub, card->p.id == selected.p.id,
              lead >= 0 ? sourcePreview(&sources[lead]) : 0, lead >= 0 ? sources[lead].reason : 0);
    shown++;
    used = mark;
  }
  if (!shown)
    text("#topicChoices", railNear ? "Select a dot to see nearby questions."
                          : activeLayer == 1
                              ? "Run a project scan in GitHub projects, then return here."
                              : "Search for a question or pick a dot.");
  text("#resultTab", join(activeLayer == 1   ? "Recommended"
                          : activeLayer == 2 ? "Results"
                                             : "Highlights",
                          shown && !railNear ? join(" · ", num(shown)) : ""));
  css("#resultTab", "picked", !railNear);
  css("#nearTab", "picked", railNear);
  scanControls();
  set("#topicChoices", "scrollTop", num(old));
}
static void describe(void) {
  unsigned id = selected.p.id;
  if (!id)
    return;
  int m = matchCount(id), position = 0;
  text("#atlasTitle", selected.title);
  text("#atlasMeta", details(selected.p));
  attr("#atlasOpen", "href", join("#topic/", num(id)));
  show("#atlasOpen", 1);
  show("#codeMatch,#connections", m > 0);
  expandCode(m && has("#atlas", "readingCode"));
  show("#onlyChange", activeLayer == 1);
  show("#atlasSources", m > 1);
  show("#proofSteps", m > 1);
  text("#connectionStats", "");
  text("#moreSources", "");
  css("#track button", "current", 0);
  if (proof < 0 || proof >= nsource || sources[proof].id != (int)id || !fits(&sources[proof]))
    proof = leadSource(id);
  int n = 0;
  for (int j = 0; j < nsource; j++) {
    Source *s = &sources[j];
    if (s->id != (int)id || !fits(s))
      continue;
    n++;
    if (j == proof)
      position = n;
    if (s->change && activeLayer == 1)
      css(wrap("#track button[data-value='", num(s->change), "']"), "current", 1);
  }
  if (!m) {
    text("#atlasFlag", indexPin(id) < 0   ? "EXPLORING"
                       : activeLayer == 2 ? "SEARCH RESULT"
                                          : "FEATURED QUESTION");
    return;
  }
  connectionRows(id, m);
  Source *s = &sources[proof];
  if (s->change && !onlyChange) {
    Str current = wrap("#track button[data-value='", num(s->change), "']");
    if (count(current)) {
      int x = integer(get(current, "offsetLeft")), w = integer(get("#track", "clientWidth"));
      int start = integer(get("#track", "scrollLeft"));
      if (x < start || x + 16 > start + w)
        set("#track", "scrollLeft", x < w / 2 ? "0" : num(x - w / 2));
    }
  }
  text("#proofPlace", wrap(num(position), " / ", num(m)));
  attr("#atlasCard", "data-match", s->type == MINE ? "mine" : s->type == TEAM ? "team" : "scan");
  text("#atlasFlag", s->type == MINE   ? "YOUR COMMIT"
                     : s->type == TEAM ? "COMMIT MATCH"
                                       : "REPO SCAN");
  if (*s->tag)
    text("#atlasMeta", wrap(details(selected.p), "  ·  ",
                            join(num(s->votes), s->solved ? " votes  ·  Accepted" : " votes")));
  show("#signal", *s->tag);
  show("#fileFromPin", s->file > 0);
  text("#proofTerms", *s->terms ? s->terms : *s->level ? s->level : "Tag only");
  text("#proofTag", s->tag);
  text("#proofLevel", s->level);
  text("#atlasWhy", s->reason);
  set("#connectionList", "scrollTop", "0");
  text("#sourceName", repos[s->repo]);
  text("#sourcePath", s->path);
  originLinks("#atlasLinks", s->links);
  show("#sourcePath", !count("#atlasLinks a"));
  show("#revision", s->change);
  if (s->change) {
    attr("#revisionLink", "href",
         wrap(join("https://github.com/", repos[s->repo]), "/commit/", s->sha));
    text("#revisionLink", join(shortRev(s), " ↗"));
    text("#commitDay", s->date);
    text("#delta b:first-child", join("+", num(s->additions)));
    text("#delta b:last-child", join("−", num(s->deletions)));
    text("#onlyChange", onlyChange ? "Clear filter" : "Isolate commit");
  }
  int filtered = repoFilter == s->repo;
  attr("#focusSource", "data-value", filtered ? "0" : join("-", num(s->repo)));
  text("#focusAction", singleReport ? "All scans" : filtered ? "Show all" : "Filter");
  attr("#focusSource", "title",
       singleReport ? "Load all scans"
       : filtered   ? "Show all repositories"
                    : "Show matches for this repository");
}

static int closest(float x, float y, int ignore, int howmany) {
  float distances[12];
  int n = 0;
  for (int j = 0; j < ndust; j++) {
    Dot p = dust[j];
    if ((int)p.id == ignore)
      continue;
    float a = px(p.x) - x, b = py(p.y) - y, d = a * a + b * b;
    if (n == howmany && d >= distances[n - 1])
      continue;
    if (n < howmany)
      n++;
    int k = n - 1;
    while (k && distances[k - 1] > d) {
      distances[k] = distances[k - 1];
      closePoints[k] = closePoints[k - 1];
      k--;
    }
    closePoints[k] = p;
    distances[k] = d;
  }
  return n;
}
static void findNearby(void) {
  if (!selected.p.id || !ndust)
    return;
  float x = px(selected.p.x), y = py(selected.p.y);
  if (!inView(x, y))
    return;
  int n = closest(x, y, selected.p.id, 12);
  Str list = "/atlas?ids=";
  for (int j = 0; j < n; j++)
    list = wrap(list, j ? "," : "", num(closePoints[j].id));
  if (n)
    ask(CLOSE, list, 0);
}
static void pick(Card *card, int move) {
  if (selected.p.id != card->p.id) {
    proof = -1;
  }
  selected = *card;
  if (fileMode) {
    int pin = indexPin(selected.p.id);
    if (scanPin(pin)) {
      css("#filePosts article", "picked", 0);
      Str node = fileCard(pin);
      if (count(node)) {
        css(node, "picked", 1);
        int y =
            count(join(node, ":first-child"))
                ? 0
                : integer(get(node, "offsetTop")) + integer(get("#filePosts", "offsetTop")) - 15;
        set("#fileReading", "scrollTop", num(y));
      }
    } else {
      fileMode = 0;
      filePanel();
      replaceHash(mapRoute());
    }
  }
  if (activeLayer == 1 && matchRepo(selected.p.id) && indexPin(selected.p.id) >= 0) {
    lastMatch = selected.p.id;
    railNear = 0;
  }
  int selectedRepos[512] = {0};
  for (int k = 0; k < nsource; k++)
    if (sources[k].id == (int)selected.p.id && fits(&sources[k]))
      selectedRepos[sources[k].repo] = 1;
  for (int i = 0; i < npins; i++)
    related[i] = 0;
  for (int k = 0; k < nsource; k++)
    if (selectedRepos[sources[k].repo] && fits(&sources[k])) {
      int i = indexPin(sources[k].id);
      if (i >= 0)
        related[i]++;
    }
  set(".atlasRail", "scrollTop", "0");
  set("#atlasCard", "scrollTop", "0");
  describe();
  choices();
  skyFrame();
  float x = selected.p.x, y = selected.p.y;
  if (move)
    fly(x, y, magnify < 2.2 ? 2.2f : magnify);
  findNearby();
}
// Frame the selected repository as a whole, even if the previous view was deeply zoomed.
static void fitMatches(void) {
  float x0 = 65536, y0 = 65536, x1 = 0, y1 = 0;
  for (int i = 0; i < npins; i++)
    if (scanPin(i)) {
      Dot p = pins[i].p;
      if (p.x < x0)
        x0 = p.x;
      if (p.x > x1)
        x1 = p.x;
      if (p.y < y0)
        y0 = p.y;
      if (p.y > y1)
        y1 = p.y;
    }
  if (x1 < x0)
    return;
  float range = x1 - x0 > y1 - y0 ? x1 - x0 : y1 - y0;
  fly((x0 + x1) / 2, (y0 + y1) / 2,
      (repoFilter || onlyChange || fileFocus) ? clampf(44000 / (range + 1), 1, 2.2f) : 1);
}
static void stepMatch(int dir) {
  if (!npins)
    return;
  if (fileMode && fileCount) {
    int start = 0;
    for (int j = 0; j < fileCount; j++)
      if (sources[fileOrder[j]].id == (int)selected.p.id)
        start = j;
    int at = fileOrder[(start + dir + fileCount) % fileCount];
    pick(&pins[sources[at].pin], 1);
    proof = at;
    describe();
    return;
  }
  int start = indexPin(selected.p.id);
  if (start < 0)
    start = indexPin(lastMatch);
  for (int j = 1; j <= npins; j++) {
    int i = (start + j * dir + npins * 2) % npins;
    if (scanPin(i)) {
      pick(&pins[i], 1);
      if (count("#topicChoices .selected"))
        set("#topicChoices", "scrollTop",
            num(integer(get("#topicChoices .selected", "offsetTop"))));
      return;
    }
  }
}
static void labelMap(void) {
  nlabels = 0;
  // Label high-frequency landmarks first, then reveal finer terms as the camera approaches.
  int limit = sw < 530 ? 10 : sw < 850 ? 19 : 27;
  for (int j = 0; j < nland && nlabels < limit; j++) {
    int i = orderLabel[j];
    Anchor *a = &land[i];
    float x = px(a->x), y = py(a->y);
    if (i == 2400 && magnify == 1)
      y -= 26;
    float r = len(a->name) * 3.8f + 10;
    if (x < r + 7 || x > sw - r - 7 || y < 73 || y > sh - 55)
      continue;
    if (selected.p.id && absf(x - px(selected.p.x)) < r + 22 && absf(y - py(selected.p.y)) < 26)
      continue;
    int ok = 1;
    for (int k = 0; k < nlabels; k++)
      if (absf(x - labels[k].x) < r + labels[k].r + 26 && absf(y - labels[k].y) < 49) {
        ok = 0;
        break;
      }
    for (int k = 0; ok && k < npins; k++)
      if (pinSize[k] && absf(x - px(pins[k].p.x)) < r + 15 && absf(y - py(pins[k].p.y)) < 24)
        ok = 0;
    if (!ok)
      continue;
    labels[nlabels++] = (Label){x, y, r, i};
    skyLabel(x, y, a->name, a->group, j < 30 || hot == i + 1);
  }
}
static void plot(float now) {
  int n = 0;
  static int last;
  if (dirty) {
    for (int j = 0; j < ndust; j++) {
      Dot d = dust[j];
      float x = px(d.x), y = py(d.y);
      if (!inView(x, y) || d.t >= nland)
        continue;
      pixels[n][0] = x;
      pixels[n][1] = y;
      pixels[n][2] = land[d.t].group;
      pixels[n++][3] = .88f + (d.id % 13) * .066f +
                       (d.a > 6   ? 1.05f
                        : d.a > 1 ? .39f
                                  : 0) +
                       (ndust < 3000 ? 1.5f : 0);
    }
    last = n;
  }
  if (dirty)
    text("#visibleDots", join(num(last), last == 1 ? " dot" : " dots"));
  skyBase(pixels, last, dirty);
  dirty = 0;
  float x = px(selected.p.x), y = py(selected.p.y);
  if (selected.p.id && inView(x, y)) {
    for (int i = 0; i < nnear; i++) {
      float a = px(nearby[i].p.x), b = py(nearby[i].p.y);
      if (absf(a - x) + absf(b - y) < 270) {
        skyLink(x, y, a, b, .40f);
        skyDot(a, b, 0, 0, 0);
      }
    }
  }
  // Collapse overlapping results into a zoomable count at the first ranked point.
  for (int i = 0; i < npins; i++) {
    Dot d = pins[i].p;
    float a = px(d.x), b = py(d.y);
    pinSize[i] = 0;
    groupFlags[i] = activeLayer == 1 ? flags[i] : 0;
    if (!pins[i].title[0] || !inView(a, b) || (activeLayer == 1 && !flags[i]))
      continue;
    pinSize[i] = 1;
    for (int j = 0; j < i; j++)
      if (pinSize[j]) {
        float u = a - px(pins[j].p.x), v = b - py(pins[j].p.y);
        if (u * u + v * v < 500) {
          groupFlags[j] |= groupFlags[i];
          pinSize[j]++;
          pinSize[i] = 0;
          break;
        }
      }
    if (related[i] && selected.p.id && selected.p.id != d.id && inView(x, y))
      skyLink(x, y, a, b, -clampf(.19f + .05f * related[i], .2f, .66f));
  }
  labelMap();
  for (int i = 0; i < npins; i++) {
    Dot d = pins[i].p;
    float a = px(d.x), b = py(d.y);
    if (pinSize[i] > 1)
      skyDot(a, b, -pinSize[i], 0, groupFlags[i]);
    else if (pinSize[i] && d.id != selected.p.id)
      skyDot(a, b, 1, 0, groupFlags[i]);
  }
  int which = indexPin(selected.p.id);
  if (selected.p.id && inView(x, y)) {
    float t = now / 1850;
    skyDot(x, y, which >= 0 && pinSize[which] > 1 ? 3 : 2, t - (int)t,
           which >= 0 ? groupFlags[which] : 0);
  }
  if (hover > 0) {
    Dot p = dust[hover - 1];
    skyDot(px(p.x), py(p.y), 0, 0, 0);
  }
}
export(skyPaint) void skyPaint(float now) {
  if (mode != ATLAS || sw < 1 || sh < 1)
    return;
  if (zoomTo) {
    float f = clampf((now - clockMs) / 90, .08f, .38f);
    magnify += (scaleTarget - magnify) * f;
    cx += (dxTarget - cx) * f;
    cy += (dyTarget - cy) * f;
    dxTarget = clampf(dxTarget, 32768 / scaleTarget, 65536 - 32768 / scaleTarget);
    dyTarget = clampf(dyTarget, 32768 / scaleTarget, 65536 - 32768 / scaleTarget);
    if (absf(cx - dxTarget) + absf(cy - dyTarget) < 20 / magnify &&
        absf(magnify - scaleTarget) < .006f) {
      magnify = scaleTarget;
      cx = dxTarget;
      cy = dyTarget;
      zoomTo = 0;
    }
    camera();
  }
  plot(now);
  clockMs = now;
  used = 0;
}
export(skySize) void skySize(int w, int h) {
  sw = w;
  sh = h;
  if (mode == ATLAS) {
    camera();
    loadCloud();
  }
  used = 0;
}

static void chase(int id) {
  for (int i = 0; i < npins; i++)
    if ((int)pins[i].p.id == id && scanPin(i)) {
      pick(&pins[i], 0);
      return;
    }
  ask(TIP, join("/atlas?ids=", num(id)), 0);
  hover = -id;
}
export(skyPointer) void skyPointer(int event, float x, float y, float ratio) {
  if (mode != ATLAS)
    return;
  if (event == 1) {
    zoomTo = 0;
    cx -= x * 65536 / plotWidth() / magnify;
    cy -= y * 65536 / plotHeight() / magnify;
    camera();
  } else if (event == 3)
    scaleAt(x, y, ratio);
  else {
    int hit = 0, mark = -1, label = -1;
    float best = event == 2 ? 520 : 125;
    if (inView(x, y)) {
      for (int i = 0; i < npins; i++) {
        Dot p = pins[i].p;
        float a = px(p.x) - x, b = py(p.y) - y, d = a * a + b * b;
        if (d < best && pinSize[i]) {
          mark = i;
          best = d;
        }
      }
      for (int i = 0; i < nlabels; i++)
        if (absf(x - labels[i].x) < labels[i].r && absf(y - labels[i].y) < 12)
          label = labels[i].i;
      if (label < 0 && mark < 0)
        for (int i = 0; i < ndust; i++) {
          float a = px(dust[i].x) - x, b = py(dust[i].y) - y, d = a * a + b * b;
          if (d < best) {
            best = d;
            hit = i + 1;
          }
        }
    }
    if (hover >= 0 || event == 2) {
      if (!event && hover > 0 && hit == hover)
        return;
      int changed = hit != hover;
      hot = label + 1;
      hover = hit;
      skyHint(0, 0, 0);
      skyFrame();
      if (mark >= 0) {
        if (pinSize[mark] > 1 && event == 2 && magnify < 8192)
          fly(pins[mark].p.x, pins[mark].p.y, clampf(magnify * 4, 1, 8192));
        else if (event == 2)
          pick(&pins[mark], 0);
        else if (pinSize[mark] > 1)
          skyHint(x, y, join(num(pinSize[mark]), " questions · Click to zoom"));
        else if (activeLayer == 1)
          skyHint(x, y,
                  wrap(pins[mark].title, "  ·  ",
                       join(num(matchCount(pins[mark].p.id)),
                            matchCount(pins[mark].p.id) == 1 ? " source" : " sources")));
        else
          skyHint(x, y, pins[mark].title);
      } else if (label >= 0) {
        Anchor *a = &land[label];
        if (event == 2)
          fly(a->x, a->y, clampf(magnify * 3, 1, 8192));
        else
          skyHint(x, y, wrap(a->name, "  ·  ", join(num(a->total), " questions centered here")));
      } else if (hit) {
        if (event == 2)
          chase(dust[hit - 1].id);
        else if (changed)
          later("atlas-tip", 220);
      }
    }
  }
  used = 0;
}
static void readCard(Card *c, Str line) {
  c->p.id = integer(part(&line, '\t'));
  c->p.x = integer(part(&line, '\t'));
  c->p.y = integer(part(&line, '\t'));
  c->p.t = integer(part(&line, '\t'));
  c->p.a = integer(part(&line, '\t'));
  store(c->title, line);
}
static void resetPins(void) {
  singleReport = lastMatch = excluded = autoOpen = 0;
  expandCode(0);
  text("#connectionStats", "");
  text("#sourceCount", "");
  text("#jumpRepo select", "");
  show("#connections", 0);
  linkUsed = 0;
  nfiles = fileMode = fileFocus = wantFiles = 0;
  text("#fileName", "");
  text("#fileOwner", "");
  text("#fileList", "");
  text("#filePosts", "");
  set("#findFile", "value", "");
  filePanel();
  reportTotal = checked = lens = onlyChange = 0;
  proof = -1;
  text("#track", "");
  show("#changes,#scanScopes", 0);
  text("#revisionLink", "");
  attr("#revisionLink", "href", "#");
  text("#commitDay", "");
  text("#delta b:first-child", "");
  text("#delta b:last-child", "");
  text("#coverage", "");
  text("#changeHint", "");
  text("#changeCount", "");
  text("#oldDate", "");
  text("#newDate", "");
  text("#proofTerms", "");
  text("#proofLevel", "");
  show("#fileFromPin", 0);
  text("#proofTag", "");
  attr("#atlasCard", "data-match", "");
  css("#atlas", "withActivity", 0);
  text("#atlasLinks", "");
  show("#atlasSources,#codeMatch,#scanEmpty,#scanHint,#fitMatches,#matchNav", 0);
  show("#atlasCard,#atlasTabs,#topicChoices", 1);
  text("#sourceName", "");
  text("#sourcePath", "");
  text("#scanStatus", "");
  statusMap("");
  text("#moreSources", "");
  selected.p.id = nnear = 0;
  hover = 0;
  skyHint(0, 0, 0);
  show("#atlasOpen", 0);
  text("#atlasTitle", "Choose a point on the map");
  text("#atlasMeta", "");
  text("#atlasFlag", "TOPIC ATLAS");
  npins = nsource = nrepos = repoFilter = fetchIndex = scanI = scanN = shared = railNear = 0;
  focusFirst = 1;
  collecting = 0;
  for (int i = QUERY; i <= CONTEXT; i++)
    sequence[i]++;
  text("#repoChoice", "");
  text("#matchCount", "");
  text("#topicChoices", "");
  text("#atlasWhy", "");
  show("#repoChoice", 0);
  skyFrame();
}
static void mapChunk(void) {
  if (fetchIndex >= npins)
    return;
  Str list = "/atlas?ids=";
  for (int i = fetchIndex; i < npins && i < fetchIndex + 80; i++)
    list = wrap(list, i > fetchIndex ? "," : "", num(pins[i].p.id));
  ask(HITS, list, 0);
}
static void addPin(int id) {
  if (id <= 0 || npins >= MAX_PINS || indexPin(id) >= 0)
    return;
  pins[npins].p = (Dot){id, 0, 0, 0, 0};
  pins[npins++].title[0] = 0;
}
static void addSource(Str line) {
  Str repo = part(&line, '\t');
  if (eq(repo, "!shared")) {
    shared = 1;
    return;
  }
  if (eq(repo, "!skipped")) {
    excluded = integer(line);
    return;
  }
  if (eq(repo, "!repo")) {
    if (scanN < 512) {
      store(scanQueue[scanN], line);
      scanN++;
    }
    return;
  }
  if (eq(repo, "!coverage")) {
    checked = integer(part(&line, '\t'));
    reportTotal = integer(line);
    return;
  }
  if (nsource >= SOURCES)
    return;
  Source *s = &sources[nsource];
  s->type = SCAN;
  s->change = 0;
  *s->sha = *s->tag = *s->date = *s->terms = 0;
  Str filename = "";
  int specific = eq(repo, "!file");
  s->file = 0;
  *s->level = 0;
  if (specific || eq(repo, "!match")) {
    Str kind = part(&line, '\t');
    s->type = eq(kind, "mine") ? MINE : eq(kind, "team") ? TEAM : SCAN;
    store(s->sha, part(&line, '\t'));
    store(s->date, part(&line, '\t'));
    store(s->tag, part(&line, '\t'));
    store(s->terms, part(&line, '\t'));
    s->votes = integer(part(&line, '\t'));
    s->solved = integer(part(&line, '\t'));
    s->additions = integer(part(&line, '\t'));
    s->deletions = integer(part(&line, '\t'));
    if (specific) {
      filename = part(&line, '\t');
      store(s->level, part(&line, '\t'));
    }
    repo = part(&line, '\t');
  }
  int id = integer(part(&line, '\t'));
  if (!id || nsource >= SOURCES)
    return;
  int i = 1;
  while (i <= nrepos && !eq(repos[i], repo))
    i++;
  if (i > nrepos) {
    if (i >= 512)
      return;
    store(repos[i], repo);
    nrepos = i;
  }
  s->file = fileKey(i, filename);
  for (int k = 0; k < nsource; k++)
    if (sources[k].repo == i && sources[k].id == id && sources[k].file == s->file &&
        eq(sources[k].sha, s->sha))
      return;
  if (*s->sha) {
    s->change = nsource + 1;
    if (nsource && sources[nsource - 1].repo == i && eq(sources[nsource - 1].sha, s->sha))
      s->change = sources[nsource - 1].change;
  }
  nsource++;
  s->id = id;
  s->repo = i;
  store(s->reason, part(&line, '\t'));
  s->links = "";
  unsigned bytes = len(line) + 1;
  if (bytes <= sizeof linkPool - linkUsed) {
    s->links = linkPool + linkUsed;
    assign(linkPool + linkUsed, bytes, line);
    linkUsed += bytes;
  }
  store(s->path, part(&line, '\t'));
  if (activeLayer == 1)
    addPin(id);
  s->pin = indexPin(id);
}
static void finishScan(void) {
  collecting = 0;
  scanI = scanN;
  fetchIndex = 0;
  // A rolling upgrade may already have displayed some of the saved reports.
  // Keep titles together with their IDs when ranking by number of matching repos.
  if (reportTotal && nsource) {
    int available = 0;
    for (int j = 0; j < nsource; j++)
      available |= sources[j].type;
    if (!(scopeMask(lens) & available)) {
      lens = 0;
      replaceHash(mapRoute());
    }
    for (int j = 0; j < nsource; j++)
      if ((sources[j].type & scopeMask(lens)) && eq(repos[sources[j].repo], targetRepo))
        repoFilter = sources[j].repo;
    *targetRepo = 0;
  } else
    lens = 0;
  int scores[MAX_PINS];
  for (int i = 0; i < npins; i++)
    scores[i] = reportTotal ? 0 : matchCount(pins[i].p.id);
  for (int i = 1; i < npins; i++) {
    int j = i;
    Card card = pins[i];
    int m = scores[i];
    while (j && scores[j - 1] < m) {
      pins[j] = pins[j - 1];
      scores[j] = scores[j - 1];
      j--;
    }
    pins[j] = card;
    scores[j] = m;
  }
  resetFlags();
  text("#matchCount", num(npins));
  repoOptions();
  if (!npins) {
    if (shared)
      noScan("A shared report is active",
             "Open your shared report in GitHub projects and choose Map this report.");
    else if (excluded)
      noScan("No questions matched",
             "See the skipped repositories in GitHub projects, or scan another repository.");
    else
      noScan("No scan reports yet", "Open GitHub projects and choose Scan next to a repository. "
                                    "Linked reader accounts keep their reports.");
    return;
  }
  if (shared)
    transient("Showing the shared report. Revoke its key to map the full batch.");
  mapChunk();
}
static void mapResults(int layer, Str q) {
  resetPins();
  activeLayer = layer;
  autoOpen = layer == 1 && eq(q, "auto");
  wantFiles = layer == 1 && eq(q, "files");
  lens = eq(q, "mine") ? 1 : eq(q, "commits") ? 2 : eq(q, "repos") ? 3 : 0;
  css("#atlas", "withScan", layer == 1);
  show("#scanTools,#repoChoice", layer == 1);
  show("#luckyMap", layer != 1);
  set(".atlasRail", "scrollTop", "0");
  set("#atlasCard", "scrollTop", "0");
  css("#allLayer", "picked", layer != 1);
  css("#scanLayer", "picked", layer == 1);
  store(searchText, layer == 2 ? q : "");
  set("#atlasQuery", "value", searchText);
  if (layer == 1 && eq(q, "report") && count(".report .reportCommits")) {
    store(targetRepo, get(".report h2", "textContent"));
  } else if (layer == 1 && eq(q, "report") && count(".report .recommendation")) {
    singleReport = 1;
    Str repo = get(".report h2", "textContent");
    int n = count(".report .recommendation");
    for (int i = 1; i <= n; i++) {
      Str row = wrap(".report .recommendation:nth-of-type(", num(i), ") ");
      Str dest = get(join(row, "a"), "hash");
      part(&dest, '/');
      Str reason = get(join(row, "p"), "textContent"), path = get(join(row, "code"), "textContent");
      if (count(join(row, ".originLink"))) {
        path = "";
        for (int j = 1; j <= 3; j++) {
          Str a = join(row, wrap(".originLink:nth-of-type(", num(j), ")"));
          if (!count(a))
            break;
          if (*path)
            path = join(path, "\t");
          path = join(path, wrap(get(join(a, " code"), "textContent"), "\t",
                                 wrap(get(a, "href"), "\t", get(join(a, " span"), "textContent"))));
        }
      }
      addSource(wrap(wrap(repo, "\t", dest), "\t", wrap(reason, "\t", path)));
    }
    finishScan();
    return;
  }
  if (layer == 1) {
    collecting = 1;
    repoOptions();
    scanControls();
    text("#atlasTitle", "Loading your GitHub scans…");
    text("#atlasFlag", "SCAN REPORTS");
    text("#resultTab", "Recommended");
    ask(RECS, "/github/atlas?activity=1&files=1", 0);
  } else {
    if (!eq(q, "noctx"))
      ask(CONTEXT, "/github/atlas?activity=1&files=1", 0);
    statusMap(layer == 2 ? "Searching the archive…" : "Loading highlights…");
    ask(QUERY, layer == 2 ? wrap("/api/topics?q=", encode(q), "&page=1") : "/api/topics?page=1", 0);
  }
}
static void dataSky(int kind, int seq, int status, Str input, int bytes) {
  if (mode != ATLAS || sequence[kind] != seq)
    return;
  if (kind == RECS && autoOpen) {
    autoOpen = 0;
    if (status != 200 || !*input) {
      mapResults(0, "noctx");
      return;
    }
  }
  if (kind == CONTEXT) {
    if (status != 200 || activeLayer == 1)
      return;
    while (*input) {
      unsigned mark = used;
      Str line = part(&input, '\n');
      if (line[0] != '!' || (line[1] == 'm' || line[1] == 'f'))
        addSource(line);
      used = mark;
    }
    if (nsource) {
      describe();
      choices();
    }
    return;
  }
  if (kind == RECS && status == 404) {
    ask(OLD, "/github/panel", 0);
    return;
  }
  if (status != 200) {
    if (kind == TIP) {
      hover = 0;
      return;
    }
    if (kind == CLOSE)
      return;
    if (kind == IMPORT && status == 429) {
      scanI--;
      later("atlas-import", 1800);
      return;
    }
    if (kind == TERMS || kind == CLOUD)
      statusMap("Map data unavailable. Reconnect and reload the reader.");
    else if (kind == IMPORT) {
      finishScan();
      statusMap("Some reports could not be loaded. Choose My scan to retry.");
    } else if ((kind == RECS || kind == OLD || kind == HITS) && activeLayer == 1) {
      noScan("Couldn’t load your matches", "Check your connection and try again. You can also open "
                                           "a report directly from GitHub projects.");
    } else if (kind == QUERY && activeLayer == 2) {
      statusMap("No results. Try another question.");
      choices();
    } else
      statusMap("Couldn’t load these topics. Select a layer to retry.");
    return;
  }
  if (kind == CLOUD) {
    if (bytes < 8 || bytes > 8 + (int)sizeof dust)
      return;
    ndust = (bytes - 8) / sizeof(Dot);
    for (int i = 0; i < ndust; i++)
      dust[i] = ((const Dot *)(input + 8))[i];
    hover = 0;
    dirtySky();
    findNearby();
  } else if (kind == TERMS) {
    part(&input, '\n');
    nland = 0;
    while (*input && nland < 2401) {
      Str line = part(&input, '\n');
      Anchor *a = &land[nland++];
      store(a->name, part(&line, '\t'));
      a->x = integer(part(&line, '\t'));
      a->y = integer(part(&line, '\t'));
      a->group = integer(part(&line, '\t'));
      a->freq = integer(part(&line, '\t'));
      a->total = integer(line);
    }
    orderLabels();
    describe();
    if (npins)
      choices();
    dirtySky();
  } else if (kind == QUERY) {
    while (*input)
      addPin(integer(part(&input, ',')));
    if (!npins) {
      statusMap("No results. Try another question.");
      choices();
    } else {
      statusMap("");
      mapChunk();
    }
  } else if (kind == RECS || kind == OLD || kind == IMPORT) {
    int previous = nrepos;
    while (*input) {
      unsigned mark = used;
      Str line = part(&input, '\n');
      if (kind != IMPORT || line[0] != '!')
        addSource(line);
      used = mark;
    }
    if (scanI < scanN && !shared) {
      resetFlags();
      if (previous != nrepos)
        repoOptions();
      scanControls();
      if (npins && (scanI <= 1 || scanI % 3 == 0)) {
        fetchIndex = 0;
        mapChunk();
      }
      later("atlas-import", 560);
    } else if (!nsource && eq(hash(), "atlas"))
      mapResults(0, "noctx");
    else
      finishScan();
  } else if (kind == HITS) {
    while (*input) {
      Str line = part(&input, '\n');
      int i = indexPin(integer(line));
      if (i >= 0)
        readCard(&pins[i], line);
    }
    fetchIndex += 80;
    if (fetchIndex < npins)
      mapChunk();
    else {
      if (!collecting) {
        int n = 0;
        for (int i = 0; i < npins; i++)
          if (pins[i].title[0]) {
            if (i != n)
              pins[n] = pins[i];
            n++;
          }
        npins = n;
      }
      if (!npins && !collecting && activeLayer == 1) {
        noScan("No mapped questions",
               "Open GitHub projects to check the reports or try another repository.");
        return;
      }
      if (activeLayer == 1) {
        resetFlags();
        if (reportTotal && !collecting) {
          if (wantFiles && nfiles) {
            fileMode = 1;
            if (*targetPath) {
              for (int f = 1; f <= nfiles; f++)
                if (files[f].repo == repoFilter && eq(files[f].path, targetPath))
                  fileFocus = f;
              *targetPath = 0;
            }
            fileList();
            fileCards();
            resetFlags();
            if (fileMode && firstProof >= 0) {
              focusFirst = 0;
              pick(&pins[sources[firstProof].pin], 0);
              proof = firstProof;
            }
            wantFiles = 0;
          }
          show("#scanScopes", 1);
          css("#atlas", "withActivity", 1);
          repoOptions();
          timeline();
          int at = indexPin(targetQuestion);
          if (targetQuestion && scanPin(at)) {
            focusFirst = 0;
            pick(&pins[at], 1);
          }
          targetQuestion = 0;
        }
      }
      if (npins && focusFirst) {
        for (int i = 0; i < npins; i++)
          if (scanPin(i)) {
            focusFirst = 0;
            pick(&pins[i], 0);
            break;
          }
      } else if (selected.p.id && indexPin(selected.p.id) >= 0 && matchRepo(selected.p.id)) {
        int old = integer(get(".atlasRail", "scrollTop"));
        int tab = railNear;
        pick(&selected, 0);
        railNear = tab;
        set(".atlasRail", "scrollTop", num(old));
      }
      choices();
      dirtySky();
    }
  } else if (kind == CLOSE) {
    nnear = 0;
    while (*input && nnear < 12)
      readCard(&nearby[nnear++], part(&input, '\n'));
    if (railNear)
      choices();
    skyFrame();
  } else if (kind == TIP) {
    Card hit;
    readCard(&hit, part(&input, '\n'));
    if (hover == -(int)hit.p.id) {
      hover = 0;
      railNear = 1;
      pick(&hit, 0);
    } else if (hover > 0 && dust[hover - 1].id == hit.p.id)
      skyHint(px(hit.p.x), py(hit.p.y), hit.title);
  }
}
export(skyData) void skyData(int kind, int seq, int status, Str input, int bytes) {
  dataSky(kind, seq, status, input, bytes);
  used = 0;
}
static void atlasEnter(Str rest) {
  title("Topic Atlas · Stack Overflow");
  if (!nland)
    ask(TERMS, "/atlas?terms", 0);
  if (!ndust)
    loadCloud();
  skyHint(0, 0, 0);
  hover = 0;
  int scanRoute = (!*rest && activeLayer == 1) || eq(rest, "files") || eq(rest, "scan") ||
                  eq(rest, "mine") || eq(rest, "commits") || eq(rest, "repos");
  if (returnToAtlas && !collecting && npins && fetchIndex >= npins &&
      ((activeLayer == 1) == scanRoute)) {
    choices();
    describe();
    camera();
  } else if (!*rest) {
    fly(32768, 32768, 1);
    mapResults(1, "auto");
  } else if (scanRoute || eq(rest, "report")) {
    if (eq(rest, "report"))
      replaceHash("atlas/scan");
    fly(32768, 32768, 1);
    mapResults(1, rest);
  } else if (!npins || activeLayer != 0)
    mapResults(0, "");
  else {
    choices();
    describe();
  }
  dirtySky();
}
static void applyLens(int scope, int repo, int rev, int keep) {
  lens = scope;
  onlyChange = rev;
  repoFilter = repo;
  if (fileMode) {
    fileList();
    fileCards();
  } else if (fileFocus) {
    int any = 0;
    for (int j = 0; j < nsource; j++)
      if (sourceFits(sources + j) && sources[j].file == fileFocus)
        any = 1;
    if (!any || rev)
      fileFocus = 0;
  }
  filePanel();
  proof = -1;
  railNear = 0;
  resetFlags();
  repoOptions();
  timeline();
  replaceHash(mapRoute());

  text("#topicChoices", "");
  int next = keep ? indexPin(selected.p.id) : -1;
  if (fileMode && !scanPin(next) && firstProof >= 0)
    next = sources[firstProof].pin;
  if (!scanPin(next)) {
    for (int i = 0; i < npins; i++)
      if (scanPin(i)) {
        next = i;
        break;
      }
  }
  if (scanPin(next))
    pick(&pins[next], 0);
  fitMatches();
  skyFrame();
}

static void atlasEvent(Str event, Str value) {
  if (eq(event, "expand-code")) {
    expandCode(!has("#atlas", "readingCode"));
    set(".atlasRail", "scrollTop", "0");
    set("#atlasCard", "scrollTop", "0");
  } else if (activeLayer != 1 && proof >= 0 &&
             (eq(event, "atlas-source") || eq(event, "file-from-pin"))) {
    Source *s = sources + proof;
    store(targetRepo, repos[s->repo]);
    targetQuestion = selected.p.id;
    int file = eq(event, "file-from-pin");
    if (file && s->file)
      store(targetPath, files[s->file].path);
    replaceHash(file ? "atlas/files" : "atlas/scan");
    mapResults(1, file ? "files" : "scan");
  } else if (eq(event, "atlas-files") || eq(event, "file-from-pin")) {
    if (activeLayer != 1 || !nfiles) {
      replaceHash("atlas/files");
      mapResults(1, "files");
      return;
    }
    if (fileMode) {
      fileMode = 0;
      fileFocus = 0;
      filePanel();
    } else {
      fileMode = 1;
      if (eq(event, "file-from-pin") && proof >= 0)
        fileFocus = sources[proof].file;
    }
    applyLens(lens, repoFilter, 0, 1);
  } else if (eq(event, "clear-file")) {
    fileMode = fileFocus = 0;
    filePanel();
    applyLens(lens, repoFilter, 0, 1);
  } else if (eq(event, "find-file") && fileMode)
    filterFiles(value);
  else if (eq(event, "choose-file") && fileMode) {
    int i = integer(value);
    if (i < 1 || i > nfiles)
      return;
    if (has(fileRow(i), "hidden")) {
      set("#findFile", "value", "");
      filterFiles("");
    }
    fileFocus = i;
    int y = integer(get(fileRow(i), "offsetTop")), top = integer(get("#fileList", "scrollTop"));
    if (y < top || y + 60 > top + integer(get("#fileList", "clientHeight")))
      set("#fileList", "scrollTop", num(y));
    proof = -1;
    fileCards();
    resetFlags();

    int best = -1;
    for (int j = 0; j < nsource; j++)
      if (fits(&sources[j]) && sources[j].pin >= 0 &&
          (best < 0 || strength(sources + j) > strength(sources + best)))
        best = j;
    if (best >= 0) {
      pick(&pins[sources[best].pin], 0);
      proof = best;
      describe();
    }
    fitMatches();
  } else if (eq(event, "file-map") && fileMode) {
    fileMode = 0;
    filePanel();
    describe();
    replaceHash(mapRoute());
    fitMatches();
  } else if ((eq(event, "file-pin") || eq(event, "file-read")) && fileMode) {
    int j = integer(value);
    if (j < 0 || j >= nsource || !fits(&sources[j]) || sources[j].pin < 0)
      return;
    pick(&pins[sources[j].pin], eq(event, "file-pin"));
    proof = j;
    describe();
    if (eq(event, "file-read"))
      go(join("topic/", num(sources[j].id)));
  } else if (eq(event, "atlas-scope")) {
    fileFocus = 0;
    applyLens(integer(value), repoFilter, 0, 0);
  } else if (eq(event, "atlas-change") || eq(event, "atlas-clear") || eq(event, "atlas-only")) {
    int rev = eq(event, "atlas-only") && proof >= 0 ? sources[proof].change : integer(value);
    applyLens(lens, repoFilter, rev == onlyChange ? 0 : rev, 1);
  } else if (eq(event, "atlas-proof") || eq(event, "proof-prev") || eq(event, "proof-next")) {
    if (!nsource || proof < 0)
      return;
    if (eq(event, "atlas-proof"))
      proof = -integer(value) - 1;
    else {
      int dir = eq(event, "proof-prev") ? -1 : 1;
      for (int k = 0; k < nsource; k++) {
        proof = (proof + dir + nsource) % nsource;
        if (sources[proof].id == (int)selected.p.id && fits(&sources[proof]))
          break;
      }
    }

    describe();
    if (eq(event, "atlas-proof")) {
      set(".atlasRail", "scrollTop", "0");
      set("#atlasCard", "scrollTop", "0");
    }
  } else if (eq(event, "atlas-in"))
    scaleAt(sw / 2, sh / 2, 1.65f);
  else if (eq(event, "atlas-out"))
    scaleAt(sw / 2, sh / 2, .61f);
  else if (eq(event, "atlas-home"))
    fly(32768, 32768, 1);
  else if (eq(event, "atlas-info"))
    css("#atlasInfo", "hidden", -1);
  else if (eq(event, "atlas-cloud") && !zoomTo)
    loadCloud();
  else if (eq(event, "atlas-hide") && !(scanI < scanN))
    statusMap("");
  else if (eq(event, "atlas-tip") && hover > 0)
    ask(TIP, join("/atlas?ids=", num(dust[hover - 1].id)), 0);
  else if (eq(event, "atlas-next") || eq(event, "atlas-prev"))
    stepMatch(eq(event, "atlas-next") ? 1 : -1);
  else if (eq(event, "atlas-fit")) {
    railNear = 0;
    int i = indexPin(lastMatch);
    if (scanPin(i))
      pick(&pins[i], 0);
    fitMatches();
  } else if (eq(event, "atlas-scan") || eq(event, "atlas-refresh") ||
             (eq(event, "atlas-source") && singleReport) ||
             (eq(event, "atlas-repo") && eq(value, "-1"))) {
    if (eq(event, "atlas-scan") && activeLayer == 1 && !singleReport && npins) {
      railNear = 0;
      int i = indexPin(lastMatch);
      if (scanPin(i))
        pick(&pins[i], 0);
      fitMatches();
      return;
    }
    fly(32768, 32768, 1);
    if (eq(event, "atlas-refresh") && !singleReport && repoFilter)
      store(targetRepo, repos[repoFilter]);
    Str dest = eq(event, "atlas-refresh") ? mapRoute() : "atlas/scan";
    replaceHash(dest);
    mapResults(1, dest + 6);
  } else if (eq(event, "atlas-all")) {
    replaceHash("atlas/archive");
    fly(32768, 32768, 1);
    mapResults(0, "");
  } else if (eq(event, "atlas-search") && *value) {
    replaceHash("atlas/archive");
    fly(32768, 32768, 1);
    mapResults(2, value);
  } else if (eq(event, "atlas-import") && scanI < scanN && activeLayer == 1)
    ask(IMPORT, "/github/result", scanQueue[scanI++]);
  else if (eq(event, "atlas-locate") && selected.p.id)
    fly(selected.p.x, selected.p.y, clampf(magnify * 3, 1, 8192));
  else if (eq(event, "atlas-source")) {
    fileFocus = 0;
    applyLens(lens, -integer(value), 0, 1);
  } else if (eq(event, "atlas-pick")) {
    int i = integer(value);
    if (i >= 0 && i < (railNear ? nnear : npins))
      pick((railNear ? nearby : pins) + i, 1);
  } else if (eq(event, "atlas-repo")) {
    fileFocus = 0;
    applyLens(lens, integer(value), 0, 0);
  } else if (eq(event, "atlas-near") || eq(event, "atlas-list")) {
    railNear = eq(event, "atlas-near");
    if (!railNear && activeLayer == 1 && scanPin(indexPin(lastMatch)) &&
        selected.p.id != (unsigned)lastMatch) {
      pick(&pins[indexPin(lastMatch)], 0);
      fitMatches();
    }
    text("#topicChoices", "");
    choices();
  } else if (eq(event, "atlas-lucky") && ndust) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    for (int j = 0; j < ndust; j++) {
      Dot d = dust[(seed + j) % ndust];
      if (inView(px(d.x), py(d.y))) {
        chase(d.id);
        break;
      }
    }
  }
}
