'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const path = require('node:path');
const os = require('node:os');
const crypto = require('node:crypto');
const { getFirmware, listVersions } = require('./releases.cjs');

const fingerprint = 'e4b98255e274fe06b1e7698973f40885445ab4e266990af6fbe039d63b710558';
const sha256 = bytes => crypto.createHash('sha256').update(bytes).digest('hex');
const filename = 'firmware-0.8.0.json';
const version = '0.8.0';
const prefix = `ridenlink-${version}-esp8266`;

function fakeRelease(version = '0.8.0') {
  const prefix = 'ridenlink-' + version + '-esp8266';
  const factory = Buffer.alloc(512);
  factory[0] = 0xe9;
  factory.write('RIDENLINK-OTA1\0' + '0,0,115200,1,0,1,1\0' + version + '\0', factory.length - 96, 'ascii');
  const ota = Buffer.concat([factory, Buffer.alloc(256), Buffer.from([0, 1, 0, 0])]);
  const manifest = {
    schema_version: 1, version, platform: 'esp8266', target: '0,0,115200,1,0,1,1', distributable: true,
    signature: { algorithm: 'RSA-2048-PKCS1-v1_5-SHA256', public_key_sha256: fingerprint },
    artifacts: {
      [`${prefix}-factory.bin`]: { size: factory.length, sha256: sha256(factory) },
      [`${prefix}-ota.bin`]: { size: ota.length, sha256: sha256(ota) },
    },
  };
  return { manifest, factory, ota };
}

function mockRelease(t, { manifest, factory, ota }) {
  t.mock.method(globalThis, 'fetch', async url => {
    if (url.endsWith('manifest.json')) return new Response(JSON.stringify(manifest));
    if (url.endsWith('-factory.bin')) return new Response(factory);
    if (url.endsWith('-ota.bin')) return new Response(ota);
    throw new Error('Unexpected request');
  });
}

async function temporary(t) {
  const dir = await fs.mkdtemp(path.join(os.tmpdir(), 'riden-firmware-test-'));
  t.after(() => fs.rm(dir, { recursive: true, force: true }));
  return dir;
}

test('Odmítne nepodporované verze a nebezpečné cesty ještě před připojením', async t => {
  const dir = await temporary(t);
  const fetch = t.mock.method(globalThis, 'fetch', async () => { throw new Error('Unexpected request'); });
  for (const version of ['../test', '0.7.0', '0.10.0', '1.0.0', '0.9.01', '0.9.1-01', '0.8.01', '0.8.1-01', 'v0.8.0', ''])
    await assert.rejects(getFirmware(dir, version), /Nepodporovaná verze/);
  assert.equal(fetch.mock.callCount(), 0);
});

test('Nespoléhá na manifest s cizím podpisovým klíčem', async t => {
  const dir = await temporary(t);
  const data = fakeRelease();
  data.manifest.signature.public_key_sha256 = '0'.repeat(64);
  mockRelease(t, data);
  await assert.rejects(getFirmware(dir, version), /podpisový klíč/);
  assert.deepEqual(await fs.readdir(dir), []);
});

test('Odmítne falešný podpis i při správných hashech a traileru', async t => {
  const dir = await temporary(t);
  mockRelease(t, fakeRelease());
  await assert.rejects(getFirmware(dir, version), /Podpis firmwaru OTA/);
  assert.deepEqual(await fs.readdir(dir), []);
});

test('Odmítne jiné tělo a chybný kontrolní součet', async t => {
  const dir = await temporary(t);
  const data = fakeRelease();
  data.factory[10] ^= 1;
  mockRelease(t, data);
  await assert.rejects(getFirmware(dir, version), /kontrolní součet/);
  assert.deepEqual(await fs.readdir(dir), []);
});

test('Odmítne podvrženou mezipaměť offline', async t => {
  const dir = await temporary(t);
  const { manifest, factory, ota } = fakeRelease();
  await fs.writeFile(path.join(dir, filename), JSON.stringify({ manifest, factory: factory.toString('base64'), ota: ota.toString('base64') }));
  t.mock.method(globalThis, 'fetch', async () => { throw new Error('Offline'); });
  await assert.rejects(getFirmware(dir, version), /Mezipaměť firmwaru nelze ověřit/);
  await assert.rejects(getFirmware(dir), /Připojení/);
});

test('Skutečné vydání 0.8.0, offline ověření a změna podepsaného těla', { skip: !process.env.RIDEN_TEST_LIVE_RELEASE }, async t => {
  const dir = await temporary(t);
  assert.ok((await listVersions()).includes(version));
  const first = await getFirmware(dir, version);
  assert.equal(first.version, version);
  assert.equal(first.cached, false);
  assert.equal(sha256(first.factory), '5efdb6056974214de9e59a6278b9b25a8413314f545102aa3e90d10a3db662f6');
  t.mock.method(globalThis, 'fetch', async () => { throw new Error('Offline'); });
  const second = await getFirmware(dir);
  assert.equal(second.cached, true);
  assert.deepEqual(second.factory, first.factory);
  const file = path.join(dir, filename);
  const cache = JSON.parse(await fs.readFile(file, 'utf8'));
  const factory = Buffer.from(cache.factory, 'base64');
  factory[10] ^= 1;
  cache.factory = factory.toString('base64');
  cache.manifest.artifacts[`${prefix}-factory.bin`].sha256 = sha256(factory);
  await fs.writeFile(file, JSON.stringify(cache));
  await assert.rejects(getFirmware(dir, version), /Mezipaměť firmwaru nelze ověřit/);
  await assert.rejects(getFirmware(dir), /Připojení/);
});

test('Seznam nabízí kompatibilní stabilní verze a RC ve správném pořadí', async t => {
  const versions = ['0.8.1-rc.2', '0.8.1-rc.10', '0.8.0', '0.9.0', '0.9.1-rc.1', '0.9.2', '0.9.3', '0.7.0', '0.8.2'];
  const releases = versions.map(version => ({
    tag_name: `v${version}`, draft: version === '0.8.2', prerelease: version.includes('-'),
    assets: ['manifest.json', `ridenlink-${version}-esp8266-ota.bin`, `ridenlink-${version}-esp8266-factory.bin`].map(name => ({ name })),
  }));
  t.mock.method(globalThis, 'fetch', async url => {
    if (url.includes('/releases?')) return new Response(JSON.stringify(releases));
    const version = /\/v([^/]+)\/manifest\.json$/.exec(url)[1];
    const { manifest } = fakeRelease(version);
    if(version==='0.9.2')manifest.target='0,0,9600,1,0,1,1';
    if(version==='0.9.3')manifest.signature.public_key_sha256='0'.repeat(64);
    return new Response(JSON.stringify(manifest));
  });
  assert.deepEqual(await listVersions(), ['0.9.1-rc.1','0.9.0','0.8.1-rc.10', '0.8.1-rc.2', '0.8.0']);
});

test('Řada 0.9 používá stejný podepsaný profil, klíč i kontrolu obrazu', async t => {
  const dir = await temporary(t);
  const data = fakeRelease('0.9.0');
  mockRelease(t,data);
  await assert.rejects(getFirmware(dir,'0.9.0'), /Podpis firmwaru OTA/);
  assert.deepEqual(await fs.readdir(dir),[]);
});

test('Instalátor přímo odmítne 0.9 s odlišným profilem', async t => {
  const dir = await temporary(t);
  const data = fakeRelease('0.9.0');
  data.manifest.target='0,0,9600,1,0,1,1';
  mockRelease(t,data);
  await assert.rejects(getFirmware(dir,'0.9.0'),/Nekompatibilní manifest/);
  assert.deepEqual(await fs.readdir(dir),[]);
});
