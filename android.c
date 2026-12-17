#include "protocol.h"
#include "../host/android.h"

static ZxValue call(ZxRuntime *r, void *state, ZxValue request) {
  ZxHttpRequest q = {0};
  int valid = zx_http_request(r, request, &q);
  if (valid && q.op == HTTP_CA_BUNDLE) {
    return zx_http_error(r, "no_bundle");
  }
  zx_http_request_free(&q);
  if (!valid) {
    return zx_http_error(r, "request");
  }
  ZxValue reply = zx_java_call(r, state, request);
  return reply.type == ZX_VOID ? zx_http_error(r, "network") : reply;
}

static ZxValue call_values(ZxRuntime *r, void *state, ZxValue request) {
  ZxHttpRequest q = {0};
  int valid = zx_http_request(r, request, &q) && q.op == HTTP_READ_BYTES;
  zx_http_request_free(&q);
  if (!valid) {
    return zx_http_value(r, zx_http_error(r, "request"));
  }
  ZxValue reply = zx_java_call(r, state, request);
  return reply.type == ZX_VOID ? zx_http_value(r, zx_http_error(r, "network"))
                               : zx_http_hex_part_value(r, reply);
}

void zx_http_prepare(ZxRuntime *r, void *platform) {
  ZxJavaService *service = zx_java_service(platform, "com/ziran/modules/Http");
  zx_register_service(r, "http", call, service, zx_java_dispose);
  zx_register_value_service(r, "http", call_values, service, NULL);
}
