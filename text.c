#include <ziran_value.h>
#include "http-date.h"
#include "sse-values.h"

static zx_value date_entry(zx_value text, zx_value last_year) {
  char bytes[33];
  double end = zxv_as_number(last_year);
  if (!zxv_is_string(text) || zxv_length(text) > sizeof(bytes) ||
      !(end >= 1970 && end <= 9999) || end != (int)end) {
    return zxv_number(-1);
  }
  size_t n = (size_t)zxv_length(text);
  for (size_t i = 0; i < n; ++i) {
    unsigned unit = (unsigned)zxv_char_code(text, i);
    if (unit > 127) {
      return zxv_number(-1);
    }
    bytes[i] = (char)unit;
  }
  return zxv_number((double)zx_http_date_seconds(bytes, n, (int)end));
}

/* Imported where it is called, so that a program leaves out what it does not call. */
static zx_value start_entry(zx_value request) {
  return zxv_call2(zxv_import("./client.c", "http_start"), request,
                   zxv_import("ziran/text/utf8", "byteLength"));
}

static zx_value poll_entry(zx_value id) {
  return zxv_call1(zxv_import("./client.c", "http_poll"), id);
}

static zx_value cancel_entry(zx_value id) {
  return zxv_call1(zxv_import("./client.c", "http_cancel"), id);
}

static zx_value start_bytes_entry(zx_value request) {
  return zxv_call1(zxv_import("./client.c", "http_start_bytes"), request);
}

static zx_value poll_bytes_entry(zx_value id) {
  return zxv_call1(zxv_import("./client.c", "http_poll_bytes"), id);
}

static zx_value read_bytes_entry(zx_value id) {
  return zxv_call1(zxv_import("./client.c", "http_read_bytes"), id);
}

static zx_value execute_binary_entry(zx_value request) {
  return zxv_call3(zxv_import("./client.c", "http_execute_binary"), request,
                   zxv_import("ziran/bytes/hex", "encodeHex"),
                   zxv_import("ziran/bytes/hex", "decodeHex"));
}

static zx_value execute_pinned_entry(zx_value request) {
  return zxv_call3(zxv_import("./client.c", "http_execute_pinned"), request,
                   zxv_import("ziran/bytes/hex", "encodeHex"),
                   zxv_import("ziran/bytes/hex", "decodeHex"));
}

static zx_value execute_device_entry(zx_value request) {
  return zxv_call3(zxv_import("./client.c", "http_execute_device"), request,
                   zxv_import("ziran/bytes/hex", "encodeHex"),
                   zxv_import("ziran/bytes/hex", "decodeHex"));
}

static zx_value device_key_entry(zx_value request) {
  return zxv_call2(zxv_import("./client.c", "http_device_key"), request,
                   zxv_import("ziran/bytes/hex", "decodeHex"));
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

enum Failure_state {
  error,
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

typedef struct PinnedRequest {
  const char *url;
  ZX_ARRAY Header headers;
  double timeout;
  double maxBytes;
  const char *spkiSha256;
  enum Request_method method;
  ZX_ARRAY double body;
} PinnedRequest;

typedef struct DeviceKeyRequest {
  const char *url;
  double timeout;
} DeviceKeyRequest;

typedef union DeviceKeyResult {
  struct {
    enum { key } state;

    ZX_ARRAY double spki;
  } u0;

  struct {
    enum Failure_state state;

    const char *error;
  } u1;
} DeviceKeyResult;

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
    enum Failure_state state;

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

typedef struct ServerEvent {
  const char *event;
  const char *data;
  const char *id;
  const char *retryMs;
} ServerEvent;

typedef struct ServerEvents {
  ZX_ARRAY ServerEvent events;
} ServerEvents;

typedef struct EventInput {
  ZX_ARRAY double bytes;
} EventInput;

ServerEvents parseEvents(EventInput input);

double dateSeconds(const char *text, double lastYear);

Result start(Request request);

Result poll(double id);

Result cancel(double id);

BinaryResult startBytes(BinaryRequest request);

BinaryResult pollBytes(double id);

BinaryResult readBytes(double id);

BinaryExecuteResult executePinned(PinnedRequest request);

DeviceKeyResult deviceKey(DeviceKeyRequest request);

BinaryExecuteResult executeDevice(PinnedRequest request);

BinaryExecuteResult executeBinary(ExecuteBinaryRequest request);

static void zx_module_init(void) {
  zxv_declared_public();
  zxv_export("parseEvents", zxv_callback(sse_entry));
  zxv_export("dateSeconds", zxv_callback(date_entry));
  zxv_export("start", zxv_callback(start_entry));
  zxv_export("poll", zxv_callback(poll_entry));
  zxv_export("cancel", zxv_callback(cancel_entry));
  zxv_export("startBytes", zxv_callback(start_bytes_entry));
  zxv_export("pollBytes", zxv_callback(poll_bytes_entry));
  zxv_export("readBytes", zxv_callback(read_bytes_entry));
  zxv_export("executePinned", zxv_callback(execute_pinned_entry));
  zxv_export("deviceKey", zxv_callback(device_key_entry));
  zxv_export("executeDevice", zxv_callback(execute_device_entry));
  zxv_export("executeBinary", zxv_callback(execute_binary_entry));
}
