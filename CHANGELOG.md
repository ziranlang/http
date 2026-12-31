# Changelog

## [Unreleased]
- Browser binary requests can receive redirect status and repeated fields from an explicitly configured cooperating origin.
- Decode large server-sent events incrementally in C99 or parse a complete byte array with `parseEvents`.
- Parse all three HTTP date forms as Unix seconds with an explicit two-digit year window.
- Verify a local HTTPS device’s pinned public key before sending a direct request on native and Android. Read a self-signed device’s key with `deviceKey` and send to it with `executeDevice`.
- Allow explicit User-Agent headers on native and Android binary requests made with `executeBinary`.
- Parse fragmented server-sent events in C99 and select native HTTP versions through the transport header.

- Send a file as the body of a request with `bodyFile`.
- Refuse a text body whose bytes are not UTF-8 instead of sending other bytes.
- Use the JSON module's raw-data codec for native and web host protocol messages.
- Pin `host 14319703`.

- Enforce optional localOnly on all request forms: canonical numeric loopback,
  direct native/Android connections, and explicit browser rejection.
- Permit synchronous binary bodies up to 32 MiB plus 16 bytes on every provider.

- Use the published UTF-8 and hexadecimal helpers so HTTP builds from installed
  packages without local checkout links.
