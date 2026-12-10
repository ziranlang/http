import { native, service } from "ziran";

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
  method: "GET" | "POST" | "PUT" | "DELETE" | "HEAD" | "OPTIONS";
  body: string;
}

type TransferResult =
  | { state: "started"; id: number }
  | { state: "pending" }
  | { state: "cancelled" }
  | { state: "error"; error: string };
export type Result =
  TransferResult | { state: "done"; status: number; body: string; etag: string };
export type BinaryResult =
  | TransferResult
  | { state: "bytes"; status: number; length: number }
  | { state: "chunk"; bytes: number[]; last: boolean };

type Transport = (request: string) => string | undefined;
const transport = service("http");
const startText = native("http.start") as (
  request: Request,
  broker: Transport
) => Result;
const textTicket = native("http.textTicket") as (
  id: number,
  cancel: boolean,
  broker: Transport
) => Result;
const startBinary = native("http.startBytes") as (
  request: BinaryRequest,
  broker: Transport
) => BinaryResult;
const binaryTicket = native("http.binaryTicket") as (
  id: number,
  read: boolean,
  broker: Transport
) => BinaryResult;

export function start(request: Request): Result {
  return startText(request, transport);
}

export function poll(id: number): Result {
  return textTicket(id, false, transport);
}

export function cancel(id: number): Result {
  return textTicket(id, true, transport);
}

export function startBytes(request: BinaryRequest): BinaryResult {
  return startBinary(request, transport);
}

export function pollBytes(id: number): BinaryResult {
  return binaryTicket(id, false, transport);
}

export function readBytes(id: number): BinaryResult {
  return binaryTicket(id, true, transport);
}
