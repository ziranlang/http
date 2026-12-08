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
