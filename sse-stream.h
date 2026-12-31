#ifndef ZIRAN_HTTP_SSE_STREAM_H
#define ZIRAN_HTTP_SSE_STREAM_H

#include "sse.h"
#include <stdlib.h>
#ifndef ZIRAN_TEXT_H
#include "../text/ziran_text.h"
#endif

typedef struct {
  char *bytes;
  size_t length, capacity;
} ZxSseBuffer;

typedef struct {
  ZxSseBuffer line, data, event, id;
  size_t checked;
  uint64_t retry_ms;
  int has_retry, started, cr, dispatched;
} ZxSseStream;

enum {
  ZX_SSE_LIMIT = -3,
  ZX_SSE_NOMEM = -2,
  ZX_SSE_UTF8 = -1,
  ZX_SSE_MORE = 0,
  ZX_SSE_READY = 1
};

/* Optional zero-initialized wire guard. Check a complete transport chunk before
 * passing any of it to zx_sse_next. Count comments and both bytes of CRLF.
 * Stop on error. The decoder handles a truncated final scalar at EOF. */
typedef struct {
  size_t frame;
  unsigned char partial[4], used, content, cr;
} ZxSseGuard;

static inline int zx_sse_preflight(ZxSseGuard *g, const char *bytes, size_t n,
                                   size_t limit) {
  for (size_t i = 0; i < n; ++i) {
    unsigned char c = (unsigned char)bytes[i];
    if (g->used || c >= 128) {
      size_t at = 0;
      unsigned code;
      g->partial[g->used++] = c;
      ZxTextStatus status = zx_text_utf8_next(g->partial, g->used, &at, &code);
      if (status == ZX_TEXT_OK) {
        g->used = 0;
      } else if (status != ZX_TEXT_SPLIT || g->used == sizeof g->partial) {
        g->used = 0;
        return ZX_SSE_UTF8;
      }
    }
    if (g->cr && c != '\n') {
      if (!g->content) {
        g->frame = 0;
      }
      g->content = 0;
    }
    if (g->frame >= limit) {
      return ZX_SSE_LIMIT;
    }
    ++g->frame;
    g->cr = c == '\r';
    if (c == '\n') {
      if (!g->content) {
        g->frame = 0;
      }
      g->content = 0;
    } else if (!g->cr) {
      g->content = 1;
    }
  }
  return ZX_SSE_MORE;
}

static inline void zx_sse_dispose(ZxSseStream *s) {
  free(s->line.bytes);
  free(s->data.bytes);
  free(s->event.bytes);
  free(s->id.bytes);
  memset(s, 0, sizeof *s);
}

static inline int zx_sse_append(ZxSseBuffer *b, const char *p, size_t n) {
  if (n > SIZE_MAX - b->length) {
    return 0;
  }
  size_t need = b->length + n;
  if (need > b->capacity) {
    size_t cap = b->capacity ? b->capacity : 128;
    while (cap < need) {
      cap = cap > SIZE_MAX / 2 ? need : cap * 2;
    }
    char *next = realloc(b->bytes, cap);
    if (!next) {
      return 0;
    }
    b->bytes = next;
    b->capacity = cap;
  }
  if (n) {
    memcpy(b->bytes + b->length, p, n);
    b->length = need;
  }
  return 1;
}

static inline void zx_sse_reset_event(ZxSseStream *s) {
  s->data.length = s->event.length = 0;
  s->has_retry = s->dispatched = 0;
}

/* Zero-initialize. Advance *at through at most one dispatch. On READY, borrow
 * fields until the next call. On error stop. Dispose on EOF or cancellation. */
static inline int zx_sse_next(ZxSseStream *s, const char *bytes, size_t n, size_t *at) {
  if (s->dispatched) {
    zx_sse_reset_event(s);
  }
  while (*at < n) {
    if (s->cr) {
      s->cr = 0;
      if (bytes[*at] == '\n') {
        ++*at;
        continue;
      }
    }
    size_t start = *at;
    while (*at < n && bytes[*at] != '\r' && bytes[*at] != '\n') {
      ++*at;
    }
    ZxSseBuffer *line = &s->line;
    if (!zx_sse_append(line, bytes + start, *at - start)) {
      return ZX_SSE_NOMEM;
    }
    while (s->checked < line->length) {
      unsigned code;
      ZxTextStatus status = zx_text_utf8_next((const unsigned char *)line->bytes,
                                              line->length, &s->checked, &code);
      if (status != ZX_TEXT_OK) {
        return status == ZX_TEXT_SPLIT && *at == n ? ZX_SSE_MORE : ZX_SSE_UTF8;
      }
    }
    if (*at == n) {
      break;
    }
    s->cr = bytes[(*at)++] == '\r';
    const char *v;
    size_t len;
    int field =
        zx_sse_field(line->bytes, line->length, !s->started, &v, &len, &s->retry_ms);
    s->started = 1;
    s->checked = line->length = 0;
    if (field == ZX_SSE_BLANK) {
      if (s->data.length) {
        --s->data.length;
        s->dispatched = 1;
        return ZX_SSE_READY;
      }
      zx_sse_reset_event(s);
    } else if (field == ZX_SSE_DATA) {
      if (!zx_sse_append(&s->data, v, len) || !zx_sse_append(&s->data, "\n", 1)) {
        return ZX_SSE_NOMEM;
      }
    } else if (field == ZX_SSE_EVENT || field == ZX_SSE_ID) {
      ZxSseBuffer *b = field == ZX_SSE_ID ? &s->id : &s->event;
      b->length = 0;
      if (!zx_sse_append(b, v, len)) {
        return ZX_SSE_NOMEM;
      }
    } else if (field == ZX_SSE_RETRY) {
      s->has_retry = 1;
    }
  }
  return ZX_SSE_MORE;
}

/* A final incomplete event is discarded. A truncated code point is an error. */
static inline int zx_sse_finish(const ZxSseStream *s) {
  return s->checked == s->line.length ? ZX_SSE_MORE : ZX_SSE_UTF8;
}
#endif
