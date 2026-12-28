"""Run from modules/http, passing android.jar and a JVM org.json jar."""
import hashlib
import http.server
import json
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading


class Handler(http.server.BaseHTTPRequestHandler):
    def handle(self):
        try:
            super().handle()
        except (ConnectionResetError, BrokenPipeError):
            pass  # Client rejected the peer after the TLS handshake.

    def parse_request(self):
        # Count even an incomplete request line on a rejected connection.
        self.server.lines.append(self.raw_requestline)
        return super().parse_request()

    def do_PUT(self):
        self.server.bodies.append(self.rfile.read(int(self.headers['Content-Length'])))
        self.send_response(307 if self.path == '/redirect' else 200)
        self.send_header('Location', '/forbidden')
        self.send_header("Content-Length", "2")
        self.end_headers()
        self.wfile.write(b'{}')

    def log_message(self, *args):
        pass


def run(*args, **options):
    return subprocess.check_output(args, timeout=20, **options)


def exercise(command, trusted, wrong_host):
    with http.server.HTTPServer(('127.0.0.1', 0), Handler) as server:
        server.lines, server.bodies = [], []
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        server.socket = context.wrap_socket(server.socket, server_side=True)
        worker = threading.Thread(target=server.serve_forever, args=(0.02,))
        worker.start()
        try:
            url = f'https://127.0.0.1:{server.server_port}'
            request = dict(op='executePinned', url=url + '/secret', method='PUT',
                           headers=[dict(name='Content-Type', value='application/json')],
                           body=b'{"test":1}'.hex(), timeout=4000, maxBytes=1024, spkiSha256=pin)
            success = trusted and not wrong_host
            cases = [request]
            if success:
                cases += [dict(request, spkiSha256='0' * 64),
                          dict(request, url=url + '/redirect'),
                          dict(request, spkiSha256=''), dict(request, op='execute')]
            # Device operations ignore certificate trust and names, never the key.
            read = dict(op='deviceKey', url=url, timeout=4000)
            device = dict(request, op='executeDevice')
            cases += [read, device, dict(device, spkiSha256='0' * 64),
                      dict(device, url=url + '/redirect'), dict(device, spkiSha256=''),
                      dict(read, spkiSha256=pin),
                      dict(read, url=url.replace('https', 'http'))]
            # The C layer refuses other addresses before Android's Java host runs.
            native = command[0] != 'java'
            if native:
                cases.append(dict(read, url='https://192.0.2.1/'))
            env = dict(os.environ, HTTPS_PROXY='http://127.0.0.1:1',
                       https_proxy='http://127.0.0.1:1', no_proxy='', NO_PROXY='')
            env.pop('FIXTURE_CA', None)
            if trusted:
                env['FIXTURE_CA'] = str(cert)
            replies = list(map(json.loads, run(*command, *map(json.dumps, cases), env=env).splitlines()))
        finally:
            server.shutdown()
            worker.join()
        first = [200, 'network', 307, 'request', 'request'] if success else ['network']
        expected = first + ['key', 200, 'network', 307] + ['request'] * (4 if native else 3)
        assert [r.get('status', r.get('error', r['state'])) for r in replies] == expected, replies
        if success:
            assert replies[0]['body'] == b'{}'.hex()
        assert replies[len(first)]['spki'] == spki.hex(), replies[len(first)]
        sent = [b'PUT /secret HTTP/1.1\r\n', b'PUT /redirect HTTP/1.1\r\n']
        assert server.lines == sent * (2 if success else 1), server.lines
        assert server.bodies == [b'{"test":1}'] * len(server.lines)


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    android, orgjson = sys.argv[1:]
    for name in ('protocol', 'pinned'):
        run('cc', '-std=c99', '-ffunction-sections', '-Wl,--gc-sections', '-I../../src',
            f'tests/{name}.c', 'protocol.c', '../json/host.c', '../../src/zx/context.c',
            '../../build/libzx.a', '-l:libcurl.so.4', '-lm', '-o', root / name)
    print(run(root / 'protocol').decode().strip())
    run('javac', '-cp', android, '-d', root, 'Http.java', 'tests/Pinned.java')
    for wrong in (False, True):
        key, cert, store = root / 'key', root / 'cert', root / f'store{wrong}'
        ip = '127.0.0.2' if wrong else '127.0.0.1'
        run('openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256',
            '-nodes', '-days', '1', '-subj', '/CN=fixture', '-addext', f'subjectAltName=IP:{ip}',
            '-keyout', key, '-out', cert)
        spki = run('openssl', 'pkey', '-in', key, '-pubout', '-outform', 'DER')
        pin = hashlib.sha256(spki).hexdigest()
        run('keytool', '-importcert', '-noprompt', '-file', cert, '-keystore', store,
            '-storepass', 'fixture')
        for trust in (True, False):
            exercise([root / 'pinned'], trust, wrong)
            java = ['java', '-cp', f'{root}:{orgjson}:{android}', '-Dhttps.proxyHost=127.0.0.1',
                    '-Dhttps.proxyPort=1', '-Dhttp.nonProxyHosts=']
            if trust:
                java += [f'-Djavax.net.ssl.trustStore={store}', '-Djavax.net.ssl.trustStorePassword=fixture']
            exercise(java + ['Pinned'], trust, wrong)
    print('Native and JVM loopback pin, chain, IP, device key, direct connection and redirects passed')
