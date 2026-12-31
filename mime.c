#include <zx.h>
#include <stdint.h>
#include <string.h>
#include "../text/encoding.h"
#define HTTP_MIME_ZX
#include "mime.h"
#include "mime-types.h"

enum { MIME_INVERSE = HTTP_MIME_ALIAS + 1 };

/* Database state lives in the bound ZX object. Only an individual resolution
 * borrows C memory, including the strings provided by its lookup callback. */
typedef struct {
  Value db;
  char *storage[HTTP_MIME_ALIAS + 1];
} MimeQuery;

static Value argument(Value args, int index) {
  Value value = zx_get(args, index);
  if (!zxv_is_string(value)) {
    zxv_throw(zxv_type_error(zx("expected MIME text")));
  }
  Value text = zx_text(value);
  for (double i = 0; i < zx_length(text); i++) {
    if (zx_char_code(text, i) == 0) {
      zxv_throw(zxv_type_error(zx("embedded NUL in MIME text")));
    }
  }
  return text;
}

static char *utf8(Value text, size_t *length) {
  double units = zx_length(text);
  if (units > (SIZE_MAX - 1) / 3) {
    return NULL;
  }
  char *bytes = malloc(3 * (size_t)units + 1);
  if (!bytes) {
    return NULL;
  }
  size_t used = 0;
  for (double at = 0; at < units;) {
    unsigned scalar = zx_text_scalar(text, &at, units);
    if (scalar >= 0xd800 && scalar <= 0xdfff) {
      scalar = 0xfffd;
    }
    used += zx_text_utf8_sequence(scalar, (unsigned char *)bytes + used);
  }
  bytes[used] = 0;
  *length = used;
  return bytes;
}

static Value preferred_type(Value extension) {
  if (!zxv_is_string(extension)) {
    zxv_throw(zxv_type_error(zx("expected MIME extension")));
  }
  Value text = zx_text(extension);
  if (zx_length(text) > 24) {
    return zx_null();
  }
  size_t length;
  char *bytes = utf8(text, &length);
  if (!bytes) {
    zxv_throw(zxv_error(zx("MIME allocation failed")));
  }
  const char *type = http_mime_preferred(bytes, length);
  free(bytes);
  return type ? zxv_string(type) : zx_null();
}

static Value folded(Value text) {
  size_t length;
  char *bytes = utf8(text, &length);
  if (!bytes) {
    zxv_throw(zxv_error(zx("MIME allocation failed")));
  }
  http_mime_span span = {bytes, length};
  http_mime_fold(bytes, span);
  Value key = zxv_string(bytes);
  free(bytes);
  return key;
}

static Value token(http_mime_span word) {
  char *copy = malloc(word.len + 1);
  if (!copy) {
    return zx_null();
  }
  memcpy(copy, word.data, word.len);
  copy[word.len] = 0;
  Value value = zxv_string(copy);
  free(copy);
  return value;
}

static int lookup(void *ctx, int kind, http_mime_span key, http_mime_span *out) {
  MimeQuery *query = ctx;
  Value name = token(key);
  if (zx_equal(name, zx_null())) {
    return -1;
  }
  Value mapping = zx_get(query->db, kind);
  Value value = zx_method(mapping, "get", name);
  if (zx_equal(value, zx_undefined())) {
    return 0;
  }
  char *data = utf8(value, &out->len);
  if (!data) {
    return -1;
  }
  free(query->storage[kind]);
  query->storage[kind] = data;
  out->data = data;
  return 1;
}

static Value resolve(Value db, Value args) {
  Value path = argument(args, 0);
  MimeQuery query = {db, {NULL, NULL, NULL}};
  http_mime_span input;
  char *bytes = utf8(path, &input.len);
  input.data = bytes;
  http_mime_result result;
  int ok = bytes && http_mime_resolve(input, lookup, &query, &result);
  Value type = ok && result.type.data ? zxv_string(result.type.data) : zx_null();
  Value encoding =
      ok && result.encoding.data ? zxv_string(result.encoding.data) : zx_null();
  free(bytes);
  for (size_t i = 0; i <= HTTP_MIME_ALIAS; i++) {
    free(query.storage[i]);
  }
  if (!ok) {
    zxv_throw(zxv_error(zx("MIME resolution failed or cyclic alias")));
  }
  return zx_props("type", type, "encoding", encoding);
}

static void register_type(Value db, Value type, Value extension) {
  http_mime_register(zx_get(db, HTTP_MIME_TYPE), zx_get(db, MIME_INVERSE),
                     folded(extension), type, folded(type));
}

static int emit(void *ctx, http_mime_span type, http_mime_span suffix) {
  Value name = token(type), ext = token(suffix);
  if (zx_equal(name, zx_null()) || zx_equal(ext, zx_null())) {
    return 0;
  }
  register_type(*(Value *)ctx, name, zx_join(".", ext));
  return 1;
}

static Value read_types(Value db, Value args) {
  Value text = argument(args, 0);
  http_mime_span input;
  char *bytes = utf8(text, &input.len);
  input.data = bytes;
  int ok = bytes && http_mime_parse(input, emit, &db);
  free(bytes);
  if (!ok) {
    zxv_throw(zxv_error(zx("MIME parsing failed")));
  }
  return zx_undefined();
}

static Value extension_arg(Value args, int at) {
  Value ext = argument(args, at);
  if (zx_length(ext) < 2 || zx_char_code(ext, 0) != '.') {
    zxv_throw(zxv_type_error(zx("expected a dotted suffix")));
  }
  for (double i = 1; i < zx_length(ext); ++i) {
    unsigned c = (unsigned)zx_char_code(ext, i);
    if (c == '/' || c <= ' ' || c == 127 || c == '.') {
      zxv_throw(zxv_type_error(zx("invalid MIME suffix")));
    }
  }
  return ext;
}

static Value add_type(Value db, Value args) {
  Value type = argument(args, 0), ext = extension_arg(args, 1);
  if (!zx_length(type)) {
    zxv_throw(zxv_type_error(zx("empty MIME type")));
  }
  register_type(db, type, ext);
  return zx_undefined();
}

static Value add_encoding(Value db, Value args) {
  Value ext = extension_arg(args, 0), encoding = argument(args, 1);
  if (!zx_length(encoding)) {
    zxv_throw(zxv_type_error(zx("empty MIME encoding")));
  }
  zx_method(zx_get(db, HTTP_MIME_ENCODING), "set", ext, encoding);
  return zx_undefined();
}

static Value add_alias(Value db, Value args) {
  Value ext = extension_arg(args, 0), replacement = argument(args, 1);
  zx_method(zx_get(db, HTTP_MIME_ALIAS), "set", folded(ext), replacement);
  return zx_undefined();
}

static Value extensions(Value db, Value args) {
  return http_mime_extensions(zx_get(db, MIME_INVERSE), folded(argument(args, 0)));
}

static Value create_database(void) {
  Value db = zx_array();
  for (int i = 0; i <= MIME_INVERSE; i++) {
    zx_set(db, i, zxv_new_map(zx_array()));
  }
  return zx_props("addType", zxv_bind(add_type, db), "addEncoding",
                  zxv_bind(add_encoding, db), "addAlias", zxv_bind(add_alias, db),
                  "read", zxv_bind(read_types, db), "resolve", zxv_bind(resolve, db),
                  "extensions", zxv_bind(extensions, db));
}

static void zx_module_init(void) {
  zxv_type_source(
      "export interface MimeResult { type: string | null; encoding: string | "
      "null; }\n"
      "export interface MimeDatabase { addType(type: string, extension: "
      "string): void; addEncoding(extension: string, encoding: string): void; "
      "addAlias(extension: string, replacement: string): void; read(text: "
      "string): void; resolve(path: string): MimeResult; extensions(type: "
      "string): string[]; }\n"
      "export declare const preferredMimeType: (extension: string) => string | null;\n"
      "export declare const createMimeDatabase: () => MimeDatabase;\n");
  zxv_export("preferredMimeType", zxv_callback(preferred_type));
  zxv_export("createMimeDatabase", zxv_callback(create_database));
}
