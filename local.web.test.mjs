import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { execFileSync } from "node:child_process";
import { buildSync } from "esbuild";
import { chromium } from "playwright-core";
import { buildNatives } from "../../tools/web/natives.ts";
import { readerSetup } from "../../src/zx/reader.ts";

const root = path.resolve(import.meta.dirname, "../..");
const scratch = fs.mkdtempSync(path.join(os.tmpdir(), "http-local-web-"));
let browser;
try {
  const image = path.join(scratch, "local.zx");
  execFileSync(
    process.env.ZIRAN_TEST_COMPILER || path.join(root, "ziran"),
    ["build", path.join(import.meta.dirname, "local.web.test.ts"), "-o", image],
    { cwd: root, stdio: "inherit" }
  );
  buildNatives(root, scratch, {
    initializers: ["zx_http_web_register"],
    sources: ["protocol.c", "web.c", "../json/host.c"].map((name) =>
      path.join(import.meta.dirname, name)
    ),
    includes: [import.meta.dirname],
    ports: [],
    features: ["host-suspension"],
    libraries: [path.join(import.meta.dirname, "web-adapter.js")]
  });
  const contents =
    readerSetup() +
    `
    import {Runtime} from './src/platform/web/runtime.ts';
    import {decode} from './src/zx/format.ts';
    import {prepareNatives} from './src/platform/web/native.ts';
    import factory from ${JSON.stringify(path.join(scratch, "native-module.mjs"))};
    import wasmBinary from ${JSON.stringify(path.join(scratch, "native-module.wasm"))};
    const bytes = new Uint8Array(${JSON.stringify([...fs.readFileSync(image)])});
    window.fetch=()=>{throw new Error('unexpected fetch');};
    window.runLocal=async(mode)=>{
      const lines=[];let natives;
      const runtime=new Runtime(decode(bytes),{write:(s)=>lines.push(s),callService:(n,r)=>natives.service(n,r)});
      const c=mode==='C/Wasm';
      natives=await prepareNatives(options=>factory({...options,wasmBinary,locateFile:name=>"http://127.0.0.1/"+name}),()=>runtime,c?bytes:undefined);
      runtime.native=natives.native;
      try {
        if(mode==='compiled JavaScript')await runtime.prepare();
        await(c?natives.start():runtime.start());
        return lines.join('');
      }finally{natives.dispose();}
    };
  `;
  const bundle = buildSync({
    stdin: { resolveDir: root, contents },
    loader: { ".wasm": "binary" },
    bundle: true,
    write: false,
    target: "es2022",
    format: "esm",
    platform: "browser",
    external: ["node:*"]
  }).outputFiles[0].text;
  browser = await chromium.launch({
    headless: true,
    executablePath:
      process.env.CHROMIUM ??
      execFileSync("which", ["chromium"], { encoding: "utf8" }).trim()
  });
  const page = await browser.newPage();
  await page.addScriptTag({ content: bundle, type: "module" });
  await page.waitForFunction(() => typeof window.runLocal === "function");
  for (const mode of ["JavaScript", "compiled JavaScript", "C/Wasm"]) {
    const output = await page.evaluate((mode) => window.runLocal(mode), mode);
    assert.match(output, /HTTP browser localOnly rejected before fetch/);
    console.log(mode + ": " + output.trim());
  }
} finally {
  if (browser) {
    await browser.close();
  }
  fs.rmSync(scratch, { recursive: true, force: true });
}
