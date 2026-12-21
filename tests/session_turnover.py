"""Run explicitly against a test ESP, consuming at most one temporary admin slot."""

import argparse
from getpass import getpass
import time

from admin_session import AdminSession


class IntentionalExit(Exception):
    """Simulate a test failure while the admin session is active."""


def verify(ip, password):
    for index in range(5):
        if index:
            time.sleep(4)
        try:
            with AdminSession(ip, password) as admin:
                identity = admin.identity()
                if identity.get('identity') != 'admin' or not identity.get('can_manage'):
                    raise RuntimeError('Admin session was not confirmed')
                if index % 2:
                    raise IntentionalExit()
        except IntentionalExit as error:
            if getattr(error, '__notes__', None):
                raise RuntimeError('Cleanup after simulated failure was not confirmed') from error
        print(f'{index + 1}/5 logout verified', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ip', help='Private IPv4 address of the test ESP')
    verify(parser.parse_args().ip, getpass('Admin password: '))
