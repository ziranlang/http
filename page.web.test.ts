import { cancel, poll, pollBytes, readBytes, start, startBytes } from "./text";

import { begin, checkCancel, checkTransfer, sizes } from "./tests/transfer";

const base = { headers: [], timeout: 5000, maxBytes: 100000 };

function wait<T extends { state: string }>(id: number, look: (id: number) => T) {
  return new Promise<T>((done) => {
    const timer = setInterval(() => {
      const now = look(id);
      if (now.state !== "pending") {
        clearInterval(timer);
        done(now);
      }
    }, 3);
  });
}

async function text(method: "GET" | "POST", url: string, body = "") {
  const reply = start({ ...base, url, method, body });
  if (reply.state !== "started") {
    return JSON.stringify(reply);
  }
  const got = await wait(reply.id, poll);
  return got.state === "done" ? `${got.status} ${got.body}` : JSON.stringify(got);
}

async function main() {
  const host = "http://127.0.0.1:8899/";
  console.log(await text("GET", host + "text"));
  console.log(await text("POST", host + "echo", "grüße"));
  console.log(await text("GET", "nonsense"));
  const names = ["text", "missing", "text"];
  console.log((await Promise.all(names.map((n) => text("GET", host + n)))).join());
  const bytes = startBytes({ ...base, url: host + "bytes" });
  if (bytes.state !== "started") {
    throw new Error(bytes.state);
  }
  console.log(JSON.stringify(await wait(bytes.id, pollBytes)));
  let sum = 0;
  let last = false;
  while (!last) {
    const part = readBytes(bytes.id);
    if (part.state !== "chunk") {
      throw new Error(part.state);
    }
    sum = part.bytes.reduce((a, b) => a + b, sum);
    last = part.last;
  }
  console.log(sum);
  const origin = host + "chunks";
  checkCancel(origin, false);
  for (const length of sizes) {
    const id = begin(origin, length, false);
    checkTransfer(id, length, await wait(id, pollBytes));
  }
  console.log("PASS HTTP byte transfers");
  const dropped = start({ ...base, url: host + "text", method: "GET", body: "" });
  if (dropped.state === "started") {
    console.log(cancel(dropped.id).state, JSON.stringify(poll(dropped.id)));
  }
  begin(origin, 1, false);
}

main();
