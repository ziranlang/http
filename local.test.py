"""Disposable loopback-only provider check; no accounts, library or peers."""
import hashlib
import http.server
import os
from pathlib import Path
import subprocess
import tempfile
import threading

ROOT = Path(__file__).resolve().parents[2]
ZIRAN = os.environ.get("ZIRAN_TEST_COMPILER", str(ROOT / "ziran"))
seen = []


class Node(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_args):
        pass

    def do_PUT(self):
        assert self.headers.get_all("User-Agent") == (["ZX-Test"] if not seen else ["waozi-http/1.0"])
        seen.append(self.path)
        remaining = int(self.headers.get("Content-Length", "0"))
        length = remaining
        digest = hashlib.sha256()
        while remaining:
            part = self.rfile.read(min(65536, remaining))
            if not part:
                break
            digest.update(part)
            remaining -= len(part)
        expected = hashlib.sha256()
        for _ in range(128):
            expected.update(bytes([42]) * 65536)
        expected.update(bytes([42]) * 16)
        assert length == 8388624 and remaining == 0 and digest.digest() == expected.digest()
        self.send_response(201)
        self.send_header("Content-Length", "1")
        self.end_headers()
        self.wfile.write(bytes([42]))

    def do_GET(self):
        seen.append(self.path)
        if self.path == "/blob":
            self.send_response(200)
            self.send_header("Content-Length", "8388624")
            self.end_headers()
            for _ in range(128):
                self.wfile.write(bytes([42]) * 65536)
            self.wfile.write(bytes([42]) * 16)
            return
        self.send_response(302 if self.path == "/redirect" else 500)
        self.send_header("Location", "/must-not-follow")
        self.send_header("Content-Length", "0")
        self.end_headers()


with tempfile.TemporaryDirectory(prefix="ziran-private-http-") as scratch:
    image = str(Path(scratch) / "local-test.zx")
    subprocess.run([ZIRAN, "build", str(Path(__file__).with_suffix(".ts")), "-o", image],
                   cwd=ROOT, check=True)
    server = http.server.HTTPServer(("127.0.0.1", 0), Node)
    worker = threading.Thread(target=server.serve_forever)
    worker.start()
    environment = dict(os.environ)
    Path(scratch, "body").write_bytes(bytes([42]) * 8388624)
    environment.update(ZIRAN_SYNTHETIC_HTTP_FILES=scratch, ZIRAN_SYNTHETIC_HTTP_ORIGIN=f"http://127.0.0.1:{server.server_port}",
                       http_proxy="http://127.0.0.1:1", HTTP_PROXY="http://127.0.0.1:1",
                       ALL_PROXY="http://127.0.0.1:1", all_proxy="http://127.0.0.1:1",
                       no_proxy="", NO_PROXY="")
    try:
        subprocess.run([ZIRAN, "run", image], cwd=ROOT, env=environment,
                       check=True, timeout=90)
        assert seen == ["/blob", "/blob", "/blob", "/redirect"], seen
        print("Disposable server verified exact bytes and no redirected request")
    finally:
        server.shutdown()
        server.server_close()
        worker.join()
