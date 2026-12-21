import unittest
from unittest.mock import patch

import requests

from admin_session import AdminSession


class Response:
    def __init__(self, value=None, error=None):
        self.value = value
        self.error = error
        self.status_code = 200

    def json(self):
        if self.error:
            raise self.error
        return self.value

    def __enter__(self):
        return self

    def __exit__(self, *args):
        pass


class Client:
    def __init__(self):
        self.cookies = {}
        self.headers = {}
        self.calls = []
        self.active = False
        self.closed = False
        self.outage = False
        self.bad_login = False
        self.logout_lost = False

    def request(self, method, url, **kwargs):
        endpoint = url.split('/api/v1/')[1]
        self.calls.append((method, endpoint, kwargs))
        if endpoint == 'auth/login':
            self.cookies['riden_session'] = 'fixture'
            self.active = True
            return Response({'identity': 'admin', 'csrf': 'fixture-csrf'},
                            error=ValueError('bad body') if self.bad_login else None)
        if endpoint == 'auth/session':
            if self.outage:
                self.outage = False
                raise requests.ConnectionError('Wi-Fi outage')
            assert kwargs['headers']['Cookie'] == 'riden_session=fixture'
            return Response({'identity': 'admin' if self.active else 'invalid',
                             'authenticated': self.active, 'csrf': 'fixture-csrf'})
        if endpoint == 'auth/logout':
            assert kwargs['headers']['X-CSRF-Token'] == 'fixture-csrf'
            self.active = False
            self.cookies.clear()
            if self.logout_lost:
                raise requests.ConnectionError('lost logout response')
            return Response({'ok': True})
        raise requests.ConnectionError('uncertain device write')

    def close(self):
        self.closed = True


class SessionTest(unittest.TestCase):
    def setUp(self):
        self.client = Client()
        self.addCleanup(patch.stopall)
        patch('admin_session.requests.Session', return_value=self.client).start()
        patch('admin_session.time.sleep').start()

    def count(self, method, endpoint):
        return sum((m, e) == (method, endpoint) for m, e, _ in self.client.calls)

    def test_write_once_cleanup_after_outage(self):
        with self.assertRaises(requests.ConnectionError):
            with AdminSession('192.168.1.1', 'fixture-password') as session:
                self.client.outage = True
                self.client.logout_lost = True
                session.request('PUT', 'network', json={}, timeout=110)
        self.assertEqual(self.count('POST', 'auth/login'), 1)
        self.assertEqual(self.count('PUT', 'network'), 1)
        self.assertEqual(self.client.calls[1][2]['timeout'], 110)
        self.assertEqual(self.count('POST', 'auth/logout'), 1)
        self.assertEqual(self.count('GET', 'auth/session'), 3)
        self.assertFalse(self.client.active)
        self.assertTrue(self.client.closed)

    def test_login_body_failure(self):
        self.client.bad_login = True
        with self.assertRaises(ValueError):
            with AdminSession('192.168.1.1', 'fixture-password'):
                self.fail('unexpected login success')
        self.assertEqual(self.count('POST', 'auth/logout'), 1)
        self.assertFalse(self.client.active)
        self.assertTrue(self.client.closed)

    def test_restart_invalidates_session(self):
        with AdminSession('192.168.1.1', 'fixture-password'):
            self.client.active = False
        self.assertEqual(self.count('POST', 'auth/logout'), 0)
        self.assertTrue(self.client.closed)

    def test_cleanup_failure_preserves_original_exception(self):
        with self.assertRaisesRegex(RuntimeError, 'test failure') as caught:
            with AdminSession('192.168.1.1', 'fixture-password', cleanup_timeout=0):
                self.client.outage = True
                raise RuntimeError('test failure')
        self.assertIn('Could not verify session logout', caught.exception.__notes__[0])
        self.assertTrue(self.client.closed)


if __name__ == '__main__':
    unittest.main()
