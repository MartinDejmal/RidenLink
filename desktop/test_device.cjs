'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { createCipheriv, createDecipheriv, randomBytes } = require('node:crypto');
const { prepareDevice, encodeDevice } = require('./device.cjs');

function temporary(t) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'riden-device-test-'));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  return dir;
}

function secureStorage() {
  const key = randomBytes(32);
  return {
    isEncryptionAvailable: () => true,
    getSelectedStorageBackend: () => 'gnome_libsecret',
    encryptString(value) {
      const nonce = randomBytes(12);
      const cipher = createCipheriv('aes-256-gcm', key, nonce);
      const ciphertext = Buffer.concat([cipher.update(value, 'utf8'), cipher.final()]);
      return Buffer.concat([nonce, cipher.getAuthTag(), ciphertext]);
    },
    decryptString(value) {
      const decipher = createDecipheriv('aes-256-gcm', key, value.subarray(0, 12));
      decipher.setAuthTag(value.subarray(12, 28));
      return Buffer.concat([decipher.update(value.subarray(28)), decipher.final()]).toString('utf8');
    }
  };
}

const mac = 'ac:d0:74:00:ab:cd';

test('matches tools/device_config.py and firmware field offsets', () => {
  // Python: base64.b64encode(encode('admin!123456', '~'*48, 'setup!123456')).decode()
  const python = 'UkxCT09UMDFhZG1pbiExMjM0NTYAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAfn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+fn5+AAAAAHNldHVwITEyMzQ1NgAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABikbljbjsj6PJ+JFnHGjgfTaZ/Ki5x8/V5ggacx+5CZA==';
  const device = encodeDevice('admin!123456', '~'.repeat(48), 'setup!123456');
  assert.equal(device.length, 196);
  assert.deepEqual(device, Buffer.from(python, 'base64'));
  for (const invalid of ['short', 'long'.repeat(13), 'space 123456', 'abc123456789\n', 'é'.repeat(12), 'setup!123456']) {
    assert.throws(() => encodeDevice(invalid, '~'.repeat(48), 'setup!123456'));
  }
});

test('persists independent credentials before returning and reuses them by MAC', t => {
  const dir = temporary(t);
  const storage = secureStorage();
  const first = prepareDevice(dir, mac, storage);
  assert.equal(first.ssid, 'RidenLink-00abcd');
  assert.equal(new Set([first.admin, first.ota, first.setup]).size, 3);
  for (const password of [first.admin, first.ota, first.setup]) assert.match(password, /^[A-Za-z0-9_-]{24}$/);
  assert.deepEqual(first.device, encodeDevice(first.admin, first.ota, first.setup));
  assert.deepEqual(fs.readdirSync(dir), ['riden-device-acd07400abcd.bin']);
  const storedPath = path.join(dir, fs.readdirSync(dir)[0]);
  const ciphertext = fs.readFileSync(storedPath);
  for (const secret of [first.admin, first.ota, first.setup, first.device]) assert(!ciphertext.includes(secret));
  assert.deepEqual(prepareDevice(dir, 'AC-D0-74-00-AB-CD', storage), first);
  assert.deepEqual(prepareDevice(dir, 'ACD07400ABCD', storage), first);
  assert.deepEqual(fs.readFileSync(storedPath), ciphertext);
  const second = prepareDevice(dir, '18:fe:34:00:ab:cd', storage);
  assert.notDeepEqual(second.device, first.device);
  assert.equal(second.ssid, first.ssid);
});

test('rejects invalid addresses and unavailable or insecure encryption before writing', t => {
  const dir = temporary(t);
  const storage = secureStorage();
  for (const invalid of ['', '../ab', null, 'ac:d0-74:00:ab:cd', 'ac:d0:74:00:ab:cd\n']) {
    assert.throws(() => prepareDevice(dir, invalid, storage), /MAC/);
  }
  for (const insecure of [
    {},
    { ...storage, isEncryptionAvailable: () => false },
    { ...storage, getSelectedStorageBackend: () => 'basic_text' },
    { ...storage, getSelectedStorageBackend: () => 'unknown' },
    { ...storage, encryptString: () => { throw new Error(); } },
    { ...storage, encryptString: value => Buffer.from(value), decryptString: value => value.toString() },
    { ...storage, decryptString: () => 'invalid' }
  ]) {
    assert.throws(() => prepareDevice(dir, mac, insecure), /bezpečn/i);
    assert.deepEqual(fs.readdirSync(dir), []);
  }
});

test('keeps already saved credentials when ciphertext is unreadable or bound to another MAC', t => {
  const dir = temporary(t);
  const storage = secureStorage();
  prepareDevice(dir, mac, storage);
  const file = path.join(dir, 'riden-device-acd07400abcd.bin');
  const ciphertext = fs.readFileSync(file);
  assert.throws(() => prepareDevice(dir, mac, secureStorage()), /načíst/);
  assert.deepEqual(fs.readFileSync(file), ciphertext);
  const wrongMac = 'ac:d0:74:00:ab:ce';
  const other = path.join(dir, 'riden-device-acd07400abce.bin');
  fs.copyFileSync(file, other);
  assert.throws(() => prepareDevice(dir, wrongMac, storage), /načíst/);
  assert.deepEqual(fs.readFileSync(other), ciphertext);
  fs.writeFileSync(file, Buffer.from('broken'));
  assert.throws(() => prepareDevice(dir, mac, storage), /načíst/);
  assert.equal(fs.readFileSync(file, 'utf8'), 'broken');
});

test('fails when the local storage cannot be written', t => {
  const dir = temporary(t);
  const file = path.join(dir, 'existing-file');
  fs.writeFileSync(file, 'fixture');
  assert.throws(() => prepareDevice(file, mac, secureStorage()), /nelze/);
  assert.equal(fs.readFileSync(file, 'utf8'), 'fixture');
});
