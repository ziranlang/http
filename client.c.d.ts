type DecodeHex = (text: string) => number[] | undefined;

export function http_start(
  request: unknown,
  byteLength: (text: string) => number
): unknown;

export function http_execute(
  request: unknown,
  byteLength: (text: string) => number
): unknown;

export function http_execute_binary(
  request: unknown,
  encodeHex: (bytes: number[]) => string,
  decodeHex: DecodeHex
): unknown;

export function http_execute_pinned(
  request: unknown,
  encodeHex: (bytes: number[]) => string,
  decodeHex: DecodeHex
): unknown;

export function http_execute_device(
  request: unknown,
  encodeHex: (bytes: number[]) => string,
  decodeHex: DecodeHex
): unknown;

export function http_device_key(request: unknown, decodeHex: DecodeHex): unknown;

export function http_poll(id: number): unknown;

export function http_cancel(id: number): unknown;

export function http_start_bytes(request: unknown): unknown;

export function http_poll_bytes(id: number): unknown;

export function http_read_bytes(id: number): unknown;

export function http_ca_bundle(): string | undefined;
