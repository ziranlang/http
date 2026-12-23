import { executeBinary } from "./text";

const reply = executeBinary({
  url: "http://127.0.0.1:8899/echo",
  method: "PUT",
  headers: [],
  timeout: 5000,
  maxBytes: 1000,
  body: [104, 105]
});
console.log(JSON.stringify(reply.state === "done" ? reply.bytes : reply));
