#include "../sse-stream.h"
#include <assert.h>

static void fixed(const ZxSse *s, void *ctx) {
  assert(s->used == 3 && !memcmp(s->data, "a\nb", 3));
  assert(s->has_retry && s->retry_ms == 123 && s->id_length == 1);
  ++*(int *)ctx;
}

static void chunks(size_t step) {
  const char input[] =
      "\xef\xbb\xbf: note\r\nid: 7\r\nevent: delta\nretry: 18446744073709551615\r"
      "retry:18446744073709551616\ndata: 🌈\r\ndata:x\r\n\r\n"
      "id: a\0b\ndata\r\rdata: unfinished";
  ZxSseStream s = {0};
  int seen = 0;
  for (size_t offset = 0; offset < sizeof input - 1;) {
    size_t n = sizeof input - 1 - offset, at = 0;
    if (n > step) {
      n = step;
    }
    int status;
    while ((status = zx_sse_next(&s, input + offset, n, &at)) == ZX_SSE_READY) {
      assert(s.id.length == 1 && *s.id.bytes == '7');
      if (!seen++) {
        assert(s.has_retry && s.retry_ms == UINT64_MAX);
        assert(s.event.length == 5 && !memcmp(s.event.bytes, "delta", 5));
        assert(s.data.length == 6 && !memcmp(s.data.bytes, "🌈\nx", 6));
      } else {
        assert(!s.has_retry && !s.event.length && !s.data.length);
      }
    }
    assert(status == ZX_SSE_MORE && at == n);
    offset += n;
  }
  assert(seen == 2 && zx_sse_finish(&s) == ZX_SSE_MORE);
  zx_sse_dispose(&s);
}

static void wire_limit(void) {
  const char input[] = ":🌈\r\n\r\n:123456\r\r:123456\n\n";
  size_t length = sizeof input - 1;
  for (size_t i = 0; i <= length; ++i) {
    ZxSseGuard g = {0};
    assert(zx_sse_preflight(&g, input, i, 9) == ZX_SSE_MORE);
    assert(zx_sse_preflight(&g, input + i, length - i, 9) == ZX_SSE_MORE);
    assert(!g.frame && !g.used);
  }
  ZxSseGuard g = {0};
  assert(zx_sse_preflight(&g, input, 8, 8) == ZX_SSE_MORE);
  assert(zx_sse_preflight(&g, input + 8, 1, 8) == ZX_SSE_LIMIT);
  g = (ZxSseGuard){0};
  assert(zx_sse_preflight(&g, ":\xe2", 2, 10) == ZX_SSE_MORE);
  assert(zx_sse_preflight(&g, "\n", 1, 10) == ZX_SSE_UTF8);
  g = (ZxSseGuard){0};
  assert(zx_sse_preflight(&g, "\n", 1, 0) == ZX_SSE_LIMIT);
}

int main(void) {
  wire_limit();
  for (size_t n = 1; n <= 256; n++) {
    chunks(n);
  }
  ZxSse legacy = {0};
  int count = 0;
  const char *input = "id:a\nretry:123\ndata:a\r\ndata:b\n\n";
  assert(zx_sse_feed(&legacy, input, strlen(input), fixed, &count) && count == 1);
  char block[16384];
  memset(block, 'x', sizeof block);
  assert(!zx_sse_feed(&legacy, block, sizeof block, fixed, &count));
  ZxSseStream s = {0};
  size_t at = 0;
  assert(zx_sse_next(&s, "data:", 5, &at) == ZX_SSE_MORE);
  for (int i = 0; i < 128; ++i) {
    at = 0;
    assert(zx_sse_next(&s, block, sizeof block, &at) == ZX_SSE_MORE);
  }
  at = 0;
  assert(zx_sse_next(&s, "\n\n\xff", 3, &at) == ZX_SSE_READY && at == 2);
  assert(s.data.length == sizeof block * 128 && s.data.bytes[s.data.length - 1] == 'x');
  assert(zx_sse_next(&s, "\n\n\xff", 3, &at) == ZX_SSE_UTF8);
  zx_sse_dispose(&s);
  at = 0;
  assert(zx_sse_next(&s, ":\xe2", 2, &at) == ZX_SSE_MORE);
  assert(zx_sse_finish(&s) == ZX_SSE_UTF8);
  zx_sse_dispose(&s);
}
