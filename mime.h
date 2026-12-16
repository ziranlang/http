#ifndef ZIRAN_HTTP_MIME_H
#define ZIRAN_HTTP_MIME_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Lengths count bytes. No string needs a terminator. NULL is valid only for
 * length zero, and denotes an absent value in a successful result. */
typedef struct {
  const char *data;
  size_t len;
} http_mime_span;

typedef struct {
  http_mime_span type, encoding;
} http_mime_result;

enum { HTTP_MIME_TYPE, HTTP_MIME_ENCODING, HTTP_MIME_ALIAS };

/* Keys are borrowed for the call. Return 1 and stable caller-owned storage
 * for a hit, 0 for a miss or -1 on failure. Alias storage must last until the next
 * lookup. Type and encoding storage must outlive the returned result. */
typedef int (*http_mime_lookup)(void *ctx, int kind, http_mime_span key,
                                http_mime_span *value);
/* Parser tokens borrow the input. Suffixes are exactly as written (no dot
 * added). Return 1 to continue or 0 to stop with an error. */
typedef int (*http_mime_emit)(void *ctx, http_mime_span type, http_mime_span suffix);

/* One callback per mapping, in input order. A comment starts at a token
 * beginning with '#'. CR, LF and CRLF all terminate records. */
static inline int http_mime_parse(http_mime_span text, http_mime_emit emit, void *ctx) {
  if (!emit || (!text.data && text.len)) {
    return 0;
  }
  http_mime_span type = {NULL, 0};
  size_t at = 0;
  while (at < text.len) {
    char c = text.data[at];
    if (c == '\r' || c == '\n') {
      type.len = 0;
      at++;
    } else if (c == '#') {
      while (at < text.len && text.data[at] != '\r' && text.data[at] != '\n') {
        at++;
      }
    } else if (c == ' ' || c == '\t' || c == '\v' || c == '\f') {
      at++;
    } else {
      size_t start = at++;
      while (at < text.len) {
        c = text.data[at];
        if (c == ' ' || (c >= '\t' && c <= '\r')) {
          break;
        }
        at++;
      }
      http_mime_span word = {text.data + start, at - start};
      if (!type.len) {
        type = word;
      } else if (!emit(ctx, type, word)) {
        return 0;
      }
    }
  }
  return 1;
}

/* An initially empty or all-dot basename may gain a stem on a rewrite. */
static inline int http_mime_has_stem(http_mime_span path, size_t end) {
  while (end && path.data[end - 1] == '.') {
    end--;
  }
  return end && path.data[end - 1] != '/';
}

/* Return the byte offset of the final extension. */
static inline size_t http_mime_split(http_mime_span path) {
  for (size_t i = path.len; i; i--) {
    if (path.data[i - 1] == '/') {
      break;
    }
    if (path.data[i - 1] == '.') {
      if (http_mime_has_stem(path, i - 1)) {
        return i - 1;
      }
      break;
    }
  }
  return path.len;
}

static inline void http_mime_fold(char *dst, http_mime_span src) {
  for (size_t i = 0; i < src.len; ++i) {
    char c = src.data[i];
    dst[i] = c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
  }
}

static inline int http_mime_find(http_mime_lookup lookup, void *ctx, int kind,
                                 http_mime_span key, http_mime_span *out) {
  http_mime_span value = {NULL, 0};
  int found = lookup(ctx, kind, key, &value);
  if (found == 0) {
    return 0;
  }
  if (found != 1 || !value.data) {
    return -1;
  }
  *out = value;
  return 1;
}

/* An alias is active until a rewrite consumes part of its base. This catches
 * growing cycles (.a -> .b.a), but lets .drop -> "" remove repeated suffixes. */
typedef struct http_mime_visit {
  struct http_mime_visit *prior;
  size_t base, len;
  int has_stem;
  char *key;
} http_mime_visit;

static inline void http_mime_pop(http_mime_visit **head) {
  http_mime_visit *step = *head;
  *head = step->prior;
  free(step->key);
  free(step);
}

static inline int http_mime_expand(http_mime_span *path, size_t base,
                                   http_mime_span replacement, char **buffer,
                                   http_mime_visit **head, char *key) {
  size_t len = path->len - base;
  int has_stem = len || http_mime_has_stem(*path, base);
  while (*head && (*head)->base > base) {
    http_mime_pop(head);
  }
  for (http_mime_visit *it = *head; it; it = it->prior) {
    if (it->len == len && it->has_stem == has_stem && !memcmp(it->key, key, len)) {
      return 0;
    }
  }
  if (replacement.len > SIZE_MAX - base) {
    return 0;
  }
  size_t total = base + replacement.len;
  http_mime_visit *step = malloc(sizeof *step);
  if (!step) {
    return 0;
  }
  int first = *buffer == NULL;
  char *next = realloc(*buffer, total ? total : 1);
  if (!next) {
    free(step);
    return 0;
  }
  if (first && base) {
    memcpy(next, path->data, base);
  }
  memcpy(next + base, replacement.data, replacement.len);
  *buffer = next;
  path->data = next;
  path->len = total;
  step->prior = *head;
  step->base = base;
  step->has_stem = has_stem;
  step->key = key;
  step->len = len;
  *head = step;
  return 1;
}

/* Resolve a slash-separated path without URL or filesystem processing.
 * Return 1 even for a miss, 0 for invalid arguments, an alias cycle or failed
 * lookup/allocation. A failure never publishes partial results. */
static inline int http_mime_resolve(http_mime_span path, http_mime_lookup lookup,
                                    void *ctx, http_mime_result *out) {
  if (!out || !lookup || (!path.data && path.len)) {
    return 0;
  }
  if (!path.data) {
    path.data = "";
  }
  http_mime_result result = {{NULL, 0}, {NULL, 0}};
  http_mime_visit *visits = NULL;
  char *buffer = NULL;
  int ok = 0;
  for (;;) {
    size_t base = http_mime_split(path);
    http_mime_span suffix = {path.data + base, path.len - base};
    char *key = malloc(suffix.len ? suffix.len : 1);
    if (!key) {
      break;
    }
    http_mime_fold(key, suffix);
    http_mime_span normalized = {key, suffix.len};
    http_mime_span alias = {NULL, 0};
    int hit = http_mime_find(lookup, ctx, HTTP_MIME_ALIAS, normalized, &alias);
    if (hit == 1 && http_mime_expand(&path, base, alias, &buffer, &visits, key)) {
      continue;
    }
    if (hit != 0) {
      free(key);
      break;
    }
    int encoded =
        http_mime_find(lookup, ctx, HTTP_MIME_ENCODING, suffix, &result.encoding);
    if (encoded > 0) {
      path.len = base;
      base = http_mime_split(path);
      suffix.data = path.data + base;
      suffix.len = path.len - base;
      free(key);
      key = malloc(suffix.len ? suffix.len : 1);
      if (!key) {
        break;
      }
      http_mime_fold(key, suffix);
      normalized.data = key;
      normalized.len = suffix.len;
    }
    ok = encoded >= 0 &&
         http_mime_find(lookup, ctx, HTTP_MIME_TYPE, normalized, &result.type) >= 0;
    free(key);
    break;
  }
  while (visits) {
    http_mime_pop(&visits);
  }
  free(buffer);
  if (ok) {
    *out = result;
  }
  return ok;
}

/* Optional helpers for portable callers with ZX Maps. The caller chooses the
 * forward and inverse keys. A replacement keeps earlier inverse associations. */
#ifdef HTTP_MIME_ZX
#include <ziran_value.h>

static inline void http_mime_append_unique(zx_value list, zx_value extension) {
  if (zxv_as_number(zxv_method1(list, "indexOf", extension)) < 0) {
    zxv_method1(list, "push", extension);
  }
}

static inline void http_mime_register(zx_value types, zx_value inverse,
                                      zx_value extension, zx_value type,
                                      zx_value inverse_key) {
  zxv_method2(types, "set", extension, type);
  zx_value list = zxv_method1(inverse, "get", inverse_key);
  if (zxv_equal(list, zxv_undefined())) {
    list = zxv_array();
    zxv_method2(inverse, "set", inverse_key, list);
  }
  http_mime_append_unique(list, extension);
}

static inline zx_value http_mime_extensions(zx_value inverse, zx_value key) {
  zx_value list = zxv_method1(inverse, "get", key);
  return zxv_equal(list, zxv_undefined()) ? zxv_array()
                                          : zxv_method1(list, "slice", zxv_number(0));
}
#endif
#endif
