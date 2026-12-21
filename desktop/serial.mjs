import { ESPLoader, Transport } from 'esptool-js';

const FLASH_SIZE = 4 * 1024 * 1024;
const CHECK_SIZE = 256 * 1024;
const READ_SIZE = 64 * 1024;
// MD5 of exactly 256 KiB of erased flash (0xff). The stub computes the
// digest on the ESP, avoiding a multi-minute serial transfer of empty data.
const ERASED_MD5 = '09a1d434dbd7197e7c3af8a7c28ca38b';
const DEVICE_OFFSET = 0x3c0000;
const FACTORY_MAX = 0xfe000;

const silentTerminal = { clean() {}, write() {}, writeLine() {} };
const noProgress = () => {};

function percentProgress(progress, label) {
  let previous = -1;
  return (completed, total) => {
    const percent = total ? Math.floor(100 * completed / total) : 0;
    if (percent !== previous) {
      previous = percent;
      progress(`${label} ${percent} %`);
    }
  };
}

async function checkBlank(loader, progress) {
  const report = percentProgress(progress, 'Kontrola celé flash');
  report(0, FLASH_SIZE);
  for (let address = 0; address < FLASH_SIZE; address += CHECK_SIZE) {
    const digest = await loader.flashMd5sum(address, CHECK_SIZE);
    if (typeof digest !== 'string' || !/^[0-9a-f]{32}$/i.test(digest)) {
      throw new Error('ESP nevrátil platný kontrolní součet flash.');
    }
    if (digest.toLowerCase() !== ERASED_MD5) return false;
    report(address + CHECK_SIZE, FLASH_SIZE);
  }
  return true;
}

async function writeAndVerify(loader, transport, data, address, label, progress) {
  const reportWrite = percentProgress(progress, `Zápis ${label}`);
  await loader.writeFlash({
    fileArray: [{ data, address }],
    flashSize: 'keep', flashMode: 'keep', flashFreq: 'keep',
    eraseAll: false, compress: true,
    reportProgress: (_index, completed, total) => reportWrite(completed, total),
  });
  const reportRead = percentProgress(progress, `Kontrola zápisu ${label}`);
  reportRead(0, data.length);
  // Match esptool's four-byte FF padding and bound the readback's memory use.
  const paddedLength = Math.ceil(data.length / 4) * 4;
  for (let offset = 0; offset < paddedLength; offset += READ_SIZE) {
    const length = Math.min(READ_SIZE, paddedLength - offset);
    const readback = await loader.readFlash(address + offset, length,
      (_packet, completed) => reportRead(Math.min(data.length, offset + completed), data.length));
    // Version 0.7.1 leaves the stub's final raw MD5 frame unread. Explicitly
    // consume it and confirm the digest before sending another command.
    const digest = await transport.read(5000);
    if (!(digest instanceof Uint8Array) || digest.length !== 16 ||
        !(readback instanceof Uint8Array) || readback.length !== length ||
        !readback.every((byte, i) => byte === (data[offset + i] ?? 0xff))) {
      throw new Error('Zpětné čtení flash se neshoduje.');
    }
    const digestHex = Array.from(digest, byte => byte.toString(16).padStart(2, '0')).join('');
    if ((await loader.flashMd5sum(address + offset, length)).toLowerCase() !== digestHex) {
      throw new Error('Kontrolní součet zpětného čtení flash se neshoduje.');
    }
  }
  reportRead(data.length, data.length);
}

export async function connect(port, progress = noProgress, implementation = { ESPLoader, Transport }) {
  const transport = new implementation.Transport(port, false);
  // Some transport lifecycle errors call trace even when tracing is disabled.
  transport.trace = noProgress;
  // Fixed baud avoids reopening the serial port, which can reset some boards.
  const loader = new implementation.ESPLoader({ transport, baudrate: 115200,
    romBaudrate: 115200, serialOptions: { bufferSize: READ_SIZE }, terminal: silentTerminal, debugLogging: false, enableTracing: false });
  let closed = false;
  let busy = false;
  let blank = false;
  let mac;
  let phase = 'Připojení se nezdařilo. Ověřte GPIO0 a ruční reset do režimu nahrávání.';

  async function close() {
    if (closed) return;
    if (busy) throw new Error('Počkejte na dokončení probíhajícího zápisu.');
    blank = false;
    await transport.disconnect();
    closed = true;
  }

  try {
    progress('Připojování k zavaděči ESP8266…');
    await loader.detectChip('no_reset');
    if (loader.chip?.CHIP_NAME !== 'ESP8266' ||
        await loader.chip.getChipDescription(loader) !== 'ESP8266EX') {
      phase = 'Připojený čip není ESP8266EX.';
      throw new Error(phase);
    }
    mac = (await loader.chip.readMac(loader)).toLowerCase();
    if (!/^[0-9a-f]{2}(:[0-9a-f]{2}){5}$/.test(mac) || mac.startsWith('00:00:00:') ||
        (parseInt(mac.slice(0, 2), 16) & 1)) {
      phase = 'Nepodařilo se ověřit MAC adresu ESP8266.';
      throw new Error(phase);
    }
    phase = 'Nepodařilo se ověřit flash ESP8266.';
    await loader.runStub();
    if (!loader.IS_STUB) throw new Error(phase);
    if (await loader.detectFlashSize() !== '4MB') {
      phase = 'Instalace vyžaduje potvrzenou flash 4 MB.';
      throw new Error(phase);
    }
    blank = await checkBlank(loader, progress);
    progress(blank ? 'Flash je prázdná, připravena k instalaci.' : 'Flash obsahuje data. Instalace je zakázána.');
  } catch {
    // Never propagate esptool errors or serial packet content to the UI/logs.
    try { await close(); } catch { /* Best effort if the port has disappeared. */ }
    throw new Error(phase);
  }

  return {
    mac,
    get blank() { return blank; },
    async write(factory, device, report = progress) {
      if (closed || busy || !blank) throw new Error('Zápis není povolen. Připojte znovu prázdný ESP8266.');
      if (!(factory instanceof Uint8Array) || factory.length < 8 || factory.length > FACTORY_MAX || factory[0] !== 0xe9 ||
          !(device instanceof Uint8Array) || device.length !== 196) {
        throw new Error('Neplatná velikost nebo formát instalačních souborů.');
      }
      // Copy before asynchronous calls to preserve verified inputs.
      const factoryBytes = new Uint8Array(factory);
      const deviceBytes = new Uint8Array(device);
      busy = true;
      blank = false;
      try {
        // Reconfirm identity and the full erased state after user interaction.
        if ((await loader.chip.readMac(loader)).toLowerCase() !== mac ||
            await loader.detectFlashSize() !== '4MB' || !await checkBlank(loader, report)) {
          throw new Error('Stav modulu se změnil.');
        }
        // Provision and verify credentials before creating bootable firmware.
        await writeAndVerify(loader, transport, deviceBytes, DEVICE_OFFSET, 'údajů zařízení', report);
        await writeAndVerify(loader, transport, factoryBytes, 0, 'firmwaru', report);
        report('Instalace dokončena, oba obrazy ověřeny zpětným čtením.');
      } catch {
        throw new Error('Zápis nebo jeho kontrola se nezdařily. Modul může být částečně naprogramovaný.');
      } finally {
        deviceBytes.fill(0);
        busy = false;
      }
    },
    close,
  };
}
