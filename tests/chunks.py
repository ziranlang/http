"""Use the SDK runner with its freshly built HTTP and process providers."""
import http.server
import os
from pathlib import Path
import subprocess
import tempfile
import threading

ROOT = Path(__file__).resolve().parents[3]


class Bytes(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        size = int(self.path[1:])
        assert size in (0, 1, 32767, 32768, 32769)
        self.send_response(200)
        self.send_header('Content-Length', str(size))
        self.end_headers()
        self.wfile.write(bytes(i % 251 for i in range(size)))


with tempfile.TemporaryDirectory(prefix='zx-chunks-') as tmp:
    image = Path(tmp) / 'chunks.zx'
    subprocess.run([ROOT / 'ziran', 'build', Path(__file__).with_suffix('.ts').resolve(),
                    '-o', image], cwd=ROOT, check=True)
    with http.server.HTTPServer(('127.0.0.1', 0), Bytes) as server:
        worker = threading.Thread(target=server.serve_forever)
        worker.start()
        try:
            origin = f'http://127.0.0.1:{server.server_port}'
            runner = Path(os.environ.get('BUILD_DIR', ROOT / 'build')) / 'ziran-run'
            result = subprocess.run([runner, image], cwd=ROOT, check=True, timeout=15,
                                    env={**os.environ, 'ZIRAN_SYNTHETIC_HTTP_ORIGIN': origin},
                                    stdout=subprocess.PIPE, text=True)
            assert result.stdout.strip() == 'PASS HTTP byte transfers', result
            print(result.stdout.strip())
        finally:
            server.shutdown()
            worker.join()
