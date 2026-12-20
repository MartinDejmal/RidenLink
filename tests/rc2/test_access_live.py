"""Offline checks for live acceptance guards and redacted failures."""
import unittest
from unittest.mock import Mock

import requests

from access_live import AUTH, Failure, request, verify_identity


class SafetyTests(unittest.TestCase):
    def setUp(self):
        self.client = Mock()
        self.base = 'http://192.0.2.1'

    def test_device_mutations_never_sent(self):
        for path in ('/api/v1/setpoint', '/api/v1/output'):
            with self.assertRaises(Failure):
                request(self.client, self.base, 'PUT', path, 200, json={})
        self.client.request.assert_not_called()

    def test_password_change_never_sent(self):
        for status, body in [(200, {}), (403, {'new_password': 'example'}), (200, {'new_password': 'example'})]:
            with self.assertRaises(Failure):
                request(self.client, self.base, 'POST', AUTH + 'password', status, json=body)
        self.client.request.assert_not_called()

    def test_get_disables_redirects_and_does_not_log_body(self):
        result = Mock(status_code=302, headers={}, text='private example')
        self.client.request.return_value = result
        with self.assertRaisesRegex(Failure, 'HTTP 302, expected 200') as error:
            request(self.client, self.base, 'GET', AUTH + 'session', 200)
        self.assertNotIn('private example', str(error.exception))
        self.client.request.assert_called_once_with('GET', self.base + AUTH + 'session',
                                                    timeout=15, allow_redirects=False, headers={'Connection':'close'})

    def test_transport_redaction(self):
        self.client.request.side_effect = requests.RequestException('private example')
        with self.assertRaisesRegex(Failure, 'transport error') as error:
            request(self.client, self.base, 'POST', AUTH + 'login', 200, json={'password': 'private example'})
        self.assertNotIn('private example', str(error.exception))

    def test_identity_matrix(self):
        for identity in ('anonymous', 'invalid', 'read', 'write', 'admin'):
            valid = identity in ('read', 'write', 'admin')
            write = identity in ('write', 'admin')
            document = {'identity': identity, 'authenticated': valid, 'can_write': write,
                        'can_manage': identity == 'admin', 'storage_ready': True,
                        'default_password': False, 'id': '0' * 16 if valid else ''}
            verify_identity(document, identity)
            document['can_manage'] = identity != 'admin'
            with self.assertRaises(Failure):
                verify_identity(document, identity)


if __name__ == '__main__':
    unittest.main()
