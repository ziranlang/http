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

enum {
  ZX_SSE_IGNORE,
  ZX_SSE_BLANK,
  ZX_SSE_DATA,
  ZX_SSE_EVENT,
  ZX_SSE_ID,
  ZX_SSE_RETRY
};

/* Both the fixed callback and growable pull interfaces use this field grammar. */
static inline int zx_sse_field(const char *p, size_t n, int first, const char **value,
                               size_t *length, uint64_t *retry) {
  *value = NULL;
  *length = 0;
  if (first && n >= 3 && !memcmp(p, "\xef\xbb\xbf", 3)) {
    p += 3;
    n -= 3;
  }

  if (!n) {
    return ZX_SSE_BLANK;
  }
  size_t key = 0;
  while (key < n && p[key] != ':') {
    key++;
  }
  if (!key) {
    return ZX_SSE_IGNORE;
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
  *value = v;
  *length = len;
  if (key == 4 && !memcmp(p, "data", 4)) {
    return ZX_SSE_DATA;
  }
  if (key == 5 && !memcmp(p, "event", 5)) {
    return ZX_SSE_EVENT;
  }
  if (key == 2 && !memcmp(p, "id", 2) && !memchr(v, 0, len)) {
    return ZX_SSE_ID;
  }
  if (key == 5 && !memcmp(p, "retry", 5) && len) {
    uint64_t ms = 0;
    for (size_t i = 0; i < len; i++) {
      unsigned digit = (unsigned)(v[i] - '0');
      if (digit > 9 || ms > (UINT64_MAX - digit) / 10) {
        return ZX_SSE_IGNORE;
      }
      ms = 10 * ms + digit;
    }
    *retry = ms;
    return ZX_SSE_RETRY;
  }
  return ZX_SSE_IGNORE;
}

static inline int zx_sse_line(ZxSse *s, ZxSseHandler emit, void *context) {
  const char *v;
  size_t len;
  uint64_t ms;
  int field = zx_sse_field(s->line, s->length, !s->started, &v, &len, &ms);
  s->started = 1;
  s->length = 0;
  if (field == ZX_SSE_BLANK) {
    if (s->used) {
      s->used--;
      emit(s, context);
    }
    s->used = s->event_length = 0;
  } else if (field == ZX_SSE_DATA) {
    if (len >= sizeof(s->data) - s->used) {
      return 0;
    }
    memcpy(s->data + s->used, v, len);
    s->used += len;
    s->data[s->used++] = '\n';
  } else if (field == ZX_SSE_EVENT) {
    memcpy(s->event, v, len);
    s->event_length = len;
  } else if (field == ZX_SSE_ID) {
    memcpy(s->id, v, len);
    s->id_length = len;
  } else if (field == ZX_SSE_RETRY && ms <= UINT32_MAX) {
    s->retry_ms = (uint32_t)ms;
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
