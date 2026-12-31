# MIME types and content encodings

`createMimeDatabase()` in `mime.c` creates an independent, empty database.
An HTTP client can use it to label an upload. An asset server can load its own
`mime.types` text and resolve paths without consulting the host filesystem.

```ts
import { createMimeDatabase } from "./mime.c";

const db = createMimeDatabase();
db.read("application/x-tar tar\ntext/plain txt log # local names\n");
db.addEncoding(".gz", "gzip");
db.addAlias(".tgz", ".tar.gz");
const result = db.resolve("files/ARCHIVE.TGZ");
// result.type === "application/x-tar", result.encoding === "gzip"
db.addType("text/x-log", ".log");
// db.extensions("text/plain") returns [".txt", ".log"] in registration order.
```

## Preferred media types

`preferredMimeType("JPEG")` returns `"image/jpeg"`. Pass the extension without
its leading dot. Unknown, empty and malformed extensions return `null`. The
caller chooses the last suffix, handles special names and decides what to do
with a miss. This lookup never changes a `MimeDatabase` or reads the host.

`http_mime_preferred(ext, length)` in `mime-types.h` accepts UTF-8 bytes and
returns a static C string or `NULL`. Binary search uses a bounded stack key.
Only Unicode case folds with entirely ASCII output can match these keys.
The table retains the first association for each of the 1,408 extensions in
`mime_guess` 2.0.5, normalized to lowercase media type essences. Its MIT
notice is in the header. The existing BSD-licensed database remains available
for caller-defined mappings. Host databases such as shared-mime-info vary by
installation and can inspect file contents. This operation only labels names.

## Portable entry

- `resolve(path)` takes a slash-separated path. Leading dots in the basename
  do not introduce an extension. The resolver expands aliases on the final
  suffix, removes at most one exact encoding suffix and looks up the type.
  Each unknown field is `null` independently. `file.unknown.gz` can therefore
  have a known encoding. URL parsing and path normalization belong to callers.
- `addType(type, extension)` replaces the forward mapping. `extensions(type)`
  returns a fresh array of unique dotted extensions in first-registration
  order, including earlier associations after replacement. Extension and
  inverse keys fold ASCII uppercase to lowercase. Type values keep their spelling.
- `addEncoding(extension, encoding)` uses exact case. `addAlias(extension,
  replacement)` folds the alias key in ASCII and preserves the replacement's
  case. The resolver appends the replacement to the base and splits the new
  path again. A replacement may be empty or contain several suffixes. Cycles
  throw on resolution. Finite chains have no fixed depth limit.
- `read(text)` appends mappings in input order. Each physical line has a type
  followed by zero or more suffix tokens without a leading dot. A token starting
  with `#` discards the rest of the line. Spaces, tabs, form feeds and vertical
  tabs separate tokens. CR, LF and CRLF separate records. Tokens are opaque text.

The entry accepts Unicode text, including UTF-8 strings from Lua. Non-string
arguments, embedded NULs, empty type or encoding values, and invalid explicit
suffixes throw. Explicit keys must contain one leading dot and a nonempty
suffix without slashes, spaces or ASCII control bytes. No default types, network requests,
content sniffing or system database reads are implicit.

## Standalone C99

Include `mime.h` for `http_mime_resolve(path, lookup, ctx, &result)` and
`http_mime_parse(text, emit, ctx)`. Each `http_mime_span` holds a borrowed data
pointer and byte count. No terminator is required. A null input pointer is valid
only with a zero count. Both operations return 1 on success and 0 on failure.

`lookup(ctx, kind, key, &value)` receives a dotted key for `HTTP_MIME_ALIAS`,
`HTTP_MIME_ENCODING` or `HTTP_MIME_TYPE`. A missing suffix has a zero-length
key. Return 0 for absence, -1 for failure
or 1 with a non-null caller-owned span. Keys live only during the callback.
Alias spans must survive until the next lookup. Type and encoding spans must
remain valid while the result is in use. Missing fields are `{NULL, 0}`. A
failed resolution leaves the output untouched. Scratch storage covers the
expanded path and active alias keys. Rewriting a shorter base retires the
consumed keys, so a chain such as `.drop` to `""` can remove repeated suffixes.

`emit(ctx, type, suffix)` receives input slices with no added dot. Return 1 to
continue or 0 to abort. Previously emitted mappings remain the caller's
responsibility. Parsing allocates no memory. ZX callers can define `HTTP_MIME_ZX`
before including the header to share ordered registration and reverse lookup
with their own forward and inverse Maps.

## Reuse and verification

The SDK's `src/compiler/resource_mime.h` and `src/compiler/website.c` at
`11ea1da0c` (BSD-3-Clause) contain fixed import and website tables. Their
binary resource and website defaults are specific to the compiler. HTTP's
`multipart.h` writes bytes and headers. None supplies configurable encoding,
alias or inverse lookup. The portable entry reuses `text/encoding.h` for
UTF-8 conversion and ZX Maps for storage.

CPython 3.13.5 `Lib/mimetypes.py` (PSF License Version 2) supplied behavior
for comparison, including case-sensitive encodings, ordered inverse history
and token comments. Its tables, URL rules and strict/common policy stay in
the adapter. GLib 2.84.4 GIO `gcontenttype.h` (LGPL-2.1-or-later) exposes
host content-type guessing and MIME directories. It requires platform services
and lacks this caller-defined mapping contract. The new resolver and parser
are BSD-3-Clause C99. No third-party implementation or database is copied here.

Run `python3 tests/http-mime-core.py` from the SDK with Python 3.13 to compare
standalone C99 lookups and parser events with CPython using explicit tables.
The six `http/mime` clients exercise the public ZX entry separately.
