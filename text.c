#include <ziran_value.h>

static zx_value start_fn, poll_fn, cancel_fn, start_bytes_fn, poll_bytes_fn,
    read_bytes_fn, execute_binary_fn, byte_length, encode_hex, decode_hex;

static zx_value start(zx_value request) {
  return zxv_call2(start_fn, request, byte_length);
}

static zx_value poll(zx_value id) {
  return zxv_call1(poll_fn, id);
}

static zx_value cancel(zx_value id) {
  return zxv_call1(cancel_fn, id);
}

static zx_value start_bytes(zx_value request) {
  return zxv_call2(start_bytes_fn, request, decode_hex);
}

static zx_value poll_bytes(zx_value id) {
  return zxv_call2(poll_bytes_fn, id, decode_hex);
}

static zx_value read_bytes(zx_value id) {
  return zxv_call2(read_bytes_fn, id, decode_hex);
}

static zx_value execute_binary(zx_value request) {
  return zxv_call3(execute_binary_fn, request, encode_hex, decode_hex);
}

static void zx_module_init(void) {
  start_fn = zxv_import("./client.c", "http_start");
  poll_fn = zxv_import("./client.c", "http_poll");
  cancel_fn = zxv_import("./client.c", "http_cancel");
  start_bytes_fn = zxv_import("./client.c", "http_start_bytes");
  poll_bytes_fn = zxv_import("./client.c", "http_poll_bytes");
  read_bytes_fn = zxv_import("./client.c", "http_read_bytes");
  execute_binary_fn = zxv_import("./client.c", "http_execute_binary");
  byte_length = zxv_import("../text/utf8.c", "byteLength");
  encode_hex = zxv_import("../bytes/bytes.c", "zx_bytes_encode_hex");
  decode_hex = zxv_import("../bytes/bytes.c", "zx_bytes_decode_hex");
  zxv_types("./text.types.d.ts");
  zxv_export("start", zxv_callback(start), "(request: Request) => Result");
  zxv_export("poll", zxv_callback(poll), "(id: number) => Result");
  zxv_export("cancel", zxv_callback(cancel), "(id: number) => Result");
  zxv_export("startBytes", zxv_callback(start_bytes),
             "(request: BinaryRequest) => BinaryResult");
  zxv_export("pollBytes", zxv_callback(poll_bytes), "(id: number) => BinaryResult");
  zxv_export("readBytes", zxv_callback(read_bytes), "(id: number) => BinaryResult");
  zxv_export("executeBinary", zxv_callback(execute_binary),
             "(request: ExecuteBinaryRequest) => BinaryExecuteResult");
}
