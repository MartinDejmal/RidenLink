"""Loopback-only interoperability check. Requires PyVISA, pyvisa-py and pymodbus."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import math
import socket
import subprocess
import sys
import time

import pyvisa
from pymodbus.client import ModbusTcpClient


def check(server, stale):
    manager = pyvisa.ResourceManager('@py')
    with subprocess.Popen([server] + (['--stale'] if stale else [])) as child:
        try:
            time.sleep(.25)
            assert child.poll() is None
            with closing(manager.open_resource('TCPIP0::127.0.0.1::15025::SOCKET',
                                              read_termination='\n', write_termination='\n',
                                              timeout=2500)) as instrument, \
                    closing(ModbusTcpClient('127.0.0.1', port=1502, retries=0, timeout=2)) as bus:
                assert bus.connect()
                def read():
                    return bus.read_holding_registers(519, count=4, device_id=1)
                if stale:
                    assert math.isnan(float(instrument.query('MEAS:VOLT?')))
                    assert instrument.query('SYST:ERR?').startswith('-230')
                    assert read().exception_code == 4
                    print('stale SCPI + Modbus OK')
                    return
                assert instrument.query('*IDN?').startswith('RidenLink,RD6006,')
                values = [float(instrument.query(f'MEAS:{name}?')) for name in ('VOLT','CURR','POW')]
                words = read().registers
                assert [words[0]/100, words[1]/1000, ((words[2]<<16)+words[3])/100] == values
                output = instrument.query('OUTP?')
                instrument.write('OUTP ' + ('0' if output == '1' else '1'))
                assert instrument.query('SYST:ERR?').startswith('-203')
                assert bus.write_register(18, int(output == '0'), device_id=1).exception_code == 1
                assert instrument.query('OUTP?') == output and read().registers == words

                def scpi_loop():
                    for _ in range(250):
                        assert float(instrument.query('MEAS:VOLT?')) == values[0]

                def bus_loop():
                    for _ in range(250):
                        assert read().registers == words

                with ThreadPoolExecutor(max_workers=2) as pool:
                    for job in [pool.submit(scpi_loop), pool.submit(bus_loop)]:
                        job.result(timeout=30)
                # Keep the original sessions open while incomplete clients expire.
                with socket.create_connection(('127.0.0.1',15025),timeout=6) as text, \
                        socket.create_connection(('127.0.0.1',1502),timeout=6) as binary:
                    text.sendall(b'MEAS:')
                    binary.sendall(b'\x01\x02\x00')
                    assert text.recv(1) == binary.recv(1) == b''
                assert instrument.query('OUTP?') == output and read().registers == words
                print('dual socket OK: 250 + 250 reads, both writes rejected')
        finally:
            child.terminate()
            child.wait(timeout=5)
            manager.close()


if __name__ == '__main__':
    check(sys.argv[1], False)
    check(sys.argv[1], True)
