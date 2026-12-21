'use strict';

const { test } = require('node:test');
const assert = require('node:assert/strict');
const { EventEmitter } = require('node:events');
const { collect, scan, verifyDevice } = require('./discovery.cjs');

const service = '_ridenlink._tcp.local';
const name = 'riden.' + service;
const sender = address => ({ address, port: 5353 });
const record = (type, name, data, ttl = 120) => ({ type, name, data, ttl });
const ptr = record('PTR', service, name);
const srv = record('SRV', name, { target: 'riden.local', port: 80 });
const txt = record('TXT', name, ['api=1', 'model=RD6006', 'version=0.8.2-alpha.1'].map(value => Buffer.from(value)));
const advertised = { answers: [ptr], additionals: [srv, txt] };

test('discovery retains same-name devices and ignores public, loopback and non-mDNS senders', () => {
  const devices = new Map(), questions = [];
  for (const address of ['192.168.1.4', '192.168.1.5', '127.0.0.1', '8.8.8.8']) {
    collect(advertised, sender(address), devices, query => questions.push(query));
  }
  collect(advertised, { address: '192.168.1.6', port: 1234 }, devices, () => assert.fail());
  assert.deepEqual([...devices.keys()], ['192.168.1.4', '192.168.1.5']);
  assert.equal(questions.length, 2);
  assert.equal(devices.get('192.168.1.5').txt.model, 'RD6006');
});

test('split records and goodbye are tracked independently per sender', () => {
  const devices = new Map(), query = () => {};
  const host = sender('10.0.0.4');
  collect({ answers: [ptr] }, host, devices, query);
  collect({ answers: [srv] }, host, devices, query);
  collect({ answers: [txt] }, host, devices, query);
  assert.equal(devices.get(host.address).target, 'riden.local');
  assert.equal(devices.get(host.address).txt.api, '1');
  collect({ answers: [{ ...ptr, ttl: 0 }] }, host, devices, query);
  assert.equal(devices.size, 0);
});

test('verification requests only system without credentials and checks address, name and version', async () => {
  const devices = new Map();
  const host = '192.168.1.4';
  collect(advertised, sender(host), devices, () => {});
  const device = devices.get(host);
  const system = { hostname: 'riden', ip: host, source: 'uart', model_raw: 60062, version: '0.8.2-alpha.1', boot_id: 'started', mac: 'aa:bb:cc:dd:ee:ff' };
  const result = await verifyDevice(device, async (connection, path) => {
    assert.deepEqual(connection, { host, apiKey: '' });
    assert.equal(path, '/api/v1/system');
    return system;
  });
  assert.deepEqual(result, { host, hostname: 'riden', mac: 'AA:BB:CC:DD:EE:FF', version: system.version, model: 'RD6006' });
  for (const patch of [{ ip: '192.168.1.5' }, { hostname: 'other' }, { version: '9.9.9' },
    { model_raw: 60120 }, { source: 'simulator' }, { mac: 'invalid' }, { boot_id: '' }]) {
    assert.equal(await verifyDevice(device, async () => ({ ...system, ...patch })), null);
  }
  assert.equal(await verifyDevice(device, async () => { throw new Error('offline'); }), null);
  assert.equal(await verifyDevice({ ...device, target: undefined }, () => assert.fail()), null);
});

const address = (address, family = 'IPv4', internal = false) => ({ address, family, internal });
const adapters = {
  Ethernet: [address('192.168.1.12')],
  WiFi: [address('10.0.0.12'), address('fe80::a', 'IPv6')],
  Public: [address('8.8.8.8')],
  Loopback: [address('127.0.0.1', 'IPv4', true)],
  duplicate: [address('192.168.1.12')]
};

function mockSocket(options, responseAddresses = [], error = undefined) {
  const socket = new EventEmitter();
  socket.options = options;
  socket.closed = false;
  socket.queried = false;
  socket.query = (questions, callback) => {
    socket.queried = true;
    for (const host of responseAddresses) socket.emit('response', advertised, sender(host));
    callback(null);
  };
  socket.destroy = () => { socket.closed = true; };
  queueMicrotask(() => error ? socket.emit('error', error) : socket.emit('ready'));
  return socket;
}

test('scan binds each private IPv4 interface and deduplicates results across adapters', async () => {
  const sockets = [];
  const results = await scan(options => {
    const hosts = options.interface === '10.0.0.12' ? ['10.0.0.4'] : ['10.0.0.4', '192.168.1.4'];
    const socket = mockSocket(options, hosts);
    sockets.push(socket);
    return socket;
  }, 30, adapters);
  assert.deepEqual(sockets.map(socket => socket.options), [
    { type: 'udp4', interface: '192.168.1.12', bind: '0.0.0.0' },
    { type: 'udp4', interface: '10.0.0.12', bind: '0.0.0.0' }
  ]);
  assert.deepEqual(results.map(device => device.host).sort(), ['10.0.0.4', '192.168.1.4']);
  assert.ok(sockets.every(socket => socket.closed && socket.queried && socket.listenerCount('response') === 0));
});

test('failure of one adapter does not hide results from another', async () => {
  const sockets = [];
  const results = await scan(options => {
    const socket = options.interface === '10.0.0.12' ?
      mockSocket(options, [], new Error('bind')) : mockSocket(options, ['192.168.1.4']);
    sockets.push(socket);
    return socket;
  }, 30, adapters);
  assert.equal(results.length, 1);
  assert.ok(sockets.every(socket => socket.closed));
});

test('empty wildcard scan falls back to private interface binds and closes every socket', async () => {
  const sockets = [];
  const results = await scan(options => {
    const socket = mockSocket(options, options.bind ? [] : ['192.168.1.4']);
    sockets.push(socket);
    return socket;
  }, 30, adapters);
  assert.equal(results.length, 1);
  assert.equal(sockets.length, 4);
  assert.ok(sockets.every(socket => socket.closed));
  assert.ok(sockets.slice(2).every(socket => !Object.hasOwn(socket.options, 'bind')));
});

test('scan does not open sockets without private LAN adapters and reports failed binds', async () => {
  assert.deepEqual(await scan(() => assert.fail(), 30, { Public: adapters.Public }), []);
  await assert.rejects(scan(options => mockSocket(options, [], new Error('bind')), 30, adapters), /bind/);
});
