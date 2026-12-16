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

export interface ExecuteBinaryRequest extends BinaryRequest {
  method: Request["method"];
  body: number[];
}

export type TransferResult =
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

export type BinaryExecuteResult =
  | { state: "done"; status: number; bytes: number[]; headers: Header[] }
  | TransferResult;
