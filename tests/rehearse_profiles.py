"""Offline rehearsal: local Chrome, local HTTP fixture, no real device or credentials."""
import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import threading
import time
import unittest

from profile_bench import (Bench, CASES, CheckFailed, LIMITS, ROOT, VERSION, check_sample,
                           chrome, exercise, render_web)


class Fixture(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, data, code=200, cookie=None):
        html = isinstance(data, str)
        raw = data.encode() if html else json.dumps(data).encode()
        self.send_response(code)
        self.send_header('Content-Type', ('text/html' if html else 'application/json')+'; charset=utf-8')
        self.send_header('Content-Length', str(len(raw)))
        self.send_header('Cache-Control', 'no-store')
        if cookie is not None:
            self.send_header('Set-Cookie', 'demo='+cookie+'; Path=/; HttpOnly')
        self.end_headers()
        self.wfile.write(raw)

    def session(self):
        admin = self.headers.get('Cookie') == 'demo=fixture'
        return dict(identity='admin' if admin else 'anonymous', can_manage=admin,
                    can_write=admin, csrf='local-only' if admin else None)

    def status(self):
        s = self.server
        mv, ma = s.point
        i = min(ma/1000, mv/47000) if s.enabled else 0
        u = 47*i
        seq = int((time.monotonic()-s.start)*10)
        state = dict(version=VERSION, sequence=seq, uptime_s=seq//10, source='uart',
                     age_ms=0, model_raw=60062, protocol_raw=8, firmware_raw=142,
                     valid=True, poll_error=0, session=self.session(),
                     measurement=dict(set_voltage_v=mv/1000, set_current_a=ma/1000,
                                      mode='CC' if i == ma/1000 else 'CV', output=s.enabled,
                                      voltage_v=u, current_a=i, power_w=u*i, protection=0,
                                      input_v=24, temperature_c=25))
        if self.session()['can_write']:
            state['control'] = dict(epoch='fixture', revision=s.revision, request_id=s.revision,
                                    enable=True, setpoint=True, output=True, verified=s.verified,
                                    profile_set=True, uncertain=False, max_voltage_mv=30000,
                                    max_current_ma=6000, max_power_mw=90000)
        return state

    def do_GET(self):
        s = self.server
        if self.path == '/':
            self.send(render_web(ROOT))
            return
        if self.path.startswith('/api/v1/status'):
            self.send(self.status())
            return
        name = self.path.rsplit('/', 1)[-1]
        data = dict(session=self.session(), keys={'keys': []}, audit=[],
                    protection={'limits':dict(ovp_v=30, ocp_a=6.2, opp_w=0)},
                    memories={'memories':list(range(10))},
                    statistics=dict(gaps=0, output_changes=s.changes, output_ms=s.changes*5000,
                                    charge_ah=s.changes*.0001, energy_wh=s.changes*.0005))
        self.send(data.get(name, {}))

    def do_POST(self):
        if self.path.endswith('/login'):
            self.send(dict(identity='admin', can_write=True, can_manage=True, csrf='local-only'),
                      cookie='fixture')
        else:
            self.send({'ok': True}, cookie='none')

    def do_PUT(self):
        s = self.server
        body = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        if not self.session()['can_write'] or self.headers.get('X-CSRF-Token') != 'local-only':
            self.send({}, 403)
            return
        if body.get('confirm') is not True or body.get('revision') != s.revision:
            self.send({}, 409)
            return
        action = body['action']
        point = body.get('voltage_mv'), body.get('current_ma')
        if action == 'set' and not s.enabled:
            if point != s.original and body.get('load') != LIMITS:
                self.send({'error':'unsafe'}, 409)
                return
            s.verified = True
            s.point = point
        elif action == 'off' or (action == 'on' and s.verified and point == s.point):
            s.enabled = action == 'on'
            s.changes += 1
            s.verified = False
        else:
            self.send({}, 409)
            return
        s.revision += 1
        self.send(self.status())


class Rehearsal(unittest.TestCase):
    def test_bad_sample(self):
        with self.assertRaises(CheckFailed):
            check_sample(dict(output=True, protection=0, set_voltage_v=5, set_current_a=.15,
                              voltage_v=5, current_a=.01, power_w=.05, mode='CV'), *CASES[1])

    def test_cycle(self):
        with ThreadingHTTPServer(('127.0.0.1',0), Fixture) as server:
            server.original = server.point = (5000, 1000)
            server.start = time.monotonic()
            server.enabled = server.verified = False
            server.changes = 0
            server.revision = 1
            threading.Thread(target=server.serve_forever, daemon=True).start()
            try:
                b = Bench('127.0.0.1:'+str(server.server_port))
                with b.s, chrome() as page:
                    b.login('fixture')
                    exercise(b, page, 'fixture', server.original)
                    self.assertFalse(server.enabled)
                    self.assertEqual(server.point, server.original)
            finally:
                server.shutdown()


if __name__ == '__main__':
    unittest.main()
