#ifndef ZIRAN_HTTP_REQUEST_H
#define ZIRAN_HTTP_REQUEST_H

#include "protocol.h"

#include "../bytes/ziran_bytes.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The wire carries synchronous binary bodies as hex pairs. Decoding uses the
   shared bytes primitives and rejects odd lengths, non-hex digits and decoded
   sizes above the limit. */
static inline char *http_hex_bytes(const char *text, size_t length, size_t limit,
                                   size_t *decoded_length) {
  if (length % 2 || length / 2 > limit) {
    return NULL;
  }
  char *out = malloc(length / 2 ? length / 2 : 1);
  if (!out) {
    return NULL;
  }
  for (size_t i = 0; i < length; i += 2) {
    int high = zx_hex_digit((uint16_t)(unsigned char)text[i]);
    int low = zx_hex_digit((uint16_t)(unsigned char)text[i + 1]);
    if (high < 0 || low < 0) {
      free(out);
      return NULL;
    }
    out[i / 2] = (char)(high * 16 + low);
  }
  *decoded_length = length / 2;
  return out;
}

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
  free(q->body_file);
  free(q->spki);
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
  ZxValue local = http_field(r, v, "localOnly");
  if (local.type != ZX_VOID && local.type != ZX_BOOLEAN) {
    return 0;
  }
  q->local_only = zx_truth(local);
  if (q->local_only && (!q->url || !http_loopback_url(q->url))) {
    return 0;
  }
  if (q->spki && (!q->url || !http_device_url(q->url))) {
    return 0;
  }
  int binary = q->op == HTTP_START_BYTES;
  int execute_binary = q->op == HTTP_EXECUTE_BINARY;
  size_t wire_body_limit =
      execute_binary ? HTTP_EXECUTE_BODY_LIMIT * 2 : HTTP_BODY_LIMIT;
  if (!q->url || !q->method || body.type != ZX_STRING ||
      body.heap->length > wire_body_limit ||
      !http_integer(timeout, 1, HTTP_TIMEOUT_LIMIT) ||
      !http_integer(max, 1,
                    binary || execute_binary ? HTTP_BYTES_LIMIT : HTTP_TEXT_LIMIT) ||
      headers.type != ZX_ARRAY || headers.heap->length > HTTP_HEADER_LIMIT ||
      !http_valid_url(q->url, browser_url != NULL)) {
    return 0;
  }
  q->body = zx_to_utf8_bytes(r, body, &q->body_length);
  if (execute_binary) {
    char *decoded = q->body ? http_hex_bytes(q->body, q->body_length,
                                             HTTP_EXECUTE_BODY_LIMIT, &q->body_length)
                            : NULL;
    free(q->body);
    q->body = decoded;
    if (!q->body) {
      return 0;
    }
  }
  ZxValue file = http_field(r, v, "bodyFile");
  if (file.type != ZX_VOID) {
    q->body_file = http_text(r, file, HTTP_FILE_LIMIT);
    /* The file is the body, for a plain request on a system with files. */
    if (q->op != HTTP_START || browser_url || !q->body_file || !*q->body_file ||
        q->body_length || !http_valid_method(q->method, 0, 1)) {
      return 0;
    }
  }
  if (execute_binary ? !http_valid_execute_method(q->method, q->body_length)
                     : !http_valid_method(q->method, binary, q->body_length)) {
    return 0;
  }
  q->timeout = (long)timeout.number;
  q->max_bytes = (size_t)max.number;
  q->header_count = headers.heap->length;
  for (size_t i = 0; i < q->header_count; i++) {
    ZxValue h = headers.heap->items[i];
    q->names[i] = http_text(r, http_field(r, h, "name"), HTTP_NAME_LIMIT);
    q->values[i] = http_text(r, http_field(r, h, "value"), HTTP_VALUE_LIMIT);
    if (!http_valid_request_header(q->names[i], q->values[i],
                                   execute_binary && !browser_url)) {
      return 0;
    }
  }
  return !browser_url || browser_url(q->url);
}

#endif
