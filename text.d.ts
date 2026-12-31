// Generated from the ZX01 image descriptor table.
export type BinaryExecuteResult =
  | { state: "done"; status: number; bytes: number[]; headers: Header[] }
  | TransferResult;
export type TransferResult =
  | { state: "started"; id: number }
  | { state: "pending" }
  | { state: "cancelled" }
  | { state: "error"; error: string };

export interface Header {
  name: string;
  value: string;
}

export interface ExecuteBinaryRequest {
  url: string;
  headers: Header[];
  timeout: number;
  maxBytes: number;
  localOnly?: boolean;
  method: "GET" | "POST" | "PUT" | "PATCH" | "DELETE" | "HEAD" | "OPTIONS";
  body: number[];
}

export interface PinnedRequest {
  url: string;
  headers: Header[];
  timeout: number;
  maxBytes: number;
  spkiSha256: string;
  method: "GET" | "POST" | "PUT" | "PATCH" | "DELETE" | "HEAD" | "OPTIONS";
  body: number[];
}

export type DeviceKeyResult =
  { state: "key"; spki: number[] } | { state: "error"; error: string };

export interface DeviceKeyRequest {
  url: string;
  timeout: number;
}

export type BinaryResult =
  | TransferResult
  | { state: "bytes"; status: number; length: number }
  | { state: "chunk"; bytes: number[]; last: boolean };

export interface BinaryRequest {
  url: string;
  headers: Header[];
  timeout: number;
  maxBytes: number;
  localOnly?: boolean;
}

export type Result =
  | TransferResult
  | { state: "done"; status: number; body: string; etag: string; headers: Header[] };

export interface Request {
  url: string;
  headers: Header[];
  timeout: number;
  maxBytes: number;
  localOnly?: boolean;
  method: "GET" | "POST" | "PUT" | "PATCH" | "DELETE" | "HEAD" | "OPTIONS";
  body: string;
  bodyFile?: string;
}

export interface ServerEvents {
  events: ServerEvent[];
}

export interface ServerEvent {
  event: string;
  data: string;
  id: string;
  retryMs: string;
}

export interface EventInput {
  bytes: number[];
}

export declare function executeBinary(arg0: ExecuteBinaryRequest): BinaryExecuteResult;

export declare function executeDevice(arg0: PinnedRequest): BinaryExecuteResult;

export declare function deviceKey(arg0: DeviceKeyRequest): DeviceKeyResult;

export declare function executePinned(arg0: PinnedRequest): BinaryExecuteResult;

export declare function readBytes(arg0: number): BinaryResult;

export declare function pollBytes(arg0: number): BinaryResult;

export declare function startBytes(arg0: BinaryRequest): BinaryResult;

export declare function cancel(arg0: number): Result;

export declare function poll(arg0: number): Result;

export declare function start(arg0: Request): Result;

export declare function dateSeconds(arg0: string, arg1: number): number;

export declare function parseEvents(arg0: EventInput): ServerEvents;
