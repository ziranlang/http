#include "protocol.h"
#include "../host/services.h"
#include "transport.h"
#include "../bytes/ziran_bytes.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct {
  int id, done, oversized, binary, sync_binary, ready, key;
  CURL *easy;
  CURLcode result;
  struct curl_slist *headers;
  char *upload, *body;
  size_t length, capacity, limit, cursor;
} Transfer;

typedef struct {
  CURLM *multi;
  int next_id;
  Transfer transfers[HTTP_CAPACITY];
} Http;

static size_t receive(char *bytes, size_t size, size_t count, void *state) {
  Transfer *t = state;
  if (size && count > SIZE_MAX / size) {
    return 0;
  }
  size_t n = size * count;
  if (n > t->limit - t->length) {
    t->oversized = 1;
    return 0;
  }
  size_t needed = t->length + n;
  if (needed > t->capacity) {
    size_t capacity = t->capacity ? t->capacity : 4096;
    while (capacity < needed) {
      capacity *= 2;
    }
    if (capacity > t->limit) {
      capacity = t->limit;
    }
    char *body = realloc(t->body, capacity);
    if (!body) {
      return 0;
    }
    t->body = body;
    t->capacity = capacity;
  }
  if (n) {
    memcpy(t->body + t->length, bytes, n);
  }
  t->length += n;
  return n;
}

/* Field values are HTTP octets. Map them one-to-one to Latin-1, including
   non-ASCII values, independently of the UTF-8 response body. */
static ZxValue header_value(ZxRuntime *r, const char *value) {
  size_t length = strlen(value);
  uint16_t *units = length ? malloc(length * sizeof *units) : NULL;
  if (length && !units) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < length; i++) {
    units[i] = (unsigned char)value[i];
  }
  ZxValue text = zx_string(r, units, length);
  free(units);
  return text;
}

static ZxValue response_headers(ZxRuntime *r, CURL *easy) {
  ZxValue headers = zx_array(r, NULL, 0);
  ZxValue keys[] = {zx_utf8(r, "name"), zx_utf8(r, "value")};
  /* Only the final server response, excluding CONNECT, 1xx and trailers. */
  struct curl_header *field = NULL;
  while ((field = curl_easy_nextheader(easy, CURLH_HEADER, -1, field))) {
    ZxValue pair[] = {zx_utf8(r, field->name), header_value(r, field->value)};
    zx_set(r, headers, zx_number(headers.heap->length), zx_object(r, keys, pair, 2));
  }
  return headers;
}

static void clear(Http *h, Transfer *t) {
  if (t->easy) {
    curl_multi_remove_handle(h->multi, t->easy);
    curl_easy_cleanup(t->easy);
  }
  curl_slist_free_all(t->headers);
  free(t->upload);
  free(t->body);
  memset(t, 0, sizeof *t);
}

static void dispose(void *state) {
  Http *h = state;
  for (int i = 0; i < HTTP_CAPACITY; i++) {
    clear(h, &h->transfers[i]);
  }
  curl_multi_cleanup(h->multi);
  free(h);
  curl_global_cleanup();
}

/* Reads the request's file as its body. */
static int read_body(ZxHttpRequest *q) {
  FILE *file = fopen(q->body_file, "rb");
  char *bytes = file ? malloc(HTTP_BYTES_LIMIT + 1) : NULL;
  size_t length = bytes ? fread(bytes, 1, HTTP_BYTES_LIMIT + 1, file) : 0;
  int whole = bytes && !ferror(file) && length <= HTTP_BYTES_LIMIT;
  if (file) {
    fclose(file);
  }
  if (!whole) {
    free(bytes);
    return 0;
  }
  char *fitted = realloc(bytes, length ? length : 1);
  free(q->body);
  q->body = fitted ? fitted : bytes;
  q->body_length = length;
  return 1;
}

/* Step over one DER element with the expected tag and return its content. */
static const unsigned char *der(const unsigned char **at, const unsigned char *end,
                                int tag, size_t *length) {
  const unsigned char *p = *at;
  if (end - p < 2 || *p++ != tag) {
    return NULL;
  }
  size_t n = *p++;
  if (n & 128) {
    size_t count = n & 127;
    if (!count || count > 3 || (size_t)(end - p) < count) {
      return NULL;
    }
    for (n = 0; count; count--) {
      n = n << 8 | *p++;
    }
  }
  if (n > (size_t)(end - p)) {
    return NULL;
  }
  *at = p + n;
  *length = n;
  return p;
}

/* SubjectPublicKeyInfo inside an X.509 certificate (RFC 5280, section 4.1). */
static const unsigned char *certificate_key(const unsigned char *at, size_t size,
                                            size_t *length) {
  const unsigned char *end = at + size;
  size_t n;
  if (!(at = der(&at, end, 0x30, &n)) || !(at = der(&at, at + n, 0x30, &n))) {
    return NULL;
  }
  end = at + n;
  if (at < end && *at == 0xa0 && !der(&at, end, 0xa0, &n)) {
    return NULL;
  }
  /* Serial number, signature algorithm, issuer, validity and subject. */
  if (!der(&at, end, 0x02, &n)) {
    return NULL;
  }
  for (int i = 0; i < 4; i++) {
    if (!der(&at, end, 0x30, &n)) {
      return NULL;
    }
  }
  const unsigned char *key = at;
  if (!der(&at, end, 0x30, &n)) {
    return NULL;
  }
  *length = (size_t)(at - key);
  return key;
}

/* Decode the PEM text libcurl gives for the leaf certificate, then find its key. */
static ZxValue peer_key(ZxRuntime *r, CURL *easy) {
  struct curl_certinfo *chain = NULL;
  const char *pem = NULL;
  if (curl_easy_getinfo(easy, CURLINFO_CERTINFO, &chain) == CURLE_OK && chain &&
      chain->num_of_certs > 0) {
    for (struct curl_slist *field = chain->certinfo[0]; field; field = field->next) {
      if (!strncmp(field->data, "Cert:", 5)) {
        pem = strstr(field->data, "-----BEGIN CERTIFICATE-----");
      }
    }
  }
  if (!pem) {
    return zx_http_error(r, "network");
  }
  pem += strlen("-----BEGIN CERTIFICATE-----");
  unsigned char *bytes = malloc(strlen(pem));
  if (!bytes) {
    zx_error("out of memory");
  }
  size_t size = 0;
  unsigned held = 0, bits = 0;
  static const char digits[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  for (; *pem && *pem != '-' && *pem != '='; pem++) {
    const char *digit = strchr(digits, *pem);
    if (!digit) {
      continue;
    }
    held = held << 6 | (unsigned)(digit - digits);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      bytes[size++] = held >> bits & 255;
    }
  }
  size_t length = 0;
  const unsigned char *key = certificate_key(bytes, size, &length);
  ZxValue reply = zx_http_key_result(r, key, length);
  free(bytes);
  return reply;
}

static ZxValue start(ZxRuntime *r, Http *h, ZxHttpRequest *q) {
  if (q->body_file && !read_body(q)) {
    return zx_http_error(r, "file");
  }
  const char *method = q->op == HTTP_DEVICE_KEY ? "GET" : q->method;
  Transfer *t = NULL;
  size_t reserved = 0;
  for (int i = 0; i < HTTP_CAPACITY; i++) {
    Transfer *existing = &h->transfers[i];
    if (existing->binary) {
      reserved += existing->limit;
    }
    if (!existing->id && !t) {
      t = existing;
    }
  }
  int binary = q->op == HTTP_START_BYTES;
  if (!t || h->next_id == 2147483647 ||
      (binary && q->max_bytes > HTTP_BYTES_RESERVED - reserved)) {
    return zx_http_error(r, "capacity");
  }
  t->easy = curl_easy_init();
  if (!t->easy) {
    return zx_http_error(r, "network");
  }
  t->limit = q->max_bytes;
  t->key = q->op == HTTP_DEVICE_KEY;
  t->binary = binary;
  t->sync_binary = q->op == HTTP_EXECUTE_BINARY;
#define SET(option, value)                                                             \
  do {                                                                                 \
    if (curl_easy_setopt(t->easy, option, value) != CURLE_OK)                          \
      goto failed;                                                                     \
  } while (0)
  if (zx_http_transport(t->easy, q->url, CURL_HTTP_VERSION_NONE, q->local_only) !=
      CURLE_OK) {
    goto failed;
  }
  if (q->spki) {
    /* libcurl accepts a padded standard base64 digest after sha256//. */
    unsigned char digest[33] = {0};
    char pin[53] = "sha256//";
    for (int i = 0; i < 32; i++) {
      digest[i] = zx_hex_digit(q->spki[2 * i]) * 16 + zx_hex_digit(q->spki[2 * i + 1]);
    }
    for (int i = 0; i < 33; i += 3) {
      zx_base64url_encode_group(digest[i], digest[i + 1], digest[i + 2], 3,
                                pin + 8 + i / 3 * 4);
    }
    pin[51] = '=';
    for (int i = 8; i < 51; i++) {
      pin[i] = pin[i] == '-' ? '+' : pin[i] == '_' ? '/' : pin[i];
    }
    SET(CURLOPT_PINNEDPUBLICKEY, pin);
  }
  if (q->spki || t->key) {
    SET(CURLOPT_PROXY, "");
    SET(CURLOPT_FRESH_CONNECT, 1L);
    SET(CURLOPT_FORBID_REUSE, 1L);
    SET(CURLOPT_SSL_SESSIONID_CACHE, 0L);
  }
  if (q->device || t->key) {
    /* Local devices sign their own certificates. The pinned key identifies a
     * request's peer; reading a key sends no HTTP data. */
    SET(CURLOPT_SSL_VERIFYPEER, 0L);
    SET(CURLOPT_SSL_VERIFYHOST, 0L);
  }
  if (t->key) {
    SET(CURLOPT_CONNECT_ONLY, 1L);
    SET(CURLOPT_CERTINFO, 1L);
  }
  SET(CURLOPT_TIMEOUT_MS, q->timeout);
  SET(CURLOPT_WRITEFUNCTION, receive);
  SET(CURLOPT_WRITEDATA, t);
  SET(CURLOPT_PRIVATE, t);
  SET(CURLOPT_ACCEPT_ENCODING, "");
  SET(CURLOPT_USERAGENT, "waozi-http/1.0");
  if (!strcmp(method, "HEAD")) {
    SET(CURLOPT_NOBODY, 1L);
  } else if (strcmp(method, "GET")) {
    t->upload = q->body;
    q->body = NULL;
    SET(CURLOPT_POSTFIELDS, t->upload);
    SET(CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)q->body_length);
  }
  SET(CURLOPT_CUSTOMREQUEST, method);
  for (size_t i = 0; i < q->header_count; i++) {
    size_t n = strlen(q->names[i]) + strlen(q->values[i]) + 3;
    char *line = malloc(n);
    if (!line) {
      goto failed;
    }
    snprintf(line, n, *q->values[i] ? "%s: %s" : "%s;%s", q->names[i], q->values[i]);
    struct curl_slist *headers = curl_slist_append(t->headers, line);
    free(line);
    if (!headers) {
      goto failed;
    }
    t->headers = headers;
  }
  SET(CURLOPT_HTTPHEADER, t->headers);
  if (curl_multi_add_handle(h->multi, t->easy) != CURLM_OK) {
    goto failed;
  }
  int running;
  if (curl_multi_perform(h->multi, &running) != CURLM_OK) {
    goto failed;
  }
  q->id = t->id = ++h->next_id;
  char reply[64];
  snprintf(reply, sizeof reply, "{\"state\":\"started\",\"id\":%d}", t->id);
  return zx_utf8(r, reply);
failed:
  clear(h, t);
  return zx_http_error(r, "network");
#undef SET
}

static Transfer *find(Http *h, int id) {
  for (int i = 0; i < HTTP_CAPACITY; i++) {
    if (h->transfers[i].id == id) {
      return &h->transfers[i];
    }
  }
  return NULL;
}

static ZxValue read_part(ZxRuntime *r, Http *h, Transfer *t, int values) {
  if (!t->ready) {
    ZxValue error = zx_http_error(r, "not_ready");
    return values ? zx_http_value(r, error) : error;
  }
  size_t available = t->length - t->cursor;
  size_t size = available < HTTP_BYTES_PART ? available : HTTP_BYTES_PART;
  int last = size == available;
  const char *part = size ? t->body + t->cursor : "";
  ZxValue reply = values ? zx_http_bytes_part_value(r, part, size, last)
                         : zx_http_bytes_part(r, part, size, last);
  t->cursor += size;
  if (last) {
    clear(h, t);
  }
  return reply;
}

static ZxValue call_values(ZxRuntime *r, void *state, ZxValue request) {
  Http *h = state;
  ZxHttpRequest q = {0};
  int valid = zx_http_request(r, request, &q) && q.op == HTTP_READ_BYTES;
  int id = q.id;
  zx_http_request_free(&q);
  if (!valid) {
    return zx_http_value(r, zx_http_error(r, "request"));
  }
  Transfer *t = find(h, id);
  return t ? read_part(r, h, t, 1) : zx_http_value(r, zx_http_error(r, "unknown"));
}

static ZxValue call(ZxRuntime *r, void *state, ZxValue request) {
  Http *h = state;
  ZxHttpRequest q = {0};
  if (!zx_http_request(r, request, &q)) {
    zx_http_request_free(&q);
    return zx_http_error(r, "request");
  }
  if (q.op == HTTP_CA_BUNDLE) {
#ifndef _WIN32
    CURL *easy = curl_easy_init();
    if (easy) {
      char *path = NULL;
      CURLcode info = curl_easy_getinfo(easy, CURLINFO_CAINFO, &path);
      ZxValue reply = info == CURLE_OK && path && *path
                          ? zx_http_wire(r, zx_utf8(r, path))
                          : zx_http_error(r, "no_bundle");
      curl_easy_cleanup(easy);
      return reply;
    }
#endif
    return zx_http_error(r, "no_bundle");
  }
  if (q.op == HTTP_START || q.op == HTTP_START_BYTES || q.op == HTTP_EXECUTE ||
      q.op == HTTP_EXECUTE_BINARY || q.op == HTTP_DEVICE_KEY) {
    ZxValue reply = start(r, h, &q);
    int wait_id =
        q.op == HTTP_EXECUTE || q.op == HTTP_EXECUTE_BINARY || q.op == HTTP_DEVICE_KEY
            ? q.id
            : 0;
    zx_http_request_free(&q);
    if (!wait_id) {
      return reply;
    }
    q.op = HTTP_EXECUTE;
    q.id = wait_id;
  }
  Transfer *t = find(h, q.id);
  if (!t) {
    return zx_http_error(r, "unknown");
  }
  if (q.op == HTTP_CANCEL) {
    clear(h, t);
    return zx_utf8(r, "{\"state\":\"cancelled\"}");
  }
  if (q.op == HTTP_READ_BYTES) {
    return read_part(r, h, t, 0);
  }
  /* Drain completions for all handles, even while a synchronous caller
     waits for one. Ordinary poll remains nonblocking. */
  for (;;) {
    int running;
    if (curl_multi_perform(h->multi, &running) != CURLM_OK) {
      clear(h, t);
      return zx_http_error(r, "network");
    }
    CURLMsg *message;
    int remaining;
    while ((message = curl_multi_info_read(h->multi, &remaining))) {
      if (message->msg != CURLMSG_DONE) {
        continue;
      }
      Transfer *completed = NULL;
      curl_easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &completed);
      if (completed) {
        completed->done = 1;
        completed->result = message->data.result;
      }
    }
    if (t->done) {
      break;
    }
    if (q.op != HTTP_EXECUTE) {
      return zx_utf8(r, "{\"state\":\"pending\"}");
    }
    if (curl_multi_poll(h->multi, NULL, 0, 1000, NULL) != CURLM_OK) {
      clear(h, t);
      return zx_http_error(r, "network");
    }
  }
  long status = 0;
  curl_easy_getinfo(t->easy, CURLINFO_RESPONSE_CODE, &status);
  if (t->key) {
    ZxValue reply = t->result == CURLE_OPERATION_TIMEDOUT ? zx_http_error(r, "timeout")
                    : t->result != CURLE_OK               ? zx_http_error(r, "network")
                                                          : peer_key(r, t->easy);
    clear(h, t);
    return reply;
  }
  if (t->sync_binary) {
    ZxValue reply =
        t->oversized                            ? zx_http_error(r, "size")
        : t->result == CURLE_OPERATION_TIMEDOUT ? zx_http_error(r, "timeout")
        : t->result != CURLE_OK                 ? zx_http_error(r, "network")
        : status < 200 || status > 599
            ? zx_http_error(r, "network")
            : zx_http_binary_result(r, status, t->body ? t->body : "", t->length,
                                    response_headers(r, t->easy));
    clear(h, t);
    return reply;
  }
  if (t->binary && !t->oversized && t->result == CURLE_OK && status >= 200 &&
      status <= 599) {
    t->ready = 1;
    return zx_http_bytes_ready(r, status, t->length);
  }
  ZxValue reply = t->oversized                            ? zx_http_error(r, "size")
                  : t->result == CURLE_OPERATION_TIMEDOUT ? zx_http_error(r, "timeout")
                  : t->result != CURLE_OK || t->binary
                      ? zx_http_error(r, "network")
                      : zx_http_text_result(r, status, t->body ? t->body : "",
                                            t->length, response_headers(r, t->easy));
  clear(h, t);
  return reply;
}

void zx_http_prepare(ZxRuntime *r, void *platform) {
  (void)platform;
  if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
    zx_error("cannot initialize HTTP");
  }
  if (!(curl_version_info(CURLVERSION_NOW)->features & CURL_VERSION_ASYNCHDNS)) {
    zx_error("HTTP requires libcurl with asynchronous DNS");
  }
  Http *h = calloc(1, sizeof *h);
  if (!h || !(h->multi = curl_multi_init())) {
    zx_error("cannot initialize HTTP");
  }
  zx_register_service(r, "http", call, h, dispose);
  zx_register_value_service(r, "http", call_values, h, NULL);
}
