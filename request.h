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
  for (size_t i = 0; i < HTTP_HEADER_LIMIT; i++) {
    free(q->names[i]);
    free(q->values[i]);
  }
  memset(q, 0, sizeof *q);
}

static inline int http_start_fields_with_url(ZxRuntime *r, ZxValue v, ZxHttpRequest *q,
                                             int (*browser_url)(const char *)) {
  q->url = http_text(r, http_field(r, v, "url"), HTTP_URL_LIMIT);
  q->method = http_text(r, http_field(r, v, "method"), HTTP_METHOD_LIMIT);
  ZxValue body = http_field(r, v, "body"), timeout = http_field(r, v, "timeout"),
          max = http_field(r, v, "maxBytes"), headers = http_field(r, v, "headers");
  int binary = q->op == HTTP_START_BYTES;
  if (!q->url || !q->method || body.type != ZX_STRING ||
      body.heap->length > HTTP_BODY_LIMIT ||
      !http_integer(timeout, 1, HTTP_TIMEOUT_LIMIT) ||
      !http_integer(max, 1, binary ? HTTP_BYTES_LIMIT : HTTP_TEXT_LIMIT) ||
      headers.type != ZX_ARRAY || headers.heap->length > HTTP_HEADER_LIMIT ||
      !http_valid_url(q->url, browser_url != NULL)) {
    return 0;
  }
  q->body = zx_to_utf8_bytes(r, body, &q->body_length);
  if (!http_valid_method(q->method, binary, q->body_length)) {
    return 0;
  }
  q->timeout = (long)timeout.number;
  q->max_bytes = (size_t)max.number;
  q->header_count = headers.heap->length;
  for (size_t i = 0; i < q->header_count; i++) {
    ZxValue h = headers.heap->items[i];
    q->names[i] = http_text(r, http_field(r, h, "name"), HTTP_NAME_LIMIT);
    q->values[i] = http_text(r, http_field(r, h, "value"), HTTP_VALUE_LIMIT);
    if (!http_valid_header(q->names[i], q->values[i])) {
      return 0;
    }
  }
  return !browser_url || browser_url(q->url);
}

#endif
