#pragma once
#include <stddef.h>

typedef struct {
  char *data;
  size_t size;
  const char *mime;
  int status;
} Response;

void archive_init(void);
void map_init(void);
Response map_request(const char *query);
Response archive_request(const char *path, const char *query);
