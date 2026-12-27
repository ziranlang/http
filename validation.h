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
  HTTP_FILE_LIMIT = 4096,
  HTTP_BODY_LIMIT = 8 * 1024 * 1024,
  HTTP_TIMEOUT_LIMIT = 120000,
  HTTP_TEXT_LIMIT = 5242880,
  HTTP_BYTES_LIMIT = 33554448,
  HTTP_BYTES_PART = 32768,
  HTTP_EXECUTE_BODY_LIMIT = HTTP_BYTES_LIMIT,
  HTTP_WIRE_LIMIT = 2 * HTTP_EXECUTE_BODY_LIMIT + 1048576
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

static inline int http_authority_end(const char *tail) {
  if (*tail == ':') {
    tail++;
    if (*tail < '1' || *tail > '9') {
      return 0;
    }
    unsigned port = 0;
    do {
      port = port * 10 + (unsigned)(*tail++ - '0');
      if (port > 65535) {
        return 0;
      }
    } while (*tail >= '0' && *tail <= '9');
  }
  return (!*tail || *tail == '/' || *tail == '?');
}

/* Literal loopback only, without DNS or alternate authority spellings. */
static inline int http_loopback_url(const char *url) {
  if (strncmp(url, "http://", 7)) {
    return 0;
  }
  const char *tail = url + 7;
  if (!strncmp(tail, "127.0.0.1", 9)) {
    tail += 9;
  } else if (!strncmp(tail, "[::1]", 5)) {
    tail += 5;
  } else {
    return 0;
  }
  return http_valid_url(url, 0) && http_authority_end(tail);
}

/* Private IPv4 literals and the loopback fixture. Reject DNS, userinfo,
 * abbreviated addresses, octal and ambiguous port spellings. */
static inline int http_device_url(const char *url) {
  if (strncmp(url, "https://", 8) || !http_valid_url(url, 0)) {
    return 0;
  }
  const char *tail = url + 8;
  unsigned ip[4] = {0};
  for (int i = 0; i < 4; i++) {
    if ((i && *tail++ != '.') || *tail < '0' || *tail > '9' ||
        (*tail == '0' && tail[1] >= '0' && tail[1] <= '9')) {
      return 0;
    }
    do {
      ip[i] = ip[i] * 10 + (unsigned)(*tail++ - '0');
      if (ip[i] > 255) {
        return 0;
      }
    } while (*tail >= '0' && *tail <= '9');
  }
  return http_authority_end(tail) && (ip[0] == 10 || (ip[0] == 192 && ip[1] == 168) ||
                                      (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31) ||
                                      (ip[0] == 127 && !ip[1] && !ip[2] && ip[3] == 1));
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

static inline int http_valid_execute_method(const char *method, size_t length) {
  return length <= HTTP_EXECUTE_BODY_LIMIT && http_valid_method(method, 0, 0) &&
         (length == 0 || (strcmp(method, "GET") && strcmp(method, "HEAD")));
}

static inline int http_valid_request_header(const char *name, const char *value,
                                            int allow_agent) {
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
      (!allow_agent && !strcmp(lower, "user-agent")) || !strncmp(lower, "sec-", 4) ||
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

static inline int http_valid_header(const char *name, const char *value) {
  return http_valid_request_header(name, value, 0);
}

#endif
