import { print } from "ziran";
import type { Request } from "./text";
import { env } from "../process/process";
import { executeBinary, start, startBytes } from "./text";

function check(value: boolean, message: string): void {
  if (!value) {
    throw new Error(message);
  }
}

export function main(): void {
  const origin = env("ZIRAN_SYNTHETIC_HTTP_ORIGIN");
  if (!origin || !origin.startsWith("http://127.0.0.1:")) {
    throw new Error("disposable loopback origin required");
  }
  const size = 8388624;
  const body = Array(size).fill(42);
  const result = executeBinary({
    url: origin + "/blob",
    method: "PUT",
    headers: [],
    body,
    timeout: 30000,
    maxBytes: 64,
    localOnly: true
  });
  check(
    result.state === "done" && result.status === 201 && result.bytes[0] === 42,
    "full existing encrypted chunk size crosses native loopback without a proxy"
  );
  const downloaded = executeBinary({
    url: origin + "/blob",
    method: "GET",
    headers: [],
    body: [],
    timeout: 30000,
    maxBytes: size,
    localOnly: true
  });
  check(
    downloaded.state === "done" &&
      downloaded.status === 200 &&
      downloaded.bytes.length === size &&
      downloaded.bytes.every((byte: number) => byte === 42),
    "full existing encrypted chunk downloads with every synthetic byte intact"
  );
  const redirect = executeBinary({
    url: origin + "/redirect",
    method: "GET",
    headers: [],
    body: [],
    timeout: 3000,
    maxBytes: 64,
    localOnly: true
  });
  check(
    redirect.state === "done" && redirect.status === 302,
    "redirect is not followed"
  );
  const invalid = executeBinary({
    url: "http://127.0.0.1:01/blob",
    method: "GET",
    headers: [],
    body: [],
    timeout: 3000,
    maxBytes: 64,
    localOnly: true
  });
  check(invalid.state === "error", "noncanonical origin rejected before I/O");
  for (const url of [
    "https://example.invalid/blob",
    "http://localhost:8899/blob",
    "http://127.0.0.1:0/blob",
    "http://127.0.0.1:65536/blob",
    "http://127.0.0.1:01/blob",
    "http://127.0.0.1:/blob",
    "http://127.0.0.1.evil.invalid/blob",
    "http://127.1/blob",
    "http://2130706433/blob",
    "http://127.0.0.1@evil.invalid/blob",
    "http://127.0.0.1/#fragment",
    "http://[::1]:01/blob"
  ]) {
    const request = { url, headers: [], timeout: 100, maxBytes: 64, localOnly: true };
    check(
      start({ ...request, method: "GET", body: "" }).state === "error",
      "text rejects " + url
    );
    check(startBytes(request).state === "error", "binary ticket rejects " + url);
    check(
      executeBinary({ ...request, method: "GET", body: [] }).state === "error",
      "binary rejects " + url
    );
  }
  for (const localOnly of ["true", 1, null]) {
    const request = {
      url: origin + "/must-not-send",
      headers: [],
      timeout: 100,
      maxBytes: 64,
      localOnly
    } as unknown as Request;
    check(
      start({ ...request, method: "GET", body: "" }).state === "error",
      "localOnly must be boolean"
    );
  }
  print("HTTP pinned-loopback binary provider passed");
}
