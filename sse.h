#ifndef ZIRAN_HTTP_SSE_H
#define ZIRAN_HTTP_SSE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Zero-initialize per stream. Input is UTF-8. Field buffers are length
 * delimited and valid until the next feed. A blank line dispatches data. */
typedef struct {
  char line[8192], data[65536], event[8192], id[8192];
  size_t length, used, event_length, id_length;
  uint32_t retry_ms;
  int started, cr, has_retry, failed;
} ZxSse;

typedef void (*ZxSseHandler)(const ZxSse *, void *);

static inline int zx_sse_line(ZxSse *s, ZxSseHandler emit, void *context) {
  const char *p = s->line;
  size_t n = s->length;
  s->length = 0;
  if (!s->started && n >= 3 && !memcmp(p, "\xef\xbb\xbf", 3)) {
    p += 3;
    n -= 3;
  }
  s->started = 1;
  if (!n) {
    if (s->used) {
      s->used--;
      emit(s, context);
    }
    s->used = s->event_length = 0;
    return 1;
  }
  size_t key = 0;
  while (key < n && p[key] != ':') {
    key++;
  }
  if (!key) {
    return 1;
  }
  size_t at = key;
  if (at < n) {
    at++;
  }
  if (at < n && p[at] == ' ') {
    at++;
  }
  const char *v = p + at;
  size_t len = n - at;
  if (key == 4 && !memcmp(p, "data", 4)) {
    if (len >= sizeof(s->data) - s->used) {
      return 0;
    }
    memcpy(s->data + s->used, v, len);
    s->used += len;
    s->data[s->used++] = '\n';
  } else if (key == 5 && !memcmp(p, "event", 5)) {
    memcpy(s->event, v, len);
    s->event_length = len;
  } else if (key == 2 && !memcmp(p, "id", 2) && !memchr(v, 0, len)) {
    memcpy(s->id, v, len);
    s->id_length = len;
  } else if (key == 5 && !memcmp(p, "retry", 5) && len) {
    uint32_t ms = 0;
    for (size_t i = 0; i < len; i++) {
      unsigned digit = (unsigned)(v[i] - '0');
      if (digit > 9 || ms > (UINT32_MAX - digit) / 10) {
        return 1;
      }
      ms = 10 * ms + digit;
    }
    s->retry_ms = ms;
    s->has_retry = 1;
  }
  return 1;
}

static inline int zx_sse_feed(ZxSse *s, const char *bytes, size_t n, ZxSseHandler emit,
                              void *context) {
  if (s->failed) {
    return 0;
  }
  for (size_t i = 0; i < n; i++) {
    char c = bytes[i];
    int skip = s->cr && c == '\n';
    s->cr = c == '\r';
    if (skip) {
      continue;
    }
    if (c == '\r' || c == '\n') {
      if (!zx_sse_line(s, emit, context)) {
        s->failed = 1;
        return 0;
      }
    } else if (s->length == sizeof s->line) {
      s->failed = 1;
      return 0;
    } else {
      s->line[s->length++] = c;
    }
  }
  return 1;
}
#endif
