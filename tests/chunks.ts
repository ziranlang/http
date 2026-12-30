import { print } from "ziran";
import { env } from "../../process/process";
import { cancel, pollBytes, readBytes, startBytes } from "../text";

function begin(origin: string, length: number) {
  const result = startBytes({
    url: origin + "/" + length,
    headers: [],
    timeout: 3000,
    maxBytes: 65536,
    localOnly: true
  });
  if (result.state !== "started") {
    throw new Error(JSON.stringify(result));
  }
  return result.id;
}

function expectError(id: number, error: string) {
  const part = readBytes(id);
  if (part.state !== "error" || part.error !== error) {
    throw new Error(JSON.stringify(part));
  }
}

export function main() {
  const origin = env("ZIRAN_SYNTHETIC_HTTP_ORIGIN");
  if (!origin || !origin.startsWith("http://127.0.0.1:")) {
    throw new Error("loopback origin required");
  }
  const dropped = begin(origin, 1);
  if (cancel(dropped).state !== "cancelled") {
    throw new Error("cancel failed");
  }
  expectError(dropped, "unknown");
  for (const length of [0, 32767, 32768, 32769]) {
    const id = begin(origin, length);
    expectError(id, "not_ready");
    let ready = pollBytes(id);
    while (ready.state === "pending") {
      ready = pollBytes(id);
    }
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
  print("PASS HTTP byte transfers");
}
