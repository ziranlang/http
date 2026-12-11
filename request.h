#ifndef ZIRAN_HTTP_REQUEST_H
#define ZIRAN_HTTP_REQUEST_H

#include "protocol.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static inline ZxValue http_field(ZxRuntime *r, ZxValue v, const char *name) {
  return v.type == ZX_OBJECT ? zx_get(r, v, zx_utf8(r, name)) : zx_void();
}

static inline char *http_text(ZxRuntime *r, ZxValue v, size_t max) {
  if (v.type != ZX_STRING || v.heap->length > max) {
    return NULL;
  }
  size_t n;
  char *s = zx_to_utf8_bytes(r, v, &n);
  if (n > max || memchr(s, 0, n)) {
    free(s);
    return NULL;
  }
  return s;
}

static inline int http_integer(ZxValue v, long min, long max) {
  return v.type == ZX_NUMBER && v.number >= min && v.number <= max &&
         floor(v.number) == v.number;
}

static inline void http_request_free(ZxHttpRequest *q) {
  free(q->url);
  free(q->method);
  free(q->body);
  for (size_t i = 0; i < 32; i++) {
    free(q->names[i]);
    free(q->values[i]);
  }
  memset(q, 0, sizeof *q);
}

static inline int http_start_fields_with_url(ZxRuntime *r, ZxValue v, ZxHttpRequest *q,
                                             int (*browser_url)(const char *)) {
  q->url = http_text(r, http_field(r, v, "url"), 8192);
  q->method = http_text(r, http_field(r, v, "method"), 7);
  ZxValue body = http_field(r, v, "body"), timeout = http_field(r, v, "timeout"),
          max = http_field(r, v, "maxBytes"), headers = http_field(r, v, "headers");
  long maximum = q->op == HTTP_START_BYTES ? HTTP_BYTES_LIMIT : 5242880;
  if (!q->url || !q->method || body.type != ZX_STRING || body.heap->length > 1048576 ||
      !http_integer(timeout, 1, 120000) || !http_integer(max, 1, maximum) ||
      headers.type != ZX_ARRAY || headers.heap->length > 32) {
    return 0;
  }
  if (q->op == HTTP_START_BYTES && strcmp(q->method, "GET")) {
    return 0;
  }
  size_t offset = !strncmp(q->url, "https://", 8)  ? 8
                  : !strncmp(q->url, "http://", 7) ? 7
                                                   : 0;
  if (!offset || (!browser_url && (!q->url[offset] || q->url[offset] == '/' ||
                                   q->url[offset] == '?'))) {
    return 0;
  }
  int authority = 1;
  for (size_t i = offset; q->url[i]; i++) {
    unsigned c = (unsigned char)q->url[i];
    if (c == '/' || c == '?') {
      authority = 0;
    }
    if (c < 33 || c > 126 || c == '#' || c == '\\' ||
        (!browser_url && authority && c == '@')) {
      return 0;
    }
  }
  if (strcmp(q->method, "GET") && strcmp(q->method, "POST") &&
      strcmp(q->method, "PUT") && strcmp(q->method, "DELETE") &&
      strcmp(q->method, "HEAD") && strcmp(q->method, "OPTIONS")) {
    return 0;
  }
  q->body = zx_to_utf8_bytes(r, body, &q->body_length);
  if (q->body_length > 1048576 ||
      ((!strcmp(q->method, "GET") || !strcmp(q->method, "HEAD")) && q->body_length)) {
    return 0;
  }
  q->timeout = (long)timeout.number;
  q->max_bytes = (size_t)max.number;
  q->header_count = headers.heap->length;
  for (size_t i = 0; i < q->header_count; i++) {
    ZxValue h = headers.heap->items[i];
    char *name = q->names[i] = http_text(r, http_field(r, h, "name"), 128);
    char *value = q->values[i] = http_text(r, http_field(r, h, "value"), 8192);
    if (!name || !*name || !value) {
      return 0;
    }
    char lower[129];
    size_t j = 0;
    for (; name[j]; j++) {
      unsigned c = (unsigned char)name[j];
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') || strchr("!#$%&'*+-.^_`|~", c))) {
        return 0;
      }
      lower[j] = c >= 'A' && c <= 'Z' ? (char)(c + 32) : (char)c;
    }
    lower[j] = 0;
    if (!strcmp(lower, "host") || !strcmp(lower, "content-length") ||
        !strcmp(lower, "connection") || !strcmp(lower, "transfer-encoding") ||
        !strcmp(lower, "accept-encoding") || !strcmp(lower, "cookie") ||
        !strcmp(lower, "origin") || !strcmp(lower, "referer") ||
        !strcmp(lower, "user-agent") || !strncmp(lower, "sec-", 4) ||
        !strncmp(lower, "proxy-", 6)) {
      return 0;
    }
    for (j = 0; value[j]; j++) {
      unsigned c = (unsigned char)value[j];
      if (c != 9 && (c < 32 || c > 126)) {
        return 0;
      }
    }
  }
  return !browser_url || browser_url(q->url);
}

static inline int http_start_fields(ZxRuntime *r, ZxValue v, ZxHttpRequest *q) {
  return http_start_fields_with_url(r, v, q, NULL);
}
#endif
