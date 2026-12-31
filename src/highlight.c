#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "highlight.h"

/* Resolve explicit Stack Overflow hints first. Keep unknown languages generic. */
static const char *language(const char *hint, const char *text, const char *tag) {
  static const struct {
    const char *aliases, *name;
  } langs[] = {{" c ", "c"},
               {" cpp c++ cc ", "cpp"},
               {" cs c# csharp ", "csharp"},
               {" python python-3.x py ", "python"},
               {" js javascript node.js jsx ", "javascript"},
               {" ts typescript tsx ", "typescript"},
               {" java ", "java"},
               {" php ", "php"},
               {" html xml xhtml ", "html"},
               {" css ", "css"},
               {" yaml yml ", "yaml"},
               {" mysql sql postgresql sql-server sqlite ", "sql"},
               {" rb ruby ", "ruby"},
               {" bash sh shell git zsh ", "bash"},
               {" swift ", "swift"},
               {" rust rs ", "rust"},
               {" go golang ", "go"},
               {" hs haskell ", "haskell"},
               {" json ", "json"},
               {" none text plain ", "text"},
               {NULL, NULL}};
  const char *s = strstr(hint, "lang-");
  if (s)
    s += 5;
  else {
    if (strstr(text, "#include "))
      return "cpp";
    if (!strncmp(text, "git ", 4) || !strncmp(text, "$ ", 2))
      return "bash";
    if (strstr(text, "def ") && strstr(text, "):"))
      return "python";
    if (!strncasecmp(text, "select ", 7))
      return "sql";
    if (!strncmp(text, "<?php", 5))
      return "php";
    if (text[0] == '<' && isalpha((unsigned char)text[1]) && strchr(text, '>'))
      return "html";
    s = tag;
  }
  size_t len = strcspn(s, " \t\n");
  if (!len || len > 32)
    return "code";
  char key[36];
  snprintf(key, sizeof key, " %.*s ", (int)len, s);
  for (int i = 0; langs[i].name; i++)
    if (strstr(langs[i].aliases, key))
      return langs[i].name;
  return "code";
}

static void emit(FILE *out, const char *s, const char *end, const char *style) {
  if (style)
    fprintf(out, "<span class='tok-%s'>", style);
  for (; s < end; s++) {
    if (*s == '<')
      fputs("&lt;", out);
    else if (*s == '>')
      fputs("&gt;", out);
    else if (*s == '&')
      fputs("&amp;", out);
    else
      fputc(*s, out);
  }
  if (style)
    fputs("</span>", out);
}

static const char *word(const char *s, int len, const char *lang, char next) {
  if (len > 40)
    return NULL;
  char key[44];
  snprintf(key, sizeof key, " %.*s ", len, s);
  if (!strcmp(lang, "sql")) {
    for (int i = 1; i <= len; i++)
      key[i] = tolower((unsigned char)key[i]);
    if (strstr(
            " select count from where between group order distinct limit offset by update insert "
            "into values delete create drop alter table index union all case when then end having "
            "left right inner outer join on asc desc like is as exists and or not in ",
            key))
      return "kw";
  }
  if (!strcmp(lang, "bash") &&
      strstr(" git ls cd echo cat grep awk sed mv rm mkdir chmod printf curl wget sudo export pip "
             "python npm docker make push pull add reset commit checkout fetch merge remote branch "
             "rebase log revert switch ",
             key))
    return "fn";
  if (strstr(" if else elif unless then fi for while do done break continue switch case default "
             "return yield try except catch finally throw throws raise pass in of as is and or not "
             "from import export using def lambda fn func function class struct enum interface "
             "extends implements namespace package module public protected private static const "
             "let var final new delete this self super async await with match require use mut pub "
             "template typename typedef inline virtual override abstract extern synchronized goto ",
             key))
    return "kw";
  if (strstr(" null NULL None undefined nil true false True False NaN Infinity ", key))
    return "num";
  if (strstr(" bool boolean char int long short unsigned signed float double void auto string "
             "String size_t byte object Object str list dict tuple set array Array ",
             key))
    return "type";
  if (next == '(')
    return "fn";
  if (isupper((unsigned char)*s))
    return "type";
  return NULL;
}

void highlight(FILE *out, const char *text, const char *hint, const char *tag) {
  const char *lang = language(hint, text, tag);
  int shell = !strcmp(lang, "bash"), sql = !strcmp(lang, "sql"), html = !strcmp(lang, "html");
  int hash = shell || !strcmp(lang, "python") || !strcmp(lang, "ruby") || !strcmp(lang, "yaml") ||
             !strcmp(lang, "php");
  int slash = !shell && !sql && !html && strcmp(lang, "python") && strcmp(lang, "ruby");
  fprintf(out,
          "<div class='snippet' data-language='%s'><button data-action='copy' aria-label='Copy "
          "code' title='Copy code'><svg><use href='#i-copy'/></svg></button><pre><code>",
          lang);
  const char *p = text;
  if (!strcmp(lang, "text")) {
    emit(out, p, p + strlen(p), NULL);
    p += strlen(p);
  }
  while (*p) {
    const char *s = p, *style = NULL;
    unsigned char c = *p++;
    if ((hash && c == '#') || (slash && c == '/' && *p == '/') || (sql && c == '-' && *p == '-')) {
      style = "comment";
      p += strcspn(p, "\n");
    } else if ((c == '/' && *p == '*') || (c == '<' && !strncmp(p, "!--", 3))) {
      const char *end = c == '/' ? "*/" : "-->";
      const char *q = strstr(p + (c == '/' ? 1 : 3), end);
      p = q ? q + strlen(end) : p + strlen(p);
      style = "comment";
    } else if (c == '#' && isalpha((unsigned char)*p)) {
      while (isalpha((unsigned char)*p))
        p++;
      style = "kw";
    } else if (c == '\'' || c == '"' || c == '\x60') {
      while (*p && *p != '\n') {
        if (*p == '\\' && p[1])
          p += 2;
        else if (*p++ == c)
          break;
      }
      style = "str";
    } else if (isdigit(c)) {
      while (isalnum((unsigned char)*p) || *p == '.' || *p == '_')
        p++;
      style = "num";
    } else if (isalpha(c) || c == '_' || c == '$') {
      while (isalnum((unsigned char)*p) || *p == '_')
        p++;
      if (html && s > text && (s[-1] == '<' || s[-1] == '/'))
        style = "kw";
      else if (c == '$')
        style = "type";
      else
        style = word(s, p - s, lang, *p);
    }
    emit(out, s, p, style);
  }
  fputs("</code></pre></div>", out);
}
