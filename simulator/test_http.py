"""End-to-end tests, random loopback port and fresh native model per test."""
import http.client
import json
from pathlib import Path
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor
import unittest
from server import BASE, build, laboratory


class HttpLab(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = build(Path(tmp.name))

    def setUp(self):
        lab = laboratory(self.binary)
        self.server = lab.__enter__()
        self.addCleanup(lab.__exit__, None, None, None)
        thread = threading.Thread(target=self.server.serve_forever, args=(0.02,), daemon=True)
        thread.start()
        self.addCleanup(self.server.shutdown)
        start = self.api('status')
        self.base = dict(epoch=start['epoch'], request_id=1, expected_revision=1, load_id=1)
        self.settings = dict(self.base, voltage_mv=5000, current_ma=500)

    def api(self, path, role='read', body=None, code=200, **extra):
        client = http.client.HTTPConnection(*self.server.server_address, timeout=4)
        headers = {'Content-Type': 'application/json', **extra}
        if role is not None:
            headers['Authorization'] = 'Bearer ' + self.server.keys.get(role, 'bad')
        if isinstance(body, dict):
            body = json.dumps(body)
        try:
            client.request('GET' if body is None else 'PUT', BASE+path, body=body, headers=headers)
            response = client.getresponse()
            data = json.loads(response.read())
            self.assertEqual(response.status, code, data)
            self.assertTrue(data['simulated'])
            return data
        finally:
            client.close()

    def test_roundtrip(self):
        self.assertTrue(self.api('capabilities')['read_only'])
        result = self.api('setpoint', 'write', self.settings)
        self.assertFalse(result['output'])
        self.assertEqual(result['voltage_mv'], 5000)
        self.assertEqual(self.api('setpoint', 'write', self.settings, 409)['result'], 'replay')
        on = dict(self.settings, request_id=2, expected_revision=2, enabled=True, confirm=True)
        self.assertTrue(self.api('output', 'write', on)['output'])
        self.api('setpoint', 'write', dict(self.settings, request_id=3, expected_revision=3), 422)
        off = dict(self.base, request_id=4, expected_revision=3, enabled=False, confirm=True)
        self.assertFalse(self.api('output', 'write', off)['output'])
        self.assertEqual(self.api('status')['last_request_id'], 4)

    def test_simultaneous_duplicate(self):
        def send(_):
            client = http.client.HTTPConnection(*self.server.server_address, timeout=4)
            try:
                client.request('PUT', BASE+'setpoint', json.dumps(self.settings), {
                    'Authorization': 'Bearer ' + self.server.keys['write'],
                    'Content-Type': 'application/json'})
                return json.loads(client.getresponse().read())['result']
            finally:
                client.close()
        with ThreadPoolExecutor(2) as pool:
            self.assertEqual(sorted(pool.map(send, range(2))), ['applied', 'replay'])
        self.assertEqual(self.api('status')['last_id'], 1)

    def test_permissions(self):
        self.assertEqual(self.api('status', 'bad')['identity'], 'invalid')
        self.assertEqual(self.api('status', None)['identity'], 'anonymous')
        self.api('setpoint', 'bad', self.settings, 401)
        self.api('setpoint', None, self.settings, 401)
        self.api('status', code=403, Origin='http://elsewhere.invalid')
        self.api('setpoint', 'read', self.settings, 403)
        self.api('setpoint', 'read', self.settings, 403)
        self.api('output', 'read', dict(self.settings, enabled=True, confirm=True), 403)
        self.api('register', 'write', self.settings, 404)
        self.assertFalse(self.api('status')['output'])

    def test_fail_closed(self):
        self.api('setpoint', 'write', dict(self.settings, epoch=0), 409)
        self.api('output', 'write', dict(self.settings, enabled=True, confirm=True), 409)
        self.api('setpoint', 'write', dict(self.settings, request_id=2, current_ma=1001, voltage_mv=10000), 422)
        self.api('setpoint', 'write', dict(self.settings, request_id=3, voltage_mv=5001), 400)
        self.api('setpoint', 'write', dict(self.settings, request_id=4, expected_revision=22), 409)
        self.assertEqual(self.api('status')['revision'], 1)

    def test_schema(self):
        for bad in (True, '100', 3.14, -1, 2**32):
            self.api('setpoint', 'write', dict(self.settings, current_ma=bad), 400)
        self.api('setpoint', 'write', dict(self.settings, role='write'), 400)
        self.api('output', 'write', dict(self.base, enabled=True, confirm=True), 400)
        self.api('output', 'write', dict(self.base, enabled=False, confirm=False), 400)
        self.api('setpoint', 'write', '{"epoch":0,' + json.dumps(self.settings)[1:], 400)
        self.assertEqual(self.api('status')['last_id'], 0)


if __name__ == '__main__':
    unittest.main()
