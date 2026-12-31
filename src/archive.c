#define _GNU_SOURCE
#include "forum.h"
#include "highlight.h"
#include <ctype.h>
#include <curl/curl.h>
#include <libxml/HTMLparser.h>
#include <libxml/xpath.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ORIGIN "http://archive:8080"
#define BOOK "stackoverflow.com_en_all_2026-07"
#define CONTENT ORIGIN "/content/" BOOK "/"
#define COUNT 15

void archive_init(void) {
  curl_global_init(CURL_GLOBAL_DEFAULT);
  xmlInitParser();
}

/* Temporary strings and XPath result arrays live for one HTTP request. */
typedef struct Temp {
  struct Temp *next;
  void *p;
} Temp;
static _Thread_local Temp *temps;
static void *keep(void *p) {
  Temp *t = malloc(sizeof *t);
  *t = (Temp){temps, p};
  temps = t;
  return p;
}
static char *fmt(const char *format, ...) {
  va_list ap;
  va_start(ap, format);
  char *s;
  if (vasprintf(&s, format, ap) < 0)
    abort();
  va_end(ap);
  return keep(s);
}
static char *param(const char *q, const char *name) {
  size_t n = strlen(name);
  while (*q) {
    size_t len = strcspn(q, "&");
    if (len > n && q[n] == '=' && !strncmp(q, name, n)) {
      char *v = curl_easy_unescape(NULL, q + n + 1, len - n - 1, NULL);
      char *s = fmt("%s", v ? v : "");
      curl_free(v);
      return s;
    }
    q += len;
    if (*q)
      q++;
  }
  return "";
}
static char *encode(const char *s) {
  char *v = curl_easy_escape(NULL, s, 0);
  char *out = fmt("%s", v ? v : "");
  curl_free(v);
  return out;
}
static int digits(const char *s) { return *s && strlen(s) <= 10 && !s[strspn(s, "0123456789")]; }
static int tag_ok(const char *s) {
  return *s && strlen(s) <= 60 && strcmp(s, ".") && strcmp(s, "..") &&
         !s[strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._+#")];
}

typedef struct {
  CURL *curl;
  char *data;
  size_t len, cap;
  long code;
} Page;
static size_t receive(char *p, size_t size, size_t n, void *ptr) {
  Page *page = ptr;
  size_t len = size * n;
  if (page->len + len > 12 * 1024 * 1024)
    return 0;
  if (page->len + len + 1 > page->cap) {
    page->cap = (page->len + len + 1) * 2;
    char *new = realloc(page->data, page->cap);
    if (!new)
      return 0;
    page->data = new;
  }
  memcpy(page->data + page->len, p, len);
  page->len += len;
  page->data[page->len] = 0;
  return len;
}
/* Bound concurrency for the detail lookups behind one page of topics. */
static void fetch(Page *pages, char **urls, int count) {
  CURLM *multi = curl_multi_init();
  curl_multi_setopt(multi, CURLMOPT_MAX_TOTAL_CONNECTIONS, 5L);
  for (int i = 0; i < count; i++) {
    CURL *c = pages[i].curl = curl_easy_init();
    curl_easy_setopt(c, CURLOPT_URL, urls[i]);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, pages + i);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 4L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 45L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 4L);
    curl_multi_add_handle(multi, c);
  }
  int running = 0;
  do {
    if (curl_multi_perform(multi, &running) != CURLM_OK)
      break;
    if (running)
      curl_multi_poll(multi, NULL, 0, 1000, NULL);
  } while (running);
  int left;
  CURLMsg *msg;
  while ((msg = curl_multi_info_read(multi, &left))) {
    if (msg->msg == CURLMSG_DONE && msg->data.result == CURLE_OK)
      for (int i = 0; i < count; i++)
        if (pages[i].curl == msg->easy_handle)
          curl_easy_getinfo(pages[i].curl, CURLINFO_RESPONSE_CODE, &pages[i].code);
  }
  for (int i = 0; i < count; i++) {
    curl_multi_remove_handle(multi, pages[i].curl);
    curl_easy_cleanup(pages[i].curl);
  }
  curl_multi_cleanup(multi);
}

typedef xmlNode *Node;
typedef struct {
  int count;
  Node *v;
} Nodes;
static Node document(Page p, int rss) {
  xmlDoc *doc = NULL;
  if (p.code == 200 && p.len) {
    int flags = XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING | XML_PARSE_RECOVER;
    doc = rss ? xmlReadMemory(p.data, p.len, NULL, "UTF-8", flags)
              : htmlReadMemory(p.data, p.len, NULL, "UTF-8", flags | HTML_PARSE_NODEFDTD);
  }
  free(p.data);
  return (Node)doc;
}
static Node load(char *url, int rss) {
  Page p = {0};
  fetch(&p, &url, 1);
  return document(p, rss);
}
static Nodes find(Node n, const char *expr) {
  Nodes res = {0};
  if (!n)
    return res;
  xmlXPathContext *ctx = xmlXPathNewContext(n->doc);
  ctx->node = n;
  xmlXPathObject *o = xmlXPathEvalExpression(BAD_CAST expr, ctx);
  if (o && o->nodesetval && o->nodesetval->nodeNr) {
    res.count = o->nodesetval->nodeNr;
    size_t size = sizeof(Node) * res.count;
    res.v = memcpy(keep(malloc(size)), o->nodesetval->nodeTab, size);
  }
  xmlXPathFreeObject(o);
  xmlXPathFreeContext(ctx);
  return res;
}
static Node one(Node n, const char *expr) {
  Nodes ns = find(n, expr);
  return ns.count ? ns.v[0] : NULL;
}
static char *value(xmlChar *s) {
  if (!s)
    return "";
  char *out = fmt("%s", s);
  xmlFree(s);
  return out;
}
static char *content(Node n) { return n ? value(xmlNodeGetContent(n)) : ""; }
static char *attr(Node n, const char *key) { return n ? value(xmlGetProp(n, BAD_CAST key)) : ""; }
static char *esc(const char *s) { return value(xmlEncodeSpecialChars(NULL, BAD_CAST s)); }
static char *txt(Node n, const char *expr) { return content(one(n, expr)); }
static char *number(long n) {
  if (n < 1000)
    return fmt("%ld", n);
  double div = n >= 1000000 ? 1e6 : 1e3;
  char *s = fmt("%.1f", n / div);
  char *zero = strstr(s, ".0");
  if (zero)
    *zero = 0;
  return fmt("%s%s", s, div == 1e6 ? "M" : "k");
}
static char *author(Node post) {
  char *s = txt(post, "(.//*[contains(@class,'s-user-card--link')])[last()]");
  return *s ? s : "Community";
}
static void avatar(FILE *f, char *name) {
  unsigned h = 2166136261u;
  for (char *s = name; *s; s++)
    h = (h ^ (unsigned char)*s) * 16777619u;
  unsigned char c = *name;
  int len = c < 128 ? 1 : c < 224 ? 2 : c < 240 ? 3 : 4;
  fprintf(f, "<span class='avatar color%u' title=\"%s\">%s</span>", h % 12, esc(name),
          esc(keep(strndup(name, len))));
}
static void tag_link(FILE *f, char *s) {
  fprintf(f, "<a class='tag' href='#tag/%s'>%s</a>", encode(s), esc(s));
}
static void tags(FILE *f, Node q) {
  Nodes list = find(q, ".//a[@rel='tag']");
  fputs("<div class='tags'>", f);
  for (int i = 0; i < list.count; i++)
    tag_link(f, content(list.v[i]));
  fputs("</div>", f);
}
static char *question_id(const char *link) {
  const char *s = strstr(link, "/questions/");
  if (!s)
    return "";
  s += strlen("/questions/");
  return keep(strndup(s, strspn(s, "0123456789")));
}

typedef struct {
  Node question;
  Nodes answers;
  char *title, *id, *active, *date, *accepted;
  long votes, views;
} Topic;
static Topic topic(Node doc) {
  Topic t = {0};
  t.question = one(doc, "//*[@id='question']");
  t.id = attr(t.question, "data-questionid");
  t.title = txt(doc, "//*[@id='question-header']//h1/a");
  t.votes = atol(attr(t.question, "data-score"));
  t.answers = find(doc, "//div[@data-answerid]");
  t.accepted = attr(one(doc, "//div[@data-answerid and contains(@class,'accepted-answer')]"),
                    "data-answerid");
  char *v = txt(doc, "(//div[starts-with(@title,'Viewed ')]/@title)[1]");
  while (*v) {
    if (isdigit((unsigned char)*v) && t.views < 10000000000L)
      t.views = t.views * 10 + (*v - '0');
    v++;
  }
  t.active = txt(doc, "(//time[@class='fromnow']/@datetime)[last()]");
  int year = 0, month = 0;
  sscanf(t.active, "%d-%d", &year, &month);
  const char *months[] = {"",    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  t.date = month >= 1 && month <= 12 ? fmt("%s ’%02d", months[month], year % 100) : "–";
  return t;
}
static void row(FILE *f, Topic t) {
  fprintf(f,
          "<article class='row' data-id='%s' data-votes='%ld' data-answers='%d' "
          "data-views='%ld' data-activity=\"%s\" data-solved='%d'>"
          "<div class='subject'><a class='topic-link' href='#topic/%s'>%s</a>",
          t.id, t.votes, t.answers.count, t.views, esc(t.active), !!*t.accepted, t.id,
          esc(t.title));
  tags(f, t.question);
  fputs("</div><div class='people'>", f);
  char *names[3] = {author(t.question)};
  int participants = 1;
  for (int i = 0; i < t.answers.count && participants < 3; i++) {
    char *candidate = author(t.answers.v[i]);
    if (strcmp(candidate, names[0]) && (!names[1] || strcmp(candidate, names[1])))
      names[participants++] = candidate;
  }
  for (int i = 0; i < participants; i++)
    avatar(f, names[i]);
  fprintf(f,
          "</div><span class='votes' title='%ld votes'>%s</span>"
          "<span class='answers' title='%d answers'>%s%d</span>"
          "<span class='views' title='%ld views'>%s</span>"
          "<span class='activity' title=\"%s\">%s</span></article>",
          t.votes, number(t.votes), t.answers.count,
          *t.accepted ? "<svg aria-label='Accepted answer'><use href='#i-check'/></svg>" : "",
          t.answers.count, t.views, number(t.views), esc(t.active), t.date);
}

/* Rebuild post content from an allowlist. No archived script, style, handler
   or arbitrary URL is copied into the application. */
static char *link_to(const char *url) {
  if (!strncmp(url, "https://stackoverflow.com/", 26))
    url += 25;
  if (!strncmp(url, "//:None/", 8))
    url += 7;
  if (!strncmp(url, "https://", 8) || !strncmp(url, "http://", 7))
    return esc(url);
  if (*url != '.' && *url != '/')
    return "";
  char *id = question_id(url);
  if (digits(id)) {
    const char *fragment = strrchr(url, '#');
    if (fragment && digits(fragment + 1))
      return fmt("#topic/%s/%s", id, fragment + 1);
    return fmt("#topic/%s", id);
  }
  while (*url == '.' || *url == '/')
    url++;
  if (!strncmp(url, "questions/tagged/", 17) && tag_ok(url + 17))
    return fmt("#tag/%s", encode(url + 17));
  if (!strncmp(url, "a/", 2) || !strncmp(url, "q/", 2)) {
    char *ref = keep(strndup(url + 2, strspn(url + 2, "0123456789")));
    if (digits(ref))
      return fmt("#%s/%s", *url == 'a' ? "answer" : "topic", ref);
  }
  if (!strncmp(url, "users/", 6))
    return fmt("https://stackoverflow.com/%s", esc(url));
  return "";
}
static int image_ok(const char *id) {
  return strlen(id) == 32 && strspn(id, "0123456789abcdef") == 32;
}
/* Sotoki double-escapes nested code. Decode it once, then let the
   highlighter escape every token, including literal markup in examples. */
static void code_text(FILE *f, Node parent, int nested) {
  static const char *entities[] = {"&lt;", "&gt;", "&amp;", "&quot;", "&#39;", "&#x27;", NULL};
  for (Node n = parent->children; n; n = n->next) {
    if (n->type == XML_TEXT_NODE) {
      const char *s = (const char *)n->content;
      while (*s) {
        int decoded = 0;
        if (nested && *s == '&')
          for (int i = 0; entities[i]; i++) {
            size_t len = strlen(entities[i]);
            if (!strncmp(s, entities[i], len)) {
              fputc("<>&\"''"[i], f);
              s += len;
              decoded = 1;
              break;
            }
          }
        if (!decoded)
          fputc(*s++, f);
      }
    } else if (n->type == XML_ELEMENT_NODE) {
      const char *tag = (const char *)n->name;
      code_text(f, n, nested || !strcmp(tag, "pre"));
      if (!strcmp(tag, "p") || !strcmp(tag, "br"))
        fputc('\n', f);
    }
  }
}
static void prose(FILE *f, Node parent, const char *language_tag) {
  if (!parent)
    return;
  for (Node n = parent->children; n; n = n->next) {
    if (n->type == XML_TEXT_NODE) {
      fputs(esc((char *)n->content), f);
      continue;
    }
    if (n->type != XML_ELEMENT_NODE)
      continue;
    const char *tag = (const char *)n->name;
    if (!strcmp(tag, "img")) {
      char *src = strrchr(attr(n, "src"), '/');
      if (src && image_ok(++src))
        fprintf(f, "<img loading='lazy' src='/images/%s' alt=\"%s\">", src, esc(attr(n, "alt")));
      else
        fputs(esc(attr(n, "alt")), f);
    } else if (!strcmp(tag, "a")) {
      char *href = link_to(attr(n, "href"));
      if (*href)
        fprintf(f, "<a rel='noreferrer' href=\"%s\">", href);
      prose(f, n, language_tag);
      if (*href)
        fputs("</a>", f);
    } else if (!strcmp(tag, "pre")) {
      char *code = NULL;
      size_t len = 0;
      FILE *buffer = open_memstream(&code, &len);
      code_text(buffer, n, 0);
      fclose(buffer);
      highlight(f, code, attr(n, "class"), language_tag);
      free(code);
    } else if (!strcmp(tag, "br") || !strcmp(tag, "hr")) {
      fprintf(f, "<%s>", tag);
    } else if (strstr(" p b i em strong code kbd blockquote h1 h2 h3 h4 h5 h6 ul ol li del s sub "
                      "sup table thead tr th tbody td details summary dl dt dd ",
                      fmt(" %s ", tag))) {
      fprintf(f, "<%s>", tag);
      prose(f, n, language_tag);
      fprintf(f, "</%s>", tag);
    } else if (strcmp(tag, "script") && strcmp(tag, "style"))
      prose(f, n, language_tag);
  }
}
static void post(FILE *f, Node n, int accepted, const char *language_tag) {
  char *aid = attr(n, "data-answerid");
  char *name = author(n);
  char *date = txt(n, "(.//time[@class='s-user-card--time'])[last()]");
  char *user = txt(n, "(.//a[@class='s-user-card--link']/@href)[last()]");
  char *profile = link_to(user);
  fprintf(f, "<article class='post%s' id='post-%s'>", accepted ? " accepted" : "", aid);
  avatar(f, name);
  fputs("<div class='body'><div class='byline'>", f);
  if (*profile)
    fprintf(f, "<a href=\"%s\">%s</a>", profile, esc(name));
  else
    fprintf(f, "<b>%s</b>", esc(name));
  fprintf(f, "<span>%s</span><strong>%ld votes</strong></div>", esc(date),
          atol(attr(n, "data-score")));
  if (accepted)
    fputs("<b class='solution'><svg><use href='#i-check'/></svg> Accepted answer</b>", f);
  fputs("<div class='prose'>", f);
  prose(f, one(n, ".//div[contains(@class,'js-post-body')]"), language_tag);
  fputs("</div>", f);
  if (*aid)
    fprintf(f, "<a class='source' href='https://stackoverflow.com/a/%s'>Original answer ↗</a>",
            esc(aid));
  Nodes comments = find(n, ".//div[contains(@class,'comment-body')]");
  if (comments.count) {
    fprintf(f, "<details><summary>%d comment%s</summary>", comments.count,
            comments.count == 1 ? "" : "s");
    for (int i = 0; i < comments.count; i++) {
      Node c = comments.v[i];
      fprintf(f, "<div class='comment'><b>%s</b> ",
              esc(txt(c, ".//a[contains(@class,'comment-user')]")));
      prose(f, one(c, ".//span[@class='comment-copy']"), language_tag);
      fprintf(f, " <small>%s</small></div>", esc(txt(c, ".//span[@class='relativetime-clean']")));
    }
    fputs("</details>", f);
  }
  fputs("</div></article>", f);
}
static void thread(FILE *f, Topic t) {
  fputs("<template id='summary'>", f);
  row(f, t);
  fprintf(f, "</template><div class='thread-head' id='%s'><h1 id='title'>%s</h1>", t.id,
          esc(t.title));
  tags(f, t.question);
  fprintf(f,
          "<div class='meta'><span>%s views</span>"
          "<button data-action='answers'>%d answers</button>",
          number(t.views), t.answers.count);
  if (*t.accepted)
    fprintf(f,
            "<button data-action='jump' data-value='%s'>"
            "<svg><use href='#i-check'/></svg> Solution</button>",
            esc(t.accepted));
  fprintf(f, "<a href='https://stackoverflow.com/questions/%s'>Original question ↗</a></div></div>",
          t.id);
  char *language_tag = txt(t.question, "(.//a[@rel='tag'])[1]");
  post(f, t.question, 0, language_tag);
  fprintf(f, "<h2 id='responses'>%d answer%s</h2>", t.answers.count,
          t.answers.count == 1 ? "" : "s");
  for (int i = 0; i < t.answers.count; i++)
    post(f, t.answers.v[i], !strcmp(attr(t.answers.v[i], "data-answerid"), t.accepted),
         language_tag);
}
static void directory(FILE *f, Node doc) {
  Nodes tags = find(doc, "//a[@rel='tag']");
  Nodes descriptions = find(doc, "//div[contains(@class,'v-truncate4')]");
  Nodes counts = find(doc, "//div[contains(@class,'mt-auto')]/div");
  for (int i = 0; i < tags.count; i++) {
    char *tag = content(tags.v[i]);
    fprintf(f, "<article class='tag-card'>");
    tag_link(f, tag);
    if (i < descriptions.count)
      fprintf(f, "<p>%s</p>", esc(content(descriptions.v[i])));
    if (i < counts.count)
      fprintf(f, "<small>%s topics</small>", number(atol(content(counts.v[i]))));
    fputs("</article>", f);
  }
}
static int listing(FILE *f, const char *query, int is_tags) {
  char *tag = param(query, "tag"), *q = param(query, "q");
  int page = atoi(param(query, "page"));
  if (!page)
    page = 1;
  if (page < 1 || page > 1000000 || (*tag && !tag_ok(tag)) || strlen(q) > 256)
    return 400;
  int search = !!*q;
  char *url;
  if (search)
    url = fmt(ORIGIN "/search?content=" BOOK "&pattern=%s&format=xml&start=%d&pageLength=%d",
              encode(q), (page - 1) * COUNT, COUNT);
  else
    url = fmt(CONTENT "%s%s%s",
              is_tags ? "tags"
              : *tag  ? "questions/tagged/"
                      : "questions",
              encode(tag), page > 1 ? fmt("_page=%d", page) : "");
  Node doc = load(url, search);
  if (!doc)
    return *tag ? 404 : 502;
  int more = one(doc, "//a[@rel='next']") != NULL;
  int status = 200;
  if (is_tags)
    directory(f, doc);
  else {
    Nodes links = find(doc, search ? "//item/link" : "//a[@class='question-hyperlink']/@href");
    if (search)
      more = links.count >= COUNT;
    char *urls[COUNT];
    int count = 0;
    for (int i = 0; i < links.count && count < COUNT; i++) {
      char *id = question_id(content(links.v[i]));
      if (digits(id))
        urls[count++] = fmt(CONTENT "questions/%s", id);
    }
    if (count) {
      Page pages[COUNT] = {0};
      fetch(pages, urls, count);
      int success = 0;
      for (int i = 0; i < count; i++) {
        Node article = document(pages[i], 0);
        if (!article)
          continue;
        Topic t = topic(article);
        if (digits(t.id)) {
          row(f, t);
          success++;
        }
        xmlFreeDoc((xmlDoc *)article);
      }
      if (!success)
        status = 502;
    }
  }
  if (more)
    fputs("<i class='more' hidden></i>", f);
  xmlFreeDoc((xmlDoc *)doc);
  return status;
}
static int random_topic(FILE *f) {
  for (int i = 0; i < 12; i++) {
    Node doc = load(ORIGIN "/random?content=" BOOK, 0);
    if (!doc)
      return 502;
    char *id = txt(doc, "//*[@id='question']/@data-questionid");
    xmlFreeDoc((xmlDoc *)doc);
    if (digits(id)) {
      fprintf(f, "<span id='picked'>%s</span>", id);
      return 200;
    }
  }
  return 503;
}
static int route(FILE *f, const char *path, const char *query, const char **mime) {
  if (!strcmp(path, "/health")) {
    Node doc = load(CONTENT "questions", 0);
    if (!doc)
      return 503;
    xmlFreeDoc((xmlDoc *)doc);
    fputs("ok", f);
    return 200;
  }
  if (!strcmp(path, "/api/random"))
    return random_topic(f);
  if (!strcmp(path, "/api/topics") || !strcmp(path, "/api/tags"))
    return listing(f, query, !strcmp(path, "/api/tags"));
  if (!strcmp(path, "/api/topic")) {
    char *id = param(query, "id"), *aid = param(query, "answer");
    if (!digits(*aid ? aid : id))
      return 400;
    Node doc = load(*aid ? fmt(CONTENT "a/%s", aid) : fmt(CONTENT "questions/%s", id), 0);
    if (!doc)
      return 404;
    Topic t = topic(doc);
    int ok = digits(t.id);
    if (ok)
      thread(f, t);
    xmlFreeDoc((xmlDoc *)doc);
    return ok ? 200 : 404;
  }
  if (!strncmp(path, "/images/", 8) && image_ok(path + 8)) {
    char *url = fmt(CONTENT "images/%s", path + 8);
    Page p = {0};
    fetch(&p, &url, 1);
    keep(p.data);
    if (p.code != 200 || p.len < 12)
      return 404;
    if (!memcmp(p.data + 8, "WEBP", 4))
      *mime = "image/webp";
    else if (!memcmp(p.data, "\x89PNG", 4))
      *mime = "image/png";
    else if (!memcmp(p.data, "GIF8", 4))
      *mime = "image/gif";
    else if (!memcmp(p.data, "\xff\xd8", 2))
      *mime = "image/jpeg";
    else
      return 415;
    fwrite(p.data, 1, p.len, f);
    return 200;
  }
  return 404;
}
Response archive_request(const char *path, const char *query) {
  Response r = {.mime = "text/html; charset=utf-8"};
  FILE *out = open_memstream(&r.data, &r.size);
  r.status = route(out, path, query, &r.mime);
  fclose(out);
  while (temps) {
    Temp *t = temps;
    temps = t->next;
    free(t->p);
    free(t);
  }
  if (r.status != 200) {
    free(r.data);
    r.data = NULL;
  }
  return r;
}
