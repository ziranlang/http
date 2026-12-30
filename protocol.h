#ifndef ZIRAN_HTTP_PROTOCOL_H
#define ZIRAN_HTTP_PROTOCOL_H
#include "validation.h"
#include "zx/runtime.h"
#include "../json/host.h"

enum {
  HTTP_START = 1,
  HTTP_START_BYTES,
  HTTP_POLL,
  HTTP_CANCEL,
  HTTP_READ_BYTES,
  HTTP_EXECUTE,
  HTTP_CA_BUNDLE,
  HTTP_EXECUTE_BINARY,
  HTTP_DEVICE_KEY,
  HTTP_CAPACITY = 8,
  HTTP_BYTES_RESERVED = 2 * HTTP_BYTES_LIMIT
};

typedef struct {
  int op, id, local_only, device;
  char *url, *method, *body, *body_file, *spki;
  size_t body_length, max_bytes;
  long timeout;
  char *names[HTTP_HEADER_LIMIT], *values[HTTP_HEADER_LIMIT];
  size_t header_count;
} ZxHttpRequest;

int zx_http_request(ZxRuntime *, ZxValue, ZxHttpRequest *);
int zx_http_request_with_url(ZxRuntime *, ZxValue, ZxHttpRequest *,
                             int (*browser_url)(const char *));
void zx_http_request_free(ZxHttpRequest *);
ZxValue zx_http_error(ZxRuntime *, const char *);
ZxValue zx_http_wire(ZxRuntime *, ZxValue);
ZxValue zx_http_text_result(ZxRuntime *, long, const char *, size_t, ZxValue headers);
ZxValue zx_http_bytes_ready(ZxRuntime *, long, size_t);
ZxValue zx_http_bytes_part(ZxRuntime *, const char *, size_t, int);
ZxValue zx_http_binary_result(ZxRuntime *, long, const char *, size_t, ZxValue);
ZxValue zx_http_key_result(ZxRuntime *, const unsigned char *, size_t);
ZxValue zx_http_value(ZxRuntime *, ZxValue reply);
ZxValue zx_http_bytes_part_value(ZxRuntime *, const char *, size_t, int);
ZxValue zx_http_read_part(ZxRuntime *, int ready, const char *body, size_t length,
                          size_t *cursor, int values, int *last);
ZxValue zx_http_hex_part_value(ZxRuntime *, ZxValue reply);
int zx_http_utf8(const unsigned char *, size_t);
#endif
