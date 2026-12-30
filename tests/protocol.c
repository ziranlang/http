#include "../protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static ZxValue field(ZxRuntime *r, ZxValue object, const char *key) {
  return zx_get(r, object, zx_utf8(r, key));
}

static int text_is(ZxValue value, const char *text) {
  if (value.type != ZX_STRING || value.heap->length != strlen(text)) {
    return 0;
  }
  for (size_t i = 0; text[i]; i++) {
    if (value.heap->text[i] != (unsigned char)text[i]) {
      return 0;
    }
  }
  return 1;
}

static void check_parts(size_t length, int values) {
  ZxRuntime r = {0};
  unsigned char data[HTTP_BYTES_PART + 1];
  for (size_t i = 0; i < length; i++) {
    data[i] = (unsigned char)(i + 17);
  }
  size_t cursor = 0;
  int last = 1;
  ZxValue reply = zx_http_read_part(&r, 0, NULL, length, &cursor, values, &last);
  if (!values) {
    reply = zx_http_value(&r, reply);
  }
  assert(text_is(field(&r, reply, "error"), "not_ready") && !last && !cursor);
  do {
    size_t start = cursor;
    reply = zx_http_read_part(&r, 1, length ? (const char *)data : NULL, length,
                              &cursor, values, &last);
    if (!values) {
      reply = zx_http_hex_part_value(&r, reply);
    }
    ZxValue bytes = field(&r, reply, "bytes");
    assert(bytes.type == ZX_ARRAY && bytes.heap->length == cursor - start);
    assert(cursor <= length && last == (cursor == length));
    assert(last || cursor - start == HTTP_BYTES_PART);
    assert(field(&r, reply, "last").number == last);
    for (size_t i = start; i < cursor; i++) {
      assert(bytes.heap->items[i - start].number == data[i]);
    }
  } while (!last);
  zx_dispose(&r);
}

int main(void) {
  for (int values = 0; values <= 1; values++) {
    check_parts(0, values);
    check_parts(HTTP_BYTES_PART - 1, values);
    check_parts(HTTP_BYTES_PART, values);
    check_parts(HTTP_BYTES_PART + 1, values);
  }
  assert(http_device_url("https://10.0.0.1/api"));
  assert(http_device_url("https://172.31.0.1:443"));
  assert(http_device_url("https://192.168.1.2"));
  assert(!http_device_url("http://127.0.0.1"));
  assert(!http_device_url("https://172.32.1.2"));
  assert(!http_device_url("https://192.168.1.2.example"));
  assert(!http_device_url("https://10.0.0.1@localhost"));
  assert(!http_device_url("https://010.0.0.1"));
  assert(!http_device_url("https://10.0.0.256"));
  assert(!http_device_url("https://10.0.0.1:65536"));
  ZxRuntime r = {0};
  ZxHttpRequest q = {0};
  const char *request = "{\"op\":\"executeBinary\",\"url\":\"http://127.0.0.1:8080/a\","
                        "\"method\":\"POST\",\"body\":\"0061ff\",\"headers\":[],"
                        "\"timeout\":1000,\"maxBytes\":1024,\"localOnly\":true}";
  assert(zx_http_request(&r, zx_utf8(&r, request), &q));
  assert(q.op == HTTP_EXECUTE_BINARY && q.local_only && q.timeout == 1000);
  assert(q.body_length == 3 && (unsigned char)q.body[0] == 0 &&
         (unsigned char)q.body[1] == 'a' && (unsigned char)q.body[2] == 255);
  zx_http_request_free(&q);
  const char *bad[] = {"{",
                       "null",
                       "[]",
                       "{\"op\":\"poll\",\"id\":1e400}",
                       "{\"op\":\"poll\",\"id\":1.5}",
                       "{\"op\":\"poll\\u0000\",\"id\":1}"};
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
    assert(!zx_http_request(&r, zx_utf8(&r, bad[i]), &q));
    zx_http_request_free(&q);
  }
  assert(zx_http_value(&r, zx_utf8(&r, "{broken")).type == ZX_VOID);
  ZxValue headers =
      zx_http_value(&r, zx_utf8(&r, "[{\"name\":\"etag\",\"value\":\"abc\"}]"));
  ZxValue reply = zx_http_value(&r, zx_http_text_result(&r, 200, "a\0b", 3, headers));
  assert(text_is(field(&r, reply, "state"), "done"));
  assert(field(&r, reply, "status").number == 200);
  assert(text_is(field(&r, reply, "etag"), "abc"));
  ZxValue body = field(&r, reply, "body");
  assert(body.type == ZX_STRING && body.heap->length == 3 && body.heap->text[1] == 0);
  reply = zx_http_hex_part_value(&r, zx_http_bytes_part(&r, "\0\xff", 2, 1));
  body = field(&r, reply, "bytes");
  assert(body.type == ZX_ARRAY && body.heap->length == 2 &&
         body.heap->items[0].number == 0 && body.heap->items[1].number == 255);
  assert(field(&r, reply, "last").number == 1);
  reply = zx_http_value(&r, zx_http_text_result(&r, 200, "\xff", 1, headers));
  assert(text_is(field(&r, reply, "error"), "utf8"));
  zx_dispose(&r);
  puts("HTTP JSON protocol: requests, malformed data, binary and UTF-8 replies passed");
  return 0;
}
