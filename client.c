#include "request.h"
#include "../bytes/ziran_bytes.h"
#include "zx/json.h"

#define COUNT(values) (sizeof(values) / sizeof((values)[0]))

static ZxValue record(ZxRuntime *r, const char *const *names, const ZxValue *values,
                      size_t count) {
  ZxValue result = zx_object(r, NULL, NULL, 0);
  for (size_t i = 0; i < count; i++) {
    zx_set(r, result, zx_utf8(r, names[i]), values[i]);
  }
  return result;
}

static int is_state(ZxRuntime *r, ZxValue state, const char *name) {
  return state.type == ZX_STRING && zx_truth(zx_binary(r, 6, state, zx_utf8(r, name)));
}

static ZxValue error_result(ZxRuntime *r, ZxValue error) {
  const char *names[] = {"state", "error"};
  const ZxValue values[] = {zx_utf8(r, "error"), error};
  return record(r, names, values, COUNT(names));
}

static ZxValue read_chunk(ZxRuntime *r, ZxValue state, ZxValue body, ZxValue last) {
  if (body.type != ZX_STRING || last.type != ZX_BOOLEAN) {
    return zx_void();
  }
  size_t length = body.heap->length;
  if (length % 2 || length > HTTP_BYTES_PART * 2 ||
      (!last.number && length != HTTP_BYTES_PART * 2)) {
    return zx_void();
  }
  unsigned char data[HTTP_BYTES_PART];
  if (!zx_hex_decode(body.heap->text, data, length / 2)) {
    return zx_void();
  }
  ZxValue bytes = zx_array(r, NULL, 0);
  for (size_t i = 0; i < length / 2; i++) {
    zx_set(r, bytes, zx_number(i), zx_number(data[i]));
  }
  const char *names[] = {"state", "bytes", "last"};
  const ZxValue values[] = {state, bytes, last};
  return record(r, names, values, COUNT(names));
}

static ZxValue invoke(ZxRuntime *r, ZxValue transport, ZxValue request, int binary) {
  ZxValue wire = zx_json_stringify(r, request);
  ZxValue response = zx_call(r, transport, &wire, 1);
  if (response.type == ZX_VOID) {
    return error_result(r, zx_utf8(r, "unavailable"));
  }
  ZxValue reply = zx_json_parse(r, response, 1);
  ZxValue value = http_field(r, reply, "value");
  ZxValue state = value.type == ZX_OBJECT || value.type == ZX_ARRAY
                      ? zx_get(r, value, zx_utf8(r, "state"))
                      : zx_void();
  if (is_state(r, state, "pending") || is_state(r, state, "cancelled")) {
    return record(r, (const char *[]){"state"}, &state, 1);
  }
  if (is_state(r, state, "started")) {
    ZxValue id = http_field(r, value, "id");
    if (http_integer(id, 1, 2147483647)) {
      const char *names[] = {"state", "id"};
      const ZxValue values[] = {state, id};
      return record(r, names, values, COUNT(names));
    }
  }
  if (is_state(r, state, "error")) {
    ZxValue error = http_field(r, value, "error");
    if (error.type == ZX_STRING) {
      return error_result(r, error);
    }
  }
  ZxValue status = http_field(r, value, "status");
  ZxValue body = http_field(r, value, "body");
  if (!binary && is_state(r, state, "done") && http_integer(status, 200, 599) &&
      body.type == ZX_STRING) {
    ZxValue etag = http_field(r, value, "etag");
    const char *names[] = {"state", "status", "body", "etag"};
    const ZxValue values[] = {state, status, body,
                              etag.type == ZX_STRING ? etag : zx_utf8(r, "")};
    return record(r, names, values, COUNT(names));
  }
  if (binary && is_state(r, state, "bytes") && http_integer(status, 200, 599)) {
    ZxValue length = http_field(r, value, "length");
    if (http_integer(length, 0, HTTP_BYTES_LIMIT)) {
      const char *names[] = {"state", "status", "length"};
      const ZxValue values[] = {state, status, length};
      return record(r, names, values, COUNT(names));
    }
  }
  if (binary && is_state(r, state, "chunk")) {
    ZxValue chunk = read_chunk(r, state, body, http_field(r, value, "last"));
    if (chunk.type != ZX_VOID) {
      return chunk;
    }
  }
  return error_result(r, zx_utf8(r, "protocol"));
}

static ZxValue start_transfer(ZxRuntime *r, const ZxValue *args, size_t count,
                              int binary) {
  if (count < 2) {
    return error_result(r, zx_utf8(r, "request"));
  }
  const char *names[] = {"op",   "url",     "method",  "headers",
                         "body", "timeout", "maxBytes"};
  const ZxValue values[] = {zx_utf8(r, binary ? "startBytes" : "start"),
                            http_field(r, args[0], "url"),
                            binary ? zx_utf8(r, "GET")
                                   : http_field(r, args[0], "method"),
                            http_field(r, args[0], "headers"),
                            binary ? zx_utf8(r, "") : http_field(r, args[0], "body"),
                            http_field(r, args[0], "timeout"),
                            http_field(r, args[0], "maxBytes")};
  ZxValue request = record(r, names, values, COUNT(names));
  ZxHttpRequest fields = {.op = binary ? HTTP_START_BYTES : HTTP_START};
  int valid = http_start_fields(r, request, &fields);
  http_request_free(&fields);
  return valid ? invoke(r, args[1], request, binary)
               : error_result(r, zx_utf8(r, "request"));
}

static ZxValue transfer_ticket(ZxRuntime *r, const ZxValue *args, size_t count,
                               int binary) {
  if (count < 3 || !http_integer(args[0], 1, 2147483647)) {
    return error_result(r, zx_utf8(r, "request"));
  }
  const char *names[] = {"op", "id"};
  const char *op = !zx_truth(args[1]) ? "poll" : binary ? "readBytes" : "cancel";
  const ZxValue values[] = {zx_utf8(r, op), args[0]};
  return invoke(r, args[2], record(r, names, values, COUNT(names)), binary);
}

static ZxValue start_text(ZxRuntime *r, ZxValue self, const ZxValue *args,
                          size_t count) {
  (void)self;
  return start_transfer(r, args, count, 0);
}

static ZxValue start_binary(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  return start_transfer(r, args, count, 1);
}

static ZxValue text_ticket(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  return transfer_ticket(r, args, count, 0);
}

static ZxValue binary_ticket(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)self;
  return transfer_ticket(r, args, count, 1);
}

void zx_http_register(ZxRuntime *r, void *host) {
  (void)host;
  zx_register_native(r, "http.start", start_text);
  zx_register_native(r, "http.startBytes", start_binary);
  zx_register_native(r, "http.textTicket", text_ticket);
  zx_register_native(r, "http.binaryTicket", binary_ticket);
}
