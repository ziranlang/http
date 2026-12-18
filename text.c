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
  return zxv_call1(start_bytes_fn, request);
}

static zx_value poll_bytes(zx_value id) {
  return zxv_call1(poll_bytes_fn, id);
}

static zx_value read_bytes(zx_value id) {
  return zxv_call1(read_bytes_fn, id);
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
  byte_length = zxv_import("ziran/text/utf8.c", "byteLength");
  encode_hex = zxv_import("ziran/bytes/bytes.c", "zx_bytes_encode_hex");
  decode_hex = zxv_import("ziran/bytes/bytes.c", "zx_bytes_decode_hex");
  /* The module's public types, declared beside the exports and compiled
     into the image's descriptor table. */
  zxv_type_source(
      "export interface Header {\n"
      "  name: string;\n"
      "  value: string;\n"
      "}\n"
      "\n"
      "export interface BinaryRequest {\n"
      "  url: string;\n"
      "  headers: Header[];\n"
      "  timeout: number;\n"
      "  maxBytes: number;\n"
      "}\n"
      "\n"
      "export interface Request extends BinaryRequest {\n"
      "  method: \"GET\" | \"POST\" | \"PUT\" | \"PATCH\" | \"DELETE\" | \"HEAD\" | \"OPTIONS\";\n"
      "  body: string;\n"
      "}\n"
      "\n"
      "export interface ExecuteBinaryRequest extends BinaryRequest {\n"
      "  method: Request[\"method\"];\n"
      "  body: number[];\n"
      "}\n"
      "\n"
      "export type TransferResult =\n"
      "  | { state: \"started\"; id: number }\n"
      "  | { state: \"pending\" }\n"
      "  | { state: \"cancelled\" }\n"
      "  | { state: \"error\"; error: string };\n"
      "\n"
      "export type Result =\n"
      "  | TransferResult\n"
      "  | { state: \"done\"; status: number; body: string; etag: string; headers: Header[] };\n"
      "\n"
      "export type BinaryResult =\n"
      "  | TransferResult\n"
      "  | { state: \"bytes\"; status: number; length: number }\n"
      "  | { state: \"chunk\"; bytes: number[]; last: boolean };\n"
      "\n"
      "export type BinaryExecuteResult =\n"
      "  | { state: \"done\"; status: number; bytes: number[]; headers: Header[] }\n"
      "  | TransferResult;\n"
      "declare function start(request: Request): Result;\n"
      "declare function poll(id: number): Result;\n"
      "declare function cancel(id: number): Result;\n"
      "declare function startBytes(request: BinaryRequest): BinaryResult;\n"
      "declare function pollBytes(id: number): BinaryResult;\n"
      "declare function readBytes(id: number): BinaryResult;\n"
      "declare function executeBinary(request: ExecuteBinaryRequest): BinaryExecuteResult;");
  zxv_export("start", zxv_callback(start));
  zxv_export("poll", zxv_callback(poll));
  zxv_export("cancel", zxv_callback(cancel));
  zxv_export("startBytes", zxv_callback(start_bytes));
  zxv_export("pollBytes", zxv_callback(poll_bytes));
  zxv_export("readBytes", zxv_callback(read_bytes));
  zxv_export("executeBinary", zxv_callback(execute_binary));
}
