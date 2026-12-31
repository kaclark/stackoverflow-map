// Immutable July 2026 title index. Morton ordering keeps nearby points contiguous.
#define _GNU_SOURCE
#include "forum.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct {
  uint32_t id;
  uint16_t x, y, term, answers;
} Point;
typedef struct {
  uint32_t order, offset;
  Point p;
} Row;
static const Row *rows;
static const uint32_t *index_by_id;
static const char *titles, *terms;
static size_t row_count, index_count, title_bytes, term_bytes;

static void *map_file(const char *file, size_t width, size_t *n) {
  int fd = open(file, O_RDONLY);
  struct stat st;
  if (fd < 0)
    return NULL;
  void *p = MAP_FAILED;
  if (!fstat(fd, &st) && st.st_size > 0 && !(st.st_size % width)) {
    p = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    *n = st.st_size / width;
  }
  close(fd);
  return p == MAP_FAILED ? NULL : p;
}
void map_init(void) {
  rows = map_file("/atlas/points.dat", sizeof(Row), &row_count);
  index_by_id = map_file("/atlas/lookup.dat", sizeof(uint32_t), &index_count);
  titles = map_file("/atlas/titles.dat", 1, &title_bytes);
  terms = map_file("/atlas/terms.tsv", 1, &term_bytes);
}
static unsigned lower(uint64_t key) {
  unsigned lo = 0, hi = row_count;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (rows[mid].order < key)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo;
}
typedef struct {
  unsigned left, top, right, bottom, limit, used, total;
  struct {
    unsigned start, end;
  } spans[1024];
} Window;
static void cover(Window *v, uint64_t code, unsigned x, unsigned y, unsigned size) {
  if (x > v->right || y > v->bottom || x + size <= v->left || y + size <= v->top)
    return;
  if (size <= v->limit ||
      (x >= v->left && x + size - 1 <= v->right && y >= v->top && y + size - 1 <= v->bottom)) {
    unsigned a = lower(code), b = lower(code + (uint64_t)size * size);
    if (a >= b || v->used >= 1024)
      return;
    v->spans[v->used++] = (typeof(v->spans[0])){a, b};
    v->total += b - a;
    return;
  }
  unsigned h = size / 2;
  for (unsigned k = 0; k < 4; k++)
    cover(v, code + (uint64_t)h * h * k, x + h * (k & 1), y + h * (k >> 1), h);
}
#define LIMIT 36000
static Response points(Window v) {
  if (v.left > v.right || v.top > v.bottom || v.right > 65535 || v.bottom > 65535)
    return (Response){.status = 400};
  unsigned w = v.right - v.left + 1, h = v.bottom - v.top + 1;
  v.limit = 1 + (w > h ? w : h) / 10;
  cover(&v, 0, 0, 0, 65536);
  unsigned char *buf = malloc(8 + LIMIT * sizeof(Point));
  if (!buf)
    return (Response){.status = 503};
  unsigned n = 0, base = 0;
  double step = v.total > LIMIT ? (double)v.total / LIMIT : 1;
  double next = step * .5;
  for (unsigned i = 0; i < v.used; i++) {
    unsigned a = v.spans[i].start, b = v.spans[i].end;
    while ((unsigned)next < base + b - a && n < LIMIT) {
      const Point *p = &rows[a + ((unsigned)next - base)].p;
      if (p->x >= v.left && p->x <= v.right && p->y >= v.top && p->y <= v.bottom)
        memcpy(buf + 8 + (n++) * sizeof(Point), p, sizeof(Point));
      next += step;
    }
    base += b - a;
  }
  memcpy(buf, &v.total, 4);
  memcpy(buf + 4, &n, 4);
  return (Response){(char *)buf, 8 + sizeof(Point) * n, "application/octet-stream", 200};
}
Response map_request(const char *q) {
  if (!rows || !index_by_id || !titles || !terms)
    return (Response){.status = 503};
  const char *mime = "text/plain; charset=utf-8";
  if (!strcmp(q, "terms")) {
    char *s = malloc(term_bytes);
    if (!s)
      return (Response){.status = 503};
    memcpy(s, terms, term_bytes);
    return (Response){s, term_bytes, mime, 200};
  }
  Window v = {0};
  if (sscanf(q, "view=%u,%u,%u,%u", &v.left, &v.top, &v.right, &v.bottom) == 4)
    return points(v);
  if (strncmp(q, "ids=", 4))
    return (Response){.status = 400};
  char *data = NULL;
  size_t len = 0;
  FILE *out = open_memstream(&data, &len);
  if (!out)
    return (Response){.status = 503};
  q += 4;
  for (int k = 0; k < 128 && *q; k++) {
    char *end;
    unsigned long id = strtoul(q, &end, 10);
    if (end == q || (*end && *end != ','))
      break;
    q = end + (*end == ',');
    if (id >= index_count || !index_by_id[id] || index_by_id[id] > row_count)
      continue;
    const Row *r = &rows[index_by_id[id] - 1];
    if (r->offset >= title_bytes || r->p.id != id)
      continue;
    fprintf(out, "%u\t%u\t%u\t%u\t%u\t", r->p.id, r->p.x, r->p.y, r->p.term, r->p.answers);
    for (size_t j = r->offset; j < title_bytes && titles[j]; j++)
      fputc((unsigned char)titles[j] < 32 ? ' ' : titles[j], out);
    fputc('\n', out);
  }
  fclose(out);
  if (!len) {
    free(data);
    return (Response){.status = 404};
  }
  return (Response){data, len, mime, 200};
}
