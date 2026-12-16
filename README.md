# HTTP

Import `start`, `poll` and `cancel` from `modules/http/text`. This module
transfers UTF-8 request and response bodies without blocking the application on
network IO. It has no UI or account dependency.

```ts
import {start, poll, cancel} from "../../modules/http/text";

const request = start({
  url:"https://api.waozi.xyz/health",
  method:"GET", headers:[], body:"",
  timeout:10000, maxBytes:65536,
});
// Keep the ID when state is "started". Poll it on subsequent application ticks;
// handle "pending", "done" (status/body/headers/etag), or "error" (error code).
// cancel(id) releases a request when its owner no longer needs it.
```

Timeouts are milliseconds, from 1 to 120,000. Response limits are bytes after
HTTP content decoding, from 1 to 5,242,880. Request bodies are at most 8,388,608
UTF-8 bytes. Invalid UTF-8 responses fail with `utf8`; embedded NULs and Unicode
remain intact. Done results carry `etag`, the response's entity tag when the
host received a well-formed one (an empty string otherwise). Callers can send
it back in an `If-None-Match` request header; a matching tag answers `done`
with status 304 and an empty body. For cross-origin requests, expose `ETag`
in `Access-Control-Expose-Headers` so browsers can read it. There are at most
eight outstanding requests, including completed requests whose results have
not yet been polled. Polling a terminal result or cancelling consumes its ID.
IDs are not reused within a host instance.

Text `done` results include `headers`, an array of `{name, value}` pairs from
the final response. Compare names case-insensitively. Native and Android hosts
keep repeated fields separate. Browsers expose only the fields available
through Fetch, which may combine repeated values and enforces CORS.

The supported methods are GET, POST, PUT, PATCH, DELETE, HEAD and OPTIONS.
GET and HEAD require empty bodies. The host checks request headers before
dispatch and rejects transport-owned headers, URL credentials and fragments. Supply
`Content-Type: application/json` explicitly for JSON. Status codes, including
401 and 500, are ordinary `done` results. The module performs no authentication,
retries, redirects, account selection or persistence. HTTPS uses the platform's
certificate verification.

Native builds link libcurl only when the image binds this service. Install its
development package with pkg-config metadata, the header API and asynchronous
DNS support. The multi interface advances transfers on `poll`, so the application
must keep polling while requests are active. Android uses a Java provider
with bounded workers. Its class and INTERNET permission enter the APK only
when the service is present. Browsers use fetch and AbortController with
credentials and caching disabled. Inaccessible redirects produce `network`
errors. Hosts release outstanding work when disposed.

Other errors are `request`, `capacity`, `unknown`, `size`, `timeout`, `network`,
`unavailable` and `protocol`. A host without this service returns `unavailable`,
as does a disposed browser provider;
the CLI rejects a target build if it cannot find the requested provider.

`startBytes` issues a GET for a binary response. It takes `url`, `headers`,
`timeout` and `maxBytes`. `pollBytes(id)` returns `pending` until the body has
arrived or the request fails. A successful response returns `state: "bytes"`
with the HTTP status and byte length. `readBytes(id)` consumes up to 32 KiB at
a time and returns `state: "chunk"`, the raw bytes, and a `last` flag. An empty
response returns one empty final chunk. The final read or `cancel(id)` releases
the body and request ID. Reading before polling the ready response returns
`not_ready`.

The per-response binary limit is 32 MiB plus 16 bytes. The shared eight-request
limit still applies, and binary requests reserve at most twice the per-response
limit in total until they are consumed or cancelled. Callers should check the
HTTP status and authenticate content before using it. The same URL, TLS, header
and redirect rules apply to both response modes.

The `text.zx` package entry contains the C99 client, including request
validation, ticket handling and reply decoding. Its `.zx.d.ts` file describes
the public API. The image binds the `http` service for network operations.
`validation.h` shares the URL, method and header rules with the service
providers, which also check requests received directly from other callers.

For synchronous library APIs, `http_execute(request, byteLength)` in `client.c`
uses the same validation, timeout, transfer limits and reply as `start` and
`poll`. It waits on the native transport or Android worker. Keep it off the UI
thread. Web returns `synchronous_io_unavailable` before sending a request,
because browser fetch needs the event loop to complete.
