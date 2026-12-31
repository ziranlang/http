#ifndef ZIRAN_HTTP_SSE_VALUES_H
#define ZIRAN_HTTP_SSE_VALUES_H
#include "sse-stream.h"

static zx_value sse_text(const ZxSseBuffer *b) {
  return b->length ? zxv_string_from_utf8((const unsigned char *)b->bytes,
                                          (unsigned)b->length)
                   : zxv_string("");
}

/* Decimal text preserves the entire uint64_t range across ZX frontends. */
static zx_value sse_retry(const ZxSseStream *s) {
  if (!s->has_retry) {
    return zxv_string("");
  }
  unsigned char digits[20];
  unsigned i = 20;
  uint64_t n = s->retry_ms;
  do {
    digits[--i] = '0' + n % 10;
    n /= 10;
  } while (n);
  return zxv_string_from_utf8(digits + i, 20 - i);
}

static zx_value sse_entry(zx_value request) {
  zx_value input = zxv_get(request, zxv_string("bytes"));
  if (!zxv_is_array(input) || zxv_length(input) > UINT32_MAX) {
    return zxv_throw(zxv_string("Expected an SSE byte array"));
  }
  zx_value events = zxv_array();
  ZxSseStream stream = {0};
  size_t length = (size_t)zxv_length(input);
  for (size_t i = 0; i < length;) {
    char chunk[1024];
    size_t n = 0, at = 0;
    while (i < length && n < sizeof chunk) {
      zx_value item = zxv_get(input, zxv_number(i++));
      double v = zxv_is_number(item) ? zxv_as_number(item) : -1;
      if (!(v >= 0 && v <= 255) || (int)v != v) {
        zx_sse_dispose(&stream);
        return zxv_throw(zxv_string("Invalid SSE byte"));
      }
      chunk[n++] = (char)(unsigned char)v;
    }
    int status;
    while ((status = zx_sse_next(&stream, chunk, n, &at)) == ZX_SSE_READY) {
      zx_value event = zxv_record("data", sse_text(&stream.data));
      zxv_set(event, zxv_string("event"),
              stream.event.length ? sse_text(&stream.event) : zxv_string("message"));
      zxv_set(event, zxv_string("id"), sse_text(&stream.id));
      zxv_set(event, zxv_string("retryMs"), sse_retry(&stream));
      zxv_append(events, event);
    }
    if (status < 0 || (i == length && zx_sse_finish(&stream) < 0)) {
      zx_sse_dispose(&stream);
      return zxv_throw(zxv_string(status == ZX_SSE_NOMEM ? "SSE allocation failed"
                                                         : "Invalid SSE UTF-8"));
    }
  }
  zx_sse_dispose(&stream);
  return zxv_record("events", events);
}
#endif
