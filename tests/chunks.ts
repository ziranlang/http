import { print } from "ziran";
import { env } from "../../process/process";
import { pollBytes } from "../text";
import { begin, checkCancel, checkTransfer, sizes } from "./transfer";

export function main() {
  const origin = env("ZIRAN_SYNTHETIC_HTTP_ORIGIN");
  if (!origin || !origin.startsWith("http://127.0.0.1:")) {
    throw new Error("loopback origin required");
  }
  checkCancel(origin, true);
  for (const length of sizes) {
    const id = begin(origin, length, true);
    let ready = pollBytes(id);
    while (ready.state === "pending") {
      ready = pollBytes(id);
    }
    checkTransfer(id, length, ready);
  }
  // Leave an active transfer for provider disposal at shutdown.
  begin(origin, 1, true);
  print("PASS HTTP byte transfers");
}
