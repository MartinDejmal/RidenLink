"""Opt-in live RD6006 test with an independently checked 47 ohm resistor.

Unlike soak.py this test changes U/I and switches the physical output.
Use only at a prepared bench, with the panel available for emergency OFF.
"""
import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

import requests
from websockets.sync.client import connect

from memory_live import lan_address, require, CheckFailed

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from web_bundle import render_web

VERSION = '0.7.0-rc2'
CASES = ((3300, 100, 'CV'), (5000, 150, 'CV'), (5000, 60, 'CC'))
LIMITS = dict(max_voltage_mv=5000, max_current_ma=150, max_power_mw=750)


def setting(m):
    return round(m['set_voltage_v'] * 1000), round(m['set_current_a'] * 1000)


def idle(m):
    return m['output'] is False and m['voltage_v'] == m['current_a'] == m['power_w'] == 0


def check_sample(m, mv, ma, mode):
    u, i, p = m['voltage_v'], m['current_a'], m['power_w']
    require(m['output'] is True and not m['protection'] and setting(m) == (mv, ma),
            'Output, protection or setpoint changed')
    require(0 < u <= mv / 1000 + .1 and 0 < i <= ma / 1000 + .005 and 0 <= p <= .78,
            'Outside test envelope')
    require(m['mode'] == mode and 41 <= u / i <= 53 and abs(p - u*i) <= .03,
            'Unexpected operating mode, resistance or power')
    require(abs(u - mv/1000) <= .1 if mode == 'CV' else abs(i - ma/1000) <= .005,
            'Regulation outside test tolerance')


class Bench:
    def __init__(self, ip):
        self.base = f'http://{ip}'
        self.s = requests.Session()
        self.s.trust_env = False
        self.s.headers.update({'Origin': self.base, 'Connection': 'close'})
        self.boot = None

    def request(self, method, path, body=None, expected=200):
        r = self.s.request(method, self.base+'/api/v1/'+path, json=body,
                           timeout=(2, 8), allow_redirects=False)
        require(r.status_code == expected, f'{method} {path}: HTTP {r.status_code}')
        return r.json()

    def get(self, path):
        return self.request('GET', path)

    def state(self):
        d = self.get('status')
        require(d['source'] == 'uart' and d['version'] == VERSION and d['valid'] is True
                and 0 <= d['age_ms'] < 2500 and d['model_raw'] == 60062
                and d['protocol_raw'] == 8 and d['firmware_raw'] == 142 and d['poll_error'] == 0,
                'Wrong target or unavailable UART')
        if self.boot is not None:
            require(d['uptime_s'] >= self.boot, 'Unexpected restart')
        self.boot = d['uptime_s']
        return d

    def login(self, pw):
        info = self.request('POST', 'auth/login', {'password': pw})
        require(info['identity'] == 'admin', 'Admin required')
        self.s.headers['X-CSRF-Token'] = info['csrf']

    def command(self, d, action, point=None, rejected_limits=None):
        # The independent session can stop the output but can never enable it.
        require(action in ('off', 'set'), 'Invalid action')
        c = d['control']
        body = {key: c[key] for key in ('epoch', 'revision', 'request_id')}
        body.update(action=action, confirm=True)
        if action == 'set':
            require(idle(d['measurement']) and not c['uncertain'], 'SET requires stable OFF')
            body.update(voltage_mv=point[0], current_ma=point[1])
        if rejected_limits is not None:
            body['load'] = rejected_limits
            reply = self.request('PUT', 'setpoint', body, 409)
            require(reply.get('error') == 'unsafe', 'Unexpected rejection reason')
        else:
            reply = self.request('PUT', 'output' if action == 'off' else 'setpoint', body)
            require(reply['measurement']['output'] is False, 'OFF not acknowledged')

    def confirm_idle(self, point):
        for _ in range(5):
            d = self.state()
            m = d['measurement']
            if idle(m) and setting(m) == point and not m['protection']:
                return d
            time.sleep(.5)
        raise CheckFailed('OFF or U/I not confirmed')

    def rescue_off(self):
        # Never blindly resend a command after a lost response.
        for attempt in range(3):
            try:
                d = self.state()
                break
            except (requests.RequestException, CheckFailed):
                if attempt == 2:
                    raise
                time.sleep(.5)
        if d['measurement']['output'] is True:
            print('Observed ON during cleanup, requesting OFF', flush=True)
            self.command(d, 'off')
        self.confirm_idle(setting(d['measurement']))


class Page:
    def __init__(self, ws):
        self.ws = ws
        self.serial = 0

    def call(self, method, params=None, confirmation=None):
        self.serial += 1
        seq = self.serial
        self.ws.send(json.dumps(dict(id=seq, method=method, params=params or {})))
        approved = False
        while True:
            reply = json.loads(self.ws.recv(timeout=10))
            if reply.get('method') == 'Page.javascriptDialogOpening':
                dialog = reply['params']
                approved = (not approved and confirmation is not None
                            and dialog['type'] == 'confirm' and dialog['message'] == confirmation)
                self.serial += 1
                self.ws.send(json.dumps(dict(id=self.serial, method='Page.handleJavaScriptDialog',
                                             params={'accept': approved})))
            if reply.get('id') == seq:
                require('result' in reply and (confirmation is None or approved),
                        'Unexpected browser response or confirmation')
                return reply['result']

    def js(self, code, confirmation=None):
        r = self.call('Runtime.evaluate', dict(expression=code, returnByValue=True, awaitPromise=True),
                      confirmation)
        require('exceptionDetails' not in r, 'Web evaluation failed')
        return r['result'].get('value')

    def wait(self, condition):
        until = time.monotonic() + 9
        while time.monotonic() < until:
            if self.js(condition):
                return
            time.sleep(.12)
        raise CheckFailed('UI timeout: '+condition)

    def click(self, name, confirmation=None):
        self.wait(f'document.getElementById("{name}")?.disabled===false')
        self.js(f'document.getElementById("{name}").click()', confirmation)

    def fill(self, name, value):
        self.js('''{const el=document.getElementById(%s);
                   el.value=%s;el.dispatchEvent(new Event('input',{bubbles:true}));}'''
                % (json.dumps(name), json.dumps(str(value))))

    def sign_in(self, base, pw):
        self.call('Page.enable')
        self.call('Page.navigate', {'url': base+'/'})
        self.wait('window.location.origin==='+json.dumps(base)+
                  ' && typeof currentStatus==="object" && currentStatus?.valid && !currentStatus.measurement.output')
        self.click('authOpen')
        self.wait('!authBusy && !$("loginForm").hidden')
        self.fill('loginPassword', pw)
        self.js('$("loginForm").requestSubmit()')
        self.wait('!authBusy && session?.can_write && capabilities()?.profile_set')
        self.js('$("authDialog").close()')

    def prepare(self):
        self.click('nav-profiles')
        for field, value in [('Name', '47R'), ('U', '5'), ('I', '0.150'), ('P', '0.750')]:
            self.fill('profileLoad'+field, value)
        self.click('profileLoadSave')
        self.wait('$("profileNotice").textContent==="Zátěž uložena."')
        for mv, ma, mode in CASES:
            self.click('profileNew')
            self.fill('profileName', f'{mode}-{mv}')
            self.fill('profileLoad', '1')
            self.fill('profileVoltage', mv/1000)
            self.fill('profileCurrentValue', ma/1000)
            self.click('profileSave')
            self.wait(f'Array.from($("profileList").querySelectorAll("strong")).some(el=>el.textContent==="{mode}-{mv}")')
        self.click('nav-instrument')

    def apply(self, previous, mv, ma, mode):
        name = f'{mode}-{mv}'
        self.click('nav-profiles')
        self.js(f'Array.from($("profileList").querySelectorAll("strong")).find(el=>el.textContent==="{name}").closest("button").click()')
        self.wait(f'Number($("profileLoad").value)===1 && $("profileName").value==="{name}"')
        prompt = (f'RD6006 · {name}\n{previous[0]/1000:g} V → {mv/1000:g} V\n'
                  f'{previous[1]/1000:g} A → {ma/1000:g} A\nZátěž 47R · 0.75 W\n'
                  'Nastavit U a I? Výstup zůstane vypnutý.')
        self.click('profileApply', prompt)
        self.wait(f'!controlBusy && currentStatus?.control?.verified && $("profileNotice").textContent==="U/I profilu {name} potvrzeno."')
        self.click('nav-instrument')


@contextmanager
def chrome():
    binary = os.environ.get('CHROME_PATH') or shutil.which('chromium') or shutil.which('google-chrome')
    if not binary:
        binary = 'C:/Program Files/Google/Chrome/Application/chrome.exe'
    with tempfile.TemporaryDirectory(prefix='riden-bench-', ignore_cleanup_errors=True) as tmp:
        proc = subprocess.Popen([binary, '--headless', '--no-first-run', '--disable-extensions',
                                 '--disable-gpu', '--remote-debugging-port=0',
                                 '--user-data-dir='+tmp, 'about:blank'],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            port_file = Path(tmp)/'DevToolsActivePort'
            for _ in range(100):
                if port_file.exists():
                    break
                time.sleep(.1)
            port = int(port_file.read_text().splitlines()[0])
            with requests.Session() as local:
                local.trust_env = False
                target = local.get(f'http://127.0.0.1:{port}/json/list', timeout=3).json()[0]
            endpoint = target['webSocketDebuggerUrl']
            require(endpoint.startswith(f'ws://127.0.0.1:{port}/'), 'Expected local Chrome')
            with connect(endpoint, proxy=None, close_timeout=1) as socket:
                page = Page(socket)
                try:
                    yield page
                finally:
                    try:
                        page.call('Browser.close')
                    except Exception:
                        pass
        finally:
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


def cycle(bench, page, point, mode):
    mv, ma = point
    require((*point, mode) in CASES, 'Unapproved point')
    bench.confirm_idle(point)
    require(page.js('currentStatus.control.verified && !currentStatus.measurement.output && '
                    '!$("controlOn").disabled'), 'Enable not verified')
    measured = []
    try:
        page.click('controlOn', f'Zapnout výstup zdroje RD6006 při {mv/1000:g} V a {ma/1000:g} A?')
        page.wait('!controlBusy && currentStatus?.measurement.output')
        require(page.js('$("profileApply").disabled && $("controlSet").disabled'),
                'Profile apply or manual SET enabled during output')
        last = None
        deadline = time.monotonic() + 16
        while len(measured) < 10 and time.monotonic() < deadline:
            time.sleep(1.1)
            d = bench.state()
            m = d['measurement']
            check_sample(m, mv, ma, mode)
            if last != d['sequence']:
                measured.append((m['voltage_v'], m['current_a'], m['power_w']))
                last = d['sequence']
        require(len(measured) == 10, 'Missing fresh samples')
        page.click('controlOff', 'Vypnout výstup zdroje RD6006?')
        page.wait('!controlBusy && currentStatus?.measurement.output===false')
        bench.confirm_idle(point)
    finally:
        bench.rescue_off()
    means = [round(sum(column)/len(column), 5) for column in zip(*measured)]
    print(mode, point, '10 samples, mean V/A/W', means, 'R', round(means[0]/means[1], 2),
          'OFF verified', flush=True)


def exercise(bench, page, password, baseline):
    bench.confirm_idle(baseline)
    start = bench.get('statistics')
    protected = bench.get('protection')['limits']
    memories = bench.get('memories')['memories']
    require(len(memories) == 10, 'Incomplete memory list')
    require(protected['ovp_v'] >= 5 and protected['ocp_a'] >= .15 and
            (protected['opp_w'] == 0 or protected['opp_w'] >= .75), 'Check protection settings')
    print('Baseline OFF', baseline, 'limits', protected, flush=True)
    time.sleep(3.2)
    page.sign_in(bench.base, password)
    try:
        page.prepare()
        for field in LIMITS:
            limits = dict(LIMITS)
            limits[field] -= 1
            d = bench.confirm_idle(baseline)
            bench.command(d, 'set', (5000, 150), limits)
            bench.confirm_idle(baseline)
            print('Rejected outside', field, 'OFF unchanged', flush=True)
        previous = baseline
        for mv, ma, mode in CASES:
            bench.confirm_idle(previous)
            require(bench.get('protection')['limits'] == protected, 'Protections changed')
            page.apply(previous, mv, ma, mode)
            previous = (mv, ma)
            bench.confirm_idle(previous)
            print('Applied in browser, OFF verified', previous, flush=True)
            cycle(bench, page, previous, mode)
    finally:
        bench.rescue_off()
        d = bench.state()
        point = setting(d['measurement'])
        if point != baseline:
            require(point in [case[:2] for case in CASES], 'Unknown setpoint, abort restore')
            require(bench.get('protection')['limits'] == protected, 'Protections changed')
            bench.command(bench.confirm_idle(point), 'set', baseline)
        bench.confirm_idle(baseline)
        print('Original OFF setting verified', baseline, flush=True)
        page.click('authOpen')
        page.wait('!authBusy && session?.can_manage')
        page.click('logout')
        page.wait('!authBusy && !session?.can_manage')
    time.sleep(2.5)
    bench.confirm_idle(baseline)
    require(bench.get('protection')['limits'] == protected, 'Protections changed')
    require(bench.get('memories')['memories'] == memories, 'Memory values changed')
    stats = bench.get('statistics')
    delta = {k: stats[k]-start[k] for k in ('output_changes','output_ms','gaps','energy_wh','charge_ah')}
    print('Statistics delta', delta, flush=True)
    require(delta['output_changes'] == 6 and delta['output_ms'] > 0 and not delta['gaps'],
            'Unexpected output transitions or gaps')
    require(delta['energy_wh'] > 0 and delta['charge_ah'] > 0, 'Missing energy counters')
    print('Audit', [(r['action'], r['status'], r['result']) for r in bench.get('audit')])
    print('PASS: load cycles, OFF, original settings, protections and memory readback')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ip', type=lan_address)
    parser.add_argument('--initial-mv', type=int, required=True)
    parser.add_argument('--initial-ma', type=int, required=True)
    parser.add_argument('--confirm-47-ohm-and-enable', action='store_true', required=True,
                        help='Confirm the 47 ohm power resistor and permit three physical ON cycles')
    args = parser.parse_args()
    pw = Path(os.environ['RIDEN_TEST_PASSWORD_FILE']).read_text('ascii').strip()
    baseline = (args.initial_mv, args.initial_ma)
    bench = Bench(args.ip)
    with bench.s:
        bench.confirm_idle(baseline)
        html = bench.s.get(bench.base+'/', timeout=6, allow_redirects=False)
        require(html.status_code == 200 and html.content == render_web(ROOT).encode(), 'Unexpected installed UI')
        with chrome() as page:
            bench.login(pw)
            try:
                exercise(bench, page, pw, baseline)
            finally:
                bench.request('POST', 'auth/logout', {})


if __name__ == '__main__':
    main()
