# HTTP

`dateSeconds(text, lastYear)` reads IMF-fixdate, RFC 850 and asctime dates
after header whitespace has been removed. It returns Unix seconds from 1970
through 9999, or −1 for invalid dates, times or weekdays. For two-digit
years supply the inclusive end of the hundred-year window, typically the
current year plus 50. The caller owns the clock.

The length-delimited C99 reader in `http-date.h` uses the BSD-licensed
`ziran/time` Gregorian core and the [HTTP date grammar](https://www.rfc-editor.org/rfc/rfc9110.html#section-5.6.7).
We reviewed [curl’s date parser](https://github.com/curl/curl/blob/master/lib/parsedate.c)
(curl license) and `httpdate` 1.x (MIT or Apache-2.0). The shared reader
needs fixed field widths, weekday checks and no host time zone or `time_t`.
No third-party parser source is included.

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

Native and Android `executeBinary` requests accept an explicit `User-Agent`.
The browser provider rejects that header because the browser controls its value.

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

For `executeBinary` with a cooperating server, the embedding page can set
`globalThis.ziranHttpMetadataOrigin` to one exact trusted URL origin. Only
requests to that origin send `Ziran-Accept-Metadata: 1`. The server may
return `Ziran-Http-Metadata` containing JSON such as
`{"status":302,"headers":[["Location","/next"],["X-Tag","a"],["X-Tag","b"]]}`.
This supplies the application status and complete ordered field list. Send a
redirect inside a 200 response so Fetch exposes the original body. Allow the
request header and expose the response header through CORS. Include only
fields intended for the page. Fetch still enforces CORS and the transport
never follows redirects. Without metadata the usual Fetch limits apply.

To send a file, `start` takes its path as `bodyFile` with an empty `body`. The
host reads the file, at most 32 MiB plus 16 bytes, so its bytes never pass
through the program. An unreadable or longer file fails with `file`. Browsers
have no such files and answer `request`.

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
thread on native and Android hosts. On web, the synchronous guest frame
suspends while Fetch performs the I/O, then resumes once with its reply. The
browser event loop remains available. The service descriptor names the requests
that wait this way, so only a page with one of them loads the larger engine that
can suspend the program. `start` and `poll` never do.

`http_execute_binary(input, encodeHex, decodeHex)` in `client.c` is the
synchronous binary counterpart. The `body` is a byte array with values 0-255
and at most 33,554,448 bytes: the body crosses the wire hex-encoded through the
bytes module's `encodeHex`. The wire cap includes twice that size plus 1 MiB for
URL, escaped headers and syntax. POST, PUT, PATCH, DELETE and OPTIONS carry the byte
body; GET and HEAD require it empty. The same URL, header and
transport-owned-header rules apply, and `maxBytes` bounds the response at up
to 32 MiB plus 16 bytes. A done result carries `status`, the raw `bytes` array
(decoded with the bytes module's `decodeHex`) and `headers`; there is no
entity-tag shortcut, and the HTTP reason phrase is not transported. Native
libcurl drains its multi handle and Android waits on its worker, so the call
blocks until the transfer finishes; keep it off the UI thread. Web suspends the
guest frame until Fetch completes and preserves the opaque request bytes.

The public `executeBinary(request)` export in `text.c` supplies the shared hex
codecs to this C99 implementation. It accepts the same byte-array request and
returns the same result. All public functions are registered C99 exports with
generated declarations; `text.ts` reexports them for existing source imports.

`multipart.h` provides a host-independent multipart byte writer. Initialize a
`ZxMultipart` to zero, call `zx_multipart_begin` for each part, add optional
headers with `zx_multipart_header`, then write the opaque payload with
`zx_multipart_body`. Finish with `zx_multipart_end`, check `failed`, and free
`data`. The caller supplies valid UTF-8 header fields and a boundary token;
parameter quoting escapes CR, LF and double quotes. Allocation growth checks
size overflow. Filename selection, file reads, upstream tuple forms and error
classes belong to the consumer.

This work reuses `bytes/ziran_bytes.h` for hex transport. Before implementing
multipart formatting, we compared the existing byte, URI and HTTP modules with
[curl MIME](https://github.com/curl/curl/blob/master/lib/mime.c), under the
[curl license](https://curl.se/docs/copyright.html), and pinned
[urllib3 2.3.0 fields](https://github.com/urllib3/urllib3/blob/2.3.0/src/urllib3/fields.py)
and [filepost](https://github.com/urllib3/urllib3/blob/2.3.0/src/urllib3/filepost.py),
under MIT. Curl MIME depends on curl internals and host callbacks. The small
portable writer is new BSD-3-Clause code; urllib3 supplies reference bytes, with
no third-party source copied. Libcurl remains native I/O only.

In the SDK checkout, `tests/coverage/requests/multipart.c` and `multipart.py`
compare the writer's exact binary and UTF-8 output against that pinned urllib3.
Six-frontend HTTP examples exercise validation; successful request and response
byte comparisons are separate loopback tests. In
`tests/coverage/requests/transport.mjs`, one ZX image runs on Linux and in
Chromium's interpreted JavaScript, compiled JavaScript and C/Wasm executors.
It checks binary POST/GET, response headers, 404, size and timeout errors,
network failure, cancellation and disposal during a suspended call. Fetch
invocation counts and successful server request counts detect replay. Android
Java compilation alone does not establish device behavior.

The web bridge uses Emscripten's documented
[Asyncify](https://emscripten.org/docs/porting/asyncify.html) API for the C
executor. Emscripten is MIT/NCSA licensed; no upstream implementation source
is copied. JavaScript executors use the existing versioned host suspension
entry point. C owns HTTP validation, limits and reply construction; Fetch and
AbortController own browser I/O and cancellation.

All request forms accept `localOnly?: boolean`. When true, only literal
`http://127.0.0.1` or `http://[::1]` URLs are accepted, with an optional canonical
port from 1 to 65535. DNS names, credentials and alternate address/port spellings
are rejected before I/O. Native (including Windows) and Android providers bypass
proxies; redirects remain disabled. Browsers return `local_unsupported` before
Fetch because they cannot guarantee proxy bypass. This transport constraint does
not authorize synchronization: callers must retain explicit per-node consent and
check the node identity and replication policy separately.

### Native transport and events

`transport.h` configures fresh libcurl handles with peer and hostname checks.
The ZX service keeps automatic negotiation. Native callers can select HTTP/1.1,
HTTP/2 over TLS or HTTP/3-only over QUIC. Inspect `CURLINFO_HTTP_VERSION`
after the transfer to verify negotiation. Library capabilities vary by host.
No cookie engine is enabled. Redirects and ETag revalidation remain explicit.

For UTF-8 event streams, zero-initialize a `ZxSse` from `sse.h` and pass each
chunk to `zx_sse_feed`. The callback receives length-delimited data, event
(empty means message), last ID and optional retry milliseconds. Copy values
before returning. Discard an unterminated event at EOF. A zero return means
the 8192-byte line or 65536-byte data buffer (including appended newlines)
was exceeded. Stop processing that stream. Connection management and retry
scheduling belong to the caller.

For larger frames, zero-initialize `ZxSseStream` from `sse-stream.h`. Start
`at` at zero for each chunk and call `zx_sse_next(&stream, bytes, size, &at)`
until it returns `ZX_SSE_MORE`. `ZX_SSE_READY` exposes one event until the next
call. The last ID persists, and `has_retry` reports a digits-only 64-bit delay
on that event. Check `zx_sse_finish` at EOF. Negative status means invalid
UTF-8 or allocation failure. Always call `zx_sse_dispose` when done, including
on cancellation. Memory grows with the longest line and event, so apply any
service-specific wire limit before feeding the decoder.

For a complete byte array, `parseEvents({bytes})` in `ziran/http/text` returns
`events` with `event`, `data`, `id` and `retryMs`. The default event type is
`message`. The retry delay is decimal text to preserve precision, or an empty
string when absent. Invalid input throws. A final incomplete frame is discarded.

The fixed and growable decoders share the existing C99 field parser. The
[HTML event stream grammar](https://html.spec.whatwg.org/multipage/server-sent-events.html#event-stream-interpretation)
and eventsource-stream 0.2.3 (MIT or Apache-2.0) informed the tests. Ziran text
validates split UTF-8 without buffering the rest of a malformed stream. The
pull interface leaves scheduling and transport errors to the consumer.

### Pinned device requests

`executePinned(request: PinnedRequest): BinaryExecuteResult` from `ziran/http/text`
uses the same byte arrays, headers, timeout and response limit as `executeBinary`.
Replace `localOnly` with required `spkiSha256`, the 64 lowercase hex digits of
SHA-256 over the leaf certificate’s DER SubjectPublicKeyInfo. Supply an already
authenticated pin. The URL must use HTTPS and a canonical RFC 1918 IPv4 literal
or `127.0.0.1`. A port is optional. Proxies, caches and redirects are bypassed.
Check `state === "done"` and the expected status before reading `bytes`.

The `http` service wire operation `executePinned` uses hex bodies like
`executeBinary`. Native libcurl and Android require both normal certificate
and IP validation and a matching pin before sending HTTP data. TLS failures
return `network`. Invalid requests and web use return `request`.

Local devices such as light bridges sign their own certificates. `deviceKey({url,
timeout})` completes a TLS handshake with one and returns its DER public key in
`spki` without sending HTTP data. It trusts nothing: decide whether to accept the
key, then store its SHA-256. `executeDevice(request: PinnedRequest)` works like
`executePinned` but identifies the peer by `spkiSha256` alone, ignoring certificate
issuer, name and expiry. Both take the same private addresses as `executePinned`.

Run `python3 -B tests/pinned.py /path/to/android.jar /path/to/json.jar` from
this module with the SDK’s existing Linux `build/libzx.a`, libcurl headers
and a JDK. The test uses ephemeral loopback TLS certificates and JVM trust stores.
