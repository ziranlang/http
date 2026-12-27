/* Set a test CA on each fresh handle without changing the provider's trust policy. */
#include <curl/curl.h>
#include <assert.h>
#include <stdlib.h>

static CURL *fixture_handle(void) {
  CURL *easy = curl_easy_init();
  assert(easy);
  if (getenv("FIXTURE_CA")) {
    assert(curl_easy_setopt(easy, CURLOPT_CAINFO, getenv("FIXTURE_CA")) == CURLE_OK);
  }
  return easy;
}

#define curl_easy_init fixture_handle
#include "../curl.c"

int main(int argc, char **argv) {
  ZxRuntime r = {0};
  Http *h = calloc(1, sizeof *h);
  assert(h && (h->multi = curl_multi_init()));
  for (int i = 1; i < argc; i++) {
    size_t n;
    char *reply = zx_to_utf8_bytes(&r, call(&r, h, zx_utf8(&r, argv[i])), &n);
    puts(reply);
    free(reply);
  }
  dispose(h);
  zx_dispose(&r);
}
