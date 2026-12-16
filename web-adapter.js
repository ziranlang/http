addToLibrary({
  $zxHttp__deps: [
    "zx_http_web_chunk",
    "zx_http_web_complete",
    "zx_http_web_headers",
    "zx_http_web_network"
  ],
  $zxHttp: {
    requests: undefined,
    decoder: undefined,

    async fetch(id, url, options, active, binary) {
      try {
        const response = await fetch(url, options);
        if (!_zx_http_web_headers(id, response.status)) {
          return;
        }
        const reader = response.body?.getReader();
        if (reader) {
          try {
            while (true) {
              const { done, value } = await reader.read();
              if (done) {
                break;
              }
              if (!value.length) {
                continue;
              }
              const address = _zx_http_web_chunk(id, value.length);
              if (!address) {
                await reader.cancel();
                return;
              }
              HEAPU8.set(value, address);
            }
          } finally {
            reader.releaseLock();
          }
        }
        const headers =
          binary === 1
            ? 0
            : Module.zxTextNew(
                JSON.stringify(
                  Array.from(response.headers, ([name, value]) => ({ name, value }))
                )
              );
        _zx_http_web_complete(id, headers);
      } catch {
        _zx_http_web_network(id);
      } finally {
        clearTimeout(active.timer);
        zxHttp.requests.delete(id);
      }
    }
  },

  zx_http_adapter_url__deps: ["$UTF8ToString"],
  zx_http_adapter_url: function (url) {
    try {
      const parsed = new URL(UTF8ToString(url));
      return !parsed.username && !parsed.password && !!parsed.host;
    } catch {
      return 0;
    }
  },

  zx_http_adapter_init__deps: ["$zxHttp"],
  zx_http_adapter_init: function () {
    zxHttp.requests = new Map();
    zxHttp.decoder = new TextDecoder("utf-8", { ignoreBOM: true });
  },

  zx_http_adapter_start__deps: ["$zxHttp", "$UTF8ToString", "zx_http_web_timeout"],
  zx_http_adapter_start: function (
    id,
    url,
    method,
    body,
    length,
    timeout,
    binary,
    names,
    values,
    count
  ) {
    const verb = UTF8ToString(method);
    const headers = [];
    for (let i = 0; i < count; i++) {
      headers.push([
        UTF8ToString(HEAPU32[(names >>> 2) + i]),
        UTF8ToString(HEAPU32[(values >>> 2) + i])
      ]);
    }
    const controller = new AbortController();
    const options = {
      method: verb,
      headers,
      body:
        verb === "GET" || verb === "HEAD"
          ? undefined
          : binary === 2
            ? HEAPU8.slice(body, body + length)
            : zxHttp.decoder.decode(HEAPU8.subarray(body, body + length)),
      signal: controller.signal,
      redirect: "manual",
      credentials: "omit",
      referrerPolicy: "no-referrer",
      cache: "no-store"
    };
    const timer = setTimeout(() => {
      _zx_http_web_timeout(id);
      controller.abort();
    }, timeout);
    const active = { controller, timer };
    zxHttp.requests.set(id, active);
    void zxHttp.fetch(id, UTF8ToString(url), options, active, binary);
  },

  zx_http_adapter_abort__deps: ["$zxHttp"],
  zx_http_adapter_abort: function (id) {
    const active = zxHttp.requests.get(id);
    if (active) {
      clearTimeout(active.timer);
      active.controller.abort();
      zxHttp.requests.delete(id);
    }
  }
});
