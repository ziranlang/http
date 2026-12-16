#include "platform/web/service.h"
#include "protocol.h"
#include "zx/json.h"

#include <emscripten.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <uchar.h>

typedef struct {
  int id, binary, status, headers;
  int complete, ready;
  const char *error;
  size_t limit, capacity, length, cursor;
  char *body;
} Transfer;

static struct {
  int next, disposed;
  size_t reserved;
  Transfer transfers[HTTP_CAPACITY];
  uint16_t *request, *reply;
  size_t request_capacity, reply_capacity;
} broker;

extern int zx_http_adapter_url(const char *);
extern void zx_http_adapter_init(void);
extern void zx_http_adapter_start(int id, const char *url, const char *method,
                                  const char *body, size_t length, int timeout,
                                  int binary, char *const *names, char *const *values,
                                  size_t count);
extern void zx_http_adapter_abort(int id);

static Transfer *lookup(int id) {
  for (size_t i = 0; i < HTTP_CAPACITY; i++) {
    if (broker.transfers[i].id == id) {
      return &broker.transfers[i];
    }
  }
  return NULL;
}

static void release(Transfer *transfer) {
  if (transfer->binary) {
    broker.reserved -= transfer->limit;
  }
  if (transfer->headers) {
    zx_web_text_release(transfer->headers);
  }
  free(transfer->body);
  *transfer = (Transfer){0};
}

static void fail(Transfer *transfer, const char *error) {
  if (transfer && !transfer->complete) {
    transfer->error = error;
    transfer->complete = 1;
  }
}

EMSCRIPTEN_KEEPALIVE void zx_http_web_network(int id) {
  fail(lookup(id), "network");
}

EMSCRIPTEN_KEEPALIVE void zx_http_web_timeout(int id) {
  fail(lookup(id), "timeout");
}

EMSCRIPTEN_KEEPALIVE int zx_http_web_headers(int id, int status) {
  Transfer *transfer = lookup(id);
  if (!transfer || transfer->complete) {
    return 0;
  }
  if (status < 200 || status > 599) {
    fail(transfer, "network");
    return 0;
  }
  transfer->status = status;
  return 1;
}

// The adapter copies the current fetch chunk synchronously into this range.
EMSCRIPTEN_KEEPALIVE char *zx_http_web_chunk(int id, size_t length) {
  Transfer *transfer = lookup(id);
  if (!transfer || transfer->complete || !length) {
    return NULL;
  }
  if (length > transfer->limit - transfer->length) {
    fail(transfer, "size");
    return NULL;
  }
  size_t end = transfer->length + length;
  if (end > transfer->capacity) {
    size_t capacity = transfer->capacity ? transfer->capacity * 2 : HTTP_BYTES_PART;
    if (capacity < end) {
      capacity = end;
    }
    if (capacity > transfer->limit) {
      capacity = transfer->limit;
    }
    char *grown = realloc(transfer->body, capacity);
    if (!grown) {
      fail(transfer, "network");
      return NULL;
    }
    transfer->body = grown;
    transfer->capacity = capacity;
  }
  char *start = transfer->body + transfer->length;
  transfer->length = end;
  return start;
}

EMSCRIPTEN_KEEPALIVE void zx_http_web_complete(int id, int headers) {
  Transfer *transfer = lookup(id);
  if (!transfer || transfer->complete) {
    if (headers) {
      zx_web_text_release(headers);
    }
    return;
  }
  transfer->headers = headers;
  transfer->complete = 1;
}

static ZxValue state(ZxRuntime *r, const char *name, int id) {
  ZxValue keys[] = {zx_utf8(r, "state"), zx_utf8(r, "id")};
  ZxValue values[] = {zx_utf8(r, name), zx_number(id)};
  return zx_json_stringify(r, zx_object(r, keys, values, id ? 2 : 1));
}

static ZxValue start(ZxRuntime *r, ZxHttpRequest *q) {
  int binary = q->op == HTTP_START_BYTES;
  size_t reservation = binary ? q->max_bytes : 0;
  Transfer *transfer = lookup(0);
  if (!transfer || broker.next == INT_MAX ||
      reservation > HTTP_BYTES_RESERVED - broker.reserved) {
    return zx_http_error(r, "capacity");
  }
  int id = ++broker.next;
  *transfer = (Transfer){.id = id, .binary = binary, .limit = q->max_bytes};
  broker.reserved += reservation;
  zx_http_adapter_start(id, q->url, q->method, q->body, q->body_length, (int)q->timeout,
                        binary, q->names, q->values, q->header_count);
  return state(r, "started", id);
}

static ZxValue read_bytes(ZxRuntime *r, Transfer *transfer) {
  if (!transfer->ready) {
    return zx_http_error(r, "not_ready");
  }
  size_t remaining = transfer->length - transfer->cursor;
  size_t size = remaining < HTTP_BYTES_PART ? remaining : HTTP_BYTES_PART;
  const char *body = transfer->body ? transfer->body + transfer->cursor : "";
  int last = size == remaining;
  ZxValue reply = zx_http_bytes_part(r, body, size, last);
  transfer->cursor += size;
  if (last) {
    release(transfer);
  }
  return reply;
}

static ZxValue poll(ZxRuntime *r, Transfer *transfer) {
  if (!transfer->complete) {
    return state(r, "pending", 0);
  }
  if (!transfer->error && transfer->binary) {
    transfer->ready = 1;
    return zx_http_bytes_ready(r, transfer->status, transfer->length);
  }
  ZxValue reply;
  if (transfer->error) {
    reply = zx_http_error(r, transfer->error);
  } else {
    size_t length = zx_web_text_length(transfer->headers);
    uint16_t *units = length ? malloc(length * sizeof *units) : NULL;
    if (length && !units) {
      zx_error("out of memory");
    }
    if (length) {
      zx_web_text_units(transfer->headers, units);
    }
    ZxValue parsed = zx_json_parse(r, zx_string(r, units, length), 1);
    free(units);
    ZxValue headers = zx_get(r, parsed, zx_utf8(r, "value"));
    reply =
        zx_http_text_result(r, transfer->status, transfer->body ? transfer->body : "",
                            transfer->length, headers);
  }
  release(transfer);
  return reply;
}

static ZxValue dispatch(ZxRuntime *r, ZxHttpRequest *request) {
  if (request->op == HTTP_CA_BUNDLE) {
    return zx_http_error(r, "no_bundle");
  }
  /* Fetch completion needs the event loop. Reject before starting any I/O. */
  if (request->op == HTTP_EXECUTE || request->op == HTTP_EXECUTE_BINARY) {
    return zx_http_error(r, "synchronous_io_unavailable");
  }
  if (request->op == HTTP_START || request->op == HTTP_START_BYTES) {
    return start(r, request);
  }
  Transfer *transfer = lookup(request->id);
  if (!transfer) {
    return zx_http_error(r, "unknown");
  }
  if (request->op == HTTP_CANCEL) {
    zx_http_adapter_abort(transfer->id);
    release(transfer);
    return state(r, "cancelled", 0);
  }
  if (request->op == HTTP_READ_BYTES) {
    return read_bytes(r, transfer);
  }
  return poll(r, transfer);
}

static uint16_t *reserve(uint16_t *buffer, size_t *capacity, size_t units) {
  if (units > *capacity) {
    buffer = realloc(buffer, units * sizeof *buffer);
    if (!buffer) {
      zx_error("out of memory");
    }
    *capacity = units;
  }
  return buffer;
}

static ptrdiff_t call(void *state, ptrdiff_t length, const uint16_t **result) {
  (void)state;
  if (broker.disposed) {
    static const char16_t unavailable[] =
        u"{\"state\":\"error\",\"error\":\"unavailable\"}";
    *result = unavailable;
    return sizeof unavailable / sizeof *unavailable - 1;
  }
  ZxRuntime codec = {0};
  ZxValue reply;
  if (length < 0 || length > 8388608) {
    reply = zx_http_error(&codec, "request");
  } else {
    size_t size = (size_t)length;
    broker.request = reserve(broker.request, &broker.request_capacity, size);
    if (size) {
      zx_web_request_units(0, size, broker.request);
    }
    ZxValue input = zx_string(&codec, broker.request, size);
    ZxHttpRequest request = {0};
    reply = zx_http_request_with_url(&codec, input, &request, zx_http_adapter_url)
                ? dispatch(&codec, &request)
                : zx_http_error(&codec, "request");
    zx_http_request_free(&request);
  }
  size_t size = reply.heap->length;
  broker.reply = reserve(broker.reply, &broker.reply_capacity, size);
  memcpy(broker.reply, reply.heap->text, size * sizeof *broker.reply);
  zx_dispose(&codec);
  *result = broker.reply;
  return (ptrdiff_t)size;
}

static void dispose(void *state) {
  (void)state;
  broker.disposed = 1;
  for (size_t i = 0; i < HTTP_CAPACITY; i++) {
    Transfer *transfer = &broker.transfers[i];
    if (transfer->id) {
      zx_http_adapter_abort(transfer->id);
      release(transfer);
    }
  }
  free(broker.request);
  free(broker.reply);
  broker.request = broker.reply = NULL;
  broker.request_capacity = broker.reply_capacity = 0;
}

void zx_http_web_register(ZxRuntime *r, void *host) {
  (void)r;
  (void)host;
  zx_http_adapter_init();
  zx_web_register_service("http", call, dispose, &broker);
}
