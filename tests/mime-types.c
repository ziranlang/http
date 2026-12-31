#include "../mime-types.h"
#include <assert.h>

int main(void) {
  for (size_t i = 0; i < sizeof(http_mime_types) / sizeof(*http_mime_types); i++) {
    const char *key = http_mime_types[i][0];
    size_t n = strlen(key);
    assert(!i || strcmp(http_mime_types[i - 1][0], key) < 0);
    char upper[24];
    assert(n <= sizeof(upper));
    for (size_t j = 0; j < n; j++) {
      upper[j] = key[j] >= 'a' && key[j] <= 'z' ? key[j] - 32 : key[j];
    }
    assert(http_mime_preferred(upper, n) == http_mime_types[i][1]);
    assert(!http_mime_preferred(key, n + 1));
  }
  assert(!http_mime_preferred(NULL, 0));
  assert(!http_mime_preferred(".png", 4));
  assert(!http_mime_preferred("\xEF\xAC", 2));
  assert(!http_mime_preferred("disposition-notificatioﬃ", 26));
  assert(!strcmp(http_mime_preferred("cſs", 4), "text/css"));
  assert(!strcmp(http_mime_preferred("tiﬀ", 5), "image/tiff"));
  return 0;
}
