# Changelog

## [Unreleased]

- Pin `host 48b66f11`.

- Enforce optional localOnly on all request forms: canonical numeric loopback,
  direct native/Android connections, and explicit browser rejection.
- Permit synchronous binary bodies up to 32 MiB plus 16 bytes on every provider.

- Use the published UTF-8 and hexadecimal helpers so HTTP builds from installed
  packages without local checkout links.
