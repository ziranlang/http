#include "request.h"

void zx_http_request_free(ZxHttpRequest *q) {
  http_request_free(q);
}

int zx_http_request_with_url(ZxRuntime *r, ZxValue input, ZxHttpRequest *q,
                             int (*browser_url)(const char *)) {
  if (input.type != ZX_STRING || input.heap->length > HTTP_WIRE_LIMIT) {
    return 0;
  }
  ZiranJsonHostResult parsed = ziran_json_host_read(r, input);
  if (parsed.error) {
    return 0;
  }
  ZxValue v = parsed.value;
  char *op = http_text(r, http_field(r, v, "op"), HTTP_OP_LIMIT);
  if (!op) {
    return 0;
  }
  q->op = !strcmp(op, "start")           ? HTTP_START
          : !strcmp(op, "startBytes")    ? HTTP_START_BYTES
          : !strcmp(op, "caBundle")      ? HTTP_CA_BUNDLE
          : !strcmp(op, "execute")       ? HTTP_EXECUTE
          : !strcmp(op, "executeBinary") ? HTTP_EXECUTE_BINARY
          : !strcmp(op, "poll")          ? HTTP_POLL
          : !strcmp(op, "cancel")        ? HTTP_CANCEL
          : !strcmp(op, "readBytes")     ? HTTP_READ_BYTES
                                         : 0;
  if (!strcmp(op, "deviceKey")) {
    q->op = HTTP_DEVICE_KEY;
  }
  /* A device request trusts only its key. A pinned request also requires a
   * certificate the system trusts. */
  q->device = !strcmp(op, "executeDevice");
  if (q->device || !strcmp(op, "executePinned")) {
    q->op = HTTP_EXECUTE_BINARY;
    q->spki = http_text(r, http_field(r, v, "spkiSha256"), 64);
    if (browser_url || !q->spki || strlen(q->spki) != 64 ||
        strspn(q->spki, "0123456789abcdef") != 64) {
      q->op = 0;
    }
  } else if (http_field(r, v, "spkiSha256").type != ZX_VOID) {
    q->op = 0;
  }
  free(op);
  if (q->op == HTTP_CA_BUNDLE) {
    return 1;
  }
  if (!q->op) {
    return 0;
  }
  if (q->op == HTTP_DEVICE_KEY) {
    ZxValue timeout = http_field(r, v, "timeout");
    q->url = http_text(r, http_field(r, v, "url"), HTTP_URL_LIMIT);
    if (browser_url || !q->url || !http_device_url(q->url) ||
        !http_integer(timeout, 1, HTTP_TIMEOUT_LIMIT)) {
      return 0;
    }
    q->timeout = (long)timeout.number;
    return 1;
  }
  if (q->op != HTTP_START && q->op != HTTP_START_BYTES && q->op != HTTP_EXECUTE &&
      q->op != HTTP_EXECUTE_BINARY) {
    ZxValue id = http_field(r, v, "id");
    if (!http_integer(id, 1, 2147483647)) {
      return 0;
    }
    q->id = (int)id.number;
    return 1;
  }
  return http_start_fields_with_url(r, v, q, browser_url);
}

int zx_http_request(ZxRuntime *r, ZxValue input, ZxHttpRequest *q) {
  return zx_http_request_with_url(r, input, q, NULL);
}

ZxValue zx_http_wire(ZxRuntime *r, ZxValue value) {
  ZiranJsonHostResult result = ziran_json_host_write(r, value);
  if (result.error) {
    zx_error("HTTP reply contains invalid JSON data: %s", result.error);
  }
  return result.value;
}

ZxValue zx_http_error(ZxRuntime *r, const char *error) {
  ZxValue keys[] = {zx_utf8(r, "state"), zx_utf8(r, "error")};
  ZxValue values[] = {zx_utf8(r, "error"), zx_utf8(r, error)};
  return zx_http_wire(r, zx_object(r, keys, values, 2));
}

int zx_http_utf8(const unsigned char *s, size_t n) {
  for (size_t i = 0; i < n;) {
    unsigned c = s[i++], k, value, min;
    if (c < 128) {
      continue;
    }
    if (c >= 194 && c <= 223) {
      k = 1;
      value = c & 31;
      min = 128;
    } else if (c >= 224 && c <= 239) {
      k = 2;
      value = c & 15;
      min = 2048;
    } else if (c >= 240 && c <= 244) {
      k = 3;
      value = c & 7;
      min = 65536;
    } else {
      return 0;
    }
    if (k > n - i) {
      return 0;
    }
    while (k--) {
      c = s[i++];
      if ((c & 192) != 128) {
        return 0;
      }
      value = (value << 6) | (c & 63);
    }
    if (value < min || value > 1114111 || (value >= 55296 && value <= 57343)) {
      return 0;
    }
  }
  return 1;
}

/* Preserve the existing entity-tag shortcut without filtering response fields
   through the request-only header allowlist. */
static ZxValue entity_tag(ZxRuntime *r, ZxValue headers) {
  for (size_t i = headers.heap->length; i; i--) {
    ZxValue field = headers.heap->items[i - 1];
    ZxValue name = http_field(r, field, "name");
    if (name.type != ZX_STRING || name.heap->length != 4) {
      continue;
    }
    const uint16_t *s = name.heap->text;
    if ((s[0] | 32) != 'e' || (s[1] | 32) != 't' || (s[2] | 32) != 'a' ||
        (s[3] | 32) != 'g') {
      continue;
    }
    ZxValue tag = http_field(r, field, "value");
    if (tag.type != ZX_STRING || !tag.heap->length || tag.heap->length > 256) {
      continue;
    }
    for (size_t j = 0; j < tag.heap->length; j++) {
      if (tag.heap->text[j] < 33 || tag.heap->text[j] > 126) {
        return zx_void();
      }
    }
    return tag;
  }
  return zx_void();
}

ZxValue zx_http_text_result(ZxRuntime *r, long status, const char *body, size_t n,
                            ZxValue headers) {
  if (status < 200 || status > 599) {
    return zx_http_error(r, "network");
  }
  if (!zx_http_utf8((const unsigned char *)body, n)) {
    return zx_http_error(r, "utf8");
  }
  if (headers.type != ZX_ARRAY) {
    return zx_http_error(r, "protocol");
  }
  ZxValue keys[5], values[5];
  size_t count = 0;
  keys[count] = zx_utf8(r, "state");
  values[count++] = zx_utf8(r, "done");
  keys[count] = zx_utf8(r, "status");
  values[count++] = zx_number(status);
  keys[count] = zx_utf8(r, "body");
  values[count++] = zx_utf8_bytes(r, body, n);
  keys[count] = zx_utf8(r, "headers");
  values[count++] = headers;
  ZxValue etag = entity_tag(r, headers);
  if (etag.type == ZX_STRING) {
    keys[count] = zx_utf8(r, "etag");
    values[count++] = etag;
  }
  return zx_http_wire(r, zx_object(r, keys, values, count));
}

/* Response bytes cross the wire as lowercase hex pairs from the shared
   bytes primitives. */
static ZxValue hex_text(ZxRuntime *r, const char *bytes, size_t length) {
  char *encoded = malloc(length * 2 + 1);
  if (!encoded) {
    zx_error("out of memory");
  }
  zx_hex_encode((const uint8_t *)bytes, encoded, length);
  ZxValue text = zx_utf8_bytes(r, encoded, length * 2);
  free(encoded);
  return text;
}

ZxValue zx_http_bytes_ready(ZxRuntime *r, long status, size_t length) {
  ZxValue keys[] = {zx_utf8(r, "state"), zx_utf8(r, "status"), zx_utf8(r, "length")};
  ZxValue values[] = {zx_utf8(r, "bytes"), zx_number(status), zx_number(length)};
  return zx_http_wire(r, zx_object(r, keys, values, 3));
}

ZxValue zx_http_bytes_part(ZxRuntime *r, const char *bytes, size_t length, int last) {
  if (length > HTTP_BYTES_PART) {
    return zx_http_error(r, "protocol");
  }
  ZxValue body = hex_text(r, bytes, length);
  ZxValue keys[] = {zx_utf8(r, "state"), zx_utf8(r, "body"), zx_utf8(r, "last")};
  ZxValue values[] = {zx_utf8(r, "chunk"), body, zx_boolean(last)};
  return zx_http_wire(r, zx_object(r, keys, values, 3));
}

/* Synchronous binary replies hex-encode the whole response body once. */
ZxValue zx_http_binary_result(ZxRuntime *r, long status, const char *body, size_t n,
                              ZxValue headers) {
  if (status < 200 || status > 599) {
    return zx_http_error(r, "network");
  }
  if (n > HTTP_BYTES_LIMIT) {
    return zx_http_error(r, "size");
  }
  if (headers.type != ZX_ARRAY) {
    return zx_http_error(r, "protocol");
  }
  ZxValue text = hex_text(r, body, n);
  ZxValue keys[] = {zx_utf8(r, "state"), zx_utf8(r, "status"), zx_utf8(r, "body"),
                    zx_utf8(r, "headers")};
  ZxValue values[] = {zx_utf8(r, "done"), zx_number(status), text, headers};
  return zx_http_wire(r, zx_object(r, keys, values, 4));
}

ZxValue zx_http_key_result(ZxRuntime *r, const unsigned char *spki, size_t length) {
  if (!spki || !length) {
    return zx_http_error(r, "network");
  }
  ZxValue keys[] = {zx_utf8(r, "state"), zx_utf8(r, "spki")};
  ZxValue values[] = {zx_utf8(r, "key"), hex_text(r, (const char *)spki, length)};
  return zx_http_wire(r, zx_object(r, keys, values, 2));
}

ZxValue zx_http_value(ZxRuntime *r, ZxValue reply) {
  ZiranJsonHostResult parsed = ziran_json_host_read(r, reply);
  return parsed.error ? zx_void() : parsed.value;
}

static ZxValue byte_array(ZxRuntime *r, const unsigned char *bytes, size_t length) {
  ZxValue *items = malloc((length ? length : 1) * sizeof *items);
  if (!items) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < length; i++) {
    items[i] = zx_number(bytes[i]);
  }
  ZxValue array = zx_array(r, items, length);
  free(items);
  return array;
}

static ZxValue part_value(ZxRuntime *r, ZxValue bytes, int last) {
  ZxValue keys[] = {zx_utf8(r, "state"), zx_utf8(r, "bytes"), zx_utf8(r, "last")};
  ZxValue values[] = {zx_utf8(r, "chunk"), bytes, zx_boolean(last)};
  return zx_object(r, keys, values, 3);
}

ZxValue zx_http_bytes_part_value(ZxRuntime *r, const char *bytes, size_t length,
                                 int last) {
  if (length > HTTP_BYTES_PART) {
    return zx_http_value(r, zx_http_error(r, "protocol"));
  }
  return part_value(r, byte_array(r, (const unsigned char *)bytes, length), last);
}

/* The transport owns the buffer until the final reply has copied its bytes. */
ZxValue zx_http_read_part(ZxRuntime *r, int ready, const char *body, size_t length,
                          size_t *cursor, int values, int *last) {
  *last = 0;
  if (!ready || *cursor > length || (length && !body)) {
    ZxValue error = zx_http_error(r, ready ? "protocol" : "not_ready");
    return values ? zx_http_value(r, error) : error;
  }
  size_t remaining = length - *cursor;
  size_t size = remaining < HTTP_BYTES_PART ? remaining : HTTP_BYTES_PART;
  const char *part = size ? body + *cursor : "";
  *last = size == remaining;
  ZxValue reply = values ? zx_http_bytes_part_value(r, part, size, *last)
                         : zx_http_bytes_part(r, part, size, *last);
  *cursor += size;
  return reply;
}

static int named_state(ZxValue state, const char *name) {
  size_t length = strlen(name);
  if (state.type != ZX_STRING || state.heap->length != length) {
    return 0;
  }
  for (size_t i = 0; i < length; i++) {
    if (state.heap->text[i] != (unsigned char)name[i]) {
      return 0;
    }
  }
  return 1;
}

ZxValue zx_http_hex_part_value(ZxRuntime *r, ZxValue reply) {
  if (reply.type != ZX_STRING) {
    return zx_void();
  }
  ZxValue value = zx_http_value(r, reply);
  ZxValue state = http_field(r, value, "state");
  ZxValue body = http_field(r, value, "body");
  ZxValue last = http_field(r, value, "last");
  if (!named_state(state, "chunk") || body.type != ZX_STRING ||
      last.type != ZX_BOOLEAN) {
    return value;
  }
  size_t units = body.heap->length;
  if (units % 2 || units / 2 > HTTP_BYTES_PART) {
    return zx_http_value(r, zx_http_error(r, "protocol"));
  }
  unsigned char *bytes = malloc(units / 2 + 1);
  if (!bytes) {
    zx_error("out of memory");
  }
  ZxValue result = zx_hex_decode(body.heap->text, bytes, units / 2)
                       ? part_value(r, byte_array(r, bytes, units / 2), zx_truth(last))
                       : zx_http_value(r, zx_http_error(r, "protocol"));
  free(bytes);
  return result;
}
