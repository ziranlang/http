// Requests of real pages. Only the page that waits in the middle of a call may load the
// engine that can suspend it.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { chromium } from "playwright-core";

const root = path.resolve(import.meta.dirname, "../..");
const scratch = fs.mkdtempSync(path.join(os.tmpdir(), "http-page-web-"));
const compiler = process.env.ZIRAN_TEST_COMPILER || path.join(root, "ziran");
const types = {
  ".html": "text/html",
  ".js": "text/javascript",
  ".mjs": "text/javascript",
  ".wasm": "application/wasm"
};
const pages = {
  page: [
    "200 hello",
    "200 grüße",
    '{"state":"error","error":"request"}',
    "200 hello,404 none,200 hello",
    '{"state":"bytes","status":200,"length":76800}',
    "9792000",
    "PASS HTTP byte transfers",
    'cancelled {"state":"error","error":"unknown"}'
  ],
  blocking: ["[104,105]"]
};
let browser;
try {
  browser = await chromium.launch({
    executablePath: process.env.CHROMIUM || "/usr/bin/chromium"
  });
  for (const [name, expected] of Object.entries(pages)) {
    const source = path.join(import.meta.dirname, name + ".web.test.ts");
    execFileSync(
      compiler,
      ["build", source, "--target", "web", "-o", path.join(scratch, name)],
      { cwd: root, stdio: ["ignore", "ignore", "inherit"] }
    );
    const script = fs.readFileSync(path.join(scratch, name + "-native-module.mjs"));
    assert.equal(script.includes("asyncify_start_unwind"), name === "blocking", name);
    const page = await browser.newPage();
    const lines = [];
    const errors = [];
    // The intentional 404 also produces a browser diagnostic. Count only app
    // output when deciding whether the last cancellation check has arrived.
    page.on("console", (message) => {
      const line = message.text();
      if (!line.startsWith("Failed to load resource")) {
        lines.push(line);
      }
    });
    page.on("pageerror", (error) => errors.push(error.stack));
    await page.route("**/*", async (route) => {
      const url = new URL(route.request().url());
      const file = path.join(scratch, url.pathname);
      const chunk = /^\/chunks\/(0|1|32767|32768|32769)$/.exec(url.pathname);
      if (chunk) {
        const bytes = Buffer.from(
          Array.from({ length: Number(chunk[1]) }, (_, i) => i % 251)
        );
        await route.fulfill({ body: bytes });
        return;
      }
      const body = {
        "/text": () => "hello",
        "/echo": () => route.request().postDataBuffer(),
        "/bytes": () => Buffer.from(Array.from({ length: 76800 }, (_, i) => i % 256))
      }[url.pathname]?.();
      if (body) {
        await route.fulfill({ body });
      } else if (fs.existsSync(file)) {
        await route.fulfill({ path: file, contentType: types[path.extname(file)] });
      } else {
        await route.fulfill({ status: 404, body: "none" });
      }
    });
    await page.goto(`http://127.0.0.1:8899/${name}.html`);
    for (let i = 0; i < 100 && lines.length < expected.length && !errors.length; i++) {
      await page.waitForTimeout(100);
    }
    assert.deepEqual(errors, []);
    assert.deepEqual(lines, expected);
    await page.close();
    console.log(`PASS ${name}`);
  }
} finally {
  await browser?.close();
  fs.rmSync(scratch, { recursive: true, force: true });
}
