"""Run real firmware routes and simulator on a host with MSVC or g++."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FW = HERE.parents[1] / 'firmware'
MOD = FW / 'lib/RidenModbus/src'
TEL = FW / 'lib/Telemetry/src'


def run_api(lab):
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        for name in ('ESP8266WiFi', 'ESP8266WebServer', 'OtaService', 'Network',
                     'riden_build', 'riden_config', 'riden_web'):
            (folder / (name + '.h')).touch()
        includes = [folder, HERE, MOD, TEL, FW / 'src']
        files = [HERE / 'run.cpp', MOD / 'RidenModbus.cpp', MOD / 'RidenMemories.cpp', MOD / 'RidenWriteSession.cpp', MOD / 'RidenSimulator.cpp', TEL / 'Telemetry.cpp']
        if lab:
            policy = FW / 'lib/ControlPolicy/src'
            includes.append(policy)
            files.extend([policy / 'ControlPolicy.cpp', policy / 'ControlController.cpp'])
        binary = folder / 'api.exe'
        if shutil.which('cl'):
            cmd = ['cl', '/nologo', '/EHsc', '/std:c++14', '/Fe:' + str(binary)]
            cmd += ['/I' + str(d) for d in includes]
        else:
            cmd = ['g++', '-std=c++14', '-o', binary] + ['-I' + str(d) for d in includes]
        if lab:
            cmd.append('/DRIDEN_WRITE_TEST' if shutil.which('cl') else '-DRIDEN_WRITE_TEST')
        subprocess.run(cmd + files, cwd=folder, check=True)
        lines = subprocess.check_output([binary], cwd=folder, text=True).splitlines()
        caps, deny_set, deny_output = map(json.loads, lines[:3])
        assert caps.get('control_lab_passed', False) is lab
        assert caps['control_lock'] == 'read_only_build'
        assert caps['read_only'] and not any(caps[k] for k in ('setpoint', 'output', 'memory'))
        assert deny_set == deny_output == {'error': 'control_disabled'}
        empty, status, measurement, protection, stats, system, history, ready, bank, slot, unavailable, stale = map(json.loads, lines[3:])
        assert ready['memory_read'] and not ready['memory_write']
        assert bank['source'] == 'simulator' and bank['valid']
        assert [row['id'] for row in bank['memories']] == list(range(10))
        assert slot['memory'] == bank['memories'][9]
        assert unavailable['error'] == 'memory_unavailable'
        assert empty['samples'] == 0 and empty['voltage_v']['min'] is None
        assert status['valid'] and not stale['valid'] and stale['age_ms'] >= 3000
        assert status['measurement'] == measurement['measurement']
        assert measurement['measurement']['external_temperature_c'] == 24
        assert (protection['limits']['ovp_v'], protection['limits']['ocp_a']) == ((28, 4) if lab else (14, 2))
        assert protection['protection'] == 0
        assert system['success_pct'] == 100 and system['last_error_age_ms'] is None
        assert system['wifi_reconnects'] == 1
        assert 3250 <= system['poll_start_ms'] <= 3251 and system['poll_start_max_gap_ms'] == 2, system
        assert stats['samples'] == system['sequence'] > 60 and stats['gaps'] == 0
        power = 0 if lab else 15.23
        assert stats['power_w']['avg'] == power
        assert abs(stats['energy_wh'] - power * stats['covered_ms']/3600000) < 1e-7
        # The legacy simulator polls once per second plus the UART cycle.
        # A rolling minute therefore has fewer than 60 distinct acquisitions.
        ages = [row['age_ms'] for row in history['samples']]
        assert 55 <= len(ages) <= 60 and 58000 <= ages[0] - ages[-1] < 60000, ages
        assert all(1000 <= a - b < 1100 for a,b in zip(ages, ages[1:]))
        assert system['poll_hz'] == 1 and system['uart_timeouts'] == 0
        assert all(system[group + '_valid'] for group in ('fast','settings','slow'))
        assert all(obj['source'] == 'simulator' for obj in (status, measurement, protection, stats, system, history))
        print('PASS: 40 s Wi-Fi outage, simulated JSON routes, history, stale data and statistics')


def test_api():
    run_api(False)
    run_api(True)


if __name__ == '__main__':
    test_api()
