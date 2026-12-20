import { print } from "ziran";
import { start, startBytes, executeBinary } from "./text";

export function main(): void {
  const request = {
    url: "http://127.0.0.1:8899/never-send",
    headers: [],
    timeout: 1000,
    maxBytes: 64,
    localOnly: true
  };
  for (const result of [
    start({ ...request, method: "GET", body: "" }),
    startBytes(request),
    executeBinary({ ...request, method: "PUT", body: [42] })
  ]) {
    if (result.state !== "error" || result.error !== "local_unsupported") {
      throw new Error("browser must reject localOnly before fetch");
    }
  }
  print("HTTP browser localOnly rejected before fetch");
}
