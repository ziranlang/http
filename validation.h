#ifndef ZIRAN_HTTP_VALIDATION_H
#define ZIRAN_HTTP_VALIDATION_H

#include <stddef.h>
#include <string.h>

/* The portable client and each transport validate the same wire fields. */
enum {
  HTTP_URL_LIMIT = 8192,
  HTTP_OP_LIMIT = 16,
  HTTP_METHOD_LIMIT = 7,
  HTTP_HEADER_LIMIT = 32,
  HTTP_NAME_LIMIT = 128,
  HTTP_VALUE_LIMIT = 8192,
  HTTP_BODY_LIMIT = 8 * 1024 * 1024,
  HTTP_TIMEOUT_LIMIT = 120000,
  HTTP_TEXT_LIMIT = 5242880,
  HTTP_BYTES_LIMIT = 33554448,
  HTTP_BYTES_PART = 32768,
  /* Synchronous binary requests hex-encode the body into the shared 8 MiB
     wire JSON cap. 3.5 MiB decoded leaves room for URL, headers and syntax. */
  HTTP_EXECUTE_BODY_LIMIT = 3670016
};

/* The browser provider also checks the authority using the browser URL parser. */
static inline int http_valid_url(const char *url, int browser) {
  size_t offset = !strncmp(url, "https://", 8)  ? 8
                  : !strncmp(url, "http://", 7) ? 7
                                                : 0;
  if (!offset ||
      (!browser && (!url[offset] || url[offset] == '/' || url[offset] == '?'))) {
    return 0;
  }
  int authority = 1;
  for (size_t i = offset; url[i]; i++) {
    unsigned c = (unsigned char)url[i];
    if (c == '/' || c == '?') {
      authority = 0;
    }
    if (c < 33 || c > 126 || c == '#' || c == '\\' ||
        (!browser && authority && c == '@')) {
      return 0;
    }
  }
  return 1;
}

static inline int http_valid_method(const char *method, int binary,
                                    size_t body_length) {
  if (body_length > HTTP_BODY_LIMIT) {
    return 0;
  }
  if (!strcmp(method, "GET")) {
    return !body_length;
  }
  if (binary) {
    return 0;
  }
  if (!strcmp(method, "HEAD")) {
    return !body_length;
  }
  return !strcmp(method, "POST") || !strcmp(method, "PUT") ||
         !strcmp(method, "PATCH") || !strcmp(method, "DELETE") ||
         !strcmp(method, "OPTIONS");
}

static inline int http_valid_header(const char *name, const char *value) {
  if (!name || !*name || !value) {
    return 0;
  }
  char lower[HTTP_NAME_LIMIT + 1];
  size_t j = 0;
  for (; name[j]; j++) {
    if (j == HTTP_NAME_LIMIT) {
      return 0;
    }
    unsigned c = (unsigned char)name[j];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          strchr("!#$%&'*+-.^_`|~", c))) {
      return 0;
    }
    lower[j] = c >= 'A' && c <= 'Z' ? (char)(c + 32) : (char)c;
  }
  lower[j] = 0;
  if (!strcmp(lower, "host") || !strcmp(lower, "content-length") ||
      !strcmp(lower, "connection") || !strcmp(lower, "transfer-encoding") ||
      !strcmp(lower, "accept-encoding") || !strcmp(lower, "cookie") ||
      !strcmp(lower, "origin") || !strcmp(lower, "referer") ||
      !strcmp(lower, "user-agent") || !strncmp(lower, "sec-", 4) ||
      !strncmp(lower, "proxy-", 6)) {
    return 0;
  }
  for (j = 0; value[j]; j++) {
    unsigned c = (unsigned char)value[j];
    if (c != 9 && (c < 32 || c > 126)) {
      return 0;
    }
  }
  return 1;
}

#endif
