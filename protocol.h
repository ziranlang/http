#ifndef ZIRAN_HTTP_PROTOCOL_H
#define ZIRAN_HTTP_PROTOCOL_H
#include "zx/runtime.h"

enum {
  HTTP_START = 1,
  HTTP_START_BYTES,
  HTTP_POLL,
  HTTP_CANCEL,
  HTTP_READ_BYTES,
  HTTP_CAPACITY = 8,
  HTTP_BYTES_LIMIT = 16777232,
  HTTP_BYTES_RESERVED = 33554464,
  HTTP_BYTES_PART = 32768
};

typedef struct {
  int op, id;
  char *url, *method, *body;
  size_t body_length, max_bytes;
  long timeout;
  char *names[32], *values[32];
  size_t header_count;
} ZxHttpRequest;

int zx_http_request(ZxRuntime *, ZxValue, ZxHttpRequest *);
void zx_http_request_free(ZxHttpRequest *);
ZxValue zx_http_error(ZxRuntime *, const char *);
ZxValue zx_http_done(ZxRuntime *, long, const char *, size_t, const char *);
ZxValue zx_http_bytes_ready(ZxRuntime *, long, size_t);
ZxValue zx_http_bytes_part(ZxRuntime *, const char *, size_t, int);
int zx_http_utf8(const unsigned char *, size_t);
#endif
