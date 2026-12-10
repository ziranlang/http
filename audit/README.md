# Http source security audit

An internal authored source review of this module, kept separate from tests,
benchmarks and self-reporting. It records what was reviewed, the findings with
line and run evidence, and the limits of the review. This is not an external
independent audit and makes no such claim.

## Scope and method

Reviewed files (SHA-256 in report.json): Http.java, android.c, curl.c,
protocol.c, protocol.h, service.json, text.ts, web.ts, zx-package.json at the
module git HEAD 1a708cfd1af0f7ddebfae97b4e7d0c38b3cf58c9, with the fixes below
applied on top and hashed after editing. The review covered the native libcurl,
Android (JNI/HttpURLConnection) and browser (fetch) transport boundaries, the
shared request validator, transport bounds (URL, headers, body, timeout,
maxBytes), header hygiene and transport-owned header rejection, URL credential
and fragment rejection, redirect behavior, dependency pinning and error
semantics.

Method: full line review of each file, then focused verification. The browser
provider was exercised directly with a temporary probe covering the validation
matrix, transport-owned header and credential rejection, capacity, and the new
dispose guard (22/22 checks, desktop_run cafeefee6f14e63f4622c835f5f90a77e01c, probe deleted after the
review). protocol.c, curl.c and posix.c compile clean with -Wall -Wextra
(desktop_run e097220287d68878e33d36c84dfec9fbec0b). android.c requires the NDK/JNI toolchain and was line-
reviewed only. No exploit or reproduction work was performed and none is
needed here.

## Findings

See report.json for the machine-readable list with evidence. Summary:

- HTTP-1 (low, fixed): the browser provider honored operations after dispose
  because it lacked the disposed guard its sibling providers have; fixed with
  the standard guard and covered by the probe.
- HTTP-2 (low, accepted): provider-inherent header defaults diverge when the
  caller omits Content-Type (libcurl form default, fetch text/plain default,
  Android none); the README already requires explicit Content-Type.
- HTTP-3 (low, accepted): redirect handling diverges; the browser reports
  network while native and Android return the 3xx response as an ordinary done
  result. All three disable automatic redirects.
- HTTP-4 (low, accepted): Android credential isolation depends on the
  embedding app not installing a process-global CookieHandler; libcurl ignores
  netrc and cookies and the browser omits credentials.
- HTTP-5 (low, accepted): service.json declares libcurl without a version
  floor although CURLOPT_PROTOCOLS_STR needs 7.85.0; older toolchains fail the
  build rather than degrade.
- HTTP-6 (low, open): no standing test suite ships with this module; the
  evidence above comes from review probes that were removed after the audit.

## Exclusions

- Third-party internals (libcurl, browser fetch implementations, the Android
  platform network stack) were not line-audited; they are pinned at the
  boundary and delegate TLS entirely to the platform.
- TLS certificate verification, protocol and cipher selection and any
  post-quantum key exchange support are provider-owned and were not verified
  beyond boundary behavior.
- No side-channel, timing, fuzzing or penetration testing was performed; the
  owner scoped this audit to source review with safe boundary coverage.
- The mesh envelope, key persistence and transport layers are owned elsewhere
  and were not reviewed here.

## Verification log

- desktop_run cafeefee6f14e63f4622c835f5f90a77e01c: temporary browser-provider probe, 22/22 checks
  (validation matrix, header/credential rejection, dispose guard), deleted
  after the review.
- desktop_run e097220287d68878e33d36c84dfec9fbec0b: protocol.c, curl.c and storage posix.c compile clean
  with -Wall -Wextra (curl.c against curl 8.14.1 headers).

## Binary GET follow-up

The follow-up reviewed the current files against module commit
`0e32760818c103be2bc985b95fbb8927b14f2e96`. The manifest hashes now cover the
binary request validation, reserved byte budget, response ownership, and text
API compatibility across the three providers. The providers enforce each
transfer's byte ceiling as they read the response. Binary data remains with
its transfer until the guest drains the final chunk, cancels, or disposes the
service. The guest API decodes at most 32 KiB per read. The Android and browser
providers temporarily hold a second copy when assembling a completed response,
so the reservation limit bounds response payloads, with additional allocations
listed under HTTP-7.

- `9945c28c30a3297208d0106bac70fa82e78b` exercised the ZX guest and its native
  libcurl and Chromium providers with 70,003 arbitrary bytes, 204 responses,
  response-size rejection, cancellation, reservation reuse, and text with NUL
  and Unicode characters.
- `9afbbf5d7402443d0d625ab193518e0cc481` ran the Android Java provider on a Moto
  e6 play over a temporary ADB reverse. It exercised the same provider
  behaviors using DEX. JNI was reviewed as part of this module's source. The
  device probe called Java directly.

The Android lifecycle follow-up reviewed the `Http.java` constructor change
against `56f20cc`. The provider accepts the application context for windowless
Android runtimes. It does not retain the context or use it for connections.

The native HTTP follow-up reviewed `2cb44f7`, which adds the fixed public
`waozi-http/1.0` User-Agent. An explicit User-Agent in the validated caller
headers takes precedence. The source permits HTTP and HTTPS, disables
redirect following and netrc credentials, and bounds response payloads.

The Android host dependency follow-up reviewed `72d41e9`.
The shared host resolves app Java classes through the application class
loader on native-created threads. The provider source files matched
their review hashes and the manifest pins match the current cohort.

The package dependency follow-up reviewed `7586aa0`. The
manifest aligns the exact dependency commits with the shared C bytes
revision. The previously reviewed provider source hashes matched.

The SDK follow-up reviewed `2219d99`. Traced optional ETags from receipt to
the completed text result in curl, Java and browser providers. Native code
validates bounded visible ASCII and omits rejected values. The browser
passes through the header exposed by Fetch. Reviewed the resulting provider
differences and tracked them as HTTP-8.

HTTP-8 remains open. Native providers bound optional response ETags to 256
visible ASCII characters. The browser uses the value exposed by Fetch.
Deployed cross-origin ETag exposure remains unverified.

The declaration refresh advances the peer manifest pins for
ziran/bytes@346b36e1d0ea, ziran/host@3e9b517b8be8, ziran/text@699ee8292af7.

Source follow-up at `ff81e3e`. Compared text.ts with its prior reviewed
fingerprint. The only source change is the import of fixed host or UI
bindings from the canonical core. The called binding, arguments, and
provider implementations are identical.

The typed native follow-up compared the C client and shared request header
with `28b6f6b`. The provider validates the same scheme, authority, method,
owned headers, size and timeout limits. The guest preserves the original
request field order, status and ETag mapping, and bounds hex decoding to one
32 KiB response chunk. Poll and cancel still go through the same provider
with the original transfer ID. Rechecked the exact wire and result bytes
against the previous TypeScript in 58 cases. A local libcurl and private
Chromium loopback check covered text, ETag, complete binary chunk reads,
size rejection and cancel. The Android APK includes the C client and Android
provider for both supported ABIs. Existing provider differences and peak
memory findings remain open.

The manifest follow-up at `53878357ba9f` verified the description edit.
All other manifest fields and reviewed source fingerprints matched.
