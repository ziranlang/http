import { executePinned } from "../text";

export function main(): void {
  const result = executePinned({
    url: "https://127.0.0.1/",
    method: "GET",
    spkiSha256: "",
    headers: [],
    body: [],
    timeout: 1000,
    maxBytes: 1024
  });
  if (result.state !== "error" || result.error !== "request") {
    throw new Error("Missing pin must fail before calling the provider");
  }
}
