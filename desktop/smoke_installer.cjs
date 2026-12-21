'use strict';
// A temporary Electron profile, synthetic serial port and in-memory ESP.
// No physical port is selected. Production code has no simulation switch.
const { app, Menu, dialog, BrowserWindow } = require('electron');
const { once } = require('node:events');
const { setTimeout: wait } = require('node:timers/promises');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'riden-installer-'));
app.setPath('userData', dir);
app.commandLine.appendSwitch('riden-smoke');
app.commandLine.appendSwitch('disable-gpu');
const timeout = setTimeout(() => app.exit(1), 60000);
dialog.showMessageBox = async (_win, options) => ({ response: options.cancelId });
dialog.showSaveDialog = async () => ({ filePath: path.join(dir, 'export.txt'), canceled: false });
const js = code => BrowserWindow.getAllWindows().find(w => w.webContents.getURL() === 'riden://installer/')
  .webContents.executeJavaScript(code, true);
async function until(code) {
  for (let i = 0; i < 250; i++) {
    if (await js('Boolean(' + code + ')')) return;
    await wait(50);
  }
  throw Error(code + ': ' + await js('document.getElementById("status").textContent'));
}
async function open() {
  const opening = once(app, 'browser-window-created');
  Menu.getApplicationMenu().getMenuItemById('installer').click();
  const [, win] = await opening;
  win.webContents.on('console-message', details => {
    if (details.level === 'error') console.error(details.message);
  });
  await once(win.webContents, 'did-finish-load');
  assert(await js('window.isSecureContext && !!navigator.serial && !!window.installer && !!port.onclick && install.disabled'));
  return win;
}
async function smoke() {
  if (!process.env.RIDEN_TEST_LIVE_RELEASE) {
    const fixture = require('./releases.cjs');
    fixture.listVersions = async () => ['0.8.0'];
    fixture.getFirmware = async () => ({ version: '0.8.0', factory: Buffer.from([233, 1, 2]), cached: true });
  }
  let win = await open();
  // Check real Web Serial chooser can be cancelled without selecting any port.
  await js('port.click()');
  await until('!port.disabled && document.querySelector("#status").classList.contains("error")');
  assert.match(await js('document.querySelector("#status").textContent'), /Nebyl vybrán port/);
  win.destroy();
  const source = fs.readFileSync(path.join(__dirname, 'wizard.mjs'), 'utf8')
    .replace("import { connect } from './serial.mjs';", `
    navigator.serial.requestPort = async () => ({});
    async function connect() {
      return { mac:'12:34:56:78:90:ab', blank: !!window.empty, close: async () => {},
        async write(f, d) {
          window.valid = f.length >= 3 && f[0] === 233 && d.length === 196 && d[0] === 82;
        }
      };
    }`);
  require.cache[require.resolve('./bundle-installer.cjs')].exports = async () =>
    (await require('esbuild').build({ stdin: { contents: source, resolveDir: __dirname },
      bundle: true, write: false, platform: 'browser' })).outputFiles[0].text;
  win = await open();
  await js('port.click()');
  await until('!port.disabled && install.disabled && document.querySelector("#status").textContent.includes("není prázdná")');
  await js('window.empty=true; port.click()');
  await until('!install.disabled');
  assert.equal(await js('window.valid'), undefined);
  await js('install.click()');
  await until('!result.hidden && !port.disabled');
  assert(await js('window.valid && setup.type==="password" && qr.hidden'));
  await js('reveal.click()');
  await until('qr.naturalWidth && !qr.hidden');
  await js('backup.click()');
  await until('note.textContent.includes("uložena")');
  const secret = await js('admin.value');
  assert(secret.length >= 12 && fs.readFileSync(path.join(dir, 'export.txt'), 'utf8').includes(secret));
  fs.unlinkSync(path.join(dir, 'export.txt'));
  win.destroy();
  win = await open();
  await until('!document.querySelector("#history").hidden');
  await js('recall.click()');
  await until('!result.hidden');
  assert((await js('admin.value')) === secret);
  win.destroy();
  console.log('Installer smoke OK: chooser cancellation, nonblank rejection, explicit install, protected credentials, QR, backup and reopen');
}
app.once('browser-window-created', (_, panel) => panel.webContents.once('did-finish-load', async () => {
  try { await smoke(); clearTimeout(timeout); app.exit(0); }
  catch (error) { console.error(error.message); app.exit(1); }
}));
require('./main.cjs');
