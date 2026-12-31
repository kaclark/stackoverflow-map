#define FIO_HTTP
#include "fio-stl.h"
#include "forum.h"

static char build_id[15];

static Response asset(const char *path) {
  static const struct {
    const char *name, *mime;
  } assets[] = {{"/index.html", "text/html; charset=utf-8"},
                {"/style.css", "text/css"},
                {"/host.js", "text/javascript"},
                {"/canvas.js", "text/javascript"},
                {"/sw.js", "text/javascript"},
                {"/app.wasm", "application/wasm"},
                {"/inter.woff2", "font/woff2"},
                {"/icon-192.png", "image/png"},
                {"/icon-512.png", "image/png"},
                {"/logo.svg", "image/svg+xml"},
                {"/atlas.svg", "image/svg+xml"},
                {"/manifest.webmanifest", "application/manifest+json"},
                {"/inter-license.txt", "text/plain"},
                {"/facil-license.txt", "text/plain"},
                {NULL, NULL}};
  if (!strcmp(path, "/") || !strcmp(path, "/refresh"))
    path = "/index.html";
  // Legacy workers ignore the query string. Give each release its own path,
  // and never substitute another release's files during an in-flight upgrade.
  if (!strncmp(path, "/assets/", 8)) {
    path += 8;
    if (strncmp(path, build_id, 14) || path[14] != '/')
      return (Response){.status = 409};
    path += 14;
  }
  for (int i = 0; assets[i].name; i++) {
    if (strcmp(path, assets[i].name))
      continue;
    char file[128];
    snprintf(file, sizeof(file), "public%s", path);
    FILE *fp = fopen(file, "rb");
    if (!fp)
      break;
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    rewind(fp);
    char *buf = malloc(len);
    size_t n = buf ? fread(buf, 1, len, fp) : 0;
    fclose(fp);
    if (n && n == (size_t)len)
      return (Response){buf, n, assets[i].mime, 200};
    free(buf);
    break;
  }
  return (Response){.status = 404};
}

static void header(fio_http_s *h, char *key, const char *value) {
  fio_http_response_header_set(h, FIO_STR_INFO1(key), FIO_STR_INFO1((char *)value));
}

static void serve(fio_http_s *h) {
  fio_str_info_s path = fio_http_path(h), query = fio_http_query(h);
  char *p = strndup(path.buf, path.len);
  char *q = strndup(query.buf ? query.buf : "", query.len);
  int api = !strncmp(p, "/api/", 5) || !strncmp(p, "/images/", 8) || !strcmp(p, "/health");
  Response r = !strcmp(p, "/atlas") ? map_request(q) : api ? archive_request(p, q) : asset(p);
  header(h, "x-content-type-options", "nosniff");
  header(h, "content-security-policy",
         "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; "
         "style-src 'self'; object-src 'none'; frame-ancestors 'none'; base-uri 'none'");
  header(h, "referrer-policy", "no-referrer");
  header(h, "cache-control",
         api && r.status == 200 && strcmp(p, "/api/random") && strcmp(p, "/health")
             ? "private, max-age=86400"
             : "private, no-store");
  header(h, "content-type", r.mime ? r.mime : "text/plain");
  fio_http_status_set(h, r.status);
  fio_http_write(h, .buf = r.data ? r.data : "Unavailable", .len = r.data ? r.size : 11, .copy = 1,
                 .finish = 1);
  free(p);
  free(q);
  free(r.data);
}

int main(void) {
  FILE *build = fopen("build-id", "r");
  if (!build || fscanf(build, "%14s", build_id) != 1)
    return 1;
  fclose(build);
  map_init();
  archive_init();
  static fio_io_async_s queue;
  fio_io_async_attach(&queue, 6);
  if (!fio_http_listen("tcp://0.0.0.0:6677", .on_http = serve, .queue = &queue, .timeout = 90,
                       .max_body_size = 1024))
    return 1;
  fio_io_start(0);
  return 0;
}
