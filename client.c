/* Request construction and reply handling run in ZX. Only the wire request
   crosses the host boundary, through the registered HTTP service. */
#include "validation.h"

#include <math.h>
#include <ziran_value.h>

static zx_value field(zx_value object, const char *name) {
  if (zxv_equal(object, zxv_null()) || zxv_is_array(object) ||
      !zxv_equal(zxv_typeof(object), zxv_string("object"))) {
    return zxv_undefined();
  }
  return zxv_get(object, zxv_string(name));
}

static void set(zx_value object, const char *name, zx_value value) {
  zxv_set(object, zxv_string(name), value);
}

static int integer(zx_value value, int min, int max) {
  if (!zxv_is_number(value)) {
    return 0;
  }
  double n = zxv_as_number(value);
  return n >= min && n <= max && floor(n) == n;
}

static zx_value result(zx_value state) {
  zx_value object = zxv_object();
  set(object, "state", state);
  return object;
}

static zx_value failure(zx_value error) {
  zx_value object = result(zxv_string("error"));
  set(object, "error", error);
  return object;
}

static zx_value chunk(zx_value bytes, zx_value last) {
  if (!zxv_is_array(bytes) ||
      !(zxv_equal(last, zxv_boolean(0)) || zxv_equal(last, zxv_boolean(1)))) {
    return failure(zxv_string("protocol"));
  }
  double length = zxv_length(bytes);
  if (length > HTTP_BYTES_PART || (!zxv_truth(last) && length != HTTP_BYTES_PART)) {
    return failure(zxv_string("protocol"));
  }
  zx_value object = result(zxv_string("chunk"));
  set(object, "bytes", bytes);
  set(object, "last", last);
  return object;
}

/* Reply modes: 0 decodes text transfers, 1 the byte stream, 2 one binary
   execute reply carrying the raw body as hex. */
static zx_value invoke(zx_value request, zx_value decode_hex, int mode) {
  zx_value wire = zxv_json_stringify(request);
  zx_value response = zxv_call1(zxv_service("http"), wire);
  if (zxv_equal(response, zxv_undefined())) {
    return failure(zxv_string("unavailable"));
  }
  if (!zxv_is_string(response)) {
    return failure(zxv_string("protocol"));
  }
  zx_value reply = field(zxv_json_parse_safe(response), "value");
  zx_value state = field(reply, "state");
  if (zxv_equal(state, zxv_string("pending")) ||
      zxv_equal(state, zxv_string("cancelled"))) {
    return result(state);
  }
  if (zxv_equal(state, zxv_string("started"))) {
    zx_value id = field(reply, "id");
    if (integer(id, 1, 2147483647)) {
      zx_value object = result(state);
      set(object, "id", id);
      return object;
    }
  }
  if (zxv_equal(state, zxv_string("error"))) {
    zx_value error = field(reply, "error");
    if (zxv_is_string(error)) {
      return failure(error);
    }
  }
  int binary = mode != 0;
  zx_value status = field(reply, "status");
  zx_value body = field(reply, "body");
  if (mode == 2 && zxv_equal(state, zxv_string("done")) && integer(status, 200, 599) &&
      zxv_is_string(body)) {
    zx_value headers = field(reply, "headers");
    if (!zxv_is_array(headers)) {
      return failure(zxv_string("protocol"));
    }
    for (size_t i = 0; i < zxv_length(headers); i++) {
      zx_value header = zxv_get(headers, zxv_number(i));
      if (!zxv_is_string(field(header, "name")) ||
          !zxv_is_string(field(header, "value"))) {
        return failure(zxv_string("protocol"));
      }
    }
    double encoded = zxv_length(body);
    if (fmod(encoded, 2) != 0 || encoded > HTTP_BYTES_LIMIT * 2) {
      return failure(zxv_string("protocol"));
    }
    zx_value bytes = zxv_call1(decode_hex, body);
    if (!zxv_is_array(bytes) || zxv_length(bytes) != encoded / 2) {
      return failure(zxv_string("protocol"));
    }
    zx_value object = result(state);
    set(object, "status", status);
    set(object, "bytes", bytes);
    set(object, "headers", headers);
    return object;
  }
  if (!binary && zxv_equal(state, zxv_string("done")) && integer(status, 200, 599) &&
      zxv_is_string(body)) {
    zx_value headers = field(reply, "headers");
    if (!zxv_is_array(headers)) {
      return failure(zxv_string("protocol"));
    }
    for (size_t i = 0; i < zxv_length(headers); i++) {
      zx_value header = zxv_get(headers, zxv_number(i));
      if (!zxv_is_string(field(header, "name")) ||
          !zxv_is_string(field(header, "value"))) {
        return failure(zxv_string("protocol"));
      }
    }
    zx_value etag = field(reply, "etag");
    zx_value object = result(state);
    set(object, "status", status);
    set(object, "body", body);
    set(object, "headers", headers);
    set(object, "etag", zxv_is_string(etag) ? etag : zxv_string(""));
    return object;
  }
  if (binary && zxv_equal(state, zxv_string("bytes")) && integer(status, 200, 599)) {
    zx_value length = field(reply, "length");
    if (integer(length, 0, HTTP_BYTES_LIMIT)) {
      zx_value object = result(state);
      set(object, "status", status);
      set(object, "length", length);
      return object;
    }
  }
  return failure(zxv_string("protocol"));
}

static zx_value read_part(zx_value request) {
  zx_value reply = zxv_call1(zxv_value_service("http"), zxv_json_stringify(request));
  if (zxv_equal(reply, zxv_undefined())) {
    return failure(zxv_string("unavailable"));
  }
  zx_value state = field(reply, "state");
  if (zxv_equal(state, zxv_string("chunk"))) {
    return chunk(field(reply, "bytes"), field(reply, "last"));
  }
  zx_value error = field(reply, "error");
  if (zxv_equal(state, zxv_string("error")) && zxv_is_string(error)) {
    return failure(error);
  }
  return failure(zxv_string("protocol"));
}

/* URL, method and header fields must be ASCII without embedded NULs. */
static int ascii(zx_value text, char *out, size_t limit) {
  if (!zxv_is_string(text) || zxv_length(text) > limit) {
    return 0;
  }
  size_t length = (size_t)zxv_length(text);
  for (size_t i = 0; i < length; i++) {
    unsigned unit = (unsigned)zxv_char_code(text, i);
    if (!unit || unit > 127) {
      return 0;
    }
    out[i] = (char)unit;
  }
  out[length] = 0;
  return 1;
}

static int valid_headers(zx_value headers, int allow_agent) {
  if (!zxv_is_array(headers) || zxv_length(headers) > HTTP_HEADER_LIMIT) {
    return 0;
  }
  char name[HTTP_NAME_LIMIT + 1], value[HTTP_VALUE_LIMIT + 1];
  for (size_t i = 0; i < zxv_length(headers); i++) {
    zx_value header = zxv_get(headers, zxv_number(i));
    if (!ascii(field(header, "name"), name, HTTP_NAME_LIMIT) ||
        !ascii(field(header, "value"), value, HTTP_VALUE_LIMIT) ||
        !http_valid_request_header(name, value, allow_agent)) {
      return 0;
    }
  }
  return 1;
}

static int local_valid(zx_value input, const char *address) {
  zx_value local = field(input, "localOnly");
  return zxv_equal(local, zxv_undefined()) ||
         (zxv_equal(zxv_typeof(local), zxv_string("boolean")) &&
          (!zxv_truth(local) || http_loopback_url(address)));
}

/* Whether STRING is text. A byte string that is not could only be sent with
 * other bytes; the binary requests take those as an array of numbers. */
static int is_text(zx_value string) {
  double length = zxv_is_bytes(string) ? zxv_length(string) : 0;
  for (double i = 0; i < length; i++) {
    if (zxv_char_code(string, i) > 127) {
      return 0;
    }
  }
  return 1;
}

static zx_value start_transfer(zx_value input, zx_value byte_length, int binary,
                               const char *op) {
  zx_value url = field(input, "url");
  zx_value method = binary ? zxv_string("GET") : field(input, "method");
  zx_value headers = field(input, "headers");
  zx_value body = binary ? zxv_string("") : field(input, "body");
  zx_value timeout = field(input, "timeout");
  zx_value max = field(input, "maxBytes");
  zx_value file = binary ? zxv_undefined() : field(input, "bodyFile");
  int has_file = !zxv_equal(file, zxv_undefined());
  char address[HTTP_URL_LIMIT + 1], verb[HTTP_METHOD_LIMIT + 1];
  if (!integer(timeout, 1, HTTP_TIMEOUT_LIMIT) ||
      (has_file && (!zxv_is_string(file) || !zxv_length(file) || zxv_length(body))) ||
      !integer(max, 1, binary ? HTTP_BYTES_LIMIT : HTTP_TEXT_LIMIT) ||
      !zxv_is_string(body) || !is_text(body) || zxv_length(body) > HTTP_BODY_LIMIT ||
      !ascii(url, address, HTTP_URL_LIMIT) || !http_valid_url(address, 0) ||
      !local_valid(input, address) || !ascii(method, verb, HTTP_METHOD_LIMIT) ||
      !http_valid_method(verb, binary, has_file ? 1 : (size_t)zxv_length(body)) ||
      !valid_headers(headers, 0)) {
    return failure(zxv_string("request"));
  }
  /* A UTF-16 unit encodes to at most three bytes. Only larger strings
     require an exact byte count before handing the request to the host. */
  if (zxv_length(body) > HTTP_BODY_LIMIT / 3 &&
      zxv_as_number(zxv_call1(byte_length, body)) > HTTP_BODY_LIMIT) {
    return failure(zxv_string("request"));
  }
  zx_value request = zxv_object();
  set(request, "op", zxv_string(op));
  set(request, "localOnly", zxv_boolean(zxv_truth(field(input, "localOnly"))));
  set(request, "url", url);
  set(request, "method", method);
  set(request, "headers", headers);
  set(request, "body", body);
  set(request, "timeout", timeout);
  set(request, "maxBytes", max);
  if (has_file) {
    set(request, "bodyFile", file);
  }
  return invoke(request, zxv_undefined(), binary);
}

static zx_value ticket(zx_value id, const char *op, int mode) {
  if (!integer(id, 1, 2147483647)) {
    return failure(zxv_string("request"));
  }
  zx_value request = zxv_object();
  set(request, "op", zxv_string(op));
  set(request, "id", id);
  return mode == 3 ? read_part(request) : invoke(request, zxv_undefined(), mode);
}

zx_value http_start(zx_value input, zx_value byte_length) {
  return start_transfer(input, byte_length, 0, "start");
}

zx_value http_execute(zx_value input, zx_value byte_length) {
  return start_transfer(input, byte_length, 0, "execute");
}

/* PINNED names the service operation that takes a server key, or is null. */
static zx_value execute_bytes(zx_value input, zx_value encode_hex, zx_value decode_hex,
                              const char *pinned) {
  zx_value pin = field(input, "spkiSha256");
  if (pinned ? (!zxv_is_string(pin) || zxv_length(pin) != 64)
             : !zxv_equal(pin, zxv_undefined())) {
    return failure(zxv_string("request"));
  }
  zx_value url = field(input, "url");
  zx_value method = field(input, "method");
  zx_value headers = field(input, "headers");
  zx_value body = field(input, "body");
  zx_value timeout = field(input, "timeout");
  zx_value max = field(input, "maxBytes");
  char address[HTTP_URL_LIMIT + 1], verb[HTTP_METHOD_LIMIT + 1];
  if (!integer(timeout, 1, HTTP_TIMEOUT_LIMIT) || !integer(max, 1, HTTP_BYTES_LIMIT) ||
      !zxv_is_array(body) || zxv_length(body) > HTTP_EXECUTE_BODY_LIMIT ||
      !ascii(url, address, HTTP_URL_LIMIT) || !http_valid_url(address, 0) ||
      !local_valid(input, address) || !ascii(method, verb, HTTP_METHOD_LIMIT) ||
      !http_valid_execute_method(verb, (size_t)zxv_length(body)) ||
      !valid_headers(headers, 1)) {
    return failure(zxv_string("request"));
  }
  zx_value encoded = zxv_call1(encode_hex, body);
  if (!zxv_is_string(encoded) || zxv_length(encoded) != zxv_length(body) * 2) {
    return failure(zxv_string("request"));
  }
  zx_value request = zxv_object();
  if (pinned) {
    set(request, "op", zxv_string(pinned));
    set(request, "spkiSha256", pin);
  } else {
    set(request, "op", zxv_string("executeBinary"));
  }
  set(request, "localOnly", zxv_boolean(zxv_truth(field(input, "localOnly"))));
  set(request, "url", url);
  set(request, "method", method);
  set(request, "headers", headers);
  set(request, "body", encoded);
  set(request, "timeout", timeout);
  set(request, "maxBytes", max);
  return invoke(request, decode_hex, 2);
}

zx_value http_execute_binary(zx_value input, zx_value encode_hex, zx_value decode_hex) {
  return execute_bytes(input, encode_hex, decode_hex, NULL);
}

zx_value http_execute_pinned(zx_value input, zx_value encode_hex, zx_value decode_hex) {
  return execute_bytes(input, encode_hex, decode_hex, "executePinned");
}

zx_value http_execute_device(zx_value input, zx_value encode_hex, zx_value decode_hex) {
  return execute_bytes(input, encode_hex, decode_hex, "executeDevice");
}

zx_value http_device_key(zx_value input, zx_value decode_hex) {
  zx_value url = field(input, "url"), timeout = field(input, "timeout");
  char address[HTTP_URL_LIMIT + 1];
  if (!integer(timeout, 1, HTTP_TIMEOUT_LIMIT) ||
      !ascii(url, address, HTTP_URL_LIMIT) || !http_device_url(address)) {
    return failure(zxv_string("request"));
  }
  zx_value request = zxv_object();
  set(request, "op", zxv_string("deviceKey"));
  set(request, "url", url);
  set(request, "timeout", timeout);
  zx_value response = zxv_call1(zxv_service("http"), zxv_json_stringify(request));
  zx_value reply = zxv_is_string(response)
                       ? field(zxv_json_parse_safe(response), "value")
                       : zxv_undefined();
  zx_value error = field(reply, "error");
  if (zxv_is_string(error)) {
    return failure(error);
  }
  zx_value encoded = field(reply, "spki");
  zx_value bytes =
      zxv_is_string(encoded) ? zxv_call1(decode_hex, encoded) : zxv_undefined();
  if (!zxv_is_array(bytes)) {
    return failure(zxv_string("protocol"));
  }
  zx_value object = result(zxv_string("key"));
  set(object, "spki", bytes);
  return object;
}

zx_value http_poll(zx_value id) {
  return ticket(id, "poll", 0);
}

zx_value http_cancel(zx_value id) {
  return ticket(id, "cancel", 0);
}

zx_value http_start_bytes(zx_value input) {
  return start_transfer(input, zxv_undefined(), 1, "startBytes");
}

zx_value http_poll_bytes(zx_value id) {
  return ticket(id, "poll", 1);
}

zx_value http_read_bytes(zx_value id) {
  return ticket(id, "readBytes", 3);
}

/* Only file-backed trust stores have a filesystem path. */
zx_value http_ca_bundle(void) {
  zx_value reply = zxv_call1(zxv_service("http"), zxv_string("{\"op\":\"caBundle\"}"));
  if (zxv_is_string(reply)) {
    zx_value path = field(zxv_json_parse_safe(reply), "value");
    if (zxv_is_string(path)) {
      return path;
    }
  }
  return zxv_undefined();
}
