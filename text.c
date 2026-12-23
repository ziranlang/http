#include <ziran_value.h>

static zx_value start_fn, poll_fn, cancel_fn, start_bytes_fn, poll_bytes_fn,
    read_bytes_fn, execute_binary_fn, byte_length, encode_hex, decode_hex;

static zx_value start_entry(zx_value request) {
  return zxv_call2(start_fn, request, byte_length);
}

static zx_value poll_entry(zx_value id) {
  return zxv_call1(poll_fn, id);
}

static zx_value cancel_entry(zx_value id) {
  return zxv_call1(cancel_fn, id);
}

static zx_value start_bytes_entry(zx_value request) {
  return zxv_call1(start_bytes_fn, request);
}

static zx_value poll_bytes_entry(zx_value id) {
  return zxv_call1(poll_bytes_fn, id);
}

static zx_value read_bytes_entry(zx_value id) {
  return zxv_call1(read_bytes_fn, id);
}

static zx_value execute_binary_entry(zx_value request) {
  return zxv_call3(execute_binary_fn, request, encode_hex, decode_hex);
}

enum Request_method {
  GET,
  POST,
  PUT,
  PATCH,
  DELETE,
  HEAD,
  OPTIONS,
};

enum Result_state {
  done,
};

typedef struct Header {
  const char *name;
  const char *value;
} Header;

typedef struct BinaryRequest {
  const char *url;
  ZX_ARRAY Header headers;
  double timeout;
  double maxBytes;
  ZX_OPTIONAL _Bool localOnly;
} BinaryRequest;

/* flattened from: BinaryRequest */
typedef struct Request {
  const char *url;
  ZX_ARRAY Header headers;
  double timeout;
  double maxBytes;
  ZX_OPTIONAL _Bool localOnly;
  enum Request_method method;
  const char *body;
  ZX_OPTIONAL const char *bodyFile;
} Request;

/* flattened from: BinaryRequest */
typedef struct ExecuteBinaryRequest {
  const char *url;
  ZX_ARRAY Header headers;
  double timeout;
  double maxBytes;
  ZX_OPTIONAL _Bool localOnly;
  enum Request_method method;
  ZX_ARRAY double body;
} ExecuteBinaryRequest;

typedef union TransferResult {
  struct {
    enum { started } state;

    double id;
  } u0;

  struct {
    enum { pending } state;
  } u4;

  struct {
    enum { cancelled } state;
  } u7;

  struct {
    enum { error } state;

    const char *error;
  } u10;
} TransferResult;

typedef union Result {
  TransferResult u0;

  struct {
    enum Result_state state;
    double status;
    const char *body;
    const char *etag;
    ZX_ARRAY Header headers;
  } u1;
} Result;

typedef union BinaryResult {
  TransferResult u0;

  struct {
    enum { bytes } state;

    double status;
    double length;
  } u1;

  struct {
    enum { chunk } state;

    ZX_ARRAY double bytes;
    _Bool last;
  } u6;
} BinaryResult;

typedef union BinaryExecuteResult {
  struct {
    enum Result_state state;
    double status;
    ZX_ARRAY double bytes;
    ZX_ARRAY Header headers;
  } u0;

  TransferResult u6;
} BinaryExecuteResult;

Result start(Request request);

Result poll(double id);

Result cancel(double id);

BinaryResult startBytes(BinaryRequest request);

BinaryResult pollBytes(double id);

BinaryResult readBytes(double id);

BinaryExecuteResult executeBinary(ExecuteBinaryRequest request);

static void zx_module_init(void) {
  zxv_declared_public();
  start_fn = zxv_import("./client.c", "http_start");
  poll_fn = zxv_import("./client.c", "http_poll");
  cancel_fn = zxv_import("./client.c", "http_cancel");
  start_bytes_fn = zxv_import("./client.c", "http_start_bytes");
  poll_bytes_fn = zxv_import("./client.c", "http_poll_bytes");
  read_bytes_fn = zxv_import("./client.c", "http_read_bytes");
  execute_binary_fn = zxv_import("./client.c", "http_execute_binary");
  byte_length = zxv_import("ziran/text/utf8", "byteLength");
  encode_hex = zxv_import("ziran/bytes/hex", "encodeHex");
  decode_hex = zxv_import("ziran/bytes/hex", "decodeHex");
  zxv_export("start", zxv_callback(start_entry));
  zxv_export("poll", zxv_callback(poll_entry));
  zxv_export("cancel", zxv_callback(cancel_entry));
  zxv_export("startBytes", zxv_callback(start_bytes_entry));
  zxv_export("pollBytes", zxv_callback(poll_bytes_entry));
  zxv_export("readBytes", zxv_callback(read_bytes_entry));
  zxv_export("executeBinary", zxv_callback(execute_binary_entry));
}
