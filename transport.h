#ifndef ZIRAN_HTTP_TRANSPORT_H
#define ZIRAN_HTTP_TRANSPORT_H
#include <curl/curl.h>
#include "validation.h"

/* Configure a fresh native transfer. Callers requesting a specific version
 * must also check CURLINFO_HTTP_VERSION after negotiation. */
static inline CURLcode zx_http_transport(CURL *easy, const char *url, long version,
                                         int local_only) {
  if (!http_valid_url(url, 0) || (local_only && !http_loopback_url(url))) {
    return CURLE_URL_MALFORMAT;
  }
  if (version != CURL_HTTP_VERSION_NONE && version != CURL_HTTP_VERSION_1_1 &&
      version != CURL_HTTP_VERSION_2TLS && version != CURL_HTTP_VERSION_3ONLY) {
    return CURLE_BAD_FUNCTION_ARGUMENT;
  }
  if (version == CURL_HTTP_VERSION_3ONLY && strncmp(url, "https://", 8)) {
    return CURLE_UNSUPPORTED_PROTOCOL;
  }
#define SET_HTTP(key, value)                                                           \
  do {                                                                                 \
    CURLcode rc = curl_easy_setopt(easy, key, value);                                  \
    if (rc != CURLE_OK)                                                                \
      return rc;                                                                       \
  } while (0)
  SET_HTTP(CURLOPT_URL, url);
  SET_HTTP(CURLOPT_PROTOCOLS_STR, "http,https");
  if (version != CURL_HTTP_VERSION_NONE) {
    SET_HTTP(CURLOPT_HTTP_VERSION, version);
  }
  SET_HTTP(CURLOPT_SSL_VERIFYPEER, 1L);
  SET_HTTP(CURLOPT_SSL_VERIFYHOST, 2L);
#ifdef _WIN32
  SET_HTTP(CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
  SET_HTTP(CURLOPT_CAINFO, NULL);
#endif
  if (local_only) {
    SET_HTTP(CURLOPT_PROXY, "");
    SET_HTTP(CURLOPT_NOPROXY, "*");
  }
  SET_HTTP(CURLOPT_FOLLOWLOCATION, 0L);
  SET_HTTP(CURLOPT_NOSIGNAL, 1L);
  SET_HTTP(CURLOPT_NETRC, (long)CURL_NETRC_IGNORED);
#undef SET_HTTP
  return CURLE_OK;
}
#endif
