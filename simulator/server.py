"""Loopback-only control lab. No serial driver, network backend or ESP credentials."""
import argparse
from contextlib import contextmanager
import hmac
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import secrets
import shutil
import subprocess
import tempfile
import threading

HERE = Path(__file__).resolve().parent
LIB = HERE.parent / 'firmware/lib/ControlPolicy/src'
ROLES = ('read', 'write')
BASE = '/api/v1/'


def build(folder):
    binary = folder / 'policy.exe'
    files = [HERE / 'model.cpp', *LIB.glob('*.cpp')]
    if shutil.which('cl'):
        cmd = ['cl', '/nologo', '/EHsc', '/std:c++14', '/I' + str(LIB), '/Fe:' + str(binary)]
    else:
        cmd = ['g++', '-std=c++11', '-I' + str(LIB), '-o', binary]
    subprocess.run(cmd + files, cwd=folder, check=True)
    return binary


def unique(pairs):
    result = dict(pairs)
    if len(result) != len(pairs):
        raise ValueError('duplicate key')
    return result


def fields(path, body):
    if type(body) is not dict:
        raise ValueError
    common = {'epoch', 'request_id', 'expected_revision', 'load_id'}
    if path == BASE + 'setpoint':
        expected = common | {'voltage_mv', 'current_ma'}
        action = 'set'
    else:
        expected = common | {'enabled', 'confirm'}
        if type(body.get('enabled')) is not bool or body.get('confirm') is not True:
            raise ValueError
        action = 'on' if body['enabled'] else 'off'
        if body['enabled']:
            expected |= {'voltage_mv', 'current_ma'}
    if set(body) != expected:
        raise ValueError
    for key in expected - {'enabled', 'confirm'}:
        val = body[key]
        if type(val) is not int or not 0 <= val <= (2**53-1 if key in common - {'load_id'} else 2**32-1):
            raise ValueError
    return (action, body['epoch'], body['request_id'], body['expected_revision'],
            body['load_id'], body.get('voltage_mv', 0), body.get('current_ma', 0))


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def setup(self):
        super().setup()
        self.connection.settimeout(4)

    def reply(self, status, **data):
        payload = json.dumps(dict(source='simulator', simulated=True, **data)).encode()
        self.send_response(status)
        self.send_header('Cache-Control', 'no-store')
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def request_api(self):
        if self.headers.get('Origin') or self.headers.get('Host') != f'127.0.0.1:{self.server.server_port}':
            return self.reply(403, error='local_only')
        auth = self.headers.get('Authorization', '').encode('latin1')
        role = next((name for name, token in self.server.keys.items()
                     if hmac.compare_digest(auth, ('Bearer ' + token).encode())), None)
        authenticated = role is not None
        identity = role if authenticated else 'invalid' if auth else 'anonymous'
        if self.command == 'GET':
            if self.path == BASE + 'capabilities':
                return self.reply(200, read_only=role != 'write', setpoint=role == 'write',
                                  output=role == 'write', memory=False, identity=identity)
            if self.path != BASE + 'status':
                return self.reply(404, error='unknown_route')
            command = ('status', 0, 0, 0, 0, 0, 0)
        else:
            if not authenticated:
                return self.reply(401, error='unauthorized')
            if role != 'write':
                return self.reply(403, error='forbidden')
            if self.path not in (BASE + 'setpoint', BASE + 'output'):
                return self.reply(404, error='unknown_route')
            try:
                if (self.headers.get_content_type() != 'application/json'
                        or self.headers.get('Transfer-Encoding')
                        or len(self.headers.get_all('Content-Length', [])) != 1):
                    raise ValueError
                length = int(self.headers['Content-Length'])
                if not 0 < length <= 1024:
                    raise ValueError
                command = fields(self.path, json.loads(self.rfile.read(length).decode('utf8'),
                                                       object_pairs_hook=unique))
            except (ValueError, RecursionError):
                return self.reply(400, error='invalid_request')
        # Serialize requests before the policy consumes IDs. Never reject a
        # competing request as Busy without letting the model record its ID.
        self.server.lock.acquire()
        try:
            process = self.server.model
            print(role or 'read', *command, file=process.stdin, flush=True)
            data = json.loads(process.stdout.readline())
        except (OSError, ValueError):
            return self.reply(503, error='model_unavailable')
        finally:
            self.server.lock.release()
        result = data['result']
        code = {'status': 200, 'applied': 200, 'unauthorized': 403, 'unsafe': 422,
                'invalid': 400, 'uncertain': 503}.get(result, 409)
        self.reply(code, identity=identity, **data)

    do_GET = do_PUT = request_api


@contextmanager
def laboratory(binary, port=0):
    with ThreadingHTTPServer(('127.0.0.1', port), Handler) as server:
        server.keys = {role: secrets.token_urlsafe(24) for role in ROLES}
        server.lock = threading.Lock()
        epoch = secrets.randbelow(2**53-1) + 1
        with subprocess.Popen([binary, str(epoch)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              text=True, bufsize=1) as model:
            server.model = model
            try:
                yield server
            finally:
                model.stdin.close()
                model.wait(timeout=5)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, default=8791)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp, laboratory(build(Path(tmp)), args.port) as server:
        print(f'SIMULATION ONLY http://127.0.0.1:{server.server_port}')
        print('Temporary local Bearer tokens (discard on exit):', server.keys)
        server.serve_forever()
