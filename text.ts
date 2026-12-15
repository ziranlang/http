import { decodeHex } from "../bytes/hex";
import { byteLength } from "../text/utf8";
import {
  http_start,
  http_poll,
  http_cancel,
  http_start_bytes,
  http_poll_bytes,
  http_read_bytes
} from "./client.c";

export interface Header {
  name: string;
  value: string;
}

export interface BinaryRequest {
  url: string;
  headers: Header[];
  timeout: number;
  maxBytes: number;
}

export interface Request extends BinaryRequest {
  method: "GET" | "POST" | "PUT" | "PATCH" | "DELETE" | "HEAD" | "OPTIONS";
  body: string;
}

type TransferResult =
  | { state: "started"; id: number }
  | { state: "pending" }
  | { state: "cancelled" }
  | { state: "error"; error: string };
export type Result =
  | TransferResult
  | { state: "done"; status: number; body: string; etag: string; headers: Header[] };
export type BinaryResult =
  | TransferResult
  | { state: "bytes"; status: number; length: number }
  | { state: "chunk"; bytes: number[]; last: boolean };

export function start(request: Request): Result {
  return http_start(request, byteLength) as Result;
}

export function poll(id: number): Result {
  return http_poll(id) as Result;
}

export function cancel(id: number): Result {
  return http_cancel(id) as Result;
}

export function startBytes(request: BinaryRequest): BinaryResult {
  return http_start_bytes(request, decodeHex) as BinaryResult;
}

export function pollBytes(id: number): BinaryResult {
  return http_poll_bytes(id, decodeHex) as BinaryResult;
}

export function readBytes(id: number): BinaryResult {
  return http_read_bytes(id, decodeHex) as BinaryResult;
}
