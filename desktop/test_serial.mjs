import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { connect } from './serial.mjs';

const FLASH_SIZE = 4 * 1024 * 1024;
const CHECK_SIZE = 256 * 1024;
const DEVICE_OFFSET = 0x3c0000;
const factory = Uint8Array.of(0xe9, 1, 2, 0x40, 4, 5, 6, 7);
const device = new Uint8Array(196).fill(0x56);

function mock(settings = {}) {
  const flash = new Uint8Array(FLASH_SIZE).fill(0xff);
  const calls = [];
  const progress = [];
  let pendingDigest;
  class Transport {
    constructor(_port, tracing) { assert.equal(tracing, false); }
    async disconnect() { calls.push(['close']); }
    async read() {
      assert.ok(pendingDigest);
      const digest = pendingDigest;
      pendingDigest = undefined;
      return digest;
    }
  }
  class ESPLoader {
    constructor(options) {
      assert.equal(options.romBaudrate, options.baudrate);
      assert.equal(options.enableTracing, false);
      assert.equal(options.debugLogging, false);
      assert.equal(options.serialOptions.bufferSize, 64 * 1024);
      this.chip = {
        CHIP_NAME: settings.family ?? 'ESP8266',
        getChipDescription: async () => settings.description ?? 'ESP8266EX',
        readMac: async () => settings.mac ?? '18:fe:34:12:34:56',
      };
    }
    async detectChip(mode) { calls.push(['detect', mode]); }
    async runStub() { this.IS_STUB = !settings.noStub; calls.push(['stub']); }
    async detectFlashSize() { return settings.size ?? '4MB'; }
    async flashMd5sum(address, size) {
      calls.push(['md5', address, size]);
      if (settings.failDigest) return '';
      return createHash('md5').update(flash.subarray(address, address + size)).digest('hex');
    }
    async writeFlash(options) {
      assert.equal(options.eraseAll, false);
      assert.equal(options.flashSize, 'keep');
      assert.equal(options.flashMode, 'keep');
      assert.equal(options.flashFreq, 'keep');
      assert.equal(options.fileArray.length, 1);
      const { data, address } = options.fileArray[0];
      calls.push(['write', address, data.length]);
      if (settings.failWrite === address) throw new Error('serial secret');
      flash.set(data, address);
      options.reportProgress(0, data.length, data.length);
    }
    async readFlash(address, length, onRead) {
      calls.push(['read', address, length]);
      const bytes = flash.slice(address, address + length);
      pendingDigest = new Uint8Array(createHash('md5').update(bytes).digest());
      if (settings.badDigest === address) pendingDigest[0] ^= 1;
      if (settings.badRead === address) bytes[0] ^= 1;
      if (settings.shortRead === address) return bytes.slice(0, -1);
      onRead(bytes, bytes.length, bytes.length);
      return bytes;
    }
  }
  const open = () => connect({}, message => progress.push(message), { Transport, ESPLoader });
  return { flash, calls, progress, open };
}

test('manual ROM connect checks every blank flash range and writes verified images', async () => {
  const m = mock();
  const session = await m.open();
  assert.equal(session.mac, '18:fe:34:12:34:56');
  assert.equal(session.blank, true);
  assert.deepEqual(m.calls.slice(0, 2), [['detect', 'no_reset'], ['stub']]);
  const ranges = Array.from({ length: 16 }, (_, i) => ['md5', i * CHECK_SIZE, CHECK_SIZE]);
  assert.deepEqual(m.calls.filter(c => c[0] === 'md5'), ranges);
  await session.write(factory, device);
  assert.deepEqual(m.calls.filter(c => c[0] === 'md5'), [...ranges, ...ranges, ['md5', DEVICE_OFFSET, 196], ['md5', 0, factory.length]]);
  assert.deepEqual(m.calls.filter(c => ['write', 'read'].includes(c[0])), [
    ['write', DEVICE_OFFSET, 196], ['read', DEVICE_OFFSET, 196],
    ['write', 0, factory.length], ['read', 0, factory.length],
  ]);
  assert.deepEqual(m.flash.slice(DEVICE_OFFSET, DEVICE_OFFSET + 196), device);
  assert.deepEqual(m.flash.slice(0, factory.length), factory);
  assert.equal(session.blank, false);
  await assert.rejects(session.write(factory, device));
  await session.close();
  await session.close();
  assert.equal(m.calls.filter(c => c[0] === 'close').length, 1);
});

test('nonblank byte in final sector prohibits any write', async () => {
  const m = mock();
  m.flash[FLASH_SIZE - 1] = 0;
  const session = await m.open();
  assert.equal(session.blank, false);
  await assert.rejects(session.write(factory, device));
  assert.equal(m.calls.filter(c => c[0] === 'write').length, 0);
  await session.close();
});

test('changed flash between initial check and write is refused', async () => {
  const m = mock();
  const session = await m.open();
  m.flash[0x100000] = 0;
  await assert.rejects(session.write(factory, device));
  assert.equal(m.calls.filter(c => c[0] === 'write').length, 0);
  await session.close();
});

for (const settings of [{family: 'ESP32'}, {description: 'ESP8285'}, {size: '2MB'},
    {mac: '00:00:00:00:00:00'}, {noStub: true}, {failDigest: true}]) {
  test(`invalid hardware or verification: ${Object.keys(settings)[0]}`, async () => {
    const m = mock(settings);
    await assert.rejects(m.open());
    assert.ok(m.calls.some(c => c[0] === 'close'));
    assert.ok(!m.calls.some(c => c[0] === 'write'));
  });
}

for (const settings of [{failWrite: DEVICE_OFFSET}, {badRead: DEVICE_OFFSET}, {shortRead: DEVICE_OFFSET}, {badDigest: DEVICE_OFFSET}]) {
  test(`provision failure cannot write factory: ${Object.keys(settings)[0]}`, async () => {
    const m = mock(settings);
    const session = await m.open();
    await assert.rejects(session.write(factory, device), /Modul může být částečně naprogramovaný/);
    assert.equal(session.blank, false);
    assert.ok(!m.calls.some(c => c[0] === 'write' && c[1] === 0));
    await assert.rejects(session.write(factory, device));
    await session.close();
  });
}

test('readback mismatch of factory fails closed', async () => {
  const m = mock({badRead: 0});
  const session = await m.open();
  await assert.rejects(session.write(factory, device));
  assert.equal(session.blank, false);
  await session.close();
});

test('invalid inputs never touch flash and can be corrected; closed session cannot write', async () => {
  const m = mock();
  const session = await m.open();
  await assert.rejects(session.write(factory, device.slice(1)));
  await assert.rejects(session.write(new Uint8Array(10), device));
  assert.ok(!m.calls.some(c => c[0] === 'write'));
  assert.equal(session.blank, true);
  await session.close();
  await assert.rejects(session.write(factory, device));
});

test('factory readback is bounded and verifies four-byte padding', async () => {
  const m = mock();
  const session = await m.open();
  const image = new Uint8Array(64 * 1024 + 3).fill(0x24);
  image[0] = 0xe9;
  await session.write(image, device);
  assert.deepEqual(m.calls.filter(c => c[0] === 'read'), [
    ['read', DEVICE_OFFSET, 196], ['read', 0, 64 * 1024], ['read', 64 * 1024, 4],
  ]);
  assert.equal(m.flash[image.length], 0xff);
  await session.close();
});

// Run the actual esptool-js compressor, packet builder and read loop.
// Only the ROM/stub commands and serial transport are simulated.
test('esptool-js writes and reads both images against an in-memory stub', async () => {
  const { ESPLoader } = await import('esptool-js');
  const { inflateSync } = await import('node:zlib');
  const { randomBytes } = await import('node:crypto');
  const flash = Buffer.alloc(FLASH_SIZE, 255);
  const frames = [];
  const addresses = [];
  const digest = bytes => createHash('md5').update(bytes).digest();
  let start, blocks, ack;
  class Transport {
    getInfo() { return 'emulated'; }
    async read() { return frames.shift(); }
    async write(data) {
      const n = Buffer.from(data).readUInt32LE();
      assert.ok(n > ack && n - ack <= 4096);
      ack = n;
    }
    async disconnect() {}
  }
  class Loader extends ESPLoader {
    async detectChip() {
      this.chip = { CHIP_NAME: 'ESP8266', getChipDescription: async () => 'ESP8266EX',
        readMac: async () => '18:fe:34:12:34:56' };
    }
    async runStub() { this.IS_STUB = true; }
    async readFlashId() { return 0x1640ef; }
    async checkCommand(name, op, bytes) {
      const packet = Buffer.from(bytes);
      const addr = packet.readUInt32LE();
      if (op === this.ESP_FLASH_DEFL_BEGIN) {
        blocks = [];
        start = packet.readUInt32LE(12);
        addresses.push(start);
      } else if (op === this.ESP_FLASH_DEFL_DATA) {
        assert.equal(packet.readUInt32LE(4), blocks.length);
        blocks.push(packet.subarray(16));
      } else if (op === this.ESP_FLASH_DEFL_END) {
        assert.equal(addr, 1);
        inflateSync(Buffer.concat(blocks)).copy(flash, start);
      } else if (op === this.ESP_SPI_FLASH_MD5 || op === this.ESP_READ_FLASH) {
        const part = flash.subarray(addr, addr + packet.readUInt32LE(4));
        if (op === this.ESP_SPI_FLASH_MD5) return digest(part);
        assert.equal(frames.length, 0);
        ack = 0;
        for (let i = 0; i < part.length; i += 4096) frames.push(part.subarray(i, i + 4096));
        frames.push(digest(part));
      } else assert.fail(name);
      return 0;
    }
  }
  const image = new Uint8Array(randomBytes(512960));
  image.set(factory);
  const session = await connect({}, undefined, { ESPLoader: Loader, Transport });
  await session.write(image, device);
  await session.close();
  assert.deepEqual(addresses, [DEVICE_OFFSET, 0]);
  assert.ok(flash.subarray(0, image.length).equals(image));
  assert.ok(flash.subarray(DEVICE_OFFSET, DEVICE_OFFSET + device.length).equals(device));
  assert.equal(frames.length, 0);
});
