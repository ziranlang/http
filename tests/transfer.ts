import { cancel, readBytes, startBytes, type BinaryResult } from "../text";

export const sizes = [0, 32767, 32768, 32769];

export function begin(origin: string, length: number, localOnly: boolean) {
  const result = startBytes({
    url: origin + "/" + length,
    headers: [],
    timeout: 3000,
    maxBytes: 65536,
    localOnly
  });
  if (result.state !== "started") {
    throw new Error(JSON.stringify(result));
  }
  expectError(result.id, "not_ready");
  return result.id;
}

function expectError(id: number, error: string) {
  const part = readBytes(id);
  if (part.state !== "error" || part.error !== error) {
    throw new Error(JSON.stringify(part));
  }
}

export function checkCancel(origin: string, localOnly: boolean) {
  const dropped = begin(origin, 1, localOnly);
  if (cancel(dropped).state !== "cancelled") {
    throw new Error("cancel failed");
  }
  expectError(dropped, "unknown");
}

export function checkTransfer(id: number, length: number, ready: BinaryResult) {
  if (ready.state !== "bytes" || ready.status !== 200 || ready.length !== length) {
    throw new Error(JSON.stringify(ready));
  }
  let offset = 0;
  do {
    const part = readBytes(id);
    if (
      part.state !== "chunk" ||
      part.bytes.length !== Math.min(length - offset, 32768)
    ) {
      throw new Error("wrong chunk size");
    }
    for (const byte of part.bytes) {
      if (byte !== offset % 251) {
        throw new Error("wrong byte");
      }
      offset++;
    }
    if (part.last !== (offset === length)) {
      throw new Error("wrong final flag");
    }
  } while (offset < length);
  expectError(id, "unknown");
}
