#ifndef ZIRAN_HTTP_MULTIPART_H
#define ZIRAN_HTTP_MULTIPART_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Portable multipart/form-data writer. Names, filenames and headers are UTF-8;
 * payloads are opaque bytes. The caller owns the boundary and output storage.
 * No transport, filesystem, language runtime or upstream API types enter here. */
typedef struct {
  unsigned char *data;
  size_t length, capacity;
  int failed;
} ZxMultipart;

static inline void zx_multipart_write(ZxMultipart *out, const void *data, size_t n) {
  if (out->failed || n > SIZE_MAX - out->length) {
    out->failed = 1;
    return;
  }
  size_t needed = out->length + n;
  if (needed > out->capacity) {
    size_t capacity = needed > SIZE_MAX / 2 ? needed : needed * 2;
    unsigned char *next = realloc(out->data, capacity);
    if (!next) {
      out->failed = 1;
      return;
    }
    out->data = next;
    out->capacity = capacity;
  }
  if (n) {
    memcpy(out->data + out->length, data, n);
    out->length = needed;
  }
}

static inline void zx_multipart_text(ZxMultipart *out, const char *text) {
  zx_multipart_write(out, text, strlen(text));
}

/* WHATWG multipart header parameters escape CR, LF and quotation marks. */
static inline void zx_multipart_quote(ZxMultipart *out, const char *text) {
  for (size_t i = 0; text[i]; i++) {
    unsigned char c = (unsigned char)text[i];
    if (c == '\r' || c == '\n' || c == '"') {
      zx_multipart_text(out, c == '\r' ? "%0D" : c == '\n' ? "%0A" : "%22");
    } else {
      zx_multipart_write(out, &c, 1);
    }
  }
}

static inline void zx_multipart_begin(ZxMultipart *out, const char *boundary,
                                      const char *name, const char *filename,
                                      const char *content_type) {
  zx_multipart_text(out, "--");
  zx_multipart_text(out, boundary);
  zx_multipart_text(out, "\r\nContent-Disposition: form-data; name=\"");
  zx_multipart_quote(out, name);
  zx_multipart_text(out, "\"");
  if (filename) {
    zx_multipart_text(out, "; filename=\"");
    zx_multipart_quote(out, filename);
    zx_multipart_text(out, "\"");
  }
  zx_multipart_text(out, "\r\n");
  if (content_type && *content_type) {
    zx_multipart_text(out, "Content-Type: ");
    zx_multipart_text(out, content_type);
    zx_multipart_text(out, "\r\n");
  }
}

static inline void zx_multipart_header(ZxMultipart *out, const char *name,
                                       const char *value) {
  zx_multipart_text(out, name);
  zx_multipart_text(out, ": ");
  zx_multipart_text(out, value);
  zx_multipart_text(out, "\r\n");
}

static inline void zx_multipart_body(ZxMultipart *out, const void *data, size_t n) {
  zx_multipart_text(out, "\r\n");
  zx_multipart_write(out, data, n);
  zx_multipart_text(out, "\r\n");
}

static inline void zx_multipart_end(ZxMultipart *out, const char *boundary) {
  zx_multipart_text(out, "--");
  zx_multipart_text(out, boundary);
  zx_multipart_text(out, "--\r\n");
}

#endif
